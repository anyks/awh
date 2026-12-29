/**
 * @file document.cpp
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
 * @brief Автоматические тесты дерева настроек INI — поиск по разделам и свойствам,
 *        перечни повторных значений, подстановка обращений, правка на месте с сохранением
 *        оформления и обратный ход «текст - дерево - текст»
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартные заголовочные файлы
 */
#if !defined(_WIN32) && !defined(_WIN64)
	#include <unistd.h>
/**
 * Для операционной системы MS Windows
 */
#else
	#include <process.h>
	/**
	 * Подменяем getpid версией MS Windows
	 */
	#define getpid _getpid
#endif
#include <tuple>
#include <string>
#include <algorithm>
#include "../../../include/encoding/unicode/utf8.hpp"
#include <csignal>
#include <fstream>
/**
 * Заголовок пределов ресурсов процесса нужен лишь системам POSIX
 *
 * @note У MS Windows его нет вовсе, и подключение без заслона валило сборку ВСЕГО
 *       набора кодеков - собираются они одной программой, и брешь одного файла
 *       уносила с собою проверки всех прочих
 *
 */
#if !defined(_WIN32) && !defined(_WIN64)
	#include <sys/resource.h>
#endif

/**
 * Подключаем заголовочные файлы проекта
 */
#include "../../../include/codec/ini/ini.hpp"
/**
 * Подключаем переносимые ходы по временным файлам проверок
 *
 * @note Заведение каталога зовётся посредником `makeDirectory()`, а не `::mkdir()`
 *       напрямую: у POSIX тот берёт путь да права доступа, а у MinGW под MS Windows -
 *       один лишь путь, и прямой вызов сборку там валит. Указано это у кодека CEF:
 *       проверки кодеков собираются ОДНОЙ программой, и три моих вызова
 *       остановили сборку всего набора, включая чужие проверки
 *
 */
#include "../temporary.hpp"

/**
 * Подключаем заголовочные файлы тестового окружения
 */
#include "../../main.hpp"
#include "../../../include/sys/log.hpp"
#include "../../../include/sys/fmk.hpp"

/**
 * @brief Пространство имён проверок этого файла
 *
 * @note Держится оно безымянным намеренно: проверки кодеков собираются одной
 *       программою, и одноимённые построения разных файлов иначе сходятся в
 *       одно, порождая порчу вдали от места её причины
 *
 */
namespace {
	/**
	 * @brief Способ обращения пути файловой системы в вид, системе годный
	 *
	 * @details Проверки обязаны обращаться к файловой системе ТЕМ ЖЕ ходом, каким
	 *          обращается кодек. Иначе проверка заводит файл под одним именем, а кодек
	 *          ищет под другим, и красный стенд означает не порок кодека, а расхождение
	 *          проверки с ним
	 *
	 * @warning Расхождение это и случилось 09.09.2026: кодеки переведены на широкий путь,
	 *          а проверки остались узкими, и под MS Windows при ACP=1251 пали разом семь
	 *          проверок трёх кодеков. Ни одна из них порока кодека не показывала
	 *
	 * @param path обращаемый путь файловой системы, записанный в UTF-8
	 * @return     путь в виде, годном ходам системы
	 *
	 */
	#if defined(_WIN32) || defined(_WIN64)
		// Обращение пути в широкий вид для систем MS Windows
		static ::std::wstring address(const ::std::string & path) noexcept {
			/**
			 * Обращение ведётся ходом рамки, а не своим перебором знаков
			 *
			 * @warning Прежде здесь лежал собственный обращатель через `utf8::decode` со
			 *          сборкою суррогатной пары - дословный двойник `Framework::convert`.
			 *          Двойник этот снят из кодеков 11.09.2026, а здесь уцелел и прожил
			 *          лишним ещё двое суток. Свой ход опасен не работою, а расхождением:
			 *          починка рамки его не достигает, и проверка начинает мерить не тот
			 *          путь, каким ходит кодек
			 *
			 */
			return awh::fmk::convert(path);
		}
	/**
	 * Для операционной системы, MS Windows не являющейся
	 */
	#else
		// Обращение пути без перекодировки для прочих систем
		static ::std::string address(const ::std::string & path) noexcept {
			// Выводим путь файловой системы без обращения
			return path;
		}
	#endif
	/**
	 * @brief Способ снятия файла с файловой системы
	 *
	 * @param filename путь снимаемого файла
	 * @return         признак успешности снятия файла
	 *
	 */
	static bool dropFile(const ::std::string & filename) noexcept {
		/**
		 * Для операционной системы MS Windows
		 */
		#if defined(_WIN32) || defined(_WIN64)
			// Выводим результат снятия файла широким ходом
			return (::_wremove(address(filename).c_str()) == 0);
		/**
		 * Для операционной системы, MS Windows не являющейся
		 */
		#else
			// Выводим результат снятия файла узким ходом
			return (::remove(filename.c_str()) == 0);
		#endif
	}
	/**
	 * @brief Функция выдачи имени временного файла, по процессу уникального
	 *
	 * @param name имя временного файла без уникализации
	 * @return     имя с номером процесса перед расширением
	 *
	 * @details Имена постоянные годны, покуда набор гонится в одиночку. Два прогона РАЗНЫХ
	 *          процессов из одного дерева пишут в один и тот же файл, и проверка записи
	 *          получает содержимое соседа. Воспроизведено опытом: десять прогонов подряд
	 *          чисто, два прогона разом - `FailedSaveKeepsThePreviousContent` красна
	 *
	 * @warning Помощник `temporary()` от этого НЕ спасает: он выбирает каталог, а имя берёт
	 *          как есть. Уникализация нужна именно имени
	 *
	 */
	static ::std::string unique(const ::std::string & name) noexcept {
		/**
		 * Разыскиваем место расширения имени ЗА последним разделителем пути
		 *
		 * @warning Розыск точки по всему имени негоден: у имени `./каталог/файл` точка
		 *          начала пути была бы принята за расширение, и имя обратилось бы в
		 *          `.-1234/каталог/файл` - путь в каталог несуществующий
		 *
		 */
		const ::std::size_t slash = name.find_last_of("/\\");
		// Разыскиваем место расширения имени
		const ::std::size_t found = name.rfind('.');
		// Получаем место расширения имени, за разделителем стоящее
		const ::std::size_t dot = (((found == ::std::string::npos) || ((slash != ::std::string::npos) && (found < slash))) ? ::std::string::npos : found);
		// Получаем номер текущего процесса
		const ::std::string pid = ::std::to_string(static_cast <long> (::getpid()));
		// Выводим имя с номером процесса перед расширением
		return ((dot == ::std::string::npos) ? (name + "-" + pid) : (name.substr(0, dot) + "-" + pid + name.substr(dot)));
	}
		/**
	 * @brief Ограда подписки на отчёты журнала
	 *
	 * @details Журнал с 13.09.2026 есть пространство ходов статических, и подписка живёт
	 *          в переменных ПРОЦЕССА, переживая ту область, где заведён её сборник. Отчёт,
	 *          пришедший по выходе из области, писал бы в память разрушенную
	 *
	 * @warning Снятие ведётся деструктором, а не зовом в конце проверки: `ASSERT_*`
	 *          выходит возвратом, и хвостовой зов при КРАСНОЙ проверке пропускается -
	 *          подписка оставалась бы висеть, и одна краснота плодила бы порчу у соседей
	 *
	 * @note Доказано щупом 13.09.2026: санитайзер даёт `stack-use-after-scope` на первом
	 *       же отчёте, поданном по выходе из области подписки
	 *
	 */
	class Subscription {
		public:
			/**
			 * @brief Конструктор класса "Subscription"
			 *
			 * @param callback функция приёма отчётов журнала
			 *
			 */
			explicit Subscription(::std::function <void (const awh::log::flag_t, ::std::string_view)> callback) noexcept {
				// Выполняем подписку на отчёты журнала
				awh::log::subscribe(::std::move(callback));
			}
			/**
			 * @brief Деструктор класса "Subscription"
			 *
			 */
			~Subscription() noexcept {
				// Выполняем снятие подписки на отчёты журнала
				awh::log::subscribe(nullptr);
			}
	};
}

/**
 * Используем стандартное пространство имён
 */
using namespace std;
/**
 * Подключаем пространство имён кодеков AWH
 */
using namespace awh::codec;

/**
 * @brief Проверка разбора текста настроек в дерево
 *
 */
/**
 * @brief Проверка постановки владеющего значения по пути
 *
 * @details Ход заведён ради общего вида кодеков рамки: правка дерева зовётся у одних
 *          кодеков ходом значения, у других ходом документа, и потребитель, два кодека
 *          рядом читающий, разыскивал ход не там, где тот лежал
 *
 * @note Проверка держит и то, что постановка по ключу СТРОКОЮ осталась цела: доводы её
 *       и доводы постановки владеющего значения различаются лишь видом, и заведение
 *       второй сделало первую двусмысленной. Ограждение снято шаблоном, а проверка
 *       закрепляет, что обе зовутся по-прежнему
 *
 */
/**
 * @brief Проверка счёта size() детьми корня
 *
 * @details Счёт этот един у всех семи кодеков рамки. Прежде под именем `size()` лежали
 *          ТРИ РАЗНЫЕ величины - узлы арены у YAML, объявленные разделы у INI,
 *          объявленные таблицы у TOML, - и общего договора из них не выходило вовсе
 *
 * @note Величина, от устройства либо от вида записи зависящая, получает СВОЁ имя:
 *       объявленных разделов. Проверка держит обе стороны разом - и новый смысл `size()`, и то, что
 *       прежний счёт никуда не делся, а лишь переехал. Без второй стороны смена вышла
 *       бы молчаливой: зовущий получил бы другое число без единого признака беды
 *
 * @note Смена согласована с прочими кодеками 03.09.2026
 *
 */
/**
 * @brief Проверка чтения и записи настроек в файл
 *
 * @details Ходы эти общие у всех семи кодеков рамки, и у INI с TOML их прежде не было
 *          вовсе
 *
 * @note Проверка держит и ОТКАЗ на ненайденном файле: ненайденный файл пустым текстом не
 *       является, и молчаливый успех сообщил бы потребителю, будто файл прочтён и пуст.
 *       Без этой половины проверка прошла бы и при чтении, ничего не читающем
 *
 */
/**
 * @brief Проверка выдачи кодировки прочитанного текста
 *
 * @details Ход общий у кодеков рамки, текст читающих, и у INI с TOML его прежде не было
 *          вовсе. Кодировку определяет ЧТЕНИЕ - по метке порядка октетов либо по самому
 *          виду текста, - а дерево лишь несёт её потребителю: своего опознания дерево не
 *          ведёт, ибо два опознания разошлись бы молча
 *
 * @note Проверка сличает состояние ДО разбора и ПОСЛЕ: сличать одно лишь «после» мало -
 *       ход, всегда выдающий UTF-8, дал бы тот же ответ и ничего не читая. Случай
 *       подобран так, чтобы неверное поведение давало ИНОЙ ответ, а не тот же самый
 *
 */
TEST(CodecIniDocument, EncodingIsReportedByTheReader){
	// Объект дерева настроек, ещё ничего не разобравший
	ini::document_t document;
	// Выполняем проверку того, что до разбора кодировка не выставлена
	ASSERT_EQ(document.encoding(), ini::encoding_t::NONE);
	// Выполняем разбор текста настроек
	ASSERT_TRUE(document.parse("a = 1\n")) << ini::message(document.error());
	// Выполняем проверку того, что после разбора кодировка опознана
	ASSERT_EQ(document.encoding(), ini::encoding_t::UTF8);
}
// Проверка кругового хода записи и чтения настроек через файл
TEST(CodecIniDocument, LoadAndSaveRoundTrip){
	// Путь до временного файла настроек
	const string filename = string(::testing::TempDir()) + ::unique("ini-roundtrip.conf");
	// Объект дерева настроек, текст разбирающий
	ini::document_t source;
	// Выполняем разбор текста настроек
	ASSERT_TRUE(source.parse("[server]\nhost = anyks\n")) << ini::message(source.error());
	// Выполняем запись настроек в файл
	ASSERT_TRUE(source.save(filename)) << ini::message(source.error());
	// Объект дерева настроек, файл читающий
	ini::document_t loaded;
	// Выполняем чтение настроек из файла
	ASSERT_TRUE(loaded.load(filename)) << ini::message(loaded.error());
	// Выполняем проверку того, что прочтённое совпало с записанным
	ASSERT_EQ(loaded.dump(), source.dump());
	// Выполняем проверку того, что значение по пути пережило круговой ход
	ASSERT_TRUE(loaded.at("/server/host").valid());
	// Объект дерева настроек, ненайденный файл читающий
	ini::document_t missing;
	// Выполняем проверку того, что чтение ненайденного файла ОТКАЗЫВАЕТ
	ASSERT_FALSE(missing.load(filename + ".нет-такого"));
	// Выполняем проверку того, что отказ назвал причину свою
	ASSERT_EQ(missing.error(), ini::error_t::FILE_NOT_OPENED);
	// Выполняем снятие временного файла настроек
	dropFile(filename);
}
/**
 * @brief Проверка сохранения дерева при отсутствии адреса читаемого файла
 *
 */
TEST(CodecIniDocument, EmptyFilenamePreservesTree){
	// Объект дерева настроек
	ini::document_t document;
	// Выполняем разбор исходных настроек
	ASSERT_TRUE(document.parse("key = value\n")) << ini::message(document.error());
	// Исходная запись настроек
	const string expected = document.dump();
	// Выполняем проверку отказа чтения без адреса
	ASSERT_FALSE(document.load(""));
	// Выполняем проверку кода отказа
	ASSERT_EQ(document.error(), ini::error_t::FILE_NOT_OPENED);
	// Выполняем проверку сохранения дерева
	ASSERT_EQ(document.dump(), expected);
}
// Проверка счёта детей корня вместо всех узлов дерева
TEST(CodecIniDocument, SizeCountsChildrenOfTheRoot){
	// Объект дерева документа, текст разбирающий
	ini::document_t document;
	// Выполняем разбор текста о двух детях корня
	ASSERT_TRUE(document.parse("a = 1\n[b]\nc = 2\nd = 3\n")) << ini::message(document.error());
	// Выполняем проверку того, что size() считает ДЕТЕЙ КОРНЯ
	ASSERT_EQ(document.size(), 2u);
	// Выполняем проверку того, что счёт дерева согласен со счётом владеющего значения
	ASSERT_EQ(document.size(), ini::value_t(document).size());
	// Выполняем проверку того, что прежний счёт никуда не делся, а лишь переехал
	ASSERT_NE(document.sections().size(), 0u);
}
// Проверка постановки владеющего значения по пути
TEST(CodecIniDocument, SettingOwningValueByPath){
	// Объект дерева настроек, текст разбирающий
	ini::document_t document;
	// Выполняем разбор текста настроек
	ASSERT_TRUE(document.parse("[server]\nhost = old\n")) << ini::message(document.error());
	// Выполняем проверку того, что постановка по ключу строкою цела
	ASSERT_TRUE(document.set("port", "8080", "server")) << ini::message(document.error());
	// Выполняем постановку владеющего значения по пути
	ASSERT_TRUE(document.set("/server/host", ini::value_t("anyks"))) << ini::message(document.error());
	// Снимаем настройки владеющим значением
	const ini::value_t whole(document);
	// Извлекаемое содержимое простого значения
	string text;
	// Выполняем проверку того, что поставленное значение легло по пути
	ASSERT_TRUE(whole.at("/server/host").value(text));
	// Выполняем проверку содержимого поставленного значения
	ASSERT_EQ(text, "anyks");
	// Выполняем проверку того, что постановка по ключу строкою значение сохранила
	ASSERT_TRUE(whole.at("/server/port").value(text));
	// Выполняем проверку содержимого значения, строкою поставленного
	ASSERT_EQ(text, "8080");
}
// Проверка разбора текста настроек в дерево
TEST(CodecIniDocument, Parse) {
	// Дерево настроек
	ini::document_t document;
	// Выполняем разбор текста настроек
	ASSERT_TRUE(document.parse("; шапка\n[server]\nhost = 127.0.0.1\nport = 8080\n\n[client]\nretries = 3\n"));
	// Выполняем проверку количества объявленных разделов
	ASSERT_EQ(document.size(), 2u);
	// Выполняем проверку наличия объявленного раздела
	ASSERT_TRUE(document.section("server"));
	// Выполняем проверку отсутствия необъявленного раздела
	ASSERT_FALSE(document.section("proxy"));
	// Выполняем проверку значения свойства
	ASSERT_EQ(document.get("host", "server"), "127.0.0.1");
	// Значение номера порта
	uint16_t port = 0;
	// Выполняем разбор значения свойства числом
	ASSERT_TRUE(document.value(port, "port", "server"));
	// Выполняем проверку разобранного значения свойства
	ASSERT_EQ(port, 8080);
	// Выполняем проверку значения свойства чужого раздела
	ASSERT_EQ(document.get("retries", "client"), "3");
	// Выполняем проверку отсутствия свойства в чужом разделе
	ASSERT_FALSE(document.has("host", "client"));
	// Получаем перечень объявленных разделов
	const vector <ini::name_t> sections = document.sections();
	// Выполняем проверку количества объявленных разделов
	ASSERT_EQ(sections.size(), 2u);
	// Выполняем проверку имени первого объявленного раздела
	ASSERT_TRUE(sections.front().is("server"));
	// Выполняем проверку имени последнего объявленного раздела
	ASSERT_TRUE(sections.back().is("client"));
	// Получаем перечень имён свойств раздела
	const vector <string_view> keys = document.keys("server");
	// Выполняем проверку количества имён свойств раздела
	ASSERT_EQ(keys.size(), 2u);
	// Выполняем проверку имени первого свойства раздела
	ASSERT_EQ(keys.front(), "host");
}
/**
 * @brief Проверка обращения со свойствами до первого раздела
 *
 */
TEST(CodecIniDocument, Global) {
	// Дерево настроек
	ini::document_t document;
	// Выполняем разбор текста настроек
	ASSERT_TRUE(document.parse("name = значение\n[a]\nname = другое\n"));
	// Выполняем проверку значения свойства раздела без имени
	ASSERT_EQ(document.get("name"), "значение");
	// Выполняем проверку значения свойства объявленного раздела
	ASSERT_EQ(document.get("name", "a"), "другое");
	/**
	 * Выполняем проверку того, что раздел без имени объявленным не считается
	 */
	ASSERT_EQ(document.sections().size(), 1u);
}
/**
 * @brief Проверка обращения с повторным объявлением свойства
 *
 */
TEST(CodecIniDocument, Duplicates) {
	{
		// Собираемые настройки дерева настроек
		ini::document_t::settings_t settings;
		// Устанавливаем обращение с повторным объявлением свойства
		settings.reader.duplicates = ini::duplicate_t::FIRST;
		// Дерево настроек
		ini::document_t document;
		// Выполняем разбор текста настроек
		// Выполняем установку настроек дерева настроек
		document.settings(settings);
		// Выполняем разбор текста настроек
		ASSERT_TRUE(document.parse("[a]\nk = первое\nk = второе\n"));
		// Выполняем проверку выдачи первого объявления свойства
		ASSERT_EQ(document.get("k", "a"), "первое");
	}{
		// Собираемые настройки дерева настроек
		ini::document_t::settings_t settings;
		// Устанавливаем обращение с повторным объявлением свойства
		settings.reader.duplicates = ini::duplicate_t::LAST;
		// Дерево настроек
		ini::document_t document;
		// Выполняем разбор текста настроек
		// Выполняем установку настроек дерева настроек
		document.settings(settings);
		// Выполняем разбор текста настроек
		ASSERT_TRUE(document.parse("[a]\nk = первое\nk = второе\n"));
		// Выполняем проверку выдачи последнего объявления свойства
		ASSERT_EQ(document.get("k", "a"), "второе");
	}{
		// Дерево настроек
		ini::document_t document;
		// Выполняем разбор текста настроек
		ASSERT_TRUE(document.parse("[a]\nk = первое\nk = второе\n"));
		// Получаем перечень значений свойства
		const vector <string_view> values = document.values("k", "a");
		// Выполняем проверку количества значений свойства
		ASSERT_EQ(values.size(), 2u);
		// Выполняем проверку первого значения свойства
		ASSERT_EQ(values.front(), "первое");
		// Выполняем проверку последнего значения свойства
		ASSERT_EQ(values.back(), "второе");
	}
}
/**
 * @brief Проверка продолжения раздела повторным его объявлением
 *
 */
TEST(CodecIniDocument, Continued) {
	// Дерево настроек
	ini::document_t document;
	// Выполняем разбор текста настроек
	ASSERT_TRUE(document.parse("[a]\nfirst = 1\n[b]\nx = 0\n[a]\nsecond = 2\n"));
	// Выполняем проверку количества объявленных разделов
	ASSERT_EQ(document.size(), 2u);
	// Выполняем проверку значения свойства первого объявления раздела
	ASSERT_EQ(document.get("first", "a"), "1");
	/**
	 * Выполняем проверку значения свойства повторного объявления раздела
	 *
	 * @note Повторное объявление раздела заводит не новый раздел, а продолжение
	 *       прежнего: свойства обоих объявлений принадлежат одному разделу
	 *
	 */
	ASSERT_EQ(document.get("second", "a"), "2");
}
/**
 * @brief Проверка подстановки обращений к значениям других свойств
 *
 */
TEST(CodecIniDocument, References) {
	{
		// Собираемые настройки дерева настроек
		ini::document_t::settings_t settings;
		// Устанавливаем построение обращения к значению другого свойства
		settings.references = ini::reference_t::SHELL;
		// Дерево настроек
		ini::document_t document;
		// Выполняем разбор текста настроек
		// Выполняем установку настроек дерева настроек
		document.settings(settings);
		// Выполняем разбор текста настроек
		ASSERT_TRUE(document.parse("[paths]\nroot = /opt/awh\nlogs = ${root}/logs\n[run]\npid = ${paths:root}/run.pid\n"));
		// Выполняем проверку подстановки обращения к значению своего раздела
		ASSERT_EQ(document.get("logs", "paths"), "/opt/awh/logs");
		// Выполняем проверку подстановки обращения к значению чужого раздела
		ASSERT_EQ(document.get("pid", "run"), "/opt/awh/run.pid");
	}{
		// Собираемые настройки дерева настроек
		ini::document_t::settings_t settings;
		// Устанавливаем построение обращения по образцу configparser
		settings.references = ini::reference_t::PYTHON;
		// Дерево настроек
		ini::document_t document;
		// Выполняем разбор текста настроек
		// Выполняем установку настроек дерева настроек
		document.settings(settings);
		// Выполняем разбор текста настроек
		ASSERT_TRUE(document.parse("[a]\nname = awh\ngreeting = привет, %(name)s\nescaped = 50%%\n"));
		// Выполняем проверку подстановки обращения к значению
		ASSERT_EQ(document.get("greeting", "a"), "привет, awh");
		// Выполняем проверку записи знака обращения удвоением
		ASSERT_EQ(document.get("escaped", "a"), "50%");
	}{
		// Собираемые настройки дерева настроек
		ini::document_t::settings_t settings;
		// Устанавливаем построение обращения к значению другого свойства
		settings.references = ini::reference_t::SHELL;
		// Дерево настроек
		ini::document_t document;
		// Выполняем проверку отклонения круговой ссылки
		// Выполняем установку настроек дерева настроек
		document.settings(settings);
		// Выполняем разбор текста настроек
		ASSERT_FALSE(document.parse("[a]\nfirst = ${second}\nsecond = ${first}\n"));
		// Выполняем проверку кода ошибки разбора
		ASSERT_EQ(document.error(), ini::error_t::RECURSIVE_REFERENCE);
		// Выполняем проверку отклонения обращения к необъявленному значению
		// Выполняем установку настроек дерева настроек
		document.settings(settings);
		// Выполняем разбор текста настроек
		ASSERT_FALSE(document.parse("[a]\nk = ${missing}\n"));
		// Выполняем проверку кода ошибки разбора
		ASSERT_EQ(document.error(), ini::error_t::UNKNOWN_REFERENCE);
	}{
		// Дерево настроек
		ini::document_t document;
		/**
		 * Выполняем проверку того, что без настройки обращения не подставляются
		 */
		ASSERT_TRUE(document.parse("[a]\nroot = /opt\nlogs = ${root}/logs\n"));
		// Выполняем проверку сохранения обращения в значении
		ASSERT_EQ(document.get("logs", "a"), "${root}/logs");
	}
}
/**
 * @brief Проверка соблюдения предела объёма подстановки
 *
 */
TEST(CodecIniDocument, Expansion) {
	// Собираемые настройки дерева настроек
	ini::document_t::settings_t settings;
	// Устанавливаем построение обращения к значению другого свойства
	settings.references = ini::reference_t::SHELL;
	// Устанавливаем предел объёма подстановки значений
	settings.maxExpansion = 64;
	// Дерево настроек
	ini::document_t document;
	/**
	 * Выполняем проверку отклонения многократного разрастания значения
	 *
	 * @note Каждое следующее значение удваивает предыдущее: пять таких шагов
	 *       наращивают объём в тридцать два раза, и предел прекращает разбор
	 *
	 */
	// Выполняем установку настроек дерева настроек
	document.settings(settings);
	// Выполняем разбор текста настроек
	ASSERT_FALSE(document.parse("[a]\nb0 = ЗначениеЗначение\nb1 = ${b0}${b0}\nb2 = ${b1}${b1}\nb3 = ${b2}${b2}\nb4 = ${b3}${b3}\n"));
	// Выполняем проверку кода ошибки разбора
	ASSERT_EQ(document.error(), ini::error_t::EXPANSION_EXCEEDED);
}
/**
 * @brief Проверка обратного хода «текст - дерево - текст»
 *
 * @details Текст, разобранный в дерево и записанный обратно, обязан совпасть с
 * исходным знак в знак: расхождение здесь означает потерю оформления
 *
 */
TEST(CodecIniDocument, Roundtrip) {
	// Разбираемый текст настроек
	const string text =
		"; шапка файла\n"
		"; вторая строка шапки\n"
		"\n"
		"[server]\n"
		"host = 127.0.0.1\n"
		"; примечание к порту\n"
		"port = 8080\n"
		"\n"
		"[client]\n"
		"retries = 3\n";
	// Дерево настроек
	ini::document_t document;
	// Выполняем разбор текста настроек
	ASSERT_TRUE(document.parse(text));
	// Выполняем проверку совпадения записанного текста с исходным
	ASSERT_EQ(document.dump(), text);
}
/**
 * @brief Проверка обратного хода с примечаниями в конце строк
 *
 */
TEST(CodecIniDocument, RoundtripInline) {
	// Разбираемый текст настроек
	const string text =
		"[core] ; примечание раздела\n"
		"\tpath = value ; примечание свойства\n"
		"\tbare\n";
	// Собираемые настройки дерева настроек
	ini::document_t::settings_t settings;
	// Устанавливаем настройки разбора наречия настроек Git
	settings.reader = ini::reader_t::settings_t::git();
	// Дерево настроек
	ini::document_t document;
	// Выполняем разбор текста настроек
	// Выполняем установку настроек дерева настроек
	document.settings(settings);
	// Выполняем разбор текста настроек
	ASSERT_TRUE(document.parse(text));
	// Выполняем проверку значения свойства
	ASSERT_EQ(document.get("path", "core"), "value");
	// Собираемые настройки записи текста настроек
	ini::writer_t::settings_t options = ini::writer_t::settings_t::git();
	// Устанавливаем знак начала примечания
	options.marker = ';';
	// Настройки записи текста документа
	ini::document_t::settings_t dialect = settings;
	// Устанавливаем собранные настройки записи текста документа
	dialect.writer = options;
	// Выполняем установку настроек записи документа
	document.settings(dialect);
	// Выполняем проверку совпадения записанного текста с исходным
	ASSERT_EQ(document.dump(), text);
}
/**
 * @brief Проверка сохранения обращения к значению при обратной записи
 *
 * @details Разрешённое обращение при обратной записи в файл не попадает: записано
 * оно ради того, чтобы разрешаться заново при каждом чтении, и подстановка его
 * навсегда лишила бы файл настроек этой возможности
 *
 */
TEST(CodecIniDocument, RoundtripReferences) {
	// Разбираемый текст настроек
	const string text = "[paths]\nroot = /opt/awh\nlogs = ${root}/logs\n";
	// Собираемые настройки дерева настроек
	ini::document_t::settings_t settings;
	// Устанавливаем построение обращения к значению другого свойства
	settings.references = ini::reference_t::SHELL;
	// Дерево настроек
	ini::document_t document;
	// Выполняем разбор текста настроек
	// Выполняем установку настроек дерева настроек
	document.settings(settings);
	// Выполняем разбор текста настроек
	ASSERT_TRUE(document.parse(text));
	// Выполняем проверку подстановки обращения при чтении значения
	ASSERT_EQ(document.get("logs", "paths"), "/opt/awh/logs");
	// Выполняем проверку сохранения обращения при обратной записи
	ASSERT_EQ(document.dump(), text);
}
/**
 * @brief Проверка сохранения знака примечания при обратной записи
 *
 */
TEST(CodecIniDocument, RoundtripMarkers) {
	// Разбираемый текст настроек
	const string text = "# решётка\n; точка с запятой\n[a]\nk = v\n";
	// Дерево настроек
	ini::document_t document;
	// Выполняем разбор текста настроек
	ASSERT_TRUE(document.parse(text));
	/**
	 * Выполняем проверку сохранения знака примечания каждой записи
	 *
	 * @note Знак берётся из исходного текста, а не из настроек записи: выбрал
	 *       его тот, кто файл настроек писал
	 *
	 */
	ASSERT_EQ(document.dump(), text);
}
/**
 * @brief Проверка правки значения свойства на месте
 *
 */
TEST(CodecIniDocument, Set) {
	// Разбираемый текст настроек
	const string text = "; шапка\n[server]\nhost = 127.0.0.1\nport = 8080\n";
	// Дерево настроек
	ini::document_t document;
	// Выполняем разбор текста настроек
	ASSERT_TRUE(document.parse(text));
	// Выполняем правку значения объявленного свойства
	ASSERT_TRUE(document.set("port", "9090", "server"));
	// Выполняем проверку правленого значения свойства
	ASSERT_EQ(document.get("port", "server"), "9090");
	/**
	 * Выполняем проверку сохранения оформления при правке
	 */
	ASSERT_EQ(document.dump(), "; шапка\n[server]\nhost = 127.0.0.1\nport = 9090\n");
	// Выполняем добавление свойства в объявленный раздел
	ASSERT_TRUE(document.set("timeout", "30", "server"));
	// Выполняем проверку добавленного значения свойства
	ASSERT_EQ(document.get("timeout", "server"), "30");
	// Выполняем проверку записи добавленного свойства в конец раздела
	ASSERT_EQ(document.dump(), "; шапка\n[server]\nhost = 127.0.0.1\nport = 9090\ntimeout = 30\n");
	// Выполняем добавление свойства в необъявленный раздел
	ASSERT_TRUE(document.set("level", "debug", "logs"));
	// Выполняем проверку количества объявленных разделов
	ASSERT_EQ(document.size(), 2u);
	// Выполняем проверку записи объявленного раздела
	ASSERT_EQ(document.dump(), "; шапка\n[server]\nhost = 127.0.0.1\nport = 9090\ntimeout = 30\n\n[logs]\nlevel = debug\n");
}
/**
 * @brief Проверка удаления свойства и раздела
 *
 */
TEST(CodecIniDocument, Erase) {
	// Дерево настроек
	ini::document_t document;
	// Выполняем разбор текста настроек
	ASSERT_TRUE(document.parse("[a]\nfirst = 1\nsecond = 2\n\n[b]\nthird = 3\n"));
	// Выполняем удаление свойства раздела
	ASSERT_TRUE(document.erase("first", "a"));
	// Выполняем проверку отсутствия удалённого свойства
	ASSERT_FALSE(document.has("first", "a"));
	// Выполняем проверку записи дерева без удалённого свойства
	ASSERT_EQ(document.dump(), "[a]\nsecond = 2\n\n[b]\nthird = 3\n");
	// Выполняем проверку отклонения удаления необъявленного свойства
	ASSERT_FALSE(document.erase("missing", "a"));
	// Выполняем удаление раздела
	ASSERT_TRUE(document.remove("a"));
	// Выполняем проверку отсутствия удалённого раздела
	ASSERT_FALSE(document.section("a"));
	// Выполняем проверку количества объявленных разделов
	ASSERT_EQ(document.size(), 1u);
	// Выполняем проверку записи дерева без удалённого раздела
	ASSERT_EQ(document.dump(), "[b]\nthird = 3\n");
}
/**
 * @brief Проверка объявления раздела
 *
 */
TEST(CodecIniDocument, Create) {
	// Дерево настроек
	ini::document_t document;
	// Выполняем объявление раздела
	ASSERT_TRUE(document.create("first"));
	// Выполняем повторное объявление того же раздела
	ASSERT_TRUE(document.create("first"));
	// Выполняем проверку количества объявленных разделов
	ASSERT_EQ(document.size(), 1u);
	// Выполняем объявление второго раздела
	ASSERT_TRUE(document.create("second"));
	// Выполняем проверку записи объявленных разделов
	ASSERT_EQ(document.dump(), "[first]\n\n[second]\n");
	// Выполняем проверку отклонения объявления раздела с пустым именем
	ASSERT_FALSE(document.create(""));
}
/**
 * @brief Проверка сборки дерева вызовами установки значения
 *
 * @note Указатели поиска при добавлении записи в конец перечня наращиваются, а
 *       не перестраиваются целиком. Проверка стережёт согласие приращаемого
 *       пути с перестроением: вставка в середину, правка после удаления и
 *       порядок выдачи имён свойств
 *
 */
TEST(CodecIniDocument, Assembly) {
	// Дерево настроек
	ini::document_t document;
	// Выполняем разбор текста настроек
	ASSERT_TRUE(document.parse("[a]\nfirst = 1\n\n[b]\nthird = 3\n"));
	/**
	 * Выполняем добавление свойства в раздел, последним не являющийся
	 *
	 * @note Записи прочих разделов при такой вставке сдвигаются, и указатели
	 *       поиска обязаны быть перестроены целиком
	 *
	 */
	ASSERT_TRUE(document.set("second", "2", "a"));
	// Выполняем проверку записи добавленного свойства в конец своего раздела
	ASSERT_EQ(document.dump(), "[a]\nfirst = 1\nsecond = 2\n\n[b]\nthird = 3\n");
	// Выполняем проверку доступности свойств сдвинутого раздела
	ASSERT_EQ(document.get("third", "b"), "3");
	// Выполняем проверку порядка выдачи имён свойств раздела
	ASSERT_EQ(document.keys("a"), (vector <string_view> {"first", "second"}));
	// Выполняем удаление первого свойства раздела
	ASSERT_TRUE(document.erase("first", "a"));
	// Выполняем проверку порядка выдачи имён свойств после удаления
	ASSERT_EQ(document.keys("a"), (vector <string_view> {"second"}));
	/**
	 * Выполняем повторное заведение удалённого свойства
	 *
	 * @note Указатель свойства при удалении изъят, и заведение обязано пройти
	 *       путём нового свойства, а не правки записи, снятой пометкой удаления
	 *
	 */
	ASSERT_TRUE(document.set("first", "10", "a"));
	// Выполняем проверку заведённого значения свойства
	ASSERT_EQ(document.get("first", "a"), "10");
	// Выполняем проверку порядка выдачи имён свойств после заведения
	ASSERT_EQ(document.keys("a"), (vector <string_view> {"second", "first"}));
	// Выполняем проверку записи дерева после правок
	ASSERT_EQ(document.dump(), "[a]\nsecond = 2\nfirst = 10\n\n[b]\nthird = 3\n");
	/**
	 * Выполняем сборку раздела вызовами установки значения
	 */
	for(uint32_t i = 0; i < 64; i++)
		// Выполняем добавление свойства в заводимый раздел
		ASSERT_TRUE(document.set(("key" + std::to_string(i)), std::to_string(i), "bulk"));
	// Выполняем проверку количества собранных свойств раздела
	ASSERT_EQ(document.keys("bulk").size(), 64u);
	// Выполняем проверку последнего собранного значения
	ASSERT_EQ(document.get("key63", "bulk"), "63");
	// Выполняем проверку порядка выдачи первого и последнего имён
	ASSERT_EQ(document.keys("bulk").front(), "key0");
	// Выполняем проверку порядка выдачи последнего имени
	ASSERT_EQ(document.keys("bulk").back(), "key63");
	// Выполняем проверку сохранности прежних разделов
	ASSERT_EQ(document.size(), 3u);
}
/**
 * @brief Проверка подстановки обращения при обращении с повторами по последнему
 *
 * @note Обращение к значению обязано разрешаться тем же объявлением, какое
 *       выдаёт поиск по имени: иначе «${x}» и «get(x)» давали бы разное
 *
 */
TEST(CodecIniDocument, ReferenceDuplicates) {
	// Собираемые настройки дерева настроек
	ini::document_t::settings_t settings;
	// Устанавливаем построение обращения к значению другого свойства
	settings.references = ini::reference_t::SHELL;
	// Устанавливаем обращение с повторным объявлением свойства
	settings.reader.duplicates = ini::duplicate_t::LAST;
	// Дерево настроек
	ini::document_t document;
	// Выполняем разбор текста настроек
	// Выполняем установку настроек дерева настроек
	document.settings(settings);
	// Выполняем разбор текста настроек
	ASSERT_TRUE(document.parse("[a]\nref = ${x}\nx = первое\nx = последнее\n"));
	// Выполняем проверку выдачи последнего объявления свойства
	ASSERT_EQ(document.get("x", "a"), "последнее");
	// Выполняем проверку разрешения обращения тем же объявлением
	ASSERT_EQ(document.get("ref", "a"), "последнее");
}
/**
 * @brief Проверка отказа обратной записи при неограждаемом значении
 *
 * @note Обрубок текста опаснее отказа: он прочитается без нареканий и молча
 *       подменит данные
 *
 */
TEST(CodecIniDocument, WriteFailure) {
	// Дерево настроек
	ini::document_t document;
	// Выполняем разбор текста настроек
	ASSERT_TRUE(document.parse("[a]\n"));
	// Выполняем установку значения со знаком конца строки
	ASSERT_TRUE(document.set("k", "первая\nвторая", "a"));
	/**
	 * Выполняем проверку отказа обратной записи дерева
	 *
	 * @note Запись управляющих последовательностей по умолчанию снята, и знак
	 *       конца строки внутри значения записать нечем
	 *
	 */
	ASSERT_TRUE(document.dump().empty());
	// Выполняем проверку кода ошибки записи
	ASSERT_NE(document.error(), ini::error_t::NONE);
	// Собираемые настройки записи текста настроек
	ini::writer_t::settings_t settings;
	// Устанавливаем запись управляющих последовательностей в значении
	settings.escapes = true;
	// Настройки записи текста документа
	ini::document_t::settings_t dialect;
	// Устанавливаем собранные настройки записи текста документа
	dialect.writer = settings;
	// Выполняем установку настроек записи документа
	document.settings(dialect);
	// Выполняем проверку прохождения записи с управляющими последовательностями
	ASSERT_FALSE(document.dump().empty());
}
/**
 * @brief Проверка сохранности точки с запятой в значении наречия Git
 *
 * @note Наречие это пишет примечания решёткой, а читает и точку с запятой:
 *       значение с нею обязано быть ограждено, иначе обратное чтение его обрежет
 *
 */
TEST(CodecIniDocument, RoundtripGitMarkers) {
	// Собираемые настройки дерева настроек
	ini::document_t::settings_t settings;
	// Устанавливаем настройки разбора по образцу Git
	settings.reader = ini::reader_t::settings_t::git();
	// Дерево настроек
	ini::document_t document;
	// Выполняем разбор текста настроек
	// Выполняем установку настроек дерева настроек
	document.settings(settings);
	// Выполняем разбор текста настроек
	ASSERT_TRUE(document.parse("[a]\n"));
	// Выполняем установку значения со знаком примечания внутри
	ASSERT_TRUE(document.set("k", "one ; two", "a"));
	// Настройки записи текста документа
	ini::document_t::settings_t dialect = settings;
	// Устанавливаем наречие записи текста документа
	dialect.writer = ini::writer_t::settings_t::git();
	// Выполняем установку настроек записи документа
	document.settings(dialect);
	// Получаем записанный текст настроек
	const string text = document.dump();
	// Дерево настроек обратного чтения
	ini::document_t again;
	// Выполняем разбор записанного текста настроек
	// Выполняем установку настроек дерева настроек
	again.settings(settings);
	// Выполняем разбор текста настроек
	ASSERT_TRUE(again.parse(text));
	// Выполняем проверку сохранности значения при обороте «запись - чтение»
	ASSERT_EQ(again.get("k", "a"), "one ; two");
}
/**
 * @brief Проверка сохранности записи добавления к перечню значений
 *
 */
TEST(CodecIniDocument, RoundtripArrays) {
	// Собираемые настройки дерева настроек
	ini::document_t::settings_t settings;
	// Устанавливаем признание записи добавления к перечню значений
	settings.reader.arrays = true;
	// Дерево настроек
	ini::document_t document;
	// Выполняем разбор текста настроек
	// Выполняем установку настроек дерева настроек
	document.settings(settings);
	// Выполняем разбор текста настроек
	ASSERT_TRUE(document.parse("[a]\nk[] = one\nk[] = two\n"));
	// Выполняем проверку количества значений свойства
	ASSERT_EQ(document.values("k", "a").size(), 2u);
	// Выполняем проверку сохранности записи добавления к перечню
	ASSERT_EQ(document.dump(), "[a]\nk[] = one\nk[] = two\n");
}
/**
 * @brief Проверка соблюдения предела подстановки удвоенным знаком обращения
 *
 * @note Знак, мимо предела проходящий, обращал бы предел в необязательный: набрать
 *       им можно было бы сколько угодно
 *
 */
TEST(CodecIniDocument, ExpansionBudget) {
	// Собираемые настройки дерева настроек
	ini::document_t::settings_t settings;
	// Устанавливаем построение обращения к значению другого свойства
	settings.references = ini::reference_t::SHELL;
	// Устанавливаем наибольший допустимый объём подстановки
	settings.maxExpansion = 128;
	// Собираемый текст настроек
	string text = "[a]\nk = ";
	// Выполняем сборку значения из удвоенных знаков обращения
	text.append(512, '$');
	// Выполняем добавление знака конца строки
	text.append(1, '\n');
	// Дерево настроек
	ini::document_t document;
	// Выполняем проверку отклонения разбора по превышению предела
	// Выполняем установку настроек дерева настроек
	document.settings(settings);
	// Выполняем разбор текста настроек
	ASSERT_FALSE(document.parse(text));
	// Выполняем проверку кода ошибки разбора
	ASSERT_EQ(document.error(), ini::error_t::EXPANSION_EXCEEDED);
}
/**
 * @brief Проверка сборки дерева с нуля в разделе без имени
 *
 */
TEST(CodecIniDocument, GlobalAssembly) {
	// Дерево настроек
	ini::document_t document;
	// Выполняем установку значения свойства в раздел без имени
	ASSERT_TRUE(document.set("name", "значение"));
	// Выполняем проверку установленного значения свойства
	ASSERT_EQ(document.get("name"), "значение");
	// Выполняем проверку записи собранного дерева
	ASSERT_EQ(document.dump(), "name = значение\n");
	/**
	 * Выполняем проверку того, что раздел без имени объявленным не считается
	 */
	ASSERT_EQ(document.sections().size(), 0u);
}
/**
 * @brief Проверка учёта регистра имён разделов наречием configparser
 *
 */
TEST(CodecIniDocument, SensitiveSections) {
	{
		// Собираемые настройки дерева настроек
		ini::document_t::settings_t settings;
		// Устанавливаем настройки разбора по образцу configparser
		settings.reader = ini::reader_t::settings_t::python();
		// Дерево настроек
		ini::document_t document;
		// Выполняем разбор текста настроек
		// Выполняем установку настроек дерева настроек
		document.settings(settings);
		// Выполняем разбор текста настроек
		ASSERT_TRUE(document.parse("[Server]\nHost = a\n[server]\nHost = b\n"));
		/**
		 * Выполняем проверку раздельного учёта разделов
		 *
		 * @note Имена разделов это наречие сличает как записаны, а имена свойств
		 *       приводит к нижнему регистру
		 *
		 */
		ASSERT_EQ(document.size(), 2u);
		// Выполняем проверку значения свойства первого раздела
		ASSERT_EQ(document.get("host", "Server"), "a");
		// Выполняем проверку значения свойства второго раздела
		ASSERT_EQ(document.get("HOST", "server"), "b");
	}{
		// Дерево настроек
		ini::document_t document;
		// Выполняем разбор текста настроек
		ASSERT_TRUE(document.parse("[Server]\nHost = a\n[server]\nHost = b\n"));
		/**
		 * Выполняем проверку слияния разделов при умолчании
		 */
		ASSERT_EQ(document.size(), 1u);
	}
}
/**
 * @brief Проверка оборота незримых знаков «запись - чтение»
 *
 */
TEST(CodecIniDocument, RoundtripControls) {
	// Собираемые настройки дерева настроек
	ini::document_t::settings_t settings;
	// Устанавливаем разбор управляющих последовательностей в значении
	settings.reader.escapes = true;
	// Дерево настроек
	ini::document_t document;
	// Выполняем разбор текста настроек с незримыми знаками
	// Выполняем установку настроек дерева настроек
	document.settings(settings);
	// Выполняем разбор текста настроек
	ASSERT_TRUE(document.parse("[a]\nk = one\\btwo\\fthree\n"));
	// Собираемые настройки записи текста настроек
	ini::writer_t::settings_t writing;
	// Устанавливаем запись управляющих последовательностей в значении
	writing.escapes = true;
	// Настройки записи текста документа
	ini::document_t::settings_t dialect = settings;
	// Устанавливаем собранные настройки записи текста документа
	dialect.writer = writing;
	// Выполняем установку настроек записи документа
	document.settings(dialect);
	// Получаем записанный текст настроек
	const string text = document.dump();
	// Выполняем проверку прохождения записи
	ASSERT_FALSE(text.empty());
	// Дерево настроек обратного чтения
	ini::document_t again;
	// Выполняем проверку прохождения обратного чтения
	// Выполняем установку настроек дерева настроек
	again.settings(settings);
	// Выполняем разбор текста настроек
	ASSERT_TRUE(again.parse(text));
	// Выполняем проверку сохранности значения при обороте
	ASSERT_EQ(again.get("k", "a"), document.get("k", "a"));
}
/**
 * @brief Проверка перестроения указателей при смене настроек
 *
 * @note Указатели собраны по свёртке имён, а свёртка зависит от учёта регистра:
 *       смена настроек без перестроения обращала бы поиск в неверный
 *
 */
TEST(CodecIniDocument, SettingsReindex) {
	// Дерево настроек
	ini::document_t document;
	// Выполняем разбор текста настроек
	ASSERT_TRUE(document.parse("[Server]\nHost = a\n"));
	// Выполняем проверку поиска без учёта регистра
	ASSERT_TRUE(document.has("host", "server"));
	// Собираемые настройки дерева настроек
	ini::document_t::settings_t settings;
	// Устанавливаем учёт регистра имён при сличении
	settings.reader.sensitive = true;
	// Выполняем установку настроек дерева настроек
	document.settings(settings);
	// Выполняем проверку поиска с учётом регистра
	ASSERT_TRUE(document.has("Host", "Server"));
	// Выполняем проверку отсутствия имени в ином регистре
	ASSERT_FALSE(document.has("host", "server"));
}
/**
 * @brief Проверка отклонения недопустимых имён при правке дерева
 *
 * @note Имя проверяется в месте правки, а не при записи собранного дерева: иначе
 *       правка проходила бы, а записать её было бы нельзя
 *
 */
TEST(CodecIniDocument, InvalidNames) {
	// Дерево настроек
	ini::document_t document;
	// Выполняем разбор текста настроек
	ASSERT_TRUE(document.parse("[a]\n"));
	// Выполняем проверку отклонения имени свойства со знаком возврата каретки
	ASSERT_FALSE(document.set("k\rx", "v", "a"));
	// Выполняем проверку кода ошибки правки
	ASSERT_EQ(document.error(), ini::error_t::INVALID_KEY);
	// Выполняем проверку отклонения имени свойства с разделителем
	ASSERT_FALSE(document.set("k=x", "v", "a"));
	// Выполняем проверку отклонения имени свойства с пробельной обвязкой
	ASSERT_FALSE(document.set(" k", "v", "a"));
	// Выполняем проверку отклонения имени раздела со знаком конца строки
	ASSERT_FALSE(document.create("a\nb"));
	// Выполняем проверку кода ошибки правки
	ASSERT_EQ(document.error(), ini::error_t::INVALID_SECTION);
	// Выполняем проверку прохождения записи собранного дерева
	ASSERT_EQ(document.dump(), "[a]\n");
}
/**
 * @brief Проверка обращения к значению чужого подраздела
 *
 */
TEST(CodecIniDocument, ReferenceSubsection) {
	// Собираемые настройки дерева настроек
	ini::document_t::settings_t settings;
	// Устанавливаем построение обращения к значению другого свойства
	settings.references = ini::reference_t::SHELL;
	// Устанавливаем настройки разбора по образцу Git
	settings.reader = ini::reader_t::settings_t::git();
	// Дерево настроек
	ini::document_t document;
	// Выполняем разбор текста настроек
	// Выполняем установку настроек дерева настроек
	document.settings(settings);
	// Выполняем разбор текста настроек
	ASSERT_TRUE(document.parse("[remote \"origin\"]\n\turl = https://host/repo\n[core]\n\tmirror = ${remote.origin:url}\n"));
	/**
	 * Выполняем проверку подстановки значения чужого подраздела
	 *
	 * @note Имя подраздела отделяется тем же знаком, каким оно отделяется в
	 *       объявлении раздела при построении разделителем
	 *
	 */
	ASSERT_EQ(document.get("mirror", "core"), "https://host/repo");
}
/**
 * @brief Проверка согласия проверки имён при правке с проверкой при записи
 *
 * @note Имя, которое отвергает запись, обязано отвергаться и правкой: иначе
 *       правка проходит, а записать её нечем
 *
 */
TEST(CodecIniDocument, NamesMatchWriter) {
	// Дерево настроек
	ini::document_t document;
	// Выполняем разбор текста настроек
	ASSERT_TRUE(document.parse("[sec]\n"));
	/**
	 * Выполняем проверку допустимости знака примечания внутри имени свойства
	 *
	 * @note Знак этот значащ лишь первым знаком строки: там он обращает всю строку
	 *       в примечание, а внутри имени читается наравне с прочими
	 *
	 */
	ASSERT_TRUE(document.set("a;b", "1", "sec"));
	// Выполняем проверку отклонения знака примечания первым знаком имени
	ASSERT_FALSE(document.set(";ab", "1", "sec"));
	// Выполняем проверку кода ошибки правки
	ASSERT_EQ(document.error(), ini::error_t::INVALID_KEY);
	// Выполняем проверку отклонения знака решётки первым знаком имени
	ASSERT_FALSE(document.set("#ab", "1", "sec"));
	// Выполняем проверку допустимости знака примечания в имени раздела
	ASSERT_TRUE(document.create("a;b"));
	// Выполняем проверку прохождения записи собранного дерева
	ASSERT_EQ(document.dump(), "[sec]\na;b = 1\n\n[a;b]\n");
	{
		// Собираемые настройки дерева настроек
		ini::document_t::settings_t settings;
		// Устанавливаем построение имени подраздела разделителем
		settings.reader.subsections = ini::subsection_t::DELIMITED;
		// Дерево настроек
		ini::document_t document;
		// Выполняем разбор текста настроек
		// Выполняем установку настроек дерева настроек
		document.settings(settings);
		// Выполняем разбор текста настроек
		ASSERT_TRUE(document.parse("[a]\n"));
		/**
		 * Выполняем проверку отклонения знака-разделителя в имени раздела
		 *
		 * @note Читающий режет имя по первому его появлению, и раздел «a.b»
		 *       прочитался бы разделом «a» с подразделом «b»
		 *
		 */
		ASSERT_FALSE(document.create("a.b"));
		// Выполняем проверку допустимости знака-разделителя в имени подраздела
		ASSERT_TRUE(document.create("a", "b.c"));
	}
}
/**
 * @brief Проверка сброса кода ошибки удачной операцией
 *
 */
TEST(CodecIniDocument, ErrorReset) {
	// Дерево настроек
	ini::document_t document;
	// Выполняем разбор текста настроек
	ASSERT_TRUE(document.parse("[a]\n"));
	// Выполняем проверку отклонения недопустимого имени свойства
	ASSERT_FALSE(document.set("k\rx", "v", "a"));
	// Выполняем проверку кода ошибки правки
	ASSERT_EQ(document.error(), ini::error_t::INVALID_KEY);
	// Выполняем проверку прохождения установки значения
	ASSERT_TRUE(document.set("k", "v", "a"));
	/**
	 * Выполняем проверку сброса кода ошибки удачной операцией
	 */
	ASSERT_EQ(document.error(), ini::error_t::NONE);
}
/**
 * @brief Проверка отклонения записи байтов, кодировке UTF-8 не отвечающих
 *
 */
TEST(CodecIniDocument, InvalidHexEscape) {
	// Собираемые настройки дерева настроек
	ini::document_t::settings_t settings;
	// Устанавливаем разбор управляющих последовательностей в значении
	settings.reader.escapes = true;
	{
		// Дерево настроек
		ini::document_t document;
		// Выполняем проверку отклонения одиночного байта вне набора US-ASCII
		// Выполняем установку настроек дерева настроек
		document.settings(settings);
		// Выполняем разбор текста настроек
		ASSERT_FALSE(document.parse("[a]\nk = one\\xFFtwo\n"));
		// Выполняем проверку кода ошибки разбора
		ASSERT_EQ(document.error(), ini::error_t::INVALID_ENCODING);
	}{
		// Дерево настроек
		ini::document_t document;
		/**
		 * Выполняем проверку прохождения знака, записанного байтами верно
		 *
		 * @note Знак вне набора US-ASCII записывается в кодировке UTF-8 несколькими
		 *       байтами, и каждый из них вправе быть записан своей последовательностью
		 *
		 */
		// Выполняем установку настроек дерева настроек
		document.settings(settings);
		// Выполняем разбор текста настроек
		ASSERT_TRUE(document.parse("[a]\nk = \\xc3\\xa9\n"));
		// Выполняем проверку собранного значения свойства
		ASSERT_EQ(document.get("k", "a"), "é");
	}
}
/**
 * @brief Проверка оборота имён со знаком примечания
 *
 */
TEST(CodecIniDocument, RoundtripMarkedNames) {
	// Дерево настроек
	ini::document_t document;
	// Выполняем разбор текста настроек
	ASSERT_TRUE(document.parse("[a;b]\nk;x = v\n"));
	// Выполняем проверку сохранности имён при обратной записи
	ASSERT_EQ(document.dump(), "[a;b]\nk;x = v\n");
	// Дерево настроек обратного чтения
	ini::document_t again;
	// Выполняем разбор записанного текста настроек
	ASSERT_TRUE(again.parse(document.dump()));
	// Выполняем проверку сохранности значения при обороте
	ASSERT_EQ(again.get("k;x", "a;b"), "v");
}
/**
 * @brief Проверка наследования наречия записи от наречия разбора
 *
 * @note Без наследования обратная запись дерева, прочитанного не умолчанием,
 *       отвечала бы отказом: наречие записи о подразделах ничего бы не знало
 *
 */
TEST(CodecIniDocument, InheritedWriting) {
	{
		// Собираемые настройки дерева настроек
		ini::document_t::settings_t settings;
		// Устанавливаем построение имени подраздела разделителем
		settings.reader.subsections = ini::subsection_t::DELIMITED;
		// Дерево настроек
		ini::document_t document;
		// Выполняем разбор текста настроек
		// Выполняем установку настроек дерева настроек
		document.settings(settings);
		// Выполняем разбор текста настроек
		ASSERT_TRUE(document.parse("[a.b]\nk = v\n"));
		// Выполняем проверку обратной записи без явных настроек
		ASSERT_EQ(document.dump(), "[a.b]\nk = v\n");
	}{
		// Собираемые настройки дерева настроек
		ini::document_t::settings_t settings;
		// Устанавливаем настройки разбора по образцу Git
		settings.reader = ini::reader_t::settings_t::git();
		// Дерево настроек
		ini::document_t document;
		// Выполняем разбор текста настроек
		// Выполняем установку настроек дерева настроек
		document.settings(settings);
		// Выполняем разбор текста настроек
		ASSERT_TRUE(document.parse("[remote \"origin\"]\n\turl = https://host\n"));
		// Получаем записанный текст настроек
		const string text = document.dump();
		// Выполняем проверку прохождения обратной записи
		ASSERT_FALSE(text.empty());
		// Дерево настроек обратного чтения
		ini::document_t again;
		// Выполняем разбор записанного текста настроек
		// Выполняем установку настроек дерева настроек
		again.settings(settings);
		// Выполняем разбор текста настроек
		ASSERT_TRUE(again.parse(text));
		// Выполняем проверку сохранности значения подраздела при обороте
		ASSERT_EQ(again.get("url", "remote", "origin"), "https://host");
	}
}
/**
 * @brief Проверка отклонения подраздела, записать который нечем
 *
 */
TEST(CodecIniDocument, SubsectionUnsupported) {
	// Дерево настроек
	ini::document_t document;
	/**
	 * Выполняем проверку отклонения подраздела при построении NONE
	 */
	ASSERT_FALSE(document.create("a", "b"));
	// Выполняем проверку кода ошибки правки
	ASSERT_EQ(document.error(), ini::error_t::INVALID_SUBSECTION);
}
/**
 * @brief Проверка обратной записи наречием, кавычки за данные считающим
 *
 * @note Наречиям MS Windows и configparser кавычки при чтении не снимаются, и
 *       ограждение ими значения отдало бы читающему кавычки данными
 *
 */
TEST(CodecIniDocument, WritingKeptQuotes) {
	// Собираемые настройки дерева настроек
	ini::document_t::settings_t settings;
	// Устанавливаем настройки разбора по образцу MS Windows
	settings.reader = ini::reader_t::settings_t::windows();
	{
		// Дерево настроек
		ini::document_t document;
		// Выполняем разбор текста настроек с кавычками внутри значения
		// Выполняем установку настроек дерева настроек
		document.settings(settings);
		// Выполняем разбор текста настроек
		ASSERT_TRUE(document.parse("[a]\nk = \"x\"\n"));
		// Выполняем проверку того, что кавычки остались частью значения
		ASSERT_EQ(document.get("k", "a"), "\"x\"");
		// Выполняем проверку сохранности значения при обратной записи
		ASSERT_EQ(document.dump(), "[a]\nk = \"x\"\n");
	}{
		// Дерево настроек
		ini::document_t document;
		// Выполняем разбор текста настроек
		// Выполняем установку настроек дерева настроек
		document.settings(settings);
		// Выполняем разбор текста настроек
		ASSERT_TRUE(document.parse("[a]\n"));
		// Выполняем установку значения с пробельной обвязкой
		ASSERT_TRUE(document.set("k", " v ", "a"));
		/**
		 * Выполняем проверку отказа обратной записи
		 *
		 * @note Значение это записать нечем: обвязку читающий отбросит, а оградить её
		 *       кавычками нельзя - кавычки достанутся ему частью значения
		 *
		 */
		ASSERT_TRUE(document.dump().empty());
		// Выполняем проверку кода ошибки записи
		ASSERT_NE(document.error(), ini::error_t::NONE);
	}
}
/**
 * @brief Проверка знаков примечания в именах по наречию разбора
 *
 */
TEST(CodecIniDocument, MarkersByDialect) {
	// Собираемые настройки дерева настроек
	ini::document_t::settings_t settings;
	// Устанавливаем настройки разбора по образцу MS Windows
	settings.reader = ini::reader_t::settings_t::windows();
	// Дерево настроек
	ini::document_t document;
	/**
	 * Выполняем разбор текста настроек со знаком решётки в начале имени
	 *
	 * @note Наречие это примечанием признаёт лишь точку с запятой, и строка эта -
	 *       обыкновенное свойство
	 *
	 */
	// Выполняем установку настроек дерева настроек
	document.settings(settings);
	// Выполняем разбор текста настроек
	ASSERT_TRUE(document.parse("[a]\n#path = c:\\bin\n"));
	// Выполняем проверку прочитанного имени свойства
	ASSERT_TRUE(document.has("#path", "a"));
	// Выполняем проверку принятия того же имени правкой
	ASSERT_TRUE(document.set("#path", "d:\\bin", "a"));
	// Выполняем проверку отклонения знака примечания этого наречия
	ASSERT_FALSE(document.set(";path", "v", "a"));
	// Выполняем проверку прохождения обратной записи
	ASSERT_EQ(document.dump(), "[a]\n#path = d:\\bin\n");
}
/**
 * @brief Проверка правки подразделов, заключаемых в кавычки
 *
 * @note Внутри кавычек значащи лишь знаки конца строки: правка обязана принимать
 *       всякое имя, которое разбор читает, а запись ограждает
 *
 */
TEST(CodecIniDocument, QuotedSubsectionNames) {
	// Собираемые настройки дерева настроек
	ini::document_t::settings_t settings;
	// Устанавливаем настройки разбора по образцу Git
	settings.reader = ini::reader_t::settings_t::git();
	// Дерево настроек
	ini::document_t document;
	// Выполняем разбор текста настроек с квадратной скобкой в имени подраздела
	// Выполняем установку настроек дерева настроек
	document.settings(settings);
	// Выполняем разбор текста настроек
	ASSERT_TRUE(document.parse("[remote \"a]b\"]\n\turl = x\n"));
	// Выполняем проверку значения свойства подраздела
	ASSERT_EQ(document.get("url", "remote", "a]b"), "x");
	// Выполняем удаление раздела с подразделом
	ASSERT_TRUE(document.remove("remote", "a]b"));
	// Выполняем проверку принятия того же имени правкой
	ASSERT_TRUE(document.create("remote", "a]b"));
	// Выполняем проверку принятия имени подраздела с кавычкой
	ASSERT_TRUE(document.create("remote", "a\"b"));
	// Получаем записанный текст настроек
	const string text = document.dump();
	// Дерево настроек обратного чтения
	ini::document_t again;
	// Выполняем проверку прохождения обратного чтения
	// Выполняем установку настроек дерева настроек
	again.settings(settings);
	// Выполняем разбор текста настроек
	ASSERT_TRUE(again.parse(text));
	// Выполняем проверку сохранности имени подраздела с кавычкой
	ASSERT_TRUE(again.section("remote", "a\"b"));
}
/**
 * @brief Проверка снятия признака добавления к перечню при установке значения
 *
 */
/**
 * @brief Проверка подачи документу значения, с него же и снятого
 *
 * @details Значение отдаётся видом в хранилище знаков самого документа, и подача его
 *          обратно в `set()` есть прямой способ размножить настройку. Долив хранилища
 *          при этом его перераспределяет, то есть читается то самое место, какое
 *          освобождается. Проверка закрепляет, что перенос идёт целым: у соседнего
 *          кодека CSV подобное чтение освобождённой памяти было настоящим дефектом,
 *          и отличие здесь лишь в том, что долив ровно один, а не по полю на запись
 *
 */
TEST(CodecIniDocument, SetFromOwnView) {
	// Объект дерева настроек
	ini::document_t document;
	// Значение, заведомо превышающее короткий запас строки
	const string big(4096, 'z');
	// Выполняем разбор текста настроек
	ASSERT_TRUE(document.parse("[server]\nhost = " + big + "\n"));
	/**
	 * Выполняем набивку дерева, заведомо перераспределяющую хранилище знаков
	 */
	for(size_t i = 0; i < 64; i++)
		// Выполняем установку очередной настройки
		ASSERT_TRUE(document.set("поле" + to_string(i), string(256, 'a'), "server"));
	// Выполняем снятие значения настройки видом в хранилище знаков
	const string_view value = document.get("host", "server");
	// Выполняем проверку длины снятого значения
	ASSERT_EQ(value.length(), big.length());
	// Выполняем подачу снятого значения тому же документу
	ASSERT_TRUE(document.set("копия", value, "server"));
	// Выполняем проверку того, что значение перенесено целым
	ASSERT_EQ(document.get("копия", "server"), big);
	// Выполняем проверку сохранности исходной настройки
	ASSERT_EQ(document.get("host", "server"), big);
}

TEST(CodecIniDocument, SetDropsAppend) {
	// Собираемые настройки дерева настроек
	ini::document_t::settings_t settings;
	// Устанавливаем признание записи добавления к перечню значений
	settings.reader.arrays = true;
	// Дерево настроек
	ini::document_t document;
	// Выполняем разбор текста настроек
	// Выполняем установку настроек дерева настроек
	document.settings(settings);
	// Выполняем разбор текста настроек
	ASSERT_TRUE(document.parse("[a]\nk[] = 1\n"));
	// Выполняем установку значения объявленного свойства
	ASSERT_TRUE(document.set("k", "2", "a"));
	/**
	 * Выполняем проверку записи свойства обычной записью
	 *
	 * @note Установка значения заменяет прежнее, а не добавляет к перечню
	 *
	 */
	ASSERT_EQ(document.dump(), "[a]\nk = 2\n");
}
/**
 * @brief Проверка предела глубины подразделов при объявлении раздела
 *
 * @note Дерево, которое запись соберёт, а повторный разбор отвергнет, собирать
 *       нельзя: отказ обязан приходить в месте правки
 *
 */
TEST(CodecIniDocument, DepthOnCreate) {
	// Собираемые настройки дерева настроек
	ini::document_t::settings_t settings;
	// Устанавливаем построение имени подраздела разделителем
	settings.reader.subsections = ini::subsection_t::DELIMITED;
	// Устанавливаем наибольшую допустимую глубину вложенности подразделов
	settings.reader.maxDepth = 1;
	// Дерево настроек
	ini::document_t document;
	// Выполняем разбор текста настроек
	// Выполняем установку настроек дерева настроек
	document.settings(settings);
	// Выполняем разбор текста настроек
	ASSERT_TRUE(document.parse("[a]\n"));
	// Выполняем проверку отклонения подраздела предельной глубины
	ASSERT_FALSE(document.create("a", "b.c"));
	// Выполняем проверку кода ошибки правки
	ASSERT_EQ(document.error(), ini::error_t::DEPTH_EXCEEDED);
	// Получаем записанный текст настроек
	const string text = document.dump();
	// Дерево настроек обратного чтения
	ini::document_t again;
	// Выполняем проверку прохождения обратного чтения
	// Выполняем установку настроек дерева настроек
	again.settings(settings);
	// Выполняем разбор текста настроек
	ASSERT_TRUE(again.parse(text));
}
/**
 * @brief Проверка обращения к разделу, чьё имя несёт знак-разделитель
 *
 */
TEST(CodecIniDocument, ReferenceDelimited) {
	// Собираемые настройки дерева настроек
	ini::document_t::settings_t settings;
	// Устанавливаем построение обращения к значению другого свойства
	settings.references = ini::reference_t::SHELL;
	// Устанавливаем построение имени подраздела разделителем
	settings.reader.subsections = ini::subsection_t::DELIMITED;
	// Дерево настроек
	ini::document_t document;
	/**
	 * Выполняем разбор текста настроек
	 *
	 * @note Разбор режет имя по первому разделителю: раздел «a», подраздел «b.c»
	 *
	 */
	// Выполняем установку настроек дерева настроек
	document.settings(settings);
	// Выполняем разбор текста настроек
	ASSERT_TRUE(document.parse("[a.b.c]\nk = v\n[z]\nr = ${a.b.c:k}\n"));
	// Выполняем проверку подстановки значения раздела с подразделом
	ASSERT_EQ(document.get("r", "z"), "v");
}
/**
 * @brief Проверка отсутствия сдвоенной пустой строки при объявлении раздела
 *
 */
TEST(CodecIniDocument, CreateSpacing) {
	// Дерево настроек
	ini::document_t document;
	// Выполняем разбор текста настроек, оканчивающегося пустой строкой
	ASSERT_TRUE(document.parse("[a]\nk = v\n\n"));
	// Выполняем объявление раздела
	ASSERT_TRUE(document.create("b"));
	/**
	 * Выполняем проверку записи объявленного раздела
	 *
	 * @note Пустая строка перед объявлением ставится лишь тогда, когда её ещё нет
	 *
	 */
	ASSERT_EQ(document.dump(), "[a]\nk = v\n\n[b]\n");
}
/**
 * @brief Проверка сохранения кавычек значения при обратной записи
 *
 * @note Кавычки берутся из исходного текста наравне со знаком примечания: снимать
 *       их при перезаписи значило бы править то, о чём не просили
 *
 */
TEST(CodecIniDocument, RoundtripQuotes) {
	// Дерево настроек
	ini::document_t document;
	// Выполняем разбор текста настроек
	ASSERT_TRUE(document.parse("[a]\nk = \"x\"\nplain = y\n"));
	// Выполняем проверку снятия кавычек со значения
	ASSERT_EQ(document.get("k", "a"), "x");
	// Выполняем проверку сохранности кавычек при обратной записи
	ASSERT_EQ(document.dump(), "[a]\nk = \"x\"\nplain = y\n");
	// Выполняем установку нового значения свойства
	ASSERT_TRUE(document.set("k", "z", "a"));
	/**
	 * Выполняем проверку записи установленного значения без кавычек
	 *
	 * @note Кавычки сохраняются у значения, прочитанного в них; значение,
	 *       установленное правкой, в них не нуждается
	 *
	 */
	ASSERT_EQ(document.dump(), "[a]\nk = z\nplain = y\n");
}
/**
 * @brief Проверка отсутствия сдвоенной пустой строки после удаления раздела
 *
 * @note Записи удалённого раздела остаются надгробиями, и проверка последней
 *       записи обязана их пропускать: иначе пустая строка ставится второй
 *
 */
TEST(CodecIniDocument, CreateAfterRemove) {
	// Дерево настроек
	ini::document_t document;
	// Выполняем разбор текста настроек
	ASSERT_TRUE(document.parse("[a]\nk = 1\n\n[b]\nm = 2\n"));
	// Выполняем удаление раздела
	ASSERT_TRUE(document.remove("b"));
	// Выполняем объявление нового раздела
	ASSERT_TRUE(document.create("c"));
	// Выполняем проверку записи собранного дерева
	ASSERT_EQ(document.dump(), "[a]\nk = 1\n\n[c]\n");
}
/**
 * @brief Проверка примечания конца строки у значения из строк продолжения
 *
 * @note Примечание кончается вместе со своей физической строкой: идущее до конца
 *       собранного значения, оно поглотило бы строки продолжения за собой
 *
 */
TEST(CodecIniDocument, InlineCommentContinued) {
	// Собираемые настройки дерева настроек
	ini::document_t::settings_t settings;
	// Устанавливаем настройки разбора по образцу configparser
	settings.reader = ini::reader_t::settings_t::python();
	// Устанавливаем признание примечания в конце строки свойства
	settings.reader.inlineComments = true;
	// Дерево настроек
	ini::document_t document;
	// Выполняем разбор текста настроек
	// Выполняем установку настроек дерева настроек
	document.settings(settings);
	// Выполняем разбор текста настроек
	ASSERT_TRUE(document.parse("[a]\nk = one ; хвост\n  two\nm = 2\n"));
	/**
	 * Выполняем проверку собранного значения свойства
	 *
	 * @note Значение это в точности то, какое даёт configparser
	 *
	 */
	ASSERT_EQ(document.get("k", "a"), "one\ntwo");
	// Выполняем проверку значения следующего свойства
	ASSERT_EQ(document.get("m", "a"), "2");
	// Получаем записанный текст настроек
	const string text = document.dump();
	// Выполняем проверку прохождения обратной записи
	ASSERT_FALSE(text.empty());
	// Дерево настроек обратного чтения
	ini::document_t again;
	// Выполняем проверку прохождения обратного чтения
	// Выполняем установку настроек дерева настроек
	again.settings(settings);
	// Выполняем разбор текста настроек
	ASSERT_TRUE(again.parse(text));
	// Выполняем проверку сохранности значения при обороте
	ASSERT_EQ(again.get("k", "a"), "one\ntwo");
	// Выполняем проверку устойчивости записи при повторном обороте
	ASSERT_EQ(again.dump(), text);
}
/**
 * @brief Проверка отклонения неправильного построения текста настроек
 *
 */
TEST(CodecIniDocument, Malformed) {
	// Собираемые настройки дерева настроек
	ini::document_t::settings_t settings;
	// Устанавливаем строгие настройки разбора текста настроек
	settings.reader = ini::reader_t::settings_t::strict();
	// Дерево настроек
	ini::document_t document;
	// Выполняем проверку отклонения повторного объявления свойства
	// Выполняем установку настроек дерева настроек
	document.settings(settings);
	// Выполняем разбор текста настроек
	ASSERT_FALSE(document.parse("[a]\nk=1\nk=2\n"));
	// Выполняем проверку кода ошибки разбора
	ASSERT_EQ(document.error(), ini::error_t::DUPLICATE_KEY);
	// Выполняем проверку номера строки обнаруженной ошибки
	ASSERT_EQ(document.errorLocation().line, 3u);
	// Выполняем проверку освобождения дерева при отказе разбора
	ASSERT_TRUE(document.empty());
}
/**
 * @brief Проверка освобождения дерева настроек
 *
 */
TEST(CodecIniDocument, Clear) {
	// Дерево настроек
	ini::document_t document;
	// Выполняем разбор текста настроек
	ASSERT_TRUE(document.parse("[a]\nk = v\n"));
	// Выполняем проверку наличия записей дерева
	ASSERT_FALSE(document.empty());
	// Выполняем освобождение дерева настроек
	document.clear();
	// Выполняем проверку отсутствия записей дерева
	ASSERT_TRUE(document.empty());
	// Выполняем проверку количества объявленных разделов
	ASSERT_EQ(document.size(), 0u);
	// Выполняем проверку пустоты записанного текста настроек
	ASSERT_TRUE(document.dump().empty());
}

/**
 * @brief Проверка чтения значений всех поддерживаемых видов
 *
 */
TEST(CodecIniDocument, Values) {
	// Собираемые настройки дерева настроек
	ini::document_t::settings_t settings;
	// Устанавливаем настройки разбора наречия MS Windows
	settings.reader = ini::reader_t::settings_t::windows();
	// Объект дерева настроек
	ini::document_t document(settings);
	// Выполняем разбор текста настроек
	ASSERT_TRUE(document.parse(
		"[s]\na = yes\nb = -128\nc = 255\nd = -32768\ne = 65535\n"
		"f = -2147483648\ng = 4294967295\nh = -9007199254740993\n"
		"i = 18446744073709551615\nj = 0.5\nk = -1250\n"
	));
	// Прочитанное логическое значение
	bool a = false;
	// Выполняем чтение логического значения
	ASSERT_TRUE(document.value(a, "a", "s"));
	// Выполняем проверку прочитанного значения
	ASSERT_TRUE(a);
	// Прочитанное знаковое однобайтовое целое
	int8_t b = 0;
	// Выполняем чтение знакового однобайтового целого
	ASSERT_TRUE(document.value(b, "b", "s"));
	// Выполняем проверку прочитанного значения
	ASSERT_EQ(b, -128);
	// Прочитанное беззнаковое однобайтовое целое
	uint8_t c = 0;
	// Выполняем чтение беззнакового однобайтового целого
	ASSERT_TRUE(document.value(c, "c", "s"));
	// Выполняем проверку прочитанного значения
	ASSERT_EQ(c, 255);
	// Прочитанное знаковое двухбайтовое целое
	int16_t d = 0;
	// Выполняем чтение знакового двухбайтового целого
	ASSERT_TRUE(document.value(d, "d", "s"));
	// Выполняем проверку прочитанного значения
	ASSERT_EQ(d, -32768);
	// Прочитанное беззнаковое двухбайтовое целое
	uint16_t e = 0;
	// Выполняем чтение беззнакового двухбайтового целого
	ASSERT_TRUE(document.value(e, "e", "s"));
	// Выполняем проверку прочитанного значения
	ASSERT_EQ(e, 65535);
	// Прочитанное знаковое четырёхбайтовое целое
	int32_t f = 0;
	// Выполняем чтение знакового четырёхбайтового целого
	ASSERT_TRUE(document.value(f, "f", "s"));
	// Выполняем проверку прочитанного значения
	ASSERT_EQ(f, -2147483647 - 1);
	// Прочитанное беззнаковое четырёхбайтовое целое
	uint32_t g = 0;
	// Выполняем чтение беззнакового четырёхбайтового целого
	ASSERT_TRUE(document.value(g, "g", "s"));
	// Выполняем проверку прочитанного значения
	ASSERT_EQ(g, 4294967295U);
	// Прочитанное знаковое восьмибайтовое целое
	int64_t h = 0;
	// Выполняем чтение знакового восьмибайтового целого
	ASSERT_TRUE(document.value(h, "h", "s"));
	// Выполняем проверку прочитанного значения
	ASSERT_EQ(h, -9007199254740993LL);
	// Прочитанное беззнаковое восьмибайтовое целое
	uint64_t i = 0;
	// Выполняем чтение беззнакового восьмибайтового целого
	ASSERT_TRUE(document.value(i, "i", "s"));
	// Выполняем проверку прочитанного значения
	ASSERT_EQ(i, 18446744073709551615ULL);
	// Прочитанное число с плавающей точкой одинарной точности
	float j = 0.f;
	// Выполняем чтение числа с плавающей точкой одинарной точности
	ASSERT_TRUE(document.value(j, "j", "s"));
	// Выполняем проверку прочитанного значения
	ASSERT_FLOAT_EQ(j, 0.5f);
	// Прочитанное число с плавающей точкой двойной точности
	double k = 0.;
	// Выполняем чтение числа с плавающей точкой двойной точности
	ASSERT_TRUE(document.value(k, "k", "s"));
	// Выполняем проверку прочитанного значения
	ASSERT_DOUBLE_EQ(k, -1250.);
	// Выполняем проверку отказа чтения несуществующего свойства
	ASSERT_FALSE(document.value(k, "z", "s"));
	// Выполняем проверку отказа чтения значения несовместимого вида
	ASSERT_FALSE(document.value(f, "a", "s"));
}
/**
 * @brief Проверка пересчёта подстановки обращений после правки дерева
 *
 * @details Правка меняет значения, на которые обращения ссылаются, и разрешённые
 *          прежде значения от неё устаревают: чтение выдавало бы подставленное до
 *          правки, расходясь с тем, что дало бы чтение записанного дерева обратно.
 *          Обращение, заведённое самой правкой, прежде не разрешалось вовсе
 *
 */
TEST(CodecIniDocument, ReferencesAfterEditing) {
	// Настройки дерева настроек с подстановкой обращений вида оболочки
	ini::document_t::settings_t options;
	// Выполняем установку вида записи обращения к значению
	options.references = ini::reference_t::SHELL;
	/**
	 * Выполняем проверку пересчёта после правки источника обращения
	 */
	{
		// Объект дерева настроек
		ini::document_t document(options);
		// Выполняем проверку того, что разбор текста настроек удался
		ASSERT_TRUE(document.parse("[a]\nb = мир\nk = привет ${a:b}\n"));
		// Выполняем проверку разрешённого при разборе значения
		ASSERT_EQ(document.get("k", "a"), "привет мир");
		// Выполняем правку значения, на которое обращение ссылается
		ASSERT_TRUE(document.set("b", "друг", "a"));
		// Выполняем проверку пересчитанного значения обращения
		ASSERT_EQ(document.get("k", "a"), "привет друг");
		/**
		 * Выполняем проверку совпадения с чтением записанного дерева обратно
		 *
		 * @note Ради этого пересчёт и заведён: дерево, чьё чтение расходится с чтением
		 *       собственной записи, выдаёт потребителю то одно, то другое
		 *
		 */
		ini::document_t back(options);
		// Выполняем проверку того, что разбор записанного дерева удался
		ASSERT_TRUE(back.parse(document.dump()));
		// Выполняем проверку совпадения значений обращения
		ASSERT_EQ(back.get("k", "a"), document.get("k", "a"));
		/**
		 * Выполняем проверку сохранности обращения в записанном тексте
		 *
		 * @note В файл настроек уходит обращение, а не подставленное значение: оно на
		 *       то и записано, чтобы разрешаться заново при каждом чтении файла
		 *
		 */
		ASSERT_NE(document.dump().find("${a:b}"), string::npos) << document.dump();
	}
	/**
	 * Выполняем проверку разрешения обращения, заведённого правкой
	 */
	{
		// Объект дерева настроек
		ini::document_t document(options);
		// Выполняем проверку того, что разбор текста настроек удался
		ASSERT_TRUE(document.parse("[a]\nb = мир\n"));
		// Выполняем заведение свойства с обращением к другому значению
		ASSERT_TRUE(document.set("k", "привет ${a:b}", "a"));
		// Выполняем проверку разрешённого значения обращения
		ASSERT_EQ(document.get("k", "a"), "привет мир");
	}
	/**
	 * Выполняем проверку правки при отключённой подстановке
	 *
	 * @note Обращение остаётся записанным как есть: подстановка настройками отменена
	 *
	 */
	{
		// Настройки дерева настроек без подстановки обращений
		ini::document_t::settings_t plain;
		// Выполняем отмену подстановки обращений
		plain.references = ini::reference_t::NONE;
		// Объект дерева настроек
		ini::document_t document(plain);
		// Выполняем проверку того, что разбор текста настроек удался
		ASSERT_TRUE(document.parse("[a]\nb = мир\nk = привет ${a:b}\n"));
		// Выполняем правку значения, на которое обращение ссылается
		ASSERT_TRUE(document.set("b", "друг", "a"));
		// Выполняем проверку того, что обращение осталось неразрешённым
		ASSERT_EQ(document.get("k", "a"), "привет ${a:b}");
	}
	/**
	 * Выполняем проверку удаления источника обращения
	 *
	 * @note Правка вправе оставить дерево в состоянии, где обращение разрешить не по
	 *       чему, и объявлять её неудавшейся за это нельзя: значение остаётся таким,
	 *       каким записано, и разрешится само, едва источник появится снова
	 *
	 */
	{
		// Объект дерева настроек
		ini::document_t document(options);
		// Выполняем проверку того, что разбор текста настроек удался
		ASSERT_TRUE(document.parse("[a]\nb = мир\nk = привет ${a:b}\n"));
		// Выполняем удаление свойства, на которое обращение ссылается
		ASSERT_TRUE(document.erase("b", "a"));
		// Выполняем проверку того, что значение осталось в записанном виде
		ASSERT_EQ(document.get("k", "a"), "привет ${a:b}");
		/**
		 * Выполняем проверку отказа записи при неразрешимом обращении
		 *
		 * @note Разбор такой текст с включённой подстановкой не примет, и выдать его
		 *       значило бы отдать потребителю заведомо негодный файл настроек
		 *
		 */
		ASSERT_TRUE(document.dump().empty());
		// Выполняем проверку кода ошибки отказа записи
		ASSERT_EQ(document.error(), ini::error_t::UNKNOWN_REFERENCE);
		// Выполняем заведение источника обращения заново
		ASSERT_TRUE(document.set("b", "снова", "a"));
		// Выполняем проверку разрешения обращения по заведённому источнику
		ASSERT_EQ(document.get("k", "a"), "привет снова");
	}
	/**
	 * Выполняем проверку удаления раздела с источником обращения
	 */
	{
		// Объект дерева настроек
		ini::document_t document(options);
		// Выполняем проверку того, что разбор текста настроек удался
		ASSERT_TRUE(document.parse("[a]\nb = мир\n[c]\nk = привет ${a:b}\n"));
		// Выполняем проверку разрешённого при разборе значения
		ASSERT_EQ(document.get("k", "c"), "привет мир");
		// Выполняем удаление раздела с источником обращения
		ASSERT_TRUE(document.remove("a"));
		// Выполняем проверку того, что значение осталось в записанном виде
		ASSERT_EQ(document.get("k", "c"), "привет ${a:b}");
	}
}

/**
 * @brief Проверка подстановки обращения через посредника
 *
 * @details Значение посредника само несёт удвоенный знак обращения, а тот служит записи
 * знака самого: разрешается посредник в запись обращения, обращением уже не являющуюся.
 * Свойство, к посреднику обращённое, обязано получить эту запись как есть. Подстановка
 * же читала разрешённое значение вместо записанного и подставляла второй раз, выдавая
 * значение цели
 *
 * @note Заметен изъян лишь после правки дерева, пересчёт подстановки вызывающей: при
 *       первом разборе разрешённое значение посредника ещё совпадает с записанным
 *
 */
TEST(CodecIniDocument, ReferenceThroughProxy) {
	// Настройки дерева настроек
	ini::document_t::settings_t options;
	// Устанавливаем подстановку обращений по образцу оболочки
	options.references = ini::reference_t::SHELL;
	// Объект дерева настроек
	ini::document_t document(options);
	// Выполняем разбор текста настроек с обращением через посредника
	ASSERT_TRUE(document.parse("[s]\nцель = добыто\nпосредник = $${цель}\nчерез = ${s:посредник}\n"));
	// Выполняем проверку разрешения посредника в запись обращения
	ASSERT_EQ(document.get("посредник", "s"), "${цель}");
	// Выполняем проверку того, что запись эта досталась обращённому свойству как есть
	ASSERT_EQ(document.get("через", "s"), "${цель}");
	// Выполняем правку дерева, пересчёт подстановки вызывающую
	ASSERT_TRUE(document.set("прочее", "значение", "s"));
	// Выполняем проверку того, что пересчёт значения посредника не изменил
	ASSERT_EQ(document.get("посредник", "s"), "${цель}");
	// Выполняем проверку того, что пересчёт не подставил обращение второй раз
	ASSERT_EQ(document.get("через", "s"), "${цель}");
}

/**
 * @brief Проверка места свойства, заведённого в разделе без имени
 *
 * @details Раздел без имени объявления не имеет, а значит, и последней записи: место
 * вставки бралось тогда концом перечня записей, то есть за объявлениями всех прочих
 * разделов. Записанное свойство доставалось при обратном чтении последнему из них -
 * дерево звало значение своим, а его же запись отдавала чужому разделу
 *
 */
TEST(CodecIniDocument, GlobalAfterSection) {
	// Настройки дерева настроек
	ini::document_t::settings_t options;
	// Объект дерева настроек
	ini::document_t document(options);
	// Выполняем установку свойства в именованном разделе
	ASSERT_TRUE(document.set("j", "в разделе", "a"));
	// Выполняем установку свойства в разделе без имени
	ASSERT_TRUE(document.set("g", "глобальное", ""));
	// Выполняем перезапись дерева настроек
	const string text = document.dump();
	// Выполняем проверку того, что свойство записано прежде объявления раздела
	ASSERT_LT(text.find("g = глобальное"), text.find("[a]"));
	// Объект дерева настроек, собираемого обратным разбором
	ini::document_t again(options);
	// Выполняем разбор перезаписанного текста настроек
	ASSERT_TRUE(again.parse(text));
	// Выполняем проверку того, что свойство осталось в разделе без имени
	ASSERT_EQ(again.get("g"), "глобальное");
	// Выполняем проверку того, что именованному разделу свойство не досталось
	ASSERT_FALSE(again.has("g", "a"));
	// Выполняем проверку того, что свойство раздела осталось на месте
	ASSERT_EQ(again.get("j", "a"), "в разделе");
}

/**
 * @brief Проверка долива к перечню значением, взятым у того же дерева
 *
 * @note Долив кладёт значение в хранилище знаков того же дерева, и вид, в него
 *       указывающий, наращивание хранилища пережить обязан
 *
 */
TEST(CodecIniDocument, PushFromOwnView) {
	// Объект дерева настроек
	ini::document_t document;
	// Значение, заведомо превышающее короткий запас строки
	const string big(4096, 'z');
	// Выполняем разбор текста настроек
	ASSERT_TRUE(document.parse("[server]\nhost = " + big + "\n"));
	/**
	 * Выполняем набивку дерева, заведомо перераспределяющую хранилище знаков
	 */
	for(size_t i = 0; i < 64; i++)
		// Выполняем установку очередной настройки
		ASSERT_TRUE(document.set("поле" + to_string(i), string(256, 'a'), "server"));
	// Выполняем снятие значения настройки видом в хранилище знаков
	const string_view value = document.get("host", "server");
	// Выполняем долив снятого значения тому же дереву
	ASSERT_TRUE(document.push("перечень", value, "server"));
	// Выполняем долив второго значения к перечню
	ASSERT_TRUE(document.push("перечень", "второе", "server"));
	// Выполняем проверку количества значений собранного перечня
	ASSERT_EQ(document.values("перечень", "server").size(), 2);
	// Выполняем проверку того, что значение перенесено целым
	ASSERT_EQ(document.values("перечень", "server").front(), big);
	// Выполняем проверку сохранности исходной настройки
	ASSERT_EQ(document.get("host", "server"), big);
	/**
	 * Выполняем проверку того, что перечень уходит в текст повтором имени
	 *
	 * @note Перечень записи INI есть последовательность одноимённых свойств, и
	 *       записаться иначе он не вправе
	 *
	 */
	ASSERT_NE(document.dump().find("перечень = второе"), string::npos);
}

/**
 * @brief Проверка совпадения наречия Git со средством «git config»
 *
 * @details Наречие заявлено по образцу настроек Git, и расхождения с самим средством
 * есть дефект, а не выбор. Три расхождения найдены сличением с ним и здесь закреплены:
 * примечание без пробельного знака, свойства до первого раздела и подраздел, отделённый
 * знаком-разделителем наравне с кавычками
 *
 * @note Всякое из ожиданий сверено с выдачей «git config -f файл --list» на той же
 *       записи, а не выведено из описания: описание Git о части этих случаев молчит
 *
 */
TEST(CodecIniDocument, GitDialectMatchesTool) {
	// Собираемые настройки дерева настроек
	ini::document_t::settings_t settings;
	// Устанавливаем настройки разбора по образцу Git
	settings.reader = ini::reader_t::settings_t::git();
	{
		// Дерево настроек
		ini::document_t document;
		/**
		 * Выполняем разбор текста настроек с примечанием без пробельного знака
		 *
		 * @note Средство выдаёт «s.key=a»: знак примечания режет значение где угодно
		 *
		 */
		// Выполняем установку настроек дерева настроек
		document.settings(settings);
		// Выполняем разбор текста настроек
		ASSERT_TRUE(document.parse("[s]\nkey = a#b\n"));
		// Выполняем проверку того, что значение обрезано по знаку примечания
		ASSERT_EQ(document.get("key", "s"), "a");
	}{
		// Дерево настроек
		ini::document_t document;
		/**
		 * Выполняем разбор текста настроек со свойством до первого раздела
		 *
		 * @note Средство выдаёт «loose=1» и «s.k=v»: свойство без раздела оно принимает
		 *
		 */
		// Выполняем установку настроек дерева настроек
		document.settings(settings);
		// Выполняем разбор текста настроек
		ASSERT_TRUE(document.parse("loose = 1\n[s]\nk = v\n"));
		// Выполняем проверку того, что свойство до первого раздела принято
		ASSERT_EQ(document.get("loose"), "1");
		// Выполняем проверку того, что свойство раздела принято тоже
		ASSERT_EQ(document.get("k", "s"), "v");
	}{
		// Дерево настроек
		ini::document_t document;
		/**
		 * Выполняем разбор текста настроек с подразделом, отделённым разделителем
		 *
		 * @note Средство выдаёт «a.b.key=value»: запись эту оно принимает наравне с
		 *       записью кавычками
		 *
		 */
		// Выполняем установку настроек дерева настроек
		document.settings(settings);
		// Выполняем разбор текста настроек
		ASSERT_TRUE(document.parse("[a.b]\nkey = value\n"));
		// Выполняем проверку того, что подраздел выделен
		ASSERT_TRUE(document.section("a", "b"));
		// Выполняем проверку значения свойства подраздела
		ASSERT_EQ(document.get("key", "a", "b"), "value");
	}{
		// Дерево настроек
		ini::document_t document;
		/**
		 * Выполняем разбор текста настроек с подразделом, кавычками взятым
		 *
		 * @note Признание обоих построений разом кавычек не отменяет
		 *
		 */
		// Выполняем установку настроек дерева настроек
		document.settings(settings);
		// Выполняем разбор текста настроек
		ASSERT_TRUE(document.parse("[remote \"origin\"]\nurl = https://host\n"));
		// Выполняем проверку того, что подраздел выделен
		ASSERT_TRUE(document.section("remote", "origin"));
		// Выполняем проверку значения свойства подраздела
		ASSERT_EQ(document.get("url", "remote", "origin"), "https://host");
	}{
		// Дерево настроек
		ini::document_t document;
		/**
		 * Выполняем разбор текста настроек с разделителем внутри имени, кавычками взятого
		 *
		 * @note Ровно это правка и ломала: поиск разделителя уходил внутрь кавычек и рвал
		 *       имя надвое, выдавая раздел «remote "a» с подразделом «b"»
		 *
		 */
		// Выполняем установку настроек дерева настроек
		document.settings(settings);
		// Выполняем разбор текста настроек
		ASSERT_TRUE(document.parse("[remote \"a.b\"]\nkey = value\n"));
		// Выполняем проверку того, что имя подраздела осталось целым
		ASSERT_TRUE(document.section("remote", "a.b"));
		// Выполняем проверку значения свойства подраздела
		ASSERT_EQ(document.get("key", "remote", "a.b"), "value");
	}
}

/**
 * @brief Проверка требования пробельного знака перед примечанием
 *
 * @details Требование это - защита пути и пароля, где точка с запятой и решётка стоят
 * посреди значения. Стоит оно по умолчанию, а снимается настройкою: наречие Git режет
 * значение без пробела
 *
 */
TEST(CodecIniDocument, SpacedCommentsSetting) {
	// Собираемые настройки дерева настроек
	ini::document_t::settings_t settings;
	// Устанавливаем признание примечания в конце строки свойства
	settings.reader.inlineComments = true;
	{
		// Дерево настроек
		ini::document_t document;
		// Выполняем разбор текста настроек с примечанием без пробельного знака
		// Выполняем установку настроек дерева настроек
		document.settings(settings);
		// Выполняем разбор текста настроек
		ASSERT_TRUE(document.parse("[s]\nkey = a#b\n"));
		// Выполняем проверку того, что значение осталось целым
		ASSERT_EQ(document.get("key", "s"), "a#b");
	}{
		// Дерево настроек
		ini::document_t document;
		// Выполняем разбор текста настроек с примечанием за пробельным знаком
		// Выполняем установку настроек дерева настроек
		document.settings(settings);
		// Выполняем разбор текста настроек
		ASSERT_TRUE(document.parse("[s]\nkey = a #b\n"));
		// Выполняем проверку того, что значение обрезано по знаку примечания
		ASSERT_EQ(document.get("key", "s"), "a");
	}{
		// Снимаем требование пробельного знака перед началом примечания
		settings.reader.spacedComments = false;
		// Дерево настроек
		ini::document_t document;
		// Выполняем разбор текста настроек с примечанием без пробельного знака
		// Выполняем установку настроек дерева настроек
		document.settings(settings);
		// Выполняем разбор текста настроек
		ASSERT_TRUE(document.parse("[s]\nkey = a#b\n"));
		// Выполняем проверку того, что значение обрезано по знаку примечания
		ASSERT_EQ(document.get("key", "s"), "a");
	}
}

/**
 * @brief Проверка построения имени раздела наречием configparser
 *
 * @details Наречие заявлено по образцу разбора языка Python, и два его свойства с
 * образцом расходились: закрывающая скобка объявления искалась до первой в строке, а
 * пробельная обвязка имени раздела отбрасывалась. Образец берёт имя выражением
 * `\[(?P<header>.+)\]`, жадность которого доводит поиск до последней скобки, и обвязку
 * сохраняет
 *
 * @note Оба ожидания сверены с самим `configparser`, а не выведены из описания
 *
 */
TEST(CodecIniDocument, PythonDialectSectionNames) {
	// Собираемые настройки дерева настроек
	ini::document_t::settings_t settings;
	// Устанавливаем настройки разбора по образцу configparser
	settings.reader = ini::reader_t::settings_t::python();
	{
		// Дерево настроек
		ini::document_t document;
		// Выполняем разбор текста настроек с квадратными скобками в имени раздела
		// Выполняем установку настроек дерева настроек
		document.settings(settings);
		// Выполняем разбор текста настроек
		ASSERT_TRUE(document.parse("[x[]]\nkey = value\n"));
		// Выполняем проверку того, что имя раздела взято до последней скобки
		ASSERT_TRUE(document.section("x[]"));
		// Выполняем проверку значения свойства раздела
		ASSERT_EQ(document.get("key", "x[]"), "value");
	}{
		// Дерево настроек
		ini::document_t document;
		// Выполняем разбор текста настроек с пробельной обвязкой имени раздела
		// Выполняем установку настроек дерева настроек
		document.settings(settings);
		// Выполняем разбор текста настроек
		ASSERT_TRUE(document.parse("[ section ]\nkey = value\n"));
		// Выполняем проверку того, что обвязка имени раздела сохранена
		ASSERT_TRUE(document.section(" section "));
		// Выполняем проверку значения свойства раздела
		ASSERT_EQ(document.get("key", " section "), "value");
	}{
		// Собираемые настройки дерева настроек по умолчанию
		ini::document_t::settings_t plain;
		// Дерево настроек
		ini::document_t document;
		/**
		 * Выполняем разбор текста настроек умолчанием
		 *
		 * @note Умолчание обвязку отбрасывает и берёт первую скобку: свойства эти
		 *       принадлежат наречию, а не записи INI вообще
		 *
		 */
		// Выполняем установку настроек дерева настроек
		document.settings(plain);
		// Выполняем разбор текста настроек
		ASSERT_TRUE(document.parse("[ section ]\nkey = value\n"));
		// Выполняем проверку того, что обвязка имени раздела отброшена
		ASSERT_TRUE(document.section("section"));
	}
}

/**
 * @brief Проверка пробела перед примечанием за объявлением раздела
 *
 * @details Пробел перед знаком примечания не ставился при читающем, обвязки не
 * отбрасывающем: он достался бы частью значения предыдущего свойства, и значение росло
 * бы при каждом обороте «чтение - запись». За объявлением же раздела значения нет вовсе,
 * и довод этот к нему не относится, а пробел ему НЕОБХОДИМ
 *
 * @note Без него читающий, требующий пробела, примечания не признаёт и забирает его себе
 *       в имя раздела - тем вернее, что закрывающая скобка ищется до последней в строке,
 *       и скобка внутри примечания становится границей имени. Перезапись от того теряла
 *       устойчивость: второй оборот давал текст, от первого отличный
 *
 * @note Нашёл расхождение это ворошитель, и вскрылось оно лишь по заведении поиска до
 *       последней скобки: прежде тот же изъян давал отказ разбора, а не искажение
 *
 */
TEST(CodecIniDocument, HeaderCommentKeepsSpace) {
	// Собираемые настройки дерева настроек
	ini::document_t::settings_t settings;
	// Устанавливаем признание примечания в конце строки
	settings.reader.inlineComments = true;
	// Устанавливаем поиск закрывающей скобки до последней в строке
	settings.reader.greedySections = true;
	// Снимаем отбрасывание пробельной обвязки значения свойства
	settings.reader.trim = false;
	// Дерево настроек
	ini::document_t document;
	// Выполняем разбор текста настроек с примечанием за объявлением раздела
	// Выполняем установку настроек дерева настроек
	document.settings(settings);
	// Выполняем разбор текста настроек
	ASSERT_TRUE(document.parse("[c] ; хвост [не раздел]\nkey = value\n"));
	// Выполняем первую перезапись дерева настроек
	const string first = document.dump();
	/**
	 * Выполняем проверку того, что пробел перед примечанием записан
	 *
	 * @note Знак примечания берётся не тот, каким оно записано в исходном тексте, а тот,
	 *       каким пишет наречие: читающий признаёт оба, а пишущий - один свой
	 *
	 */
	ASSERT_NE(first.find("] ;"), string::npos);
	// Дерево настроек обратного чтения
	ini::document_t again;
	// Выполняем разбор первой перезаписи
	// Выполняем установку настроек дерева настроек
	again.settings(settings);
	// Выполняем разбор текста настроек
	ASSERT_TRUE(again.parse(first));
	/**
	 * Выполняем проверку того, что имя раздела при обороте сохранилось
	 *
	 * @note Без пробела перед примечанием имя вышло бы «c] ; хвост [не раздел»: поиск
	 *       закрывающей скобки, примечания не признав, дошёл бы до последней в строке
	 *
	 */
	ASSERT_TRUE(again.section("c"));
	// Выполняем проверку устойчивости перезаписи
	ASSERT_EQ(again.dump(), first);
}

/**
 * @brief Проверка отличения ошибочного обращения от обращения к необъявленному
 *
 * @details Отказы эти разного рода, и путать их нельзя: имя, к какому обращено
 *          значение, может быть объявлено, а само обращение оборвано. Прежде оба
 *          отвечали кодом обращения к необъявленному значению, и потребитель искал
 *          недостающее свойство вместо незакрытой скобки
 *
 */
TEST(CodecIniDocument, MalformedReferenceDiffersFromUnknown) {
	{
		// Собираемые настройки дерева настроек
		ini::document_t::settings_t settings;
		// Устанавливаем построение обращения к значению другого свойства
		settings.references = ini::reference_t::SHELL;
		// Дерево настроек
		ini::document_t document;
		/**
		 * Выполняем проверку отказа разбора незакрытого обращения
		 *
		 * @note Свойство «root» объявлено тут же: отказ принадлежит построению
		 *       обращения, а не отсутствию имени
		 *
		 */
		// Выполняем установку настроек дерева настроек
		document.settings(settings);
		// Выполняем разбор текста настроек
		ASSERT_FALSE(document.parse("[a]\nroot = /opt\nlogs = ${root/logs\n"));
		// Выполняем проверку кода ошибки разбора
		ASSERT_EQ(document.error(), ini::error_t::INVALID_REFERENCE);
	}{
		// Собираемые настройки дерева настроек
		ini::document_t::settings_t settings;
		// Устанавливаем построение обращения по образцу configparser
		settings.references = ini::reference_t::PYTHON;
		// Дерево настроек
		ini::document_t document;
		// Выполняем проверку отказа разбора обращения без завершающего признака
		// Выполняем установку настроек дерева настроек
		document.settings(settings);
		// Выполняем разбор текста настроек
		ASSERT_FALSE(document.parse("[a]\nname = awh\ngreeting = привет, %(name)\n"));
		// Выполняем проверку кода ошибки разбора
		ASSERT_EQ(document.error(), ini::error_t::INVALID_REFERENCE);
	}{
		// Собираемые настройки дерева настроек
		ini::document_t::settings_t settings;
		// Устанавливаем построение обращения к значению другого свойства
		settings.references = ini::reference_t::SHELL;
		// Дерево настроек
		ini::document_t document;
		// Выполняем проверку сохранения кода обращения к необъявленному значению
		// Выполняем установку настроек дерева настроек
		document.settings(settings);
		// Выполняем разбор текста настроек
		ASSERT_FALSE(document.parse("[a]\nk = ${missing}\n"));
		// Выполняем проверку кода ошибки разбора
		ASSERT_EQ(document.error(), ini::error_t::UNKNOWN_REFERENCE);
	}
}

/**
 * @brief Проверка того, что правка неизвестного имени называет причину
 *
 * @details Снос неизвестного свойства и удаление неизвестного раздела отвечали ложью
 *          без кода ошибки, и потребитель отличить отсутствие имени от изъяна его не
 *          мог вовсе. Кодек TOML на том же случае причину называет, и расходиться им
 *          в этом незачем
 *
 */
TEST(CodecIniDocument, UnknownNameReportsReason) {
	// Дерево настроек
	ini::document_t document;
	// Выполняем разбор текста настроек
	ASSERT_TRUE(document.parse("[a]\nk = v\n"));
	// Выполняем проверку отказа сноса необъявленного свойства
	ASSERT_FALSE(document.erase("missing", "a"));
	// Выполняем проверку кода ошибки правки дерева
	ASSERT_EQ(document.error(), ini::error_t::UNKNOWN_KEY);
	// Выполняем проверку отказа удаления необъявленного раздела
	ASSERT_FALSE(document.remove("missing"));
	// Выполняем проверку кода ошибки правки дерева
	ASSERT_EQ(document.error(), ini::error_t::UNKNOWN_SECTION);
	// Выполняем проверку отказа сноса свойства из необъявленного раздела
	ASSERT_FALSE(document.erase("k", "нет"));
	// Выполняем проверку кода ошибки правки дерева
	ASSERT_EQ(document.error(), ini::error_t::UNKNOWN_SECTION);
	// Выполняем проверку отказа удаления раздела с пустым именем
	ASSERT_FALSE(document.remove(""));
	// Выполняем проверку кода ошибки правки дерева
	ASSERT_EQ(document.error(), ini::error_t::EMPTY_SECTION);
	/**
	 * Выполняем проверку того, что опрос кодом ошибки не метится
	 *
	 * @note Опрос наличия отсутствием отвечает законно, и отказом это не является
	 *
	 */
	ASSERT_FALSE(document.has("missing", "a"));
	// Выполняем проверку сохранения дерева в целости
	ASSERT_EQ(document.get("k", "a"), "v");
}
/**
 * @brief Проверка независимости предела обращений от предела подразделов
 *
 * @note Настройки эти вложены одна в другую и прежде звались одинаково: правка не той
 *       из них отказа не давала и подмены не выдавала. Проверка стережёт именно это -
 *       что всякая стережёт своё
 *
 */
TEST(CodecIniDocument, ReferenceDepthDiffersFromSubsectionDepth) {
	// Объект документа настроек
	ini::document_t document;
	// Настройки разбора текста настроек
	ini::document_t::settings_t settings;
	// Устанавливаем построение имени подраздела разделителем
	settings.reader.subsections = ini::subsection_t::DELIMITED;
	// Выполняем запрет подразделов вовсе признаком читающего
	settings.reader.nesting = false;
	// Выполняем разбор текста настроек с подразделом
	// Выполняем установку настроек дерева настроек
	document.settings(settings);
	// Выполняем разбор текста настроек
	ASSERT_FALSE(document.parse("[раздел.подраздел]\nkey = value\n"));
	// Выполняем дозволение подразделов признаком читающего
	settings.reader.nesting = true;
	// Устанавливаем предел глубины вложенности подразделов читающего
	settings.reader.maxDepth = 4;
	// Выполняем разбор того же текста настроек
	// Выполняем установку настроек дерева настроек
	document.settings(settings);
	// Выполняем разбор текста настроек
	ASSERT_TRUE(document.parse("[раздел.подраздел]\nkey = value\n"));
	// Выполняем запрет вложенности обращений пределом дерева
	settings.maxReferenceDepth = 0;
	// Выполняем разбор того же текста настроек, обращений не несущего
	// Выполняем установку настроек дерева настроек
	document.settings(settings);
	// Выполняем разбор текста настроек
	ASSERT_TRUE(document.parse("[раздел.подраздел]\nkey = value\n"));
	// Значения свойства, из документа снятые
	const vector <string_view> values = document.values("key", "раздел", "подраздел");
	// Выполняем проверку количества снятых значений
	ASSERT_EQ(values.size(), 1u);
	// Выполняем проверку того, что предел обращений подразделу не помеха
	ASSERT_EQ(values.front(), "value");
}
/**
 * @brief Проверка заслонов от ссылочной бомбы
 *
 * @details Подстановка обращений к значениям других свойств несёт два предела:
 *          глубину вложенности обращений и общий объём подстановки. Пределы эти суть
 *          заслон от ссылочной бомбы - записи, где всякий уровень удваивает объём
 *          предыдущего и десяток уровней даёт гигабайты
 *
 * @warning Проверка эта обязательна именно потому, что заслоны не срабатывают у
 *          потребителя обычного: предел, ни разу не сработавший, вправе оказаться
 *          недостижимым вовсе, и защиты тогда нет никакой, а по коду она есть
 *
 * @note Половина прохода обязательна у обоих пределов: заслон, отвергающий ВСЯКОЕ
 *       обращение, прошёл бы половину отказа и оставил бы подстановку неработающей
 *
 */
TEST(CodecIniDocument, ReferenceBombGuards) {
	// Собираемые настройки дерева настроек
	ini::document_t::settings_t settings;
	// Устанавливаем запись обращения видом оболочки
	settings.references = ini::reference_t::SHELL;
	/**
	 * Выполняем проверку предела глубины вложенности обращений
	 */
	{
		// Собираемый текст настроек с цепью обращений
		string text("[a]\nk0 = дно\n");
		/**
		 * Выполняем сборку цепи обращений глубже предела вдвое
		 */
		for(uint32_t i = 1; i < (ini::MAX_REFERENCE_DEPTH * 2); i++)
			// Добавляем очередное звено цепи обращений
			text.append("k" + std::to_string(i) + " = ${a:k" + std::to_string(i - 1) + "}\n");
		// Дерево настроек, цепь разбирающее
		ini::document_t document(settings);
		// Выполняем проверку отказа разбора цепи глубже предела
		ASSERT_FALSE(document.parse(text));
		// Выполняем проверку того, что отказ назван причиною своею
		ASSERT_EQ(document.error(), ini::error_t::REFERENCE_DEPTH);
	}
	/**
	 * Выполняем проверку того, что цепь мельче предела проходит
	 */
	{
		// Собираемый текст настроек с цепью обращений
		string text("[a]\nk0 = дно\n");
		/**
		 * Выполняем сборку цепи обращений вдвое мельче предела
		 */
		for(uint32_t i = 1; i < (ini::MAX_REFERENCE_DEPTH / 2); i++)
			// Добавляем очередное звено цепи обращений
			text.append("k" + std::to_string(i) + " = ${a:k" + std::to_string(i - 1) + "}\n");
		// Дерево настроек, цепь разбирающее
		ini::document_t document(settings);
		// Выполняем проверку успешности разбора цепи мельче предела
		ASSERT_TRUE(document.parse(text)) << ini::message(document.error());
		// Выполняем проверку того, что подстановка дна цепи достигла
		ASSERT_EQ(document.get("k" + std::to_string((ini::MAX_REFERENCE_DEPTH / 2) - 1), "a"), "дно");
	}
	/**
	 * Выполняем проверку предела общего объёма подстановки
	 *
	 * @note Всякое звено здесь удваивает объём предыдущего: двадцать четыре звена от
	 *       шестидесяти четырёх знаков дают около гигабайта, и заслон обязан оборвать
	 *       подстановку задолго до того
	 *
	 */
	{
		// Собираемый текст настроек со ссылочной бомбой
		string text("[a]\nk0 = " + string(64, 'x') + "\n");
		/**
		 * Выполняем сборку звеньев, объём предыдущего удваивающих
		 */
		for(uint32_t i = 1; i < 24; i++)
			// Добавляем очередное звено ссылочной бомбы
			text.append("k" + std::to_string(i) + " = ${a:k" + std::to_string(i - 1) +
			 "}${a:k" + std::to_string(i - 1) + "}\n");
		// Дерево настроек, бомбу разбирающее
		ini::document_t document(settings);
		// Выполняем проверку отказа разбора ссылочной бомбы
		ASSERT_FALSE(document.parse(text));
		// Выполняем проверку того, что отказ назван причиною своею
		ASSERT_EQ(document.error(), ini::error_t::EXPANSION_EXCEEDED);
	}
	/**
	 * Выполняем проверку того, что подстановка объёмом мельче предела проходит
	 */
	{
		// Дерево настроек, обращение разбирающее
		ini::document_t document(settings);
		// Выполняем проверку успешности разбора обращения
		ASSERT_TRUE(document.parse("[a]\nцель = добыто\nссылка = ${a:цель}\n")) << ini::message(document.error());
		// Выполняем проверку того, что обращение подставлено
		ASSERT_EQ(document.get("ссылка", "a"), "добыто");
	}
	/**
	 * Выполняем проверку отказа кругового обращения
	 */
	{
		// Дерево настроек, круговое обращение разбирающее
		ini::document_t document(settings);
		// Выполняем проверку отказа разбора кругового обращения
		ASSERT_FALSE(document.parse("[a]\nx = ${a:y}\ny = ${a:x}\n"));
		// Выполняем проверку того, что отказ назван причиною своею
		ASSERT_NE(document.error(), ini::error_t::NONE);
	}
}
/**
 * @brief Проверка долива свойства в раздел, ещё не заведённый
 *
 * @details Долив обязан заводить раздел сам, а дерево пустое вовсе - принимать
 *          свойство в раздел без имени: раздел тот объявления не требует и через
 *          объявление заведён быть не может
 *
 * @note Заходы эти пересечение трёх прогонов числило непройденными ничем: набор
 *       проверок доливал лишь в разделы, разбором уже заведённые
 *
 */
TEST(CodecIniDocument, PushCreatesSection) {
	/**
	 * Выполняем проверку долива в дерево пустое вовсе
	 */
	{
		// Дерево настроек, разбора не видевшее
		ini::document_t document;
		// Выполняем проверку успешности долива свойства разделу без имени
		ASSERT_TRUE(document.push("ключ", "значение"));
		// Выполняем проверку того, что свойство найдено
		ASSERT_EQ(document.get("ключ"), "значение");
		// Выполняем проверку записи дерева
		ASSERT_EQ(document.dump(), "ключ = значение\n");
	}
	/**
	 * Выполняем проверку долива в раздел, ещё не заведённый
	 */
	{
		// Дерево настроек, раздел уже несущее
		ini::document_t document;
		// Выполняем проверку успешности разбора текста настроек
		ASSERT_TRUE(document.parse("[есть]\nk = 1\n"));
		// Выполняем проверку успешности долива свойства в раздел незаведённый
		ASSERT_TRUE(document.push("ключ", "значение", "новый"));
		// Выполняем проверку того, что свойство легло именно в новый раздел
		ASSERT_EQ(document.get("ключ", "новый"), "значение");
		// Выполняем проверку того, что прежний раздел доливом не тронут
		ASSERT_EQ(document.get("k", "есть"), "1");
	}
}
/**
 * @brief Проверка разрешения обращения, правкой дерева заведённого
 *
 * @details Признак того, что дерево несёт обращения, взводится не одной лишь
 *          подстановкой при разборе, но и правкой: обращение, правкой заведённое в
 *          дереве, обращений прежде не несшем, подстановка иначе не разрешила бы вовсе
 *
 * @warning Проверка эта обязательна именно потому, что порок был бы молчалив:
 *          потребитель получил бы запись обращения вместо значения его, и ни отказа,
 *          ни кода ошибки при том не увидел бы
 *
 * @note Заход пересечение трёх прогонов числило непройденным ничем: подстановка
 *       проверялась лишь на обращениях, самим текстом принесённых
 *
 */
TEST(CodecIniDocument, EditedReferenceResolves) {
	// Собираемые настройки дерева настроек
	ini::document_t::settings_t settings;
	// Устанавливаем запись обращения видом оболочки
	settings.references = ini::reference_t::SHELL;
	/**
	 * Выполняем проверку обращения, правкой заведённого в свойстве прежнем
	 */
	{
		// Дерево настроек, обращений не несущее
		ini::document_t document(settings);
		// Выполняем проверку успешности разбора текста настроек
		ASSERT_TRUE(document.parse("[a]\nцель = добыто\nпростое = было\n"));
		// Выполняем проверку того, что значение свойства прежнее
		ASSERT_EQ(document.get("простое", "a"), "было");
		// Выполняем проверку успешности правки значения обращением
		ASSERT_TRUE(document.set("простое", "${a:цель}", "a")) << ini::message(document.error());
		// Выполняем проверку того, что обращение разрешено
		ASSERT_EQ(document.get("простое", "a"), "добыто");
	}
	/**
	 * Выполняем проверку обращения, правкой заведённого в свойстве новом
	 */
	{
		// Дерево настроек, обращений не несущее
		ini::document_t document(settings);
		// Выполняем проверку успешности разбора текста настроек
		ASSERT_TRUE(document.parse("[a]\nцель = добыто\n"));
		// Выполняем проверку успешности заведения свойства обращением
		ASSERT_TRUE(document.set("новое", "${a:цель}", "a")) << ini::message(document.error());
		// Выполняем проверку того, что обращение разрешено
		ASSERT_EQ(document.get("новое", "a"), "добыто");
	}
	/**
	 * Выполняем проверку обращения, доливом заведённого в разделе новом
	 */
	{
		// Дерево настроек, обращений не несущее
		ini::document_t document(settings);
		// Выполняем проверку успешности разбора текста настроек
		ASSERT_TRUE(document.parse("[a]\nцель = добыто\n"));
		// Выполняем проверку успешности долива свойства обращением
		ASSERT_TRUE(document.push("ссылка", "${a:цель}", "новый")) << ini::message(document.error());
		// Выполняем проверку того, что обращение разрешено
		ASSERT_EQ(document.get("ссылка", "новый"), "добыто");
	}
}
/**
 * @brief Проверка выдачи значений свойства до подстановки обращений
 *
 * @details Значение до подстановки дерево держит ради обратной записи: перезапись обязана
 *          выйти той же, какою текст читался, а подставь она разрешённое значение -
 *          обращение пропало бы из текста навсегда. Выдача эта потребителю нужна, чтобы
 *          отличить записанное от разрешённого
 *
 * @note Способ этот не звался набором проверок ни разу - розыск по объявленным наружу не
 *       дал ни одного случая. Взят он договором наружу, а не картою охвата
 *
 * @warning Порчею доказано: подмена выдачи значением разрешённым вместо записанного
 *          проверку валит. Тем она и стережёт разницу между записанным и разрешённым, а
 *          не одну лишь непустоту выдачи
 *
 */
TEST(CodecIniDocument, SourcesYieldRecordsBeforeSubstitution) {
	// Собираемые настройки дерева настроек
	ini::document_t::settings_t settings;
	// Устанавливаем построение обращения к значению другого свойства
	settings.references = ini::reference_t::SHELL;
	// Дерево настроек
	ini::document_t document;
	// Выполняем разбор текста настроек с обращениями
	// Выполняем установку настроек дерева настроек
	document.settings(settings);
	// Выполняем разбор текста настроек
	ASSERT_TRUE(document.parse("[paths]\nroot = /opt/awh\nlogs = ${root}/logs\n"));
	// Выполняем проверку того, что выдача обычная подстановку и провела
	ASSERT_EQ(document.get("logs", "paths"), "/opt/awh/logs");
	// Получаем значения свойства до подстановки обращений
	const vector <string_view> sources = document.sources("logs", "paths");
	// Выполняем проверку того, что значение до подстановки выдано одно
	ASSERT_EQ(sources.size(), static_cast <size_t> (1));
	// Выполняем проверку того, что обращение в нём осталось нетронутым
	ASSERT_EQ(sources.front(), "${root}/logs");
	/**
	 * Выполняем проверку выдачи у свойства, обращений не несущего
	 *
	 * @note Значение без обращений подстановки не знает вовсе, и выдача до подстановки
	 *       совпадает с выдачей обычной: проверка держит границу
	 *
	 */
	{
		// Получаем значения свойства, обращений не несущего
		const vector <string_view> plain = document.sources("root", "paths");
		// Выполняем проверку того, что значение выдано одно
		ASSERT_EQ(plain.size(), static_cast <size_t> (1));
		// Выполняем проверку того, что значение совпадает с выдачей обычной
		ASSERT_EQ(plain.front(), document.get("root", "paths"));
	}
	/**
	 * Выполняем проверку того, что перезапись обращение сохраняет
	 */
	{
		// Выполняем проверку того, что перезапись несёт обращение, а не разрешённое значение
		ASSERT_NE(document.dump().find("${root}/logs"), string::npos) << document.dump();
	}
}
/**
 * @brief Проверка расхода предела объёма подстановки на знаке обращения одиноком
 *
 * @details Предел объёма подстановки убывает на всяком знаке разрешаемого значения, а не
 *          только на подставленном: знак, мимо предела проходящий, обращал бы предел в
 *          необязательный. Знак обращения, за каким ни имя не открывается, ни знак тот же
 *          не стоит, обращением не является и уходит в значение знаком простым - предел
 *          убывает и на нём
 *
 * @note Место это лежало в стороне от всех трёх прогонов сразу. Набор брал предел на
 *       подстановке и на знаке удвоенном - оба хода свои, а этот, третий, оставался
 *       нетронутым
 *
 * @warning Написание подобрано по телу подстановки, а не по догадке: удвоенный знак
 *          уходит своим ходом и предел расходует иначе, оттого запись из одних знаков
 *          обращения сюда не доводит вовсе
 *
 */
TEST(CodecIniDocument, ExpansionBudgetOnLoneMarker) {
	/**
	 * Выполняем проверку отказа при пределе, знаком обращения одиноким исчерпанном
	 */
	{
		// Собираемые настройки дерева настроек
		ini::document_t::settings_t settings;
		// Устанавливаем построение обращения к значению другого свойства
		settings.references = ini::reference_t::SHELL;
		// Устанавливаем предел объёма подстановки в один байт
		settings.maxExpansion = 1;
		// Дерево настроек
		ini::document_t document;
		/**
		 * Выполняем проверку отказа разбора значения, предел исчерпавшего
		 *
		 * @note Знак обращения стоит последним нарочно: стой за ним ещё знак, предел
		 *       исчерпался бы на нём же ходом соседним, и порча этого хода проверкою не
		 *       ловилась бы вовсе - отказ приходил бы всё равно, только знаком позже
		 *
		 */
		// Выполняем установку настроек дерева настроек
		document.settings(settings);
		// Выполняем разбор текста настроек
		ASSERT_FALSE(document.parse("[a]\nk = a$\n"));
		// Выполняем проверку кода ошибки разбора
		ASSERT_EQ(document.error(), ini::error_t::EXPANSION_EXCEEDED);
	}
	/**
	 * Выполняем проверку принятия значения, в предел укладывающегося
	 *
	 * @note Проверка держит границу: то же написание при пределе, знакам его отвечающем,
	 *       принимается и знак обращения одинокий сохраняет
	 *
	 */
	{
		// Собираемые настройки дерева настроек
		ini::document_t::settings_t settings;
		// Устанавливаем построение обращения к значению другого свойства
		settings.references = ini::reference_t::SHELL;
		// Устанавливаем предел объёма подстановки в два байта
		settings.maxExpansion = 2;
		// Дерево настроек
		ini::document_t document;
		// Выполняем проверку успешности разбора значения, в предел укладывающегося
		// Выполняем установку настроек дерева настроек
		document.settings(settings);
		// Выполняем разбор текста настроек
		ASSERT_TRUE(document.parse("[a]\nk = a$\n"));
		// Выполняем проверку того, что знак обращения одинокий сохранён
		ASSERT_EQ(document.get("k", "a"), "a$");
	}
}
/**
 * @brief Проверка поля настроек чтения, ни одной проверкой не назначавшегося
 *
 * @details Четыре поля настроек чтения набор проверок не назначал ни разу: знаки
 *          начала примечания, знак-разделитель имени подраздела, отбрасывание
 *          пробельной обвязки имени раздела и учёт регистра имён разделов. Поле,
 *          настройкою не читаемое вовсе, обратило бы настройку в украшение, а разбор
 *          шёл бы по умолчанию, о чём бы ни просил потребитель
 *
 * @note Судится РАЗЛИЧИЕ разборов одного текста при двух настройках, а не точная
 *       запись дерева: договор настройки в том и состоит, что она разбор меняет
 *
 * @warning Из четырёх полей закреплено ОДНО: comments и sensitiveSections дерево
 *          настроек не выдаёт вовсе - ни примечаний, ни различия регистра имён оно не
 *          хранит, - а заход разделителя имени подраздела не удался трижды: различие
 *          давала настройка subsections, а по устранении её порча чтения знака
 *          проверку не роняла. Стеречь все три надо рядом событий разбора, как это
 *          сделано у примечаний YAML; заходы эти НЕ заводить сличением дерева
 *
 */
TEST(CodecIniDocument, UnsetReaderSettingsFields) {
	// Разбираемый текст настроек с пробельной обвязкой имени раздела
	const char * text = "[ раздел ]\nk = 1\n";
	// Разбор текста при настройках умолчания
	ini::document_t fallback;
	// Выполняем проверку успешности разбора текста умолчанием
	ASSERT_TRUE(fallback.parse(text));
	// Настройки дерева настроек
	ini::document_t::settings_t settings;
	// Снимаем отбрасывание пробельной обвязки имени раздела
	settings.reader.trimSections = false;
	// Разбор текста при изменённой настройке
	ini::document_t tuned;
	// Выполняем проверку успешности разбора текста изменённой настройкой
	// Выполняем установку настроек дерева настроек
	tuned.settings(settings);
	// Выполняем разбор текста настроек
	ASSERT_TRUE(tuned.parse(text));
	/**
	 * @brief Функция снятия отпечатка разобранного дерева
	 *
	 * @param document дерево настроек, отпечаток с какого снимается
	 * @return         отпечаток разобранного дерева
	 *
	 */
	const auto fingerprint = [](const ini::document_t & document) noexcept -> string {
		// Собираемый отпечаток разобранного дерева
		string result = document.dump();
		/**
		 * Выполняем перебор имён разделов дерева
		 */
		for(auto & name : document.sections())
			// Выполняем запись имени раздела вместе с именем подраздела
			result.append("|").append(name.section).append("~").append(name.subsection);
		// Выводим собранный отпечаток дерева
		return result;
	};
	// Выполняем проверку того, что настройка разбор изменила
	ASSERT_NE(fingerprint(fallback), fingerprint(tuned));
}
/**
 * @brief Проверка выдачи пустых перечней при обращении к необъявленному разделу
 *
 * @details Снятие имён свойств, значений, исходных записей и признаков закавыченности
 *          у раздела, которого дерево не несёт, обязано выдавать перечень пустой, а не
 *          перечень чужого раздела: пересечение прогонов числило слепыми все четыре
 *          строки отказа поиска раздела - задеты были лишь снос свойства и удаление
 *          раздела, отвечающие кодом ошибки
 *
 * @note Тот же вызов по разделу объявленному ведётся рядом нарочно: пустой перечень
 *       сам по себе прошёл бы и при дереве, ничего не несущем вовсе
 *
 */
TEST(CodecIniDocument, EmptyListsOnUnknownSection) {
	// Дерево настроек
	ini::document_t document;
	// Выполняем разбор текста настроек
	/**
	 * Свойство раздела без имени носит то же имя нарочно: промах поиска раздела
	 * порядкового номера не трогает, а заведён он нулём - номером раздела без
	 * имени. Оставь тот раздел пустым, и обход сторожа выдал бы тот же пустой
	 * перечень, а проверка прошла бы и без сторожа вовсе
	 */
	ASSERT_TRUE(document.parse("k = \"корень\"\n[a]\nk = \"v\"\n"));
	// Выполняем проверку выдачи пустого перечня имён свойств
	ASSERT_TRUE(document.keys("нет").empty());
	// Выполняем проверку выдачи пустого перечня значений
	ASSERT_TRUE(document.values("k", "нет").empty());
	// Выполняем проверку выдачи пустого перечня исходных записей
	ASSERT_TRUE(document.sources("k", "нет").empty());
	// Выполняем проверку выдачи пустого перечня признаков закавыченности
	ASSERT_TRUE(document.quotes("k", "нет").empty());
	// Выполняем проверку выдачи перечня имён свойств раздела объявленного
	ASSERT_EQ(document.keys("a"), (vector <string_view> {"k"}));
	// Выполняем проверку выдачи перечня значений раздела объявленного
	ASSERT_EQ(document.values("k", "a").size(), 1u);
	// Выполняем проверку выдачи перечня исходных записей раздела объявленного
	ASSERT_EQ(document.sources("k", "a").size(), 1u);
	// Выполняем проверку выдачи перечня признаков закавыченности раздела объявленного
	ASSERT_EQ(document.quotes("k", "a"), (vector <bool> {true}));
}
/**
 * @brief Проверка того, что код отказа и положение его отвечают последней работе
 *
 * @details Код отказа отвечает за ПОСЛЕДНЮЮ работу над деревом, а не за один разбор:
 *          переживи он удачную работу следом, потребитель судил бы о ней по причине,
 *          к ней отношения не имеющей
 *
 * @details Положение же ошибки принадлежит РАЗБОРУ текста, и работа над деревом текста
 *          под собою не имеет вовсе. Переживи оно код, донесение вышло бы стройным, но
 *          ложным - «раздел не объявлен в строке 1, столбце 5», указующее в текст,
 *          которого более нет
 *
 * @note Замерено щупом до правки: у INI положение прежнего разбора переживало и отказ
 *       работы, и удачную работу; у TOML сверх того переживал и сам КОД - сброса на
 *       входе не было вовсе, и удачный set() оставлял код прежнего отказа разбора
 *
 * @note Беда эта найдена у соседних кодеков и передана сюда
 *
 */
TEST(CodecIniDocument, ErrorAnswersForLastOperation) {
	// Объект дерева настроек
	ini::document_t document;
	// Выполняем проверку отказа разбора негодного текста
	ASSERT_FALSE(document.parse("[раздел\n"));
	// Выполняем проверку того, что отказ разбора положение своё поставил
	ASSERT_NE(document.errorLocation().line, static_cast <uint32_t> (0));
	// Запоминаем код отказа разбора
	const ini::error_t parsed = document.error();
	// Выполняем проверку того, что код отказа разбора поставлен
	ASSERT_NE(parsed, ini::error_t::NONE);
	/**
	 * Выполняем проверку отказа работы над деревом сразу за отказом разбора
	 */
	ASSERT_FALSE(document.erase("нет-такого", "раздел"));
	// Выполняем проверку того, что код отвечает работе последней, а не разбору
	ASSERT_EQ(document.error(), ini::error_t::UNKNOWN_SECTION);
	/**
	 * Выполняем проверку того, что положение прежнего разбора отказом работы снято
	 *
	 * @note Без сброса донесение указывало бы в текст, которого более нет
	 *
	 */
	ASSERT_EQ(document.errorLocation().line, static_cast <uint32_t> (0));
	// Выполняем проверку того, что положение прежнего разбора снято и по столбцу
	ASSERT_EQ(document.errorLocation().column, static_cast <uint32_t> (0));
	/**
	 * Выполняем проверку того, что удачная работа код отпускает
	 */
	ASSERT_TRUE(document.create("новый"));
	// Выполняем проверку того, что код отказа удачной работой снят
	ASSERT_EQ(document.error(), ini::error_t::NONE);
	// Выполняем проверку того, что положение ошибки удачной работой снято
	ASSERT_EQ(document.errorLocation().line, static_cast <uint32_t> (0));
}
/**
 * @brief Проверка отказов работы над деревом, входом достижимых
 *
 * @details Заходы эти пересечение трёх прогонов числило слепыми: объявление раздела с
 * пустым именем не подавалось вовсе, а долив свойства не спрашивался ни с негодным
 * именем, ни в раздел негодный
 *
 */
TEST(CodecIniDocument, RefusalsOnTreeOperations) {
	// Объект дерева настроек
	ini::document_t document;
	/**
	 * Выполняем разбор текста, свойство до первого объявления несущего
	 *
	 * @note Свойство это ложится в раздел безымянный, и раздел тот в дереве заводится
	 *
	 */
	ASSERT_TRUE(document.parse("вне = раздела\n[a]\nk=v\n"));
	// Выполняем проверку того, что свойство безымянного раздела читается
	ASSERT_EQ(document.get("вне"), "раздела");
	/**
	 * Выполняем проверку отказа поиска раздела без имени
	 *
	 * @warning Раздел безымянный в дереве ЕСТЬ - он держит свойства до первого
	 *          объявления, - и поиск его нашёл бы. Отказ выдаётся нарочно: спрашивать
	 *          наличие раздела, какой есть всегда, смысла не имеет, а положительный
	 *          ответ на пустое имя уводил бы потребителя в сторону
	 *
	 * @note Разбор здесь стоит ПРЕЖДЕ проверки нарочно: у дерева пустого поиск не нашёл
	 *       бы раздела и без сторожа, и порча его осталась бы незамечена - замерено
	 *       срывом
	 *
	 */
	ASSERT_FALSE(document.section("", ""));
	// Выполняем проверку отказа долива свойства с пустым именем
	ASSERT_FALSE(document.push("", "v", "a"));
	// Выполняем проверку кода отказа
	ASSERT_EQ(document.error(), ini::error_t::EMPTY_KEY);
	// Выполняем проверку отказа долива свойства в раздел со знаком конца строки в имени
	ASSERT_FALSE(document.push("k", "v", "a\nb"));
	// Выполняем проверку кода отказа
	ASSERT_EQ(document.error(), ini::error_t::INVALID_SECTION);
	/**
	 * Выполняем проверку того, что долив годный принимается
	 *
	 * @note Заход этот стоит рядом нарочно: отказ, приходящий на всякий долив, отвечал
	 *       бы тем же ожиданиям, и порча поверок осталась бы незамечена
	 *
	 */
	ASSERT_TRUE(document.push("second", "w", "a"));
}
/**
 * @brief Проверка признака обращений при вставке свойства в середину дерева
 *
 * @details Дерево держит признак того, что оно несёт обращения к значениям: без него
 * подстановка не ведётся вовсе. Признак этот обязан взводиться и правкой, а не одним
 * лишь разбором, - иначе обращение, заведённое доливом, осталось бы неразрешённым
 *
 * @warning Условие это стоит в теле долива ДВАЖДЫ - у дозаписи в конец и у вставки в
 *          середину, - и заходы эти разные. Пересечение трёх прогонов числило слепым
 *          именно второй: долив спрашивался лишь в раздел последний, где запись ложится
 *          в конец. Нашлось это отладчиком - останов у первого близнеца срабатывал, у
 *          второго нет. Раздел здесь взят СРЕДНИЙ нарочно: за ним стоит другой, и
 *          запись обязана лечь в середину
 *
 */
TEST(CodecIniDocument, ReferenceFlagOnMiddleInsert) {
	// Собираемые настройки дерева настроек
	ini::document_t::settings_t settings;
	// Устанавливаем построение обращений видом оболочки
	settings.references = ini::reference_t::SHELL;
	// Объект дерева настроек
	ini::document_t document(settings);
	// Выполняем разбор текста настроек из двух разделов
	ASSERT_TRUE(document.parse("[a]\nk=v\n[b]\nm=n\n"));
	// Выполняем долив свойства с обращением в раздел средний
	ASSERT_TRUE(document.push("second", "${b:m}", "a"));
	/**
	 * Выполняем проверку того, что обращение разрешилось подстановкой
	 *
	 * @note Без взведения признака дерево считалось бы обращений не несущим, и значение
	 *       осталось бы записью обращения как есть
	 *
	 */
	ASSERT_EQ(document.get("second", "a"), "n");
}
/**
 * @brief Проверка извлечения числовых значений в предельных случаях
 *
 * @details Нечисло к целому виду приводится нулём, а не отказом: приведение `NaN` к
 * целому есть неопределённое поведение при любом пределе - x86-64 выдаёт наименьшее
 * целое, ARM64 ноль, - и кодек берёт ноль сам, не полагаясь на устройство машины.
 * Запись же, числом не являющаяся вовсе, даёт отказ извлечения
 *
 * @note Строки эти пересечение трёх прогонов числило слепыми: нечисло не подавалось, а
 *       негодная запись спрашивалась лишь целым видом
 *
 * @warning Сторож нечисла на ЭТОЙ машине равнозначен: ARM64 приводит `NaN` к целому
 *          нулём и без него, и снятие сторожа проверки не роняет - замерено срывом.
 *          На x86-64 равнозначным он не является: там приведение даёт наименьшее целое,
 *          и проверка упала бы. Сторож держится ради независимости итога от устройства
 *          машины, и проверка стережёт его лишь там, где машины расходятся
 *
 */
TEST(CodecIniDocument, NumericExtractionEdges) {
	// Объект дерева настроек
	ini::document_t document;
	// Выполняем разбор текста настроек
	ASSERT_TRUE(document.parse("[a]\nнечисло=nan\nмусор=не число\nдробное=1.5\n"));
	/**
	 * Выполняем проверку приведения нечисла к целому виду
	 */
	{
		// Извлекаемое целое значение
		int64_t value = -1;
		// Выполняем проверку успешности извлечения
		ASSERT_TRUE(document.value(value, "нечисло", "a"));
		/**
		 * Выполняем проверку того, что нечисло приведено нулём
		 *
		 * @note Ноль выдаётся УСПЕХОМ, а не отказом, и это решение кодека: без него
		 *       итог зависел бы от устройства машины
		 *
		 */
		ASSERT_EQ(value, static_cast <int64_t> (0));
	}
	/**
	 * Выполняем проверку отказа извлечения записи, числом не являющейся
	 */
	{
		// Извлекаемое дробное значение
		double value = -1.;
		// Выполняем проверку отказа извлечения дробного значения
		ASSERT_FALSE(document.value(value, "мусор", "a"));
		/**
		 * Выполняем проверку того, что запись годная извлекается
		 *
		 * @note Заход этот стоит рядом нарочно: отказ, приходящий на всякую запись,
		 *       отвечал бы тому же ожиданию
		 *
		 */
		ASSERT_TRUE(document.value(value, "дробное", "a"));
		// Выполняем проверку извлечённого дробного значения
		ASSERT_DOUBLE_EQ(value, 1.5);
	}
}
/**
 * @brief Проверка пустоты дерева, записи которого снесены
 *
 * @details Дерево, все записи которого сняты, пустым является наравне с деревом, ничего
 * не разобравшим: снесённая запись в выдачу не идёт. Строку эту пересечение трёх
 * прогонов числило слепой - пустота спрашивалась лишь у дерева, ничего не разобравшего
 *
 */
TEST(CodecIniDocument, EmptyAfterEverythingRemoved) {
	// Объект дерева настроек
	ini::document_t document;
	// Выполняем разбор текста настроек
	ASSERT_TRUE(document.parse("[a]\nk=v\n"));
	// Выполняем проверку того, что дерево пустым не является
	ASSERT_FALSE(document.empty());
	// Выполняем снятие свойства
	ASSERT_TRUE(document.erase("k", "a"));
	// Выполняем снос раздела
	ASSERT_TRUE(document.remove("a"));
	// Выполняем проверку того, что дерево стало пустым
	ASSERT_TRUE(document.empty());
}
/**
 * @brief Проверка обращения к свойству, разделу неведомому
 *
 * @details Свойство, разделом не объявленное, снятию не поддаётся: запись выдаётся
 *          пустой, а перечни значений, исходных записей и признаков закавыченности -
 *          пустыми перечнями. Разница с разделом необъявленным тут в том, что раздел
 *          есть, а свойства в нём нет, и строки эти пересечение трёх прогонов числило
 *          слепыми - снимались лишь свойства наличные
 *
 */
TEST(CodecIniDocument, MissingPropertyInKnownSection) {
	// Дерево настроек
	ini::document_t document;
	// Выполняем разбор текста настроек
	ASSERT_TRUE(document.parse("[a]\nk = \"v\"\n"));
	// Выполняем проверку выдачи пустой записи у свойства неведомого
	ASSERT_TRUE(document.get("нет", "a").empty());
	// Выполняем проверку выдачи пустого перечня значений у свойства неведомого
	ASSERT_TRUE(document.values("нет", "a").empty());
	// Выполняем проверку выдачи пустого перечня исходных записей у свойства неведомого
	ASSERT_TRUE(document.sources("нет", "a").empty());
	// Выполняем проверку выдачи пустого перечня закавыченности у свойства неведомого
	ASSERT_TRUE(document.quotes("нет", "a").empty());
	// Выполняем проверку выдачи записи у свойства наличного
	ASSERT_EQ(document.get("k", "a"), "v");
	// Выполняем проверку выдачи перечня значений у свойства наличного
	ASSERT_EQ(document.values("k", "a").size(), 1u);
	// Выполняем проверку выдачи перечня исходных записей у свойства наличного
	ASSERT_EQ(document.sources("k", "a").size(), 1u);
	// Выполняем проверку выдачи перечня закавыченности у свойства наличного
	ASSERT_EQ(document.quotes("k", "a"), (vector <bool> {true}));
}
/**
 * @brief Проверка правки свойства со скобками в имени при чтении без перечней
 *
 * @details Читающий, перечней не признающий, числит «l[]» именем обыкновенным и текст
 *          такой принимает. Правка же дерева скобки отвергала всегда, и круг «чтение -
 *          правка» на них рвался: перенос значения в дерево пустое отказывал именем,
 *          какое сам же разбор и выдал. Со включёнными перечнями скобки значащи -
 *          «l[]» есть долив к перечню, - и отвергать их правке должно
 *
 * @note Правило одно с правилом записи: там скобки ограждены тем же признаком `arrays`
 *
 */
TEST(CodecIniDocument, BracketedKeyEditWithoutArrays) {
	// Дерево настроек, перечней не признающее
	ini::document_t plain;
	// Выполняем разбор текста настроек со скобками в имени свойства
	ASSERT_TRUE(plain.parse("l[] = a\n"));
	// Выполняем проверку того, что имя прочитано целиком со скобками
	ASSERT_EQ(plain.get("l[]"), "a");
	// Выполняем проверку того, что правка такого имени принимается
	ASSERT_TRUE(plain.set("m[]", "b"));
	// Выполняем проверку того, что правленое свойство снимается тем же именем
	ASSERT_EQ(plain.get("m[]"), "b");
	// Выполняем проверку того, что перезапись читается обратно
	ASSERT_NE(plain.dump().find("m[] = b"), string::npos);
	// Владеющее значение, с дерева снятое
	const ini::value_t lifted(plain);
	// Дерево настроек, куда переносится значение
	ini::document_t target;
	// Выполняем разбор пустого текста настроек
	ASSERT_TRUE(target.parse(""));
	// Выполняем проверку успешности переноса значения в дерево
	ASSERT_TRUE(lifted.graft(target));
	// Выполняем проверку того, что перенесённое свойство на месте
	ASSERT_EQ(target.get("l[]"), "a");
	// Настройки дерева настроек, перечни признающего
	ini::document_t::settings_t settings;
	// Включаем признание перечней значений
	settings.reader.arrays = true;
	// Дерево настроек, перечни признающее
	ini::document_t arrayed;
	// Выполняем разбор пустого текста настроек с признанием перечней
	// Выполняем установку настроек дерева настроек
	arrayed.settings(settings);
	// Выполняем разбор текста настроек
	ASSERT_TRUE(arrayed.parse(""));
	// Выполняем проверку того, что правка имени со скобками отвергается
	ASSERT_FALSE(arrayed.set("m[]", "b"));
}
/**
 * @brief Проверка уклада нуля у числовых пределов настроек
 *
 * @details Пределы `maxLine`, `maxName` и `maxDepth` нулём СНИМАЮТСЯ, а предел
 *          продолжений `maxContinuation` нулём ЗАПРЕЩАЕТ их вовсе. Уклады эти разные, а
 *          соседство четырёх настроек одной записи читается единым, и правку туда внесут
 *          скорее по недоразумению
 *
 * @note Прежде разноуклад шёл пополам: нулём снимались две настройки и две запрещали.
 *       `maxDepth` сведён к общему укладу кодеков рамки, ибо настройка эта есть часть
 *       общего API и переносится потребителем с кодека на кодек. `maxContinuation`
 *       оставлен как был: продолжения строк есть свойство одного лишь этого кодека,
 *       переносить его некуда, и общего уклада на него не распространяется
 *
 * @note Ограждения нуля недоставало правке дерева: разбор при `maxName` в ноль
 *       принимал имя любое, а правка отвергала всякое непустое словами «имя слишком
 *       длинно», и круг «чтение - правка» рвался целиком. Записывающий уклад этот
 *       блюл, дерево - нет
 *
 */
TEST(CodecIniDocument, ZeroConventionOfNumericLimits) {
	{
		// Настройки дерева настроек
		ini::document_t::settings_t settings;
		// Снимаем предел длины имени раздела или свойства
		settings.reader.maxName = 0;
		// Дерево настроек
		ini::document_t document;
		// Выполняем проверку успешности разбора текста настроек
		// Выполняем установку настроек дерева настроек
		document.settings(settings);
		// Выполняем разбор текста настроек
		ASSERT_TRUE(document.parse("[a]\nk = v\n"));
		// Выполняем проверку того, что правка снятым пределом проходит
		ASSERT_TRUE(document.set("m", "w", "a"));
		// Выполняем проверку того, что правленое свойство на месте
		ASSERT_EQ(document.get("m", "a"), "w");
		// Выполняем проверку того, что перезапись правку несёт
		ASSERT_NE(document.dump().find("m = w"), string::npos);
	}{
		// Настройки дерева настроек
		ini::document_t::settings_t settings;
		// Снимаем предел длины логической строки
		settings.reader.maxLine = 0;
		// Дерево настроек
		ini::document_t document;
		// Выполняем проверку того, что снятый предел длину строки не поверяет
		// Выполняем установку настроек дерева настроек
		document.settings(settings);
		// Выполняем разбор текста настроек
		ASSERT_TRUE(document.parse("k = " + string(100000, 'x') + "\n"));
	}{
		// Настройки дерева настроек
		ini::document_t::settings_t settings;
		// Включаем склеивание строк, продолженных обратной косой чертой
		settings.reader.continuations = true;
		// Запрещаем продолжения вовсе
		settings.reader.maxContinuation = 0;
		// Дерево настроек
		ini::document_t document;
		// Выполняем проверку того, что нуль продолжение отвергает, а не снимает предел
		// Выполняем установку настроек дерева настроек
		document.settings(settings);
		// Выполняем разбор текста настроек
		ASSERT_FALSE(document.parse("k = a\\\nb\n"));
		// Выполняем проверку того, что запись без продолжения тем же нулём принимается
		ASSERT_TRUE(document.parse("k = a\n"));
	}{
		// Настройки дерева настроек
		ini::document_t::settings_t settings;
		// Включаем отделение подраздела знаком-разделителем
		settings.reader.subsections = ini::subsection_t::DELIMITED;
		// Снимаем предел вложенности подразделов нулём
		settings.reader.maxDepth = 0;
		// Дерево настроек
		ini::document_t document;
		// Выполняем установку настроек дерева настроек
		document.settings(settings);
		/**
		 * Выполняем проверку того, что нуль предел СНИМАЕТ, а не запрещает вложенность
		 *
		 * @note Уклад этот сведён к общему у всех кодеков рамки: прежде нуль подразделы
		 *       запрещал, и настройка, перенесённая с иного кодека, срабатывала наоборот и
		 *       молча. Запрет получил своё выражение - признак `nesting`
		 *
		 */
		ASSERT_TRUE(document.parse("[a.b.c.d]\nk = v\n"));
		// Запрещаем подразделы вовсе признаком, а не пределом
		settings.reader.nesting = false;
		// Выполняем установку настроек дерева настроек
		document.settings(settings);
		// Выполняем проверку того, что снятый признак подраздел отвергает
		ASSERT_FALSE(document.parse("[a.b]\nk = v\n"));
		// Выполняем проверку того, что раздел без подраздела тем же признаком принимается
		ASSERT_TRUE(document.parse("[a]\nk = v\n"));
	}
}
/**
 * @brief Проверка границы открытых посредников, судящих по одному знаку
 *
 * @details Посредники `commented()` и `separated()` возвращают `bool`, выглядят
 *          приговором и молчат о том, чего не видят: на входе у них один знак - ни
 *          места его в строке, ни настроек. Кодек же решает по целому, и приговоры
 *          расходятся. Граница вписана оговорками у самих посредников, а закреплена
 *          здесь: запись без проверки читается обещанием полноты
 *
 * @note Закрепляется и ОТСУТСТВИЕ расхождения там, где его нет: знак, набору не
 *       принадлежащий, ни посредником, ни кодеком примечанием не признаётся
 *
 */
TEST(CodecIniCommon, PredicateScopeAgainstCodec) {
	// Выполняем проверку того, что посредник знак примечания признаёт всегда
	ASSERT_TRUE(ini::commented(';', ini::marker_t::BOTH));
	// Выполняем проверку того, что знак вне набора посредником не признаётся
	ASSERT_FALSE(ini::commented('!', ini::marker_t::BOTH));
	// Выполняем проверку того, что посредник знак разделителя признаёт всегда
	ASSERT_TRUE(ini::separated('=', ini::separator_t::BOTH));
	{
		// Дерево настроек
		ini::document_t document;
		// Выполняем разбор текста настроек умолчанием
		ASSERT_TRUE(document.parse("k = a;b\n"));
		// Выполняем проверку того, что умолчанием знак примечанием не служит
		ASSERT_EQ(document.get("k"), "a;b");
	}{
		// Настройки дерева настроек
		ini::document_t::settings_t settings;
		// Включаем признание примечания в конце строки
		settings.reader.inlineComments = true;
		// Дерево настроек
		ini::document_t document;
		// Выполняем разбор текста настроек
		// Выполняем установку настроек дерева настроек
		document.settings(settings);
		// Выполняем разбор текста настроек
		ASSERT_TRUE(document.parse("k = a;b\n"));
		// Выполняем проверку того, что знак без отделения примечанием не служит
		ASSERT_EQ(document.get("k"), "a;b");
		// Дерево настроек со знаком, пробелом отделённым
		ini::document_t spaced;
		// Выполняем разбор текста настроек со знаком, пробелом отделённым
		// Выполняем установку настроек дерева настроек
		spaced.settings(settings);
		// Выполняем разбор текста настроек
		ASSERT_TRUE(spaced.parse("k = a ;b\n"));
		// Выполняем проверку того, что отделённый знак примечанием служит
		ASSERT_EQ(spaced.get("k"), "a");
		// Снимаем требование пробела перед началом примечания
		settings.reader.spacedComments = false;
		// Дерево настроек без требования пробела
		ini::document_t tight;
		// Выполняем разбор текста настроек без требования пробела
		// Выполняем установку настроек дерева настроек
		tight.settings(settings);
		// Выполняем разбор текста настроек
		ASSERT_TRUE(tight.parse("k = a;b\n"));
		// Выполняем проверку того, что знак посреди значения примечанием служит
		ASSERT_EQ(tight.get("k"), "a");
	}{
		// Дерево настроек
		ini::document_t document;
		// Выполняем разбор текста настроек с двумя знаками разделителя
		ASSERT_TRUE(document.parse("k = a = b\n"));
		// Выполняем проверку того, что разделителем служит лишь первый знак
		ASSERT_EQ(document.get("k"), "a = b");
	}
}
/**
 * @brief Проверка записи звена пути отменяющими записями стандарта
 *
 * @details Путь записывается тем же порядком, каким записывает его контейнер JSON, а
 * порядок тот предписан RFC 6901. Без отменяющих записей имя, косую черту несущее,
 * недостижимо ВОВСЕ: путь разбирался бы на два звена и уходил не туда
 *
 * @note Замерено 03.09.2026 до правки: свойство `a/b` в разделе стояло, а `at("/раз/a/b")`
 *       отвечало недействительным значением - обход дерева был не замкнут
 *
 */
TEST(CodecIniDocument, PathTokenCarriesEscapesOfTheStandard){
	// Объект дерева настроек, текст разбирающего
	ini::document_t document;
	// Выполняем разбор текста настроек с именами, отменяющих записей требующими
	ASSERT_TRUE(document.parse("[раз]\na/b = 1\nтильда~тут = 2\nобычное = 3\n")) << ini::message(document.error());
	/**
	 * Выполняем проверку достижимости имени с косою чертою отменяющей записью
	 *
	 * @note Половина эта и есть починка: прежде имя это было недостижимо ничем
	 *
	 */
	ASSERT_TRUE(document.at("/раз/a~1b").valid());
	// Выполняем проверку того, что записанное звено ведёт к тому самому имени
	ASSERT_EQ(document.at("/раз/a~1b").text(), "1");
	/**
	 * Выполняем проверку того, что имя как есть путём не выражается
	 *
	 * @note Половина эта важнее первой: разбирайся звено как есть - путь `/раз/a/b` вёл бы
	 *       к свойству `b` подраздела `a`, какого в дереве нет вовсе, и обход ушёл бы в
	 *       никуда молча
	 *
	 */
	ASSERT_FALSE(document.at("/раз/a/b").valid());
	// Выполняем проверку достижимости имени со знаком отмены отменяющей записью
	ASSERT_TRUE(document.at("/раз/тильда~0тут").valid());
	// Выполняем проверку того, что записанное звено ведёт к тому самому имени
	ASSERT_EQ(document.at("/раз/тильда~0тут").text(), "2");
	/**
	 * Выполняем проверку отказа по неопознанной отменяющей записи
	 *
	 * @note Отказ намеренный: возьми мы `~x` дословно - у одного места вышло бы два
	 *       написания, и обход перестал бы быть замкнутым
	 *
	 */
	ASSERT_FALSE(document.at("/раз/тильда~тут").valid());
	// Выполняем проверку того, что имя отменяющих записей не требующее достижимо просто
	ASSERT_TRUE(document.at("/раз/обычное").valid());
	// Выполняем проверку того, что знак отмены в конце звена отвергается
	ASSERT_FALSE(document.at("/раз/обычное~").valid());
}
/**
 * @brief Проверка огранения поднятого предела вложенности потолком допустимого
 *
 * @details Настройка, поднятая потребителем выше потолка, обходила его вовсе: подразделы
 * глубже допустимого разбирались успешно
 *
 * @warning Уклад нуля здесь ИНОЙ, нежели у контейнера JSON: ноль означает запрет
 *          подразделов вовсе, а не отсутствие предела, - и огранению не подлежит.
 *          Огранись он потолком - запрет обратился бы дозволением молча, оттого вторая
 *          половина проверки его и стережёт
 *
 */
TEST(CodecIniDocument, RaisedDepthLimitIsBoundedByTheCeiling){
	{
		// Настройки дерева настроек с поднятым пределом вложенности
		ini::document_t::settings_t settings;
		/**
		 * Устанавливаем выделение подразделов знаком-разделителем
		 *
		 * @warning Без него проверка мерила бы ПУСТОТУ: по умолчанию подразделы не
		 *          выделяются вовсе, имя раздела берётся целиком, и глубина не считается
		 *          ни разу - проверка зеленела бы и при снятом огранении
		 *
		 */
		settings.reader.subsections = ini::subsection_t::DELIMITED;
		// Поднимаем предел вложенности много выше потолка допустимого
		settings.reader.maxDepth = 200000;
		// Объект дерева настроек с поднятым пределом вложенности
		ini::document_t document(settings);
		// Собираемое имя раздела с глубокой вложенностью подразделов
		string name = "[р";
		/**
		 * Выполняем сборку имени раздела с подразделами глубже потолка
		 */
		for(size_t i = 0; i < 100; i++)
			// Выполняем добавление очередного подраздела
			name.append(".п");
		// Выполняем закрытие имени раздела
		name.append("]\nk = 1\n");
		/**
		 * Выполняем проверку отказа разбора по превышению глубины вложенности
		 *
		 * @note Отказ этот и есть починка: прежде настройка потолок обходила молча
		 *
		 */
		ASSERT_FALSE(document.parse(name));
		// Выполняем проверку того, что отказано именно по глубине вложенности
		ASSERT_EQ(document.error(), ini::error_t::DEPTH_EXCEEDED);
		// Выполняем проверку того, что вложенность в пределах потолка разбирается
		ASSERT_TRUE(document.parse("[р.п.п]\nk = 1\n")) << ini::message(document.error());
	}
	{
		// Настройки дерева настроек с запретом подразделов вовсе
		ini::document_t::settings_t settings;
		// Устанавливаем выделение подразделов знаком-разделителем
		settings.reader.subsections = ini::subsection_t::DELIMITED;
		// Запрещаем подразделы вовсе признаком дозволения
		settings.reader.nesting = false;
		// Объект дерева настроек с запретом подразделов
		ini::document_t document(settings);
		/**
		 * Выполняем проверку того, что запрет подразделов уцелел
		 *
		 * @note Половина эта стережёт запрет признаком: огранение потолком его не
		 *       касается вовсе, ибо признак не число. Прежде запрет выражался нулём
		 *       предела, и огранение обращало его в дозволение молча
		 *
		 */
		ASSERT_FALSE(document.parse("[р.п]\nk = 1\n"));
		// Выполняем проверку того, что раздел без подразделов при том разбирается
		ASSERT_TRUE(document.parse("[р]\nk = 1\n")) << ini::message(document.error());
	}
}
/**
 * @brief Проверка установки пустого значения по пути к нему
 *
 * @details Ход этот общий у кодеков рамки, а у настроек прежде отсутствовал вовсе.
 * Пустое значение от снятия свойства отлично: свойство остаётся налицо, а значения при
 * нём нет
 *
 * @note Запись «ключ =» у настроек законна: замерено 04.09.2026 - разбирается свойством с
 *       пустым значением и переписывается обратно ею же. У кодека TOML хода этого нет
 *       вовсе, и расхождение то законное: запись «a = » отвергается там самим стандартом
 *
 */
TEST(CodecIniDocument, SettingEmptyValueByPath){
	// Объект дерева настроек, текст разбирающего
	ini::document_t document;
	// Выполняем разбор текста настроек с двумя свойствами
	ASSERT_TRUE(document.parse("[р]\nk = значение\nсосед = 2\n")) << ini::message(document.error());
	// Выполняем проверку того, что значение свойства на месте
	ASSERT_EQ(document.at("/р/k").text(), "значение");
	// Выполняем установку пустого значения по пути к свойству
	ASSERT_TRUE(document.reset("/р/k")) << ini::message(document.error());
	/**
	 * Выполняем проверку того, что свойство осталось налицо
	 *
	 * @note Половина эта и есть весь смысл хода: снятие свойства дало бы недействительное
	 *       значение, и отличить одно от другого можно лишь этой проверкою
	 *
	 */
	ASSERT_TRUE(document.at("/р/k").valid());
	// Выполняем проверку того, что значения при свойстве не осталось
	ASSERT_TRUE(document.at("/р/k").text().empty());
	// Выполняем проверку того, что соседнее свойство не задето
	ASSERT_EQ(document.at("/р/сосед").text(), "2");
	/**
	 * Выполняем проверку того, что перезапись читается обратно тем же
	 *
	 * @note Половина эта стережёт запись: пустое значение, записанное неверно, обратным
	 *       чтением обратилось бы либо в отказ, либо в свойство пропавшее
	 *
	 */
	{
		// Получаем перезапись правленого дерева настроек
		const string written = document.dump();
		// Объект дерева настроек, перезапись читающего обратно
		ini::document_t back;
		// Выполняем проверку того, что перезапись обратно читается
		ASSERT_TRUE(back.parse(written)) << written << ": " << ini::message(back.error());
		// Выполняем проверку того, что свойство круг пережило
		ASSERT_TRUE(back.at("/р/k").valid()) << written;
		// Выполняем проверку того, что пустота значения круг пережила
		ASSERT_TRUE(back.at("/р/k").text().empty()) << written;
	}
	/**
	 * Выполняем проверку того, что пустое значение от снятия свойства отлично
	 *
	 * @note Сличение это ловит подмену хода: сделай `reset()` то же, что `prune()`, - обе
	 *       половины выше прошли бы у отсутствующего свойства ровно так же
	 *
	 */
	ASSERT_TRUE(document.erase("сосед", "р"));
	// Выполняем проверку того, что снятое свойство недействительно
	ASSERT_FALSE(document.at("/р/сосед").valid());
	// Выполняем проверку того, что свойство с пустым значением при том действительно
	ASSERT_TRUE(document.at("/р/k").valid());
}
/**
 * @brief Проверка сохранности прежнего содержимого при отказе записи
 *
 * @details Запись ведётся во временный файл рядом с целевым, а цель подменяется
 * переименованием - действием неделимым. Прямая запись усекала цель ПЕРВЫМ ЖЕ действием,
 * ещё до подачи знаков, и отказ на середине оставлял потребителя без прежнего содержимого
 * И без нового разом: файл настроек, что правили годами, исчезал от одной неудачи
 *
 * @note Замерено 04.09.2026 до правки: файл в 62 байта обращался отказавшей записью в 4096
 *       байт мусора, а сохранение честно отвечало отказом - потребитель получал признак
 *       неудачи и потерянный файл разом
 *
 * @warning Предел размера ставится ПОСЛЕ записи прежнего содержимого и с запасом на него:
 *          поставь его раньше - усечённой оказалась бы сама подготовка, и проверка мерила
 *          бы себя вместо сохранения
 *
 * @warning Сигнал превышения предела глушится: без глушения превышение валит ВЕСЬ набор
 *          проверок вместо того, чтобы обратиться отказом записи
 *
 * @note Предел и обработчик сигнала возвращаются на место при всяком исходе: величины эти
 *       живут в ПРОЦЕССЕ, а проверки кодеков собраны одной программой, и утечка их
 *       роняла бы соседние проверки вдали от места
 *
 */
TEST(CodecIniDocument, FailedSaveKeepsThePreviousContent){
	/**
	 * Проверка эта опирается на предел размера файла, которого у MS Windows нет
	 *
	 * @note Отступление это ОГЛАШАЕТСЯ, а не проглатывается: отказ записи добывается
	 *       здесь сужением предела `RLIMIT_FSIZE`, какого у MS Windows не имеется
	 *       вовсе, и повторить им усечённую запись нечем. Образец взят у общего
	 *       договора кодеков - `CodecContract.SavingKeepsThePreviousFileOnWriteFailure`
	 *
	 * @note Заголовок `sys/resource.h` огорожен по той же причине: подключение его
	 *       без заслона валило сборку ВСЕГО набора кодеков - собираются они одной
	 *       программой. Указано это у кодека CEF, где сборка от того и была потеряна
	 *
	 */
	#if defined(_WIN32) || defined(_WIN64)
		// Выполняем пропуск проверки за отсутствием предела размера файла
		GTEST_SKIP() << "У MS Windows предела RLIMIT_FSIZE не имеется";
	/**
	 * Для операционных систем Linux, FreeBSD, NetBSD, OpenBSD, macOS и Solaris
	 */
	#else
	// Путь к записываемому файлу
	const string filename(::unique("/tmp/awh-ini-failed-save.txt"));
	// Прежнее содержимое записываемого файла
	const string previous("[раздел]\nпрежнее = содержимое\nважное = очень\n");
	{
		// Поток записи прежнего содержимого
		ofstream file(address(filename).c_str(), ios::binary | ios::trunc);
		// Выполняем проверку того, что файл открылся
		ASSERT_TRUE(file.is_open());
		// Выполняем запись прежнего содержимого
		file << previous;
	}
	// Объект дерева, записи подлежащего
	/**
	 * Объект журнала, отчёты СОБИРАЮЩИЙ
	 *
	 * @note Заведён он затем, чтобы поверить ОГЛАШЕНИЕ отказа: отказ самой записи -
	 *       третий и последний путь отказа сохранения, и достаётся он одним лишь
	 *       пределом размера файла. Проверка `EveryFailedSaveIsAnnounced` берёт два
	 *       прочих - открытие да подмену цели, - а этот доказать может лишь здесь
	 *
	 */
	// Собранные отчёты журнала
	vector <string> reports;
	// Разрешаем отложенный вывод: подписка кормится именно им
	awh::log::mode({awh::log::mode_t::DEFERRED});
	// Выполняем подписку на отчёты журнала
	const Subscription subscription1([& reports](const awh::log::flag_t, string_view text) noexcept -> void {
		// Выполняем добавление очередного отчёта журнала
		reports.push_back(string(text));
	});
	// Дерево, журнал собирающий получившее
	ini::document_t document;
	// Выполняем разбор текста, предел размера заведомо превосходящего
	{
		// Собираемый текст, предел размера заведомо превосходящий
		string bulky("[р]\n");
		/**
		 * Выполняем сборку текста многими строками, а не одною длинной
		 *
		 * @note Одна длинная строка отвергается разбором по пределу длины её, и проверка
		 *       падала бы на собственной подготовке, до записи не дойдя вовсе
		 *
		 */
		for(size_t i = 0; i < 20000; i++)
			// Выполняем добавление очередной записи настроек
			bulky.append("k").append(std::to_string(i)).append(" = значение\n");
		// Выполняем разбор собранного текста
		ASSERT_TRUE(document.parse(bulky)) << ini::message(document.error());
	}
	/**
	 * @brief Хранитель предела размера файла и обработчика сигнала
	 *
	 * @details Возврат ведётся деструктором, а не строками следом за вызовом: величины эти
	 * живут в ПРОЦЕССЕ, а проверки кодеков собраны одной программой, и утечка их роняла бы
	 * соседние проверки вдали от места
	 *
	 * @warning Строчный возврат был бы хрупок: `ASSERT`, между установкой и возвратом
	 *          вставленный, ушёл бы возвратом из проверки и оставил предел висеть на весь
	 *          набор. Ныне такого `ASSERT`-а нет, да следующая правка внесёт его не думая.
	 *          Указана хрупкость у кодеков JSON, XML и CSV, где нашлась та же хрупкость
	 *
	 */
	struct keeper_t {
		// Прежний предел размера записываемого файла
		struct rlimit limit;
		// Прежний обработчик сигнала превышения предела размера
		void (* handler)(int32_t);
		/**
		 * @brief Конструктор, предел сужающий
		 *
		 * @param bound устанавливаемый предел размера файла
		 *
		 */
		explicit keeper_t(const rlim_t bound) noexcept : limit(), handler(::signal(SIGXFSZ, SIG_IGN)) {
			// Выполняем снятие прежнего предела размера файла
			::getrlimit(RLIMIT_FSIZE, &this->limit);
			// Устанавливаемый предел размера файла
			struct rlimit narrow = this->limit;
			// Устанавливаем суженный предел размера файла
			narrow.rlim_cur = bound;
			// Выполняем установку суженного предела размера файла
			::setrlimit(RLIMIT_FSIZE, &narrow);
		}
		/**
		 * @brief Деструктор, прежние величины возвращающий
		 *
		 */
		~keeper_t() noexcept {
			// Выполняем возврат прежнего предела размера файла
			::setrlimit(RLIMIT_FSIZE, &this->limit);
			// Выполняем возврат прежнего обработчика сигнала
			::signal(SIGXFSZ, this->handler);
		}
	};
	// Признак успешности сохранения дерева в файл
	bool saved = true;
	{
		// Хранитель предела размера файла, предел сужающий
		const keeper_t keeper(4096);
		// Выполняем сохранение дерева в файл под суженным пределом
		saved = document.save(filename);
	}
	// Выполняем проверку того, что сохранение отказом ответило
	ASSERT_FALSE(saved);
	/**
	 * Выполняем проверку того, что отказ записи ОГЛАШЁН
	 *
	 * @warning Прежде отказ этот молчал: запись отвечала ложью, а журнал оставался
	 *          пуст - потребитель не узнавал ни места отказа, ни рода его. Молчали
	 *          так все три кодека разом, тогда как JSON, XML и CSV оглашают всякий
	 *          свой отказ записи
	 *
	 */
	ASSERT_FALSE(reports.empty());
	// Выполняем проверку того, что оглашение отказ называет
	// Розыск ведётся по ВСЕМ отчётам: с переходом на `sys/fs` отказ оглашает и
	// нижний слой, и наш отчёт уже не первый и не последний
	ASSERT_TRUE([&]() noexcept -> bool { for(const auto & line : reports) if(line.find("failed") != string::npos) return true; return false; }()) << reports.back();
	// Содержимое файла после отказавшего сохранения
	string current;
	{
		// Поток чтения содержимого файла
		ifstream file(address(filename).c_str(), ios::binary);
		// Выполняем проверку того, что файл открылся
		ASSERT_TRUE(file.is_open());
		// Выполняем чтение содержимого файла целиком
		current.assign((istreambuf_iterator <char> (file)), istreambuf_iterator <char> ());
	}
	/**
	 * Выполняем проверку того, что прежнее содержимое уцелело
	 *
	 * @note Половина эта и есть весь смысл: отказом запись отвечала и прежде, а вот файл
	 *       после него оставался порченым
	 *
	 */
	ASSERT_EQ(current, previous);
	/**
	 * Выполняем проверку того, что временный файл за собою не оставлен
	 *
	 * @note Половина эта стережёт уборку: временный файл, отказом брошенный, копился бы
	 *       рядом с целью при всякой неудаче
	 *
	 */
	{
		// Поток чтения временного файла
		ifstream leftover(filename + ".awh-tmp", ios::binary);
		// Выполняем проверку того, что временного файла не осталось
		ASSERT_FALSE(leftover.is_open());
	}
	/**
	 * Выполняем проверку того же у ВЛАДЕЮЩЕГО ЗНАЧЕНИЯ
	 *
	 * @warning Сохранение у значения есть ход ОТДЕЛЬНЫЙ, кодом с сохранением документа
	 *          общего не имеющий: мест записи в кодеке два, и проверка, поставленная на
	 *          одно лишь дерево, второе пропустила бы молча. Указано это по кодекам JSON,
	 *          XML и CSV, где найден тот же пробел
	 *
	 */
	{
		{
			// Поток записи прежнего содержимого
			ofstream file(address(filename).c_str(), ios::binary | ios::trunc);
			// Выполняем проверку того, что файл открылся
			ASSERT_TRUE(file.is_open());
			// Выполняем запись прежнего содержимого
			file << previous;
		}
		// Владеющее значение, дерево снявшее
		ini::value_t lifted(document);
		/**
		 * Выполняем установку журнала собирающего владеющему значению
		 *
		 * @note Без того отказ записи ЗНАЧЕНИЯ поверялся бы одним признаком, а оглашение
		 *       его - ничем: ход записи у значения свой, и журнал ему ставится отдельно
		 *
		 */
		// Признак успешности сохранения владеющего значения в файл
		bool stored = true;
		{
			// Хранитель предела размера файла, предел сужающий
			const keeper_t keeper(4096);
			// Выполняем сохранение владеющего значения под суженным пределом
			stored = lifted.save(filename);
		}
		// Выполняем проверку того, что сохранение отказом ответило
		ASSERT_FALSE(stored);
		/**
		 * Выполняем проверку того, что отказ записи значения ОГЛАШЁН
		 *
		 * @warning Ход записи у владеющего значения СВОЙ, кодом с записью дерева общего
		 *          не имеющий, и оглашение его поверяется отдельно: проверка, на одно
		 *          лишь дерево поставленная, молчание значения пропустила бы
		 *
		 */
		// Розыск ведётся по ВСЕМ отчётам: с переходом на `sys/fs` отказ оглашает и
		// нижний слой, и наш отчёт уже не первый и не последний
		ASSERT_TRUE([&]() noexcept -> bool { for(const auto & line : reports) if(line.find("value failed") != string::npos) return true; return false; }()) << reports.back();
		// Содержимое файла после отказавшего сохранения
		string keptText;
		{
			// Поток чтения содержимого файла
			ifstream file(address(filename).c_str(), ios::binary);
			// Выполняем проверку того, что файл открылся
			ASSERT_TRUE(file.is_open());
			// Выполняем чтение содержимого файла целиком
			keptText.assign((istreambuf_iterator <char> (file)), istreambuf_iterator <char> ());
		}
		// Выполняем проверку того, что прежнее содержимое уцелело
		ASSERT_EQ(keptText, previous);
		// Поток чтения временного файла
		ifstream leftover(filename + ".awh-tmp", ios::binary);
		// Выполняем проверку того, что временного файла не осталось
		ASSERT_FALSE(leftover.is_open());
	}
	// Выполняем снятие записываемого файла
	dropFile(filename);
	#endif
}
/**
 * @brief Проверка попадания правки по записанному звену в то самое свойство
 *
 * @details Снятие отменяющих записей живёт у разбора пути, и пропуск его означает, что
 * правка заводит свойство НОВОЕ вместо правки существующего: молча и правдоподобно
 *
 * @warning Сличается ЧИСЛО детей раздела, а не одно лишь значение по пути: правка,
 *          заведшая свойство новое, отдала бы по пути верное значение и прошла бы
 *          проверку, сличающую только его
 *
 */
TEST(CodecIniDocument, EditingByAnEscapedTokenReachesThatVeryProperty){
	// Объект дерева настроек, текст разбирающего
	ini::document_t document;
	// Выполняем разбор текста настроек с именами, отменяющих записей требующими
	ASSERT_TRUE(document.parse("[р]\n~ = раз\na/b = два\nобычное = три\n")) << ini::message(document.error());
	// Выполняем проверку количества детей раздела до правки
	ASSERT_EQ(document.at("/р").size(), static_cast <size_t> (3));
	// Выполняем правку свойства по записанному звену знака отмены
	ASSERT_TRUE(document.set("/р/~0", ini::value_t(string("правка")))) << ini::message(document.error());
	// Выполняем проверку того, что правка легла по записанному звену
	ASSERT_EQ(document.at("/р/~0").text(), "правка");
	/**
	 * Выполняем проверку того, что свойства НОВОГО правка не завела
	 *
	 * @note Половина эта и есть весь порок: прежде тут заводилось свойство, буквально
	 *       названное `~0`, а свойство `~` оставалось нетронутым
	 *
	 */
	ASSERT_EQ(document.at("/р").size(), static_cast <size_t> (3));
	// Выполняем правку свойства по записанному звену косой черты
	ASSERT_TRUE(document.set("/р/a~1b", ini::value_t(string("вторая")))) << ini::message(document.error());
	// Выполняем проверку того, что правка легла по записанному звену
	ASSERT_EQ(document.at("/р/a~1b").text(), "вторая");
	// Выполняем проверку того, что свойства нового и эта правка не завела
	ASSERT_EQ(document.at("/р").size(), static_cast <size_t> (3));
	// Выполняем установку пустого значения по записанному звену
	ASSERT_TRUE(document.reset("/р/~0")) << ini::message(document.error());
	// Выполняем проверку того, что пустое значение легло по записанному звену
	ASSERT_TRUE(document.at("/р/~0").text().empty());
	// Выполняем проверку того, что и здесь свойства нового не завелось
	ASSERT_EQ(document.at("/р").size(), static_cast <size_t> (3));
}

/**
 * @brief Проверка замкнутости обхода дерева на повторном объявлении свойства
 *
 * @details Повтор имени есть место, где обход мог бы РАЗОМКНУТЬСЯ молча: выдай дерево
 *          двух одноимённых потомков - и одно звено вело бы лишь к одному из них, а
 *          второе значение стало бы недостижимым ничем. Проверка закрепляет, что дерево
 *          собирает повтор ОДНИМ потомком-перечнем, а внутрь ведут числовые звенья -
 *          тем же способом, каким держится последовательность у прочих кодеков
 *
 * @note Своей грамматики звена наречию отсюда не требуется: звено остаётся ИМЕНЕМ, и
 *       записи вида `port[1]` не заводится. Мерено щупом по всем четырём видам
 *       обращения с повтором, а не выведено чтением
 *
 * @note Половина вторая закрепляет, что плоский ход и путь несут РАЗНЫЕ обещания, а не
 *       противоречат друг другу: `get()` выдаёт объявление действующее, политикой
 *       назначенное, а `at()` выдаёт все объявления перечнем, ничего не теряя. Правка,
 *       сводившая снятие с политикой, была отменена именно по этой причине
 *
 */
TEST(CodecIniDocument, RepeatedPropertyKeepsTraversalClosed){
	// Виды обращения с повторным объявлением свойства, обход сохраняющие
	const ini::duplicate_t modes[] = {
		ini::duplicate_t::FIRST, ini::duplicate_t::LAST, ini::duplicate_t::MERGE
	};
	/**
	 * Выполняем перебор всех видов обращения с повторным объявлением свойства
	 */
	for(const ini::duplicate_t mode : modes){
		// Объект дерева настроек, текст разбирающего
		ini::document_t document;
		// Настройки разбора текста настроек
		ini::document_t::settings_t settings;
		// Назначаем очередной вид обращения с повторным объявлением свойства
		settings.reader.duplicates = mode;
		// Выполняем разбор текста настроек с повторным объявлением свойства
		// Выполняем установку настроек дерева настроек
		document.settings(settings);
		// Выполняем разбор текста настроек
		ASSERT_TRUE(document.parse("[net]\nport = 80\nport = 443\n")) << ini::message(document.error());
		// Перечень имён свойств раздела
		const vector <string_view> keys = document.keys("net");
		/**
		 * Выполняем проверку того, что повтор выдан именем ОДНАЖДЫ
		 *
		 * @note Выдача имени дважды была бы ложью: потомок там один
		 *
		 */
		ASSERT_EQ(keys.size(), static_cast <size_t> (1));
		// Выполняем проверку выданного имени свойства раздела
		ASSERT_EQ(keys.front(), "port");
		// Выполняем проверку того, что звено имени ведёт к перечню
		ASSERT_TRUE(document.at("/net/port").is(ini::type_t::ARRAY));
		// Выполняем проверку количества значений перечня
		ASSERT_EQ(document.at("/net/port").size(), static_cast <size_t> (2));
		// Выполняем проверку достижимости первого объявления числовым звеном
		ASSERT_EQ(document.at("/net/port/0").text(), "80");
		// Выполняем проверку достижимости второго объявления числовым звеном
		ASSERT_EQ(document.at("/net/port/1").text(), "443");
	}
	// Объект дерева настроек, повтор отвергающего
	ini::document_t document;
	// Настройки разбора текста настроек
	ini::document_t::settings_t settings;
	// Назначаем прекращение разбора на повторном объявлении свойства
	settings.reader.duplicates = ini::duplicate_t::ERROR;
	/**
	 * Выполняем проверку отказа разбора текста настроек с повтором
	 *
	 * @note Вид этот обход не размыкает по той причине, что узлов повтора при нём не
	 *       заводится вовсе: разбор прекращается на самом повторе
	 *
	 */
	// Выполняем установку настроек дерева настроек
	document.settings(settings);
	// Выполняем разбор текста настроек
	ASSERT_FALSE(document.parse("[net]\nport = 80\nport = 443\n"));
	// Объект дерева настроек, обещания ходов разводящего
	ini::document_t plain;
	// Выполняем разбор текста настроек с повторным объявлением свойства
	ASSERT_TRUE(plain.parse("[net]\nport = 80\nport = 443\n")) << ini::message(plain.error());
	/**
	 * Выполняем проверку того, что плоский ход выдаёт объявление действующее
	 *
	 * @note Умолчание есть `LAST`, и действующим объявлением им назначено последнее
	 *
	 */
	ASSERT_EQ(plain.get("port", "net"), "443");
	/**
	 * Выполняем проверку того, что путь выдаёт все объявления перечнем
	 *
	 * @note Расхождение это НЕ есть противоречие: ходы несут разные обещания, и
	 *       владеющее значение держит запись без потерь намеренно
	 *
	 */
	ASSERT_EQ(plain.at("/net/port").size(), static_cast <size_t> (2));
}

/**
 * @brief Проверка полного обхода дерева общим перечнем звеньев и розыском
 *
 * @details Перечень звеньев вместе с розыском обязан давать ЗАМКНУТЫЙ обход: всякое
 *          выданное звено годно для розыска, и обойденных узлов ровно столько, сколько
 *          их в дереве. Замкнутость держится отменяющими записями RFC 6901
 *
 */
TEST(CodecIniDocument, EnumerationAndLookupFormAClosedTraversal){
	// Объект дерева настроек, текст разбирающего
	ini::document_t document;
	// Выполняем разбор текста настроек с разделом, повтором и трудными именами
	ASSERT_TRUE(document.parse(
		"простое = 1\n"
		"имя/с/чертой = 4\n"
		"тильда~тут = 5\n"
		"[net]\n"
		"port = 80\n"
		"port = 443\n"
	)) << ini::message(document.error());
	// Количество разысканных обходом узлов дерева настроек
	size_t walked = 0;
	/**
	 * @brief Функция обхода дерева настроек вглубь по звеньям
	 *
	 * @param self ссылка на себя для возвратного зова
	 * @param path путь к обходимому узлу дерева
	 *
	 */
	const auto walk = [&](const auto & self, const string & path) noexcept -> void {
		// Выполняем учёт разысканного узла дерева
		walked++;
		/**
		 * Выполняем перебор всех звеньев к детям узла дерева
		 */
		for(const string & key : document.keys(path)){
			// Собираем путь к очередному ребёнку узла дерева
			const string child = (path + "/" + key);
			// Выполняем проверку пригодности разысканного узла дерева
			ASSERT_TRUE(document.at(child).valid()) << child;
			// Выполняем обход разысканного узла дерева вглубь
			self(self, child);
		}
	};
	// Выполняем обход дерева настроек от корня его
	walk(walk, string());
	/**
	 * Выполняем проверку того, что обойдено ровно столько узлов, сколько их в дереве
	 *
	 * @note Счёт берётся с корнем: четыре пары корня, перечень повтора с двумя
	 *       значениями его да сам корень - восемь
	 *
	 */
	ASSERT_EQ(walked, static_cast <size_t> (8));
	// Перечень звеньев пути к детям корня дерева настроек
	const vector <string> keys = document.keys(string());
	// Выполняем проверку количества звеньев корня дерева настроек
	ASSERT_EQ(keys.size(), static_cast <size_t> (4));
	/**
	 * Выполняем проверку записи косой черты отменяющей записью
	 *
	 * @note Имя выдаётся ЗАПИСАННЫМ, а не как есть: иначе звено это разобралось бы на три
	 *
	 */
	ASSERT_EQ(keys.at(1), "имя~1с~1чертой");
	// Выполняем проверку записи знака отмены отменяющей записью
	ASSERT_EQ(keys.at(2), "тильда~0тут");
	// Выполняем проверку достижимости имени с косой чертой записанным звеном
	ASSERT_TRUE(document.at("/имя~1с~1чертой").valid());
	// Выполняем проверку недостижимости того же имени звеном сырым
	ASSERT_FALSE(document.at("/имя/с/чертой").valid());
}

/**
 * @brief Проверка того, что путь принимается только точным видом строки
 *
 * @details Застава общего перечня звеньев стоит по ТОЧНОМУ виду `string`, а не по
 *          преобразуемости, и проверка эта сторожит саму заставу, а не поведение хода:
 *          ослабь её до преобразуемости - и вызов `keys("srv")`, свойства раздела
 *          означающий, МОЛЧА стал бы означать путь
 *
 * @warning Проверка сторожит ЦЕНУ заставы наравне с её пользой: литерал уходит в ход
 *          прежний, и запись `keys("/net")` означает раздел с таким именем, а не путь, -
 *          в отличие от YAML и TOML, где литерал означает путь
 *
 */
TEST(CodecIniDocument, PathEnumerationTakesOnlyTheStringType){
	// Объект дерева настроек, текст разбирающего
	ini::document_t document;
	// Выполняем разбор текста настроек с разделом
	ASSERT_TRUE(document.parse("[net]\nhost = a\nport = 80\n")) << ini::message(document.error());
	/**
	 * Выполняем проверку того, что литерал уходит в ход ПРЕЖНИЙ
	 *
	 * @note Вид возврата и есть доказательство: у прежнего хода он `string_view`
	 *
	 */
	static_assert(std::is_same <decltype(document.keys("net")), vector <string_view>>::value, "литерал ушёл в общий ход");
	// Выполняем проверку того, что вызов без довода ушёл в ход прежний
	static_assert(std::is_same <decltype(document.keys()), vector <string_view>>::value, "вызов без довода подменён");
	// Выполняем проверку того, что вызов с двумя доводами ушёл в ход прежний
	static_assert(std::is_same <decltype(document.keys("net", "")), vector <string_view>>::value, "вызов с подразделом подменён");
	// Выполняем проверку того, что точный вид строки выбирает ход общий
	static_assert(std::is_same <decltype(document.keys(string("/net"))), vector <string>>::value, "строка не выбрала общий ход");
	// Перечень имён свойств раздела, ходом прежним выданный
	const vector <string_view> named = document.keys("net");
	// Выполняем проверку количества имён свойств раздела
	ASSERT_EQ(named.size(), static_cast <size_t> (2));
	// Выполняем проверку первого выданного имени свойства раздела
	ASSERT_EQ(named.front(), "host");
	// Перечень звеньев пути, ходом общим выданный
	const vector <string> linked = document.keys(string("/net"));
	// Выполняем проверку того, что общий ход выдал те же звенья именами
	ASSERT_EQ(linked.size(), static_cast <size_t> (2));
	// Выполняем проверку первого выданного звена пути
	ASSERT_EQ(linked.front(), "host");
	// Выполняем проверку достижимости ребёнка выданным звеном
	ASSERT_EQ(document.at("/net/" + linked.front()).text(), "a");
}

/**
 * @brief Проверка спроса наличия значения по пути
 *
 * @details Спрос по пути поставлен ПЕРЕГРУЗКОЙ рядом с прежним спросом свойства в
 *          разделе, и застава его стоит по точному виду `string`: литерал уходит в ход
 *          прежний, и смысл существующих вызовов правкою не меняется
 *
 * @note Половина последняя закрепляет замкнутость: всякое звено, перечнем выданное,
 *       спрос проходит
 *
 */
TEST(CodecIniDocument, PresenceByPath){
	// Объект дерева настроек, текст разбирающего
	ini::document_t document;
	// Выполняем разбор текста настроек с разделом и повтором
	ASSERT_TRUE(document.parse("[net]\nport = 80\nport = 443\n")) << ini::message(document.error());
	/**
	 * Выполняем проверку того, что литерал уходит в спрос ПРЕЖНИЙ
	 *
	 * @note Вид довода и есть доказательство: прежний ход спрашивает свойство в разделе,
	 *       и `has("port")` означает свойство `port` раздела без имени, а не путь `port`
	 *
	 */
	ASSERT_FALSE(document.has("port"));
	// Выполняем проверку прежнего спроса свойства в разделе именованном
	ASSERT_TRUE(document.has("port", "net"));
	// Выполняем проверку общего спроса наличия раздела по пути
	ASSERT_TRUE(document.has(string("/net")));
	// Выполняем проверку общего спроса наличия свойства по пути
	ASSERT_TRUE(document.has(string("/net/port")));
	// Выполняем проверку общего спроса наличия значения перечня по числовому звену
	ASSERT_TRUE(document.has(string("/net/port/1")));
	// Выполняем проверку отказа спроса по пути в никуда
	ASSERT_FALSE(document.has(string("/net/нет")));
	// Выполняем проверку отказа спроса по числовому звену за краем перечня
	ASSERT_FALSE(document.has(string("/net/port/2")));
	/**
	 * Выполняем проверку того, что всякое выданное звено спрос проходит
	 */
	for(const string & key : document.keys(string("/net")))
		// Выполняем проверку наличия значения по собранному пути
		ASSERT_TRUE(document.has("/net/" + key)) << key;
}

/**
 * @brief Проверка снятия значения по пути
 *
 * @details Снос по пути поставлен ПЕРЕГРУЗКОЙ рядом с прежним снятием свойства в
 *          разделе, и застава его стоит по точному виду `string`
 *
 * @note Числовое звено принимается наравне с именем: повтор имени ложится перечнем, и
 *       не прими снос номера - обход был бы замкнут для чтения и разомкнут для правки
 *
 */
TEST(CodecIniDocument, RemovalByPath){
	// Объект дерева настроек, текст разбирающего
	ini::document_t document;
	// Выполняем разбор текста настроек с разделом, повтором и трудным именем
	ASSERT_TRUE(document.parse(
		"[net]\n"
		"host = anyks\n"
		"port = 80\n"
		"port = 443\n"
		"имя/с/чертой = 4\n"
	)) << ini::message(document.error());
	// Выполняем проверку снятия свойства по пути
	ASSERT_TRUE(document.erase(string("/net/host"))) << ini::message(document.error());
	// Выполняем проверку того, что снятое свойство более недостижимо
	ASSERT_FALSE(document.has(string("/net/host")));
	// Выполняем проверку того, что соседнее свойство сносом не задето
	ASSERT_TRUE(document.has(string("/net/port")));
	/**
	 * Выполняем проверку снятия значения перечня по числовому звену
	 *
	 * @note Половина эта и есть замкнутость правки: звено выдано перечнем звеньев, и оно
	 *       же принимается сносом
	 *
	 */
	ASSERT_TRUE(document.erase(string("/net/port/0"))) << ini::message(document.error());
	// Выполняем проверку того, что у перечня осталось одно значение
	ASSERT_EQ(document.at("/net/port").text(), "443");
	/**
	 * Выполняем проверку снятия свойства по записанному звену
	 *
	 * @note Хвост пути проходит снятие отменяющих записей: возьми его сырым - и снос бил
	 *       бы мимо, молча и правдоподобно
	 *
	 */
	ASSERT_TRUE(document.erase(string("/net/имя~1с~1чертой"))) << ini::message(document.error());
	// Выполняем проверку того, что свойство с трудным именем снято
	ASSERT_FALSE(document.has(string("/net/имя~1с~1чертой")));
	// Выполняем проверку отказа снятия по пути в никуда
	ASSERT_FALSE(document.erase(string("/net/нет")));
	/**
	 * Выполняем проверку снятия всего дерева пустым путём
	 *
	 * @note Пустой путь по описанию RFC 6901 означает ВЕСЬ документ, и пустой файл
	 *       настроек INI законен вполне
	 *
	 */
	ASSERT_TRUE(document.erase(string())) << ini::message(document.error());
	// Выполняем проверку того, что дерево опустело
	ASSERT_TRUE(document.empty());
}

/**
 * @brief Проверка заведения нового свойства правкою по пути
 *
 * @details Правка по пути обязана ЗАВОДИТЬ свойство, которого в дереве ещё нет, а не
 *          одну лишь перезаписывать существующее: ход этот общий у кодеков рамки, и
 *          YAML с TOML тем же вызовом новое заводят
 *
 * @warning Здесь стоял порок: успех правки судился по ГОДНОСТИ правимого узла, а
 *          заведение отдаёт свежий узел пустым - и пустой узел негоден. Оттого правка
 *          по пути, которого в дереве нет, отвергалась ВСЕГДА, и дерево умело лишь
 *          перезаписывать. Один и тот же вызов на трёх кодеках давал разный исход, и
 *          расхождение это молчало. Судьёю ныне служит наличие ВМЕСТИЛИЩА
 *
 * @note Половина последняя закрепляет, что звенья пути, кроме последнего, обязаны быть
 *       налицо: вместилищ по дороге не заводится, ибо опечатка в пути обращалась бы в
 *       новую ветвь дерева молча
 *
 */
TEST(CodecIniDocument, SettingByPathCreatesTheMissingProperty){
	// Объект дерева настроек, текст разбирающего
	ini::document_t document;
	// Выполняем разбор текста настроек с разделом
	ASSERT_TRUE(document.parse("a = 1\n[net]\nport = 80\n")) << ini::message(document.error());
	// Выполняем проверку заведения нового свойства в корне дерева
	ASSERT_TRUE(document.set("/новое", ini::value_t(string("значение")))) << ini::message(document.error());
	// Выполняем проверку достижимости заведённого свойства
	ASSERT_EQ(document.at("/новое").text(), "значение");
	// Выполняем проверку того, что заведение прежнего свойства не задело
	ASSERT_EQ(document.at("/a").text(), "1");
	// Выполняем проверку заведения нового свойства в разделе
	ASSERT_TRUE(document.set("/net/host", ini::value_t(string("anyks")))) << ini::message(document.error());
	// Выполняем проверку достижимости заведённого свойства раздела
	ASSERT_EQ(document.at("/net/host").text(), "anyks");
	// Выполняем проверку того, что заведение соседа по разделу не задело
	ASSERT_EQ(document.at("/net/port").text(), "80");
	/**
	 * Выполняем проверку того, что успешная правка код прежнего отказа сбрасывает
	 */
	ASSERT_EQ(document.error(), ini::error_t::NONE);
	// Выполняем проверку перезаписи существующего свойства
	ASSERT_TRUE(document.set("/a", ini::value_t(string("иное")))) << ini::message(document.error());
	// Выполняем проверку того, что перезапись легла
	ASSERT_EQ(document.at("/a").text(), "иное");
	/**
	 * Выполняем проверку отказа правки по недостающему промежуточному звену
	 */
	ASSERT_FALSE(document.set("/нет/внутри", ini::value_t(string("значение"))));
	// Выполняем проверку того, что отказ дерева не задел
	ASSERT_FALSE(document.has(string("/нет")));
	/**
	 * Выполняем проверку того, что удачная правка следом код отказа сбрасывает
	 */
	ASSERT_TRUE(document.set("/a", ini::value_t(string("третье")))) << ini::message(document.error());
	// Выполняем проверку сброса кода отказа удачной правкой
	ASSERT_EQ(document.error(), ini::error_t::NONE);
}

/**
 * @brief Проверка того, что счёт детей корня копии дерева не строит
 *
 * @details Счёт вёлся снятием владеющего значения, то есть строил ПОЛНУЮ копию дерева
 *          ради одного числа. Ныне имена детей корня собираются по самому дереву
 *
 * @warning Имена собираются РАЗЛИЧНЫМИ намеренно: свойство верхнего уровня и раздел того
 *          же имени суть ОДИН ребёнок корня, а не два, - снятие сводит их вместе. Простой
 *          счёт свойств и разделов давал бы здесь два, и это единственное построение из
 *          одиннадцати, где счёты расходились
 *
 */
TEST(CodecIniDocument, SizeCountsChildrenWithoutBuildingTheTree){
	// Построения, на которых счёты могли бы разойтись
	const pair <const char *, size_t> cases[] = {
		{ "", static_cast <size_t> (0) },
		{ "a = 1\nb = 2\n", static_cast <size_t> (2) },
		{ "a = 1\n[s]\nx = 1\n", static_cast <size_t> (2) },
		{ "[s1]\nx = 1\n[s2]\ny = 2\n", static_cast <size_t> (2) },
		{ "a = 1\na = 2\n", static_cast <size_t> (1) },
		{ "[s]\n", static_cast <size_t> (1) },
		{ "[s.sub]\nx = 1\n", static_cast <size_t> (1) },
		{ "s = 1\n[s]\nx = 1\n", static_cast <size_t> (1) },
		{ "[s]\nx = 1\n[s]\ny = 2\n", static_cast <size_t> (1) }
	};
	/**
	 * Выполняем перебор всех проверяемых построений
	 */
	for(auto & one : cases){
		// Объект дерева настроек, текст разбирающего
		ini::document_t document;
		// Выполняем разбор очередного текста настроек
		ASSERT_TRUE(document.parse(one.first)) << one.first << ": " << ini::message(document.error());
		// Выполняем проверку счёта детей корня дерева настроек
		ASSERT_EQ(document.size(), one.second) << one.first;
		/**
		 * Выполняем проверку того, что счёт сходится со снятым значением
		 */
		ASSERT_EQ(document.size(), ini::value_t(document).size()) << one.first;
	}
}

/**
 * @brief Проверка оглашения всякого отказа записи в файл
 *
 * @details Отказ обязан быть ОГЛАШЁН, а не проглочен молча: потребитель, ложь без слова
 *          получивший, не узнает ни места отказа, ни рода его. Отказов у записи три -
 *          открытие временного файла, сама запись да подмена цели переименованием, - и
 *          оглашать себя обязан каждый
 *
 * @warning Поверяются ОБА хода записи - дерева и владеющего значения: пути у них
 *          порознь, и поверка, поставленная на один лишь ход, второй пропустила бы молча
 *
 * @note Прежде оглашал себя один лишь отказ открытия у дерева, а прочие молчали -
 *       и молчали у всех трёх кодеков разом, тогда как JSON, XML и CSV оглашают все.
 *       Кода FILE_NOT_WRITTEN не было вовсе, и он заведён этой правкой
 *
 * @note Пути отказов добываются не пределом размера файла, а самим устройством:
 *       каталога назначения нет вовсе - отказывает открытие; цель есть КАТАЛОГ -
 *       открытие проходит, а подмена цели переименованием отказывает
 *
 * @note Нашло пробел объединённое покрытие набора с ворошителем
 *
 */
TEST(CodecIniDocument, EveryFailedSaveIsAnnounced){
	// Собранные отчёты журнала
	vector <string> reports;
	// Разрешаем отложенный вывод: подписка кормится именно им
	awh::log::mode({awh::log::mode_t::DEFERRED});
	// Выполняем подписку на отчёты журнала
	const Subscription subscription2([& reports](const awh::log::flag_t, string_view text) noexcept -> void {
		// Выполняем добавление очередного отчёта журнала
		reports.push_back(string(text));
	});
	// Дерево, журнал собирающий получившее
	ini::document_t document;
	// Выполняем разбор текста
	ASSERT_TRUE(document.parse("a = 1\nb = 2\n")) << ini::message(document.error());
	// Владеющее значение, тот же текст несущее
	ini::value_t value;
	// Выполняем разбор текста владеющим значением
	ASSERT_TRUE(value.parse("a = 1\nb = 2\n")) << ini::message(value.error());
	/**
	 * Заводим каталог, целью записи ставимый
	 *
	 * @note Цель-каталог отказывает ПОДМЕНЕ, а не открытию: временный файл ложится
	 *       рядом с нею именем своим, и открытие его проходит
	 *
	 */
	const string folder = ::unique("./цель-записи-каталог-ini");
	/**
	 * Выполняем заведение каталога, целью записи ставимого
	 *
	 * @note Зовётся посредник переносимый, а не `::mkdir()` прямо: у MinGW под
	 *       MS Windows тот берёт один лишь путь, без прав доступа
	 *
	 */
	/**
	 * Выполняем уборку каталога, прежним прогоном оставленного
	 *
	 * @warning Уборка обязана идти ПЕРЕД заведением: заведение отвечает отказом на каталог
	 *          уже сущий, и остаток от прогона, прерванного либо порченого, красил бы
	 *          проверку в красный у сборки исправной. Зовётся снос ВМЕСТЕ С СОДЕРЖИМЫМ:
	 *          `::rmdir` берёт лишь каталог пустой, а внутри остатка может лежать и файл.
	 *          Замерено наведённой порчею 07.09.2026 - остаток валит проверку у всех трёх
	 *          кодеков. Указан разряд этот по кодекам JSON, XML и CSV
	 *
	 */
	removeDirectory(folder);
	// Заводим каталог целью записи и удостоверяемся в успехе
	ASSERT_TRUE(makeDirectory(folder));
	// Путь в каталоге несуществующем
	const string missing = "./нет-такого-каталога-ini/цель.ini";
	/**
	 * Проверяемые пути записи, отказом отвечающие
	 */
	const vector <pair <string, string>> refusals = {
		{missing, "открытие"}, {folder, "подмена"}
	};
	/**
	 * Выполняем перебор всех путей записи, отказом отвечающих
	 */
	for(auto & refusal : refusals){
		// Количество отчётов журнала до записи дерева
		size_t before = reports.size();
		// Выполняем проверку того, что запись дерева отвергнута
		ASSERT_FALSE(document.save(refusal.first)) << refusal.second;
		/**
		 * Выполняем проверку того, что отказ записи дерева оглашён
		 *
		 * @note Ровно это и молчало: запись отвечала ложью, а журнал оставался пуст
		 *
		 */
		/**
		 * @warning Сличение «БОЛЬШЕ», а не «РОВНО ОДИН»: с переходом на `sys/fs` отчёт
		 *          даёт и сам ход файловой системы, и отчётов на один отказ выходит два
		 *
		 */
		ASSERT_GT(reports.size(), before) << refusal.second;
		// Выполняем проверку того, что оглашение отказ называет
		// Розыск ведётся по ВСЕМ отчётам: с переходом на `sys/fs` отказ оглашает и
		// нижний слой, и наш отчёт уже не первый и не последний
		ASSERT_TRUE([&]() noexcept -> bool { for(const auto & line : reports) if(line.find("failed") != string::npos) return true; return false; }()) << reports.back();
		// Количество отчётов журнала до записи владеющего значения
		before = reports.size();
		// Выполняем проверку того, что запись владеющего значения отвергнута
		ASSERT_FALSE(value.save(refusal.first)) << refusal.second;
		// Выполняем проверку того, что отказ записи владеющего значения оглашён
		ASSERT_GT(reports.size(), before) << refusal.second;
		// Выполняем проверку того, что оглашение отказ называет
		// Розыск ведётся по ВСЕМ отчётам: с переходом на `sys/fs` отказ оглашает и
		// нижний слой, и наш отчёт уже не первый и не последний
		ASSERT_TRUE([&]() noexcept -> bool { for(const auto & line : reports) if(line.find("failed") != string::npos) return true; return false; }()) << reports.back();
	}
	/**
	 * Выполняем проверку того, что временного файла за отказами не осталось
	 *
	 * @note Половина эта стережёт уборку: временный файл, отказом брошенный, копился
	 *       бы рядом с целью при всякой неудаче
	 *
	 */
	{
		// Поток чтения временного файла
		ifstream leftover(folder + ".awh-tmp", ios::binary);
		// Выполняем проверку того, что временного файла не осталось
		ASSERT_FALSE(leftover.is_open());
	}
	// Выполняем снос каталога, целью записи ставимого
	removeDirectory(folder);
}

/**
 * @brief Проверка того, что отказ разбора доходит до журнала
 *
 * @details Дерево, journal при построении не получавшее, всё равно обязано огласить
 *          отказ: с 13.09.2026 журнал есть пространство ходов статических, и брать его
 *          дереву неоткуда и незачем - он просто есть
 *
 * @warning Поверяется ПРИХОД отчёта, а не то, что вызов не упал: проверка «разобрали и
 *          не упало» оглашения не проверяет вовсе - снятие вывода её не роняло бы.
 *          Здесь же отчёт обязан ПРИЙТИ и обязан отказ НАЗЫВАТЬ
 *
 * @note Прежде проверка звалась `LoggerSetAfterBuildingIsUsed` и мерила ход
 *       `setLogger()`. Хода того больше нет, и имя лгало о предмете: измеряемое
 *       осталось верным, а название - нет
 *
 */
TEST(CodecIniDocument, TheRefusalOfTheParsingReachesTheLog){
	// Собранные отчёты журнала
	vector <string> reports;
	// Разрешаем отложенный вывод: подписка кормится именно им
	awh::log::mode({awh::log::mode_t::DEFERRED});
	// Выполняем подписку на отчёты журнала
	const Subscription subscription3([& reports](const awh::log::flag_t, string_view text) noexcept -> void {
		// Выполняем добавление очередного отчёта журнала
		reports.push_back(string(text));
	});
	// Объект дерева настроек, заведомо негодный текст разбирающий
	ini::document_t broken;
	// Выполняем проверку того, что журнал пуст до всякой работы
	ASSERT_TRUE(reports.empty());
	// Выполняем разбор заведомо негодного текста
	ASSERT_FALSE(broken.parse("[раздел\nключ = 1\n"));
	/**
	 * Выполняем проверку того, что отчёт об отказе ПРИШЁЛ в поставленный журнал
	 *
	 * @note Ровно это и есть предмет проверки: без оглашения отчёт ушёл бы в никуда,
	 *       а разбор всё так же отвечал бы ложью
	 *
	 */
	ASSERT_FALSE(reports.empty());
	// Выполняем проверку того, что отчёт отказ называет
	// Розыск ведётся по ВСЕМ отчётам: с переходом на `sys/fs` отказ оглашает и
	// нижний слой, и наш отчёт уже не первый и не последний
	ASSERT_TRUE([&]() noexcept -> bool { for(const auto & line : reports) if(line.find("failed") != string::npos) return true; return false; }()) << reports.back();
	// Выполняем проверку того, что отказ назван кодом своим
	ASSERT_NE(broken.error(), ini::error_t::NONE);
}

/**
 * @brief Проверка отказа звена пути с номером, за разрядность вышедшим
 *
 * @details Звено числовое разбирается номером значения перечня, и разбор тот обязан
 *          ОТВЕРГАТЬ запись, в разрядность не вмещающуюся, а не падать на ней
 *
 * @warning Прежде номер брался `std::stoull`, а тот при переполнении КИДАЕТ
 *          `std::out_of_range`. Ходы правки объявлены `noexcept`, и исключение сносило
 *          ПРИЛОЖЕНИЕ ЦЕЛИКОМ - щуп по такому пути падал с кодом 134. Путь этот
 *          приходит от ПОТРЕБИТЕЛЯ, а не из разбора текста: поверка звена дозволяет
 *          одни цифры, но длины им не назначает вовсе, и повалить работу мог всякий,
 *          кто строит путь из чужой строки
 *
 * @note Нашло это объединённое покрытие набора с ворошителем: заход лежал непокрытым,
 *       а щуп, по нему пущенный, уронил приложение
 *
 */
TEST(CodecIniDocument, HugeIndexInThePathIsRefusedNotFatal){
	// Объект дерева настроек, текст разбирающего
	ini::document_t document;
	// Выполняем разбор текста с перечнем одноимённых объявлений
	ASSERT_TRUE(document.parse("[раздел]\nключ = 1\nключ = 2\n")) << ini::message(document.error());
	// Записанный текст дерева до всякой правки
	const string before = document.dump();
	/**
	 * Проверяемые звенья с номерами, за разрядность вышедшими
	 */
	const vector <string> huge = {
		"/раздел/ключ/99999999999999999999999999",
		"/раздел/ключ/18446744073709551616",
		"/раздел/ключ/999999999999999999999999999999999999999999"
	};
	/**
	 * Выполняем перебор всех звеньев с номерами непомерными
	 */
	for(auto & path : huge){
		/**
		 * Выполняем проверку того, что снятие по такому пути ОТВЕРГНУТО
		 *
		 * @note Ровно здесь и падало: до отказа дело не доходило вовсе
		 *
		 */
		ASSERT_FALSE(document.prune(path)) << path;
		// Выполняем проверку того, что перенос по такому пути отвергнут
		ASSERT_FALSE(document.graft(path, ini::value_t(string("x")))) << path;
		// Выполняем проверку того, что извлечение по такому пути отвергнуто
		ASSERT_FALSE(document.at(path).valid()) << path;
	}
	/**
	 * Выполняем проверку того, что дерево отказами не тронуто
	 *
	 * @note Половина эта стережёт целость: правка, до отказа успевшая тронуть дерево,
	 *       оставила бы его урезанным
	 *
	 */
	ASSERT_EQ(document.dump(), before);
	/**
	 * Выполняем проверку того, что номер годный отказом не задет
	 *
	 * @note Половина эта стережёт ширину отказа: разбор, всякий номер отвергающий,
	 *       прошёл бы перебор выше целиком
	 *
	 */
	ASSERT_TRUE(document.at("/раздел/ключ/0").valid());
}

/**
 * @brief Проверка отказа звена пути с негодной отменяющей записью
 *
 * @details Записей отменяющих у пути ровно две - `~0` знаком отмены да `~1` косой
 *          чертою, - и всякая иная отвергается, а не берётся дословно: имя `~x`,
 *          принятое как есть, стало бы ВТОРЫМ написанием того же места, и обход
 *          перестал бы быть замкнутым
 *
 * @warning Отвергать обязаны ВСЕ ходы разом - извлечение, обрезка и перенос: путь
 *          разбирают они порознь, своим снятием каждый, и поверка, на один лишь ход
 *          поставленная, прочие пропустила бы молча. У кодека TOML это подтвердилось
 *          порчею: отказ, у дерева снятый, поверки через `at()` не валил вовсе
 *
 * @note Пробел открыло объединённое покрытие набора с ворошителем: успешные записи
 *       `~0` и `~1` проверены были обе, а отказы снятия - тильда висячая да запись
 *       неопознанная - не задеты ни разу
 *
 */
/**
 * @brief Проверка того, что отказ записи по негодной кодировке причину называет
 *
 */
TEST(CodecIniDocument, RefusalOfTheMalformedContentNamesItsCauseAtTheWriting) {
	/**
	 * @note Застава негодной кодировки стояла на пути ПРАВКИ и снята 08.09.2026 вместе с
	 *       заведением правила `malformed_t`: дерево отвергает лишь то, чего не сделает
	 *       записываемым ни одна настройка, а негодная последовательность записываема при
	 *       `REPLACE` и `PASS`. Отказ тем самым переехал с правки на запись, и проверка
	 *       эта сторожит, чтобы он там не ОНЕМЕЛ: отказ без кода есть беда тяжелее самого
	 *       отказа - потребитель, спросивший причину, получил бы `NONE` при отказе
	 *
	 */
	ini::document_t document;
	// Выполняем разбор текста настроек
	ASSERT_TRUE(document.parse("[s]\nk = v\n"));
	// Выполняем правку значения негодным содержимым
	ASSERT_TRUE(document.set("k", string("bad\xC3\x28ok"), "s"));
	// Выполняем проверку того, что правка кода отказа не поставила
	ASSERT_EQ(document.error(), ini::error_t::NONE) << ini::message(document.error());
	// Настройки записи, негодную последовательность отвергающие
	ini::writer_t::settings_t settings;
	// Назначаем отказ на негодную последовательность
	settings.malformed = ini::malformed_t::REFUSE;
	// Настройки записи текста документа
	ini::document_t::settings_t dialect;
	// Устанавливаем собранные настройки записи текста документа
	dialect.writer = settings;
	// Выполняем установку настроек записи документа
	document.settings(dialect);
	// Выполняем проверку того, что запись отвергнута пустотою
	ASSERT_TRUE(document.dump().empty());
	// Выполняем проверку того, что отказ записи причину назвал
	ASSERT_EQ(document.error(), ini::error_t::INVALID_ENCODING) << ini::message(document.error());
	/**
	 * Выполняем проверку того, что умолчание то же содержимое записывает
	 *
	 * @note Половина эта сторожит заслон с другой стороны: отвергни он при всяком правиле -
	 *       и настройка перестала бы значить что-либо
	 *
	 */
	// Возвращаем настройки записи, установленные по умолчанию
	dialect.writer = ini::writer_t::settings_t();
	// Выполняем установку настроек записи документа
	document.settings(dialect);
	// Выполняем проверку того, что запись не пуста
	ASSERT_FALSE(document.dump().empty());
	// Выполняем проверку того, что запись умолчанием кода отказа не поставила
	ASSERT_EQ(document.error(), ini::error_t::NONE) << ini::message(document.error());
}

TEST(CodecIniDocument, MalformedEscapeInThePathIsRefused){
	// Объект дерева настроек, текст разбирающего
	ini::document_t document;
	// Выполняем разбор текста настроек с именами, отменяющих записей требующими
	/**
	 * Выполняем разбор текста настроек с именами, отменяющих записей требующими
	 *
	 * @warning Имя `а~x` здесь ОБЯЗАТЕЛЬНО: без него отказ снятия ничем себя не выдаёт -
	 *          путь `/раздел/а~x`, дословно взятый, ведёт в никуда так же, как и
	 *          отвергнутый, и порча снятия проверки не валит вовсе. С этим же именем
	 *          дословный путь НАХОДИТ свойство, и разница становится видна. Замерено
	 *          порчею: без имени порча значения давала 0 отказов, с ним - 3
	 *
	 */
	ASSERT_TRUE(document.parse("[раздел]\nа~x = 1\n~ = 2\nа = 3\n")) << ini::message(document.error());
	// Записанный текст дерева до всяких отказов
	const string before = document.dump();
	/**
	 * Проверяемые негодные звенья пути
	 */
	const vector <string> broken = {
		"/раздел/а~", "/раздел/~", "/раздел/а~x", "/раздел/~9", "/раздел~/а", "/раздел/а~b~"
	};
	/**
	 * Выполняем перебор всех негодных звеньев пути
	 */
	for(auto & path : broken){
		// Выполняем проверку того, что извлечение по негодному звену отвергнуто
		ASSERT_FALSE(document.at(path).valid()) << path;
		// Выполняем проверку того, что обрезка по негодному звену отвергнута
		ASSERT_FALSE(document.prune(path)) << path;
		// Выполняем проверку того, что отказ обрезки причину называет
		ASSERT_EQ(document.error(), ini::error_t::INVALID_KEY) << path;
		// Выполняем проверку того, что перенос по негодному звену отвергнут
		ASSERT_FALSE(document.graft(path, ini::value_t(string("x")))) << path;
		// Выполняем проверку того, что отказ переноса причину называет
		ASSERT_EQ(document.error(), ini::error_t::INVALID_KEY) << path;
	}
	/**
	 * Выполняем проверку того, что дерево отказами не тронуто
	 *
	 * @note Половина эта стережёт целость: обрезка, до отказа успевшая снять свойство,
	 *       оставила бы дерево урезанным
	 *
	 */
	ASSERT_EQ(document.dump(), before);
	/**
	 * Выполняем проверку того, что годные записи отказом не задеты
	 *
	 * @note Половина эта стережёт ширину отказа: поверка, тильду отвергающая без
	 *       разбора, прошла бы перебор выше целиком
	 *
	 */
	ASSERT_TRUE(document.at("/раздел/~0").valid());
	// Владеющее значение, тот же текст разбирающее
	ini::value_t value;
	// Выполняем разбор текста настроек владеющим значением
	ASSERT_TRUE(value.parse("[раздел]\nа~x = 1\n~ = 2\nа = 3\n")) << ini::message(value.error());
	/**
	 * Выполняем перебор всех негодных звеньев пути у владеющего значения
	 *
	 * @warning Ход у значения СВОЙ, кодом с ходом дерева общего не имеющий
	 *
	 */
	for(auto & path : broken)
		// Выполняем проверку того, что розыск владеющего значения отвергнут
		ASSERT_FALSE(value.at(path).valid()) << path;
	// Выполняем проверку того, что годная запись отказом не задета и здесь
	ASSERT_TRUE(value.at("/раздел/~0").valid());
	/**
	 * Выполняем проверку замкнутости обхода на имени, тильду несущем
	 *
	 * @details Имя `а~x` выдаётся обходом ЗАПИСАННЫМ - `а~0x`, - и путь тот к нему и
	 *          ведёт, а путь дословный отвергается. Тем обход и замкнут: у места одно
	 *          написание, а не два
	 *
	 */
	ASSERT_TRUE(document.at("/раздел/а~0x").valid());
	ASSERT_TRUE(value.at("/раздел/а~0x").valid());
	// Выполняем проверку того, что обход выдаёт имя записанным, а не дословным
	{
		// Перечень звеньев пути к детям раздела
		const vector <string> names = document.keys(string("/раздел"));
		// Выполняем проверку того, что дословного имени обход не выдаёт
		ASSERT_EQ(::std::find(names.begin(), names.end(), "а~x"), names.end());
		// Выполняем проверку того, что записанное имя обход выдаёт
		ASSERT_NE(::std::find(names.begin(), names.end(), "а~0x"), names.end());
	}
}

/**
 * @brief Проверка постановки значения перечня по номеру звена
 *
 * @details Свойство, объявленное в разделе дважды, есть перечень одноимённых
 *          объявлений, и звеном пути к его значениям служит НОМЕР. Постановка по
 *          номеру годному правит именно то значение, а по номеру за краем отвергается
 *
 * @warning Половины эти неразделимы: поверка, одну лишь годную постановку берущая,
 *          прошла бы и с заставою края снесённой, а поверка одного отказа - с
 *          постановкой, отвергающей всякий номер
 *
 * @note Пробел открыло объединённое покрытие набора с ворошителем: ни постановка по
 *       номеру, ни отказ её по краю не были задеты ни разу
 *
 */
TEST(CodecIniDocument, SetsByArrayIndexWithinBounds){
	// Объект дерева настроек, текст разбирающего
	ini::document_t document;
	// Выполняем разбор текста настроек с перечнем одноимённых объявлений
	ASSERT_TRUE(document.parse("[раздел]\nключ = 1\nключ = 2\n")) << ini::message(document.error());
	// Выполняем проверку количества значений перечня
	ASSERT_EQ(document.keys(string("/раздел/ключ")).size(), static_cast <size_t> (2));
	// Выполняем постановку значения перечня по номеру годному
	ASSERT_TRUE(document.graft("/раздел/ключ/0", ini::value_t(string("новое")))) << ini::message(document.error());
	/**
	 * Выполняем проверку того, что правлено именно ТО значение перечня
	 *
	 * @note Половина эта отделяет правку по номеру от правки по имени: постановка,
	 *       номер за имя принявшая, завела бы третье объявление либо затёрла оба
	 *
	 */
	ASSERT_EQ(document.dump(), "[раздел]\nключ = новое\nключ = 2\n");
	// Записанный текст дерева до отказов
	const string before = document.dump();
	/**
	 * Выполняем перебор всех номеров, за край перечня выходящих
	 */
	for(auto & path : {"/раздел/ключ/2", "/раздел/ключ/5", "/раздел/ключ/100"}){
		// Выполняем проверку того, что постановка по номеру за краем отвергнута
		ASSERT_FALSE(document.graft(path, ini::value_t(string("х")))) << path;
		// Выполняем проверку того, что отказ причину называет
		ASSERT_EQ(document.error(), ini::error_t::INVALID_KEY) << path;
	}
	// Выполняем проверку того, что дерево отказами не тронуто
	ASSERT_EQ(document.dump(), before);
}

/**
 * @brief Проверка предела глубины обращений, настройкою заданного
 *
 * @details Значение свойства вправе ссылаться на другое свойство, а то на третье - и
 * цепь эта ограничена настройкою. Обездвиживание настройки умолчанием набора не роняло
 * вовсе: цепи глубиной свыше умолчания набор не подавал, а иного предела не ставил никто,
 * и подмена настройки числом 32 проходила незамеченной
 *
 * @note Образцы подобраны РАЗЛИЧАЮЩИЕ: одна и та же цепь под тремя пределами даёт три
 *       разных итога, и предел, к числу прибитый намертво, ловится любым из них
 *
 */
TEST(CodecIniDocument, ReferenceDepthLimitIsObeyed) {
	/**
	 * @brief Сборка цепи обращений заданной глубины
	 *
	 * @param depth глубина собираемой цепи обращений
	 * @return      собранный текст настроек
	 *
	 */
	const auto chain = [](const uint32_t depth) noexcept -> string {
		// Собираемый текст настроек
		string result = "[s]\na0 = дно\n";
		/**
		 * Выполняем перебор звеньев собираемой цепи
		 */
		for(uint32_t i = 1; i <= depth; i++)
			// Выполняем добавление очередного звена цепи обращений
			result.append("a" + std::to_string(i) + " = %(a" + std::to_string(i - 1) + ")s\n");
		// Выводим собранный текст настроек
		return result;
	};
	/**
	 * Проверяемые пределы вместе с глубиной цепи и ожидаемым итогом разбора
	 */
	const vector <tuple <uint32_t, uint32_t, bool>> samples = {
		/**
		 * Предел, цепи РОВНО по мерке
		 *
		 * @note Мерка эта в таблице и отсутствовала, оттого смещение предела на единицу
		 *       жило незамеченным: цепь из трёх обращений требовала предела четыре, а
		 *       поле зовётся «наибольшей глубиной вложенности обращений». Границу берёт
		 *       ровно этот заход, и без него соседние двa лишь охватывают её с боков
		 *
		 */
		{3,  3, true},
		// Предел, на единицу цепи не достающий
		{2,  3, false},
		// Предел, цепи из одного обращения ровно достаточный
		{1,  1, true},
		// Предел, цепи из одного обращения не достающий
		{0,  1, false},
		// Предел, цепи достаточный
		{4,  3, true},
		// Тот же предел на цепи, ему не по мерке
		{4,  5, false},
		// Предел умолчальный
		{32, 5, true}
	};
	/**
	 * Выполняем перебор всех проверяемых пределов
	 */
	for(const auto & item : samples){
		// Настройки дерева настроек
		ini::document_t::settings_t settings;
		// Устанавливаем вид записи обращения к значению
		settings.references = ini::reference_t::PYTHON;
		// Устанавливаем предел глубины обращений
		settings.maxReferenceDepth = std::get <0> (item);
		// Собираемое дерево настроек
		ini::document_t document(settings);
		// Собранный текст настроек проверяемой глубины
		const string source = chain(std::get <1> (item));
		// Выполняем проверку итога разбора текста настроек
		ASSERT_EQ(document.parse(source), std::get <2> (item))
			<< "предел " << std::get <0> (item) << " глубина " << std::get <1> (item);
		/**
		 * Если разбор текста настроек удался
		 */
		if(std::get <2> (item))
			// Выполняем проверку разрешённого обращения последнего звена цепи
			ASSERT_EQ(document.get("a" + std::to_string(std::get <1> (item)), "s"), "дно")
				<< "предел " << std::get <0> (item);
		/**
		 * Если разбор текста настроек отвергнут
		 */
		else
			// Выполняем проверку выданного кода отказа разбора
			ASSERT_EQ(document.error(), ini::error_t::REFERENCE_DEPTH)
				<< "предел " << std::get <0> (item);
	}
}

/**
 * @brief Проверка передачи знака-разделителя и признака глобальных свойств
 *
 * @details Знак, разделяющий имя раздела от имени подраздела, и признак свойств, до
 * первого раздела стоящих, берутся настройками чтения, а служат ОБОИМ путям - и разбору
 * текста, и правке дерева с записью его. Замер обездвиживания по исходникам нашёл дерево
 * не задетым: настройки эти проверены у чтения и у записи порознь, а путь через дерево не
 * ходил ни разу
 *
 * @note Знак-разделитель сличается ОБЕИМИ сторонами: имя раздела, знак этот несущее,
 *       отвергается, а имя с иным знаком препинания - принимается. Одной стороны мало:
 *       запрет, к точке прибитый намертво, прошёл бы её незамеченным
 *
 */
TEST(CodecIniDocument, DelimiterAndGlobalReachTheTreeWork) {
	/**
	 * Выполняем проверку знака-разделителя имени подраздела
	 */
	{
		/**
		 * Проверяемые знаки-разделители вместе со знаком, разделителем НЕ являющимся
		 */
		const vector <pair <char, char>> samples = {
			// Разделитель точкою, двоеточие дозволено
			{'.', ':'},
			// Разделитель двоеточием, точка дозволена
			{':', '.'}
		};
		/**
		 * Выполняем перебор всех проверяемых знаков-разделителей
		 */
		for(const auto & item : samples){
			// Настройки дерева настроек
			ini::document_t::settings_t settings;
			// Устанавливаем знак-разделитель имени подраздела
			settings.reader.delimiter = item.first;
			// Устанавливаем построение имени подраздела знаком-разделителем
			settings.reader.subsections = ini::subsection_t::DELIMITED;
			// Собираемое дерево настроек
			ini::document_t document(settings);
			// Выполняем разбор текста настроек
			ASSERT_TRUE(document.parse("[раздел]\na = 1\n")) << ini::message(document.error());
			// Выполняем проверку отказа правки именем раздела со знаком-разделителем
			ASSERT_FALSE(document.set("b", "2", string("раз") + item.first + "дел")) << item.first;
			// Выполняем проверку выданного кода отказа правки
			ASSERT_EQ(document.error(), ini::error_t::INVALID_SECTION) << item.first;
			// Выполняем проверку принятия имени раздела со знаком, разделителем не являющимся
			ASSERT_TRUE(document.set("c", "3", string("раз") + item.second + "дел"))
				<< item.second << ": " << ini::message(document.error());
		}
	}
	/**
	 * Выполняем проверку признака свойств, до первого раздела стоящих
	 */
	{
		/**
		 * Выполняем проверку записи глобального свойства при дозволении их
		 */
		{
			// Настройки дерева настроек
			ini::document_t::settings_t settings;
			// Устанавливаем дозволение свойств, до первого раздела стоящих
			settings.reader.global = true;
			// Собираемое дерево настроек
			ini::document_t document(settings);
			// Выполняем разбор текста настроек
			ASSERT_TRUE(document.parse("[s]\nb = 2\n")) << ini::message(document.error());
			// Выполняем постановку свойства вне разделов
			ASSERT_TRUE(document.set("a", "1", "")) << ini::message(document.error());
			// Выполняем проверку собранной перезаписи дерева настроек
			ASSERT_EQ(document.dump(), "a = 1\n[s]\nb = 2\n") << document.dump();
		}
		/**
		 * Выполняем проверку отказа ПРАВКИ глобальным свойством при запрете их
		 *
		 * @details Отказ приходит правкою, а не записью: записать такое свойство нечем, и
		 *          дерево, его принявшее, обращалось бы в незаписываемое целиком - выдача
		 *          текста отвечала пустотою, а прежнее содержимое уходило вместе с нею.
		 *          Правка же отвечала успехом, и потребитель узнавал о потере при записи
		 *
		 * @note Закрепляется и СОХРАННОСТЬ дерева: отвергнутая правка обязана оставить
		 *       прежнее содержимое нетронутым и записываемым
		 *
		 */
		{
			// Настройки дерева настроек
			ini::document_t::settings_t settings;
			// Устанавливаем запрет свойств, до первого раздела стоящих
			settings.reader.global = false;
			// Собираемое дерево настроек
			ini::document_t document(settings);
			// Выполняем разбор текста настроек
			ASSERT_TRUE(document.parse("[s]\nb = 2\n")) << ini::message(document.error());
			// Выполняем проверку отказа постановки свойства вне разделов
			ASSERT_FALSE(document.set("a", "1", ""));
			// Выполняем проверку выданного кода отказа правки
			ASSERT_EQ(document.error(), ini::error_t::KEY_OUTSIDE_SECTION);
			// Выполняем проверку того, что дерево отказом не тронуто и записывается
			ASSERT_EQ(document.dump(), "[s]\nb = 2\n") << document.dump();
		}
	}
}

/**
 * @brief Проверка знаков разделителя, правкой дерева признаваемых запретными
 *
 * @details Знак, разделяющий имя свойства от значения, запретен внутри самого имени:
 * читающий разрезал бы пару по нему и прочёл половину именем. Набор знаков этих задаётся
 * настройкою, и правка дерева обязана держаться её, а не знака равенства прибитого. Замер
 * обездвиживания по исходникам нашёл путь этот не задетым
 *
 * @note Наречия перебираются ОБОИМИ ладами: знак, разделителем назначенный, имя отвергает,
 *       а знак, разделителем не являющийся, - дозволен. Проверка тем и отделяет настройку
 *       от запрета, к знаку прибитого намертво
 *
 */
TEST(CodecIniDocument, SeparatorSetReachesTheEditing) {
	/**
	 * Проверяемые наборы разделителей вместе с текстом наречия их
	 */
	const vector <tuple <ini::separator_t, string, string, string>> samples = {
		// Разделителем служит знак равенства
		{ini::separator_t::EQUALS, "[s]\na = 1\n", "и=мя", "и:мя"},
		// Разделителем служит двоеточие
		{ini::separator_t::COLON,  "[s]\na : 1\n", "и:мя", "и=мя"}
	};
	/**
	 * Выполняем перебор всех проверяемых наборов разделителей
	 */
	for(const auto & item : samples){
		// Настройки дерева настроек
		ini::document_t::settings_t settings;
		// Устанавливаем признаваемые знаки разделителя имени и значения
		settings.reader.separators = std::get <0> (item);
		// Собираемое дерево настроек
		ini::document_t document(settings);
		// Выполняем разбор текста настроек наречия
		ASSERT_TRUE(document.parse(std::get <1> (item)))
			<< std::get <1> (item) << ": " << ini::message(document.error());
		// Выполняем проверку отказа правки именем, разделитель несущим
		ASSERT_FALSE(document.set(std::get <2> (item), "1", "s")) << std::get <2> (item);
		// Выполняем проверку выданного кода отказа правки
		ASSERT_EQ(document.error(), ini::error_t::INVALID_KEY) << std::get <2> (item);
		// Выполняем проверку принятия имени со знаком, разделителем не являющимся
		ASSERT_TRUE(document.set(std::get <3> (item), "2", "s"))
			<< std::get <3> (item) << ": " << ini::message(document.error());
	}
}

/**
 * @brief Проверка передачи признака обвязки значения от дерева к записи
 *
 * @details Признак отбрасывания пробельной обвязки читающим служит записи защитою: зная,
 * что читающий обвязку отбросит, запись обязана её оградить - кавычками либо управляющей
 * последовательностью, - а не зная, вправе писать значение как есть. Замер обездвиживания
 * по исходникам нашёл передачу этого признака через дерево не задетой
 *
 * @note Расхождение видно лишь при читающем, кавычек не снимающем и последовательностей не
 *       признающем: оградить обвязку тогда нечем, и защита оборачивается ОТКАЗОМ записи,
 *       тогда как без защиты то же значение уходит в текст дословно
 *
 */
TEST(CodecIniDocument, TrimFlagReachesTheWriter) {
	/**
	 * Выполняем проверку записи значения с пробельной обвязкой при отбрасывании её
	 */
	{
		// Настройки дерева настроек
		ini::document_t::settings_t settings;
		// Устанавливаем отбрасывание пробельной обвязки значения читающим
		settings.reader.trim = true;
		// Устанавливаем удержание кавычек частью значения
		settings.reader.quotes = ini::quote_t::KEEP;
		// Снимаем признание управляющих последовательностей
		settings.reader.escapes = false;
		// Собираемое дерево настроек
		ini::document_t document(settings);
		// Выполняем разбор текста настроек
		ASSERT_TRUE(document.parse("[s]\na = 1\n")) << ini::message(document.error());
		// Выполняем постановку значения с пробелом на конце
		ASSERT_TRUE(document.set("b", "пробелы ", "s")) << ini::message(document.error());
		/**
		 * Выполняем проверку того, что запись такого дерева отвергнута
		 *
		 * @note Отказ верен: обвязку читающий отбросит, оградить её нечем - молчаливая
		 *       запись потеряла бы пробел
		 *
		 */
		ASSERT_TRUE(document.dump().empty()) << document.dump();
	}
	/**
	 * Выполняем проверку записи того же значения при сохранении обвязки читающим
	 */
	{
		// Настройки дерева настроек
		ini::document_t::settings_t settings;
		// Снимаем отбрасывание пробельной обвязки значения читающим
		settings.reader.trim = false;
		// Устанавливаем удержание кавычек частью значения
		settings.reader.quotes = ini::quote_t::KEEP;
		// Снимаем признание управляющих последовательностей
		settings.reader.escapes = false;
		// Собираемое дерево настроек
		ini::document_t document(settings);
		// Выполняем разбор текста настроек
		ASSERT_TRUE(document.parse("[s]\na = 1\n")) << ini::message(document.error());
		// Выполняем постановку значения с пробелом на конце
		ASSERT_TRUE(document.set("b", "пробелы ", "s")) << ini::message(document.error());
		// Выполняем проверку того, что значение ушло в текст дословно
		ASSERT_EQ(document.dump(), "[s]\na = 1\nb = пробелы \n") << document.dump();
	}
}

/**
 * @brief Проверка извлечения числа видами ЯЗЫКА
 *
 * @details Виды языка и виды разрядные равными не являются: у macOS `int64_t` есть
 *          `long long`, а у Linux - `long`. Перечень порождений одними разрядными
 *          видами негоден на ОБЕИХ системах, только по-разному, и потребитель,
 *          извлекающий число видом `long` либо `size_t`, оставался ни с чем
 *
 * @note Проверка эта - зеркало проверки записи: там та же болезнь была починена
 *       перечнем видов языка, а слой извлечения остался при разрядных
 *
 * @warning Отказ здесь бывает ДВУХ видов, и оба сборкою: у обобщённого приёма -
 *          отсутствие порождения, у необобщённого - отсутствие подходящего приёма
 *          вовсе. Ни один из них проверкою на исполнении не ловится
 *
 */
TEST(CodecIniDocument, LanguageKindsExtractTheNumber){
	// Выполняем создание объекта документа
	ini::document_t document;
	// Выполняем разбор текста настроек
	ASSERT_TRUE(document.parse("[server]\nport = 8080\n")) << static_cast <uint32_t> (document.error());
	// Извлекаемое число видом языка со знаком
	long wide = 0;
	// Выполняем проверку извлечения числа видом языка со знаком
	ASSERT_TRUE(document.value(wide, "port", "server"));
	// Выполняем проверку извлечённого числа
	ASSERT_EQ(wide, 8080);
	// Извлекаемое число видом размера
	size_t size = 0;
	// Выполняем проверку извлечения числа видом размера
	ASSERT_TRUE(document.value(size, "port", "server"));
	// Выполняем проверку извлечённого числа
	ASSERT_EQ(size, static_cast <size_t> (8080));
	// Извлекаемое число видом языка широчайшим
	long long widest = 0;
	// Выполняем проверку извлечения числа видом языка широчайшим
	ASSERT_TRUE(document.value(widest, "port", "server"));
	// Выполняем проверку извлечённого числа
	ASSERT_EQ(widest, 8080);
	// Извлекаемое число видом языка без знака
	unsigned long unsigned_ = 0;
	// Выполняем проверку извлечения числа видом языка без знака
	ASSERT_TRUE(document.value(unsigned_, "port", "server"));
	// Выполняем проверку извлечённого числа
	ASSERT_EQ(unsigned_, 8080UL);
}

/**
 * @brief Проверка отказа разбора числа видом ЯЗЫКА
 *
 * @details Отказ разбора у видов языка идёт своею дорогою: разбор ведётся видом
 *          разрядным, и отказ его надлежит выдать наружу, а не подменить нулём
 *
 * @note Проверка держит и то, что приёмник при отказе НЕ ЗАТИРАЕТСЯ: перенос
 *       разобранного идёт лишь при успехе, и прежнее содержимое приёмника отказ
 *       оставляет нетронутым
 *
 */
TEST(CodecIniDocument, LanguageKindsRefuseTheNonNumber){
	// Выполняем создание объекта документа
	ini::document_t document;
	// Выполняем разбор текста настроек
	ASSERT_TRUE(document.parse("[server]\nhost = локальный\n")) << static_cast <uint32_t> (document.error());
	// Приёмник с прежним содержимым
	long wide = 1250;
	// Выполняем проверку отказа разбора числа видом языка со знаком
	ASSERT_FALSE(document.value(wide, "host", "server"));
	// Выполняем проверку сохранности прежнего содержимого приёмника
	ASSERT_EQ(wide, 1250);
	// Приёмник вида размера с прежним содержимым
	size_t size = 77;
	// Выполняем проверку отказа разбора числа видом размера
	ASSERT_FALSE(document.value(size, "host", "server"));
	// Выполняем проверку сохранности прежнего содержимого приёмника
	ASSERT_EQ(size, static_cast <size_t> (77));
}

/**
 * @brief Проверка снятия пробельной обвязки при разборе числа
 *
 * @details Разбор числа снимает пробелы с ОБЕИХ сторон значения. Обвязка ведущая
 *          снимается и у значения голого, а хвостовая до разбора числа доходит лишь у
 *          значения в кавычках: у голого её снимает читающий прежде
 *
 * @note Место это было слепо для карты общего набора: приём `trim` одноимён приёмам
 *       иных кодеков, и записи покрытия его уходили к соседу. Найдено картою СТЕНДА,
 *       где соседей по имени нет
 *
 */
TEST(CodecIniDocument, NumberParsingTrimsBothSides) {
	// Выполняем создание объекта документа
	ini::document_t document;
	// Выполняем разбор текста настроек
	ASSERT_TRUE(document.parse("[s]\nголое = 42   \nв_кавычках = \"  7  \"\n"))
	 << static_cast <uint32_t> (document.error());
	// Разбираемое число значения голого
	int64_t bare = 0;
	// Выполняем проверку разбора числа значения голого
	ASSERT_TRUE(document.value(bare, "голое", "s"));
	// Выполняем проверку разобранного числа
	ASSERT_EQ(bare, 42);
	// Разбираемое число значения в кавычках
	int64_t quoted = 0;
	// Выполняем проверку разбора числа значения в кавычках
	ASSERT_TRUE(document.value(quoted, "в_кавычках", "s"));
	// Выполняем проверку разобранного числа
	ASSERT_EQ(quoted, 7);
}

/**
 * @brief Проверка отказа чтения по пути, на каталог указывающему
 *
 * @details Каталог ОТКРЫВАЕТСЯ успешно, а читается признаками конца и отказа - теми же,
 *          какими отзывается файл пустой. Без распознавания чтение отвечало УСПЕХОМ и
 *          отдавало документ без записей: потребитель, каталог подавший по ошибке,
 *          получал «загружено» и пустоту
 *
 * @note Замерено 07.09.2026 подачею пути `/tmp`: YAML, TOML и INI отвечали признаком
 *       успеха при коде отказа НУЛЕВОМ, тогда как JSON, XML и CSV отвергали
 *
 * @warning Распознавание стоит ДО открытия потока намеренно: у MS Windows каталог не
 *          открывается вовсе, и распознавание после открытия там мертво
 *
 * @note Проверка честна на ОБЕИХ системах: открытие каталога законно успешно и у macOS,
 *       и у Linux, а отказ приходит лишь на чтении. Замерено 07.09.2026 одной программой
 *       на macOS 15 arm64 и на Astra glibc 2.36: `fopen("/tmp","rb")` успех, `fread` даёт
 *       нуль при `errno = 21` (Is a directory) и признаке отказа потока
 *
 * @warning Прежде здесь стояло, будто у Linux `fopen` отказывает сразу кодом EISDIR и
 *          проверка там зеленеет по чужой причине. Довод тот был назван ПО ПАМЯТИ и
 *          опровергнут замером. Пустое чтение и вправду неотличимо от файла пустого -
 *          оттого распознавание и стоит `stat` с `S_ISDIR` ДО открытия, а не отдачею
 *          потока: у MS Windows каталог не открывается вовсе, и проверка после открытия
 *          там мертва
 *
 */
TEST(CodecIniDocument, DirectoryIsRefusedNotLoaded){
	// Выполняем создание объекта документа
	ini::document_t document;
	// Выполняем проверку отказа чтения по пути, на каталог указывающему
	ASSERT_FALSE(document.load("/tmp"));
	// Выполняем проверку того, что код отказа выдан
	ASSERT_NE(document.error(), ini::error_t::NONE);
}

/**
 * @brief Проверка заведения недостающего вместилища по пути
 *
 * @note Договор един у INI, TOML и YAML: вместилища по пути заводятся. Прежде запись
 *       здесь гласила обратное и ссылалась на YAML дословно, а у YAML запись и сама
 *       расходилась с телом
 *
 */
TEST(CodecIniDocument, MissingLinksOfThePathAreCreated) {
	// Дерево настроек, куда ставится значение
	ini::document_t document;
	// Выполняем разбор текста настроек с одним лишь узлом
	ASSERT_TRUE(document.parse("есть=1\n"));
	// Выполняем проверку постановки значения в раздел, коего в дереве нет вовсе
	ASSERT_TRUE(document.set("ключ", "2", "нетути")) << ini::message(document.error());
	// Выполняем проверку того, что недостающий раздел заведён
	ASSERT_NE(document.dump().find("[нетути]"), string::npos) << document.dump();
	// Выполняем проверку того, что значение поставлено внутрь заведённого раздела
	ASSERT_NE(document.dump().find("ключ = 2"), string::npos) << document.dump();
	// Выполняем проверку того, что прежний узел дерева не пострадал
	ASSERT_NE(document.dump().find("есть = 1"), string::npos) << document.dump();
}

/**
 * @brief Проверка того, что имя файла с кириллицей ложится на диск задуманным
 *
 * @details Порок этот НЕВИДИМ ни одной проверке под системами семейства UNIX: там узкий
 *          путь и есть UTF-8. Виден он лишь у MS Windows, где узкий путь толкуется по
 *          действующей странице знаков, и потому проверка спрашивает диск ШИРОКИМ ходом
 *
 * @note Замерено 09.09.2026 на стенде MSYS2 при ACP=1251: до правки запись «настройки.ini»
 *       заводила на диске «РЅР°СЃС‚СЂРѕР№РєРё.ini», задуманного имени не было вовсе, а
 *       чтение находило файл обратно тем же неверным обращением - оттого отказа не
 *       случалось НИКОГДА
 *
 * @warning Круговой ход «записал - прочитал» этого НЕ ловит: он верен и при обоих концах
 *          искажённых. Спрашивать надлежит СТОРОННИМ ходом, обращения того не знающим
 *
 */
TEST(CodecIniDocument, TheCyrillicFileNameLandsOnTheDiskAsIntended) {
	// Собираемое дерево настроек
	ini::document_t document;
	// Выполняем разбор текста настроек
	ASSERT_TRUE(document.parse("[раздел]\nключ=значение\n"));
	// Путь записи с кириллическим именем
	const string filename = string(::testing::TempDir()) + ::unique("настройки-кириллица.ini");
	// Выполняем запись дерева настроек в файл
	ASSERT_TRUE(document.save(filename)) << ini::message(document.error());
	/**
	 * Для операционной системы MS Windows
	 */
	#if defined(_WIN32) || defined(_WIN64)
		// Сведения об объекте файловой системы
		struct _stat info;
		/**
		 * Выполняем проверку того, что файл лежит на диске под задуманным именем
		 *
		 * @note Спрос ведётся ШИРОКИМ ходом `_wstat`, а не Win32 напрямую: подключение
		 *       `windows.h` принесло бы макросы `ERROR`, `DELETE` и `TEXT`, о чём и
		 *       предупреждает заголовок `codec/replace.hpp`
		 *
		 */
		ASSERT_EQ(::_wstat(address(filename).c_str(), & info), 0) << filename;
	/**
	 * Для операционной системы, MS Windows не являющейся
	 */
	#else
		// Сведения об объекте файловой системы
		struct stat info;
		// Выполняем проверку того, что файл лежит на диске под задуманным именем
		ASSERT_EQ(::stat(filename.c_str(), & info), 0) << filename;
	#endif
	// Собираемое дерево настроек, читаемое обратно
	ini::document_t back;
	// Выполняем проверку чтения записанного файла тем же именем
	ASSERT_TRUE(back.load(filename)) << ini::message(back.error());
	// Выполняем проверку того, что содержимое пережило круг
	ASSERT_EQ(back.get("ключ", "раздел"), "значение");
	// Выполняем снятие записанного файла
	dropFile(filename);
}

/**
 * @brief Проверка того, что выразимость значения задаётся наречием записи
 *
 * @details Значение с переводом строки, возвратом каретки либо нулём записывается
 *          управляющею последовательностью при взведённом `escapes` и записано быть не
 *          может при выключенном. Наречие решает, а не значение само
 *
 * @warning При невыразимости сборка отвергается ЦЕЛИКОМ: выдача пуста, а причина названа
 *          кодом. Частичной выдачи быть не может - текст настроек либо читается обратно
 *          без потерь, либо не годен вовсе. Половина проверки стережёт именно это: без
 *          неё «пусто» и «отказ» были бы неразличимы
 *
 * @note Правка значения наречием НЕ поверяется, в отличие от правки имени: наречие вольно
 *       смениться между правкой и сборкой. Проверка держит и это - `set()` принимает
 *       невыразимое ныне значение, и оно становится выразимым от одной настройки
 *
 * @note Проверка эта СОСЕДСТВУЕТ с `CodecIniDocument.WriteFailure`, а не заменяет её:
 *       та меряет один знак и путь через явные настройки записи `text(settings)`, эта -
 *       три знака и путь через настройки самого дерева, да ещё называет код отказа
 *       поимённо, тогда как соседка довольствуется «не NONE»
 *
 * @warning Заведена она по донесению о «дефекте», пришедшему трижды от трёх разных
 *          читателей кода. Все трое, и я в их числе, соседку НЕ НАШЛИ: розыск шёл по
 *          `INVALID_CHARACTER` и по именам со словами escape, newline, invalid, - а
 *          соседка зовётся `WriteFailure` и кода не называет. Отсюда правило: разыскивая
 *          закрепление, искать надлежит по СОДЕРЖАНИЮ утверждений, а не по написанию
 *          имени, - иначе отсутствие находки выдаст себя за отсутствие проверки
 *
 */
TEST(CodecIniDocument, TheExpressibilityOfAValueIsSetByTheDialect) {
	// Знаки, записать которые без управляющей последовательности нечем
	const vector <string> values = {string("a\nb"), string("a\rb"), string("a\0b", 3)};
	/**
	 * Выполняем перебор всех невыразимых значений
	 */
	for(const auto & value : values){
		/**
		 * Выполняем проверку отказа сборки при выключенной записи последовательностей
		 */
		{
			// Настройки дерева с выключенной записью управляющих последовательностей
			ini::document_t::settings_t settings;
			// Выполняем выключение записи управляющих последовательностей
			settings.reader.escapes = false;
			// Дерево настроек, наречием без управляющих последовательностей собираемое
			ini::document_t document(settings);
			// Выполняем проверку того, что правка значение ПРИНИМАЕТ
			ASSERT_TRUE(document.set("ключ", value, "")) << ini::message(document.error());
			// Выполняем проверку того, что сборка отвергнута целиком
			ASSERT_TRUE(document.dump().empty());
			// Выполняем проверку того, что причина отказа названа
			ASSERT_EQ(document.error(), ini::error_t::INVALID_CHARACTER);
		}
		/**
		 * Выполняем проверку успеха сборки при взведённой записи последовательностей
		 */
		{
			// Настройки дерева с взведённой записью управляющих последовательностей
			ini::document_t::settings_t settings;
			// Выполняем взведение записи управляющих последовательностей
			settings.reader.escapes = true;
			// Дерево настроек, наречием с управляющими последовательностями собираемое
			ini::document_t document(settings);
			// Выполняем проверку того, что правка значение принимает
			ASSERT_TRUE(document.set("ключ", value, "")) << ini::message(document.error());
			// Выполняем проверку того, что сборка удалась
			ASSERT_FALSE(document.dump().empty()) << ini::message(document.error());
			// Выполняем проверку того, что отказа не случилось
			ASSERT_EQ(document.error(), ini::error_t::NONE);
		}
	}
}

/**
 * @brief Проверка пустого документа INI
 *
 * @details Свежий документ обязан числиться пустым, а разбор пустой
 *          строки обязан проходить без записей с нулевым размером
 *
 */
TEST(CodecIniDocument, EmptyDocumentHasNoRecords) {
	// Документ INI, ничем не заполненный
	ini::document_t document;
	// Свежий документ обязан числиться пустым
	ASSERT_TRUE(document.empty());
	// Размер свежего документа обязан быть нулевым
	ASSERT_EQ(document.size(), 0u);
	// Разбор пустой строки обязан пройти без записей
	ASSERT_TRUE(document.parse("")) << ini::message(document.error());
	// Документ после разбора пустой строки обязан остаться пустым
	ASSERT_TRUE(document.empty());
	// Запись пустого документа обязана дать пустую строку
	ASSERT_TRUE(document.dump().empty());
}

/**
 * @brief Проверка поиска поля в пустом документе INI
 *
 * @details Свежий документ без записей обязан отказывать поиску
 *          отсутствующего поля, а пустой путь обязан дать корень
 *
 */
TEST(CodecIniDocument, EmptyDocumentRefusesLookup) {
	// Документ настроек INI без записей
	const ini::document_t document;
	// Поиск отсутствующего поля обязан отказать недействительным значением
	ASSERT_FALSE(document.at("/missing").valid());
	// Поиск по пустому пути обязан дать корень документа
	ASSERT_TRUE(document.at("").valid());
}

/**
 * @brief Проверка поиска отсутствующей секции в пустом документе INI
 *
 * @details Свежий документ без записей обязан отказывать поиску
 *          отсутствующей секции недействительным значением
 *
 */
TEST(CodecIniDocument, EmptyDocumentRefusesSectionLookup) {
	// Документ настроек INI без записей
	const ini::document_t document;
	// Поиск отсутствующей секции обязан отказать недействительным значением
	ASSERT_FALSE(document.at("/missing-section").valid());
	// Поиск отсутствующего ключа корневой секции обязан отказать
	ASSERT_FALSE(document.at("missing-key").valid());
}

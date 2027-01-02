/**
 * @file common.hpp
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
 * \~russian
 * @brief Заголовочный файл общих определений контейнера INI — коды ошибок разбора, виды событий чтения,
 *        наречия записи, кодировки исходного текста, пределы разбора, структуры имени раздела,
 *        свойства, примечания и положения в исходном тексте
 *
 * \~english
 * @brief Header file of the common definitions of the INI container — the error codes of the parsing, the kinds of the events of the reading,
 *        the dialects of the writing, the encodings of the source text, the limits of the parsing, the structures of the name of a section,
 *        of a property, of a comment and of a position in the source text
 *
 * \~
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Экранируем повторную инициализацию модуля
 */
#pragma once

/**
 * Стандартные заголовочные файлы
 */
#include <cstdint>
#include <string_view>

/**
 * Подключаем заголовочный файл проекта
 */
#include "../value.hpp"
#include "../../sys/macro/global.hpp"

/**
 * Подавляем системные макросы, занявшие имена членов перечислений ниже:
 * DELETE и ERROR у MS Windows, CS и PRIVATE у Sun Solaris, CS5 у termios.
 * Имена снимаются лишь на время объявлений - возврат в конце файла
 */
#include "../../sys/macro/suppress.hpp"

/**
 * \~russian
 * @brief Основное пространство имён
 *
 * \~english
 * @brief Main namespace
 *
 * \~
 */
namespace awh {
	/**
	 * Используем стандартное пространство имён
	 */
	using namespace std;

	/**
	 * \~russian
	 * @brief Пространство имён контейнеров данных
	 *
	 * \~english
	 * @brief Data containers namespace
	 *
	 * \~
	 */
	namespace codec {
		/**
		 * \~russian
		 * @brief Пространство имён контейнера INI
		 *
		 * @details Разбор и запись текста настроек в записи INI - разделов в квадратных
		 *          скобках, свойств вида «имя = значение» и примечаний. Записи этой единого
		 *          описания не существует, и разбор ведётся по наречию, выбранному настройками.
		 *
		 * @par Намеренные решения
		 *
		 * Перечисленное ниже не является пробелом реализации: это очерченные границы
		 * задачи, и каждое из решений закреплено проверочным испытанием
		 *
		 * @li **Договора RFC на запись INI не существует.** Ни один документ IETF этой
		 *     записи не описывает, и «соответствие договору» здесь невозможно по существу.
		 *     Вместо этого поддержаны наречия, сложившиеся на деле: MS Windows, configparser
		 *     языка Python, файлы описания служб systemd, настройки Git и разбор языка PHP.
		 *     Наречия эти между собой **несовместимы** - расходятся и в знаках примечания, и
		 *     в разделителе имени со значением, и в обращении с кавычками, - поэтому выбор
		 *     наречия задаётся настройками, а не зашит. Умолчание берёт общее их пересечение
		 *
		 * @li **Примечание в конце строки значения по умолчанию не признаётся.** Наречия
		 *     MS Windows и systemd считают такое примечание частью значения: запись
		 *     «key=value ; текст» даёт значение «value ; текст» целиком. Признание его -
		 *     настройка, а не поведение по умолчанию: обратный выбор молча отрезал бы
		 *     значащую часть значения у тех, кто пишет точку с запятой в пути или в пароле
		 *
		 * @li **Тип значения не выводится.** Значение свойства всегда выдаётся
		 *     последовательностью знаков, а приведение к числу либо к логическому значению
		 *     делается по явному запросу. Угадывание типа порождает разночтения: запись
		 *     «1.10» числом теряет разряд, а «011» разбирается то восьмеричным, то
		 *     десятичным - в зависимости от разбирающего
		 *
		 * @li **Вложенность разделов не встроена.** Запись «[a.b]» разбирается на раздел
		 *     и подраздел лишь при включённой настройке; иначе именем раздела считается вся
		 *     последовательность знаков между скобками. Наречия расходятся и здесь: Git
		 *     отделяет подраздел кавычками и учитывает его регистр, а разбор языка Python
		 *     точку в имени раздела значащей не считает вовсе
		 *
		 * @li **Подстановка значений выключена по умолчанию.** Обращение вида «${имя}»
		 *     либо «%(имя)s» подставляется лишь по настройке и ограничено глубиной связи и
		 *     общим объёмом подстановки. Без этих пределов подставной файл настроек в
		 *     несколько сотен байт исчерпывает память узла многократным разрастанием - тот
		 *     же разряд нападений, что подстановка сущностей в разметке XML
		 *
		 * @li **Запись TOML отдельным наречием не считается.** Внешне она на INI похожа,
		 *     но имеет собственное описание со своим набором типов, со своими таблицами и
		 *     перечнями. Натягивать её на настройки разбора INI значило бы разбирать оба
		 *     неверно; место ей в отдельном модуле
		 *
		 * @li **Внешние файлы не подключаются.** Указания вида «include» разбором не
		 *     исполняются: ни обращения к файловой системе, ни к сети разбор не совершает.
		 *     Кому такое подключение нужно, тот исполняет его сам, разбирая полученное
		 *     повторно - это оставляет ему и проверку пути, и защиту от круговых ссылок
		 *
		 * \~english
		 * @brief INI container namespace
		 *
		 * @details The parsing and the writing of a settings text in the INI notation — of the sections in square
		 *          brackets, of the properties of the form «name = value» and of the comments. There is no single description
		 *          of this notation, and the parsing is conducted by the dialect chosen by the settings.
		 *
		 * @par Deliberate decisions
		 *      What is listed below is not a gap of the implementation: these are the outlined boundaries of the
		 *      task, and each of the decisions is fixed by a verifying test
		 *
		 * @li **There is no RFC protocol for the INI notation.** No IETF document describes this
		 *     notation, and a «conformance to the protocol» is here impossible in essence.
		 *     Instead of that the dialects that have taken shape in practice are supported: MS Windows, the configparser
		 *     of the Python language, the unit files of systemd, the settings of Git and the parsing of the PHP language.
		 *     Those dialects are **incompatible** with one another — they diverge both in the comment characters, and
		 *     in the separator of a name from a value, and in the treatment of the quotes — therefore the choice of the
		 *     dialect is given by the settings rather than being hardwired. The default takes their common intersection
		 *
		 * @li **A comment at the end of a value line is not recognized by default.** The dialects
		 *     of MS Windows and of systemd consider such a comment a part of the value: the record
		 *     «key=value ; text» gives the value «value ; text» in full. Its recognition is
		 *     a setting rather than a behaviour by default: the opposite choice would silently cut off
		 *     a significant part of the value from those who write a semicolon in a path or in a password
		 *
		 * @li **The type of a value is not inferred.** The value of a property is always issued as
		 *     a sequence of characters, while a conversion to a number or to a logical value
		 *     is done upon an explicit request. A guessing of the type gives birth to discrepancies: the record
		 *     «1.10» as a number loses a digit, while «011» is parsed now as an octal, now as a
		 *     decimal one — depending on the one parsing
		 *
		 * @li **A nesting of the sections is not built in.** The record «[a.b]» is parsed into a section
		 *     and a subsection only when the setting is enabled; otherwise the whole
		 *     sequence of characters between the brackets is considered the name of the section. The dialects diverge here as well: Git
		 *     separates a subsection with quotes and takes its case into account, while the parsing of the Python language
		 *     does not consider a dot in the name of a section significant at all
		 *
		 * @li **The substitution of the values is disabled by default.** A reference of the form «${name}»
		 *     or «%(name)s» is substituted only by a setting and is limited by the depth of the linkage and
		 *     by the total volume of the substitution. Without those limits a planted settings file of
		 *     several hundred bytes exhausts the memory of a node by a multiple expansion — the
		 *     same class of attacks as the substitution of the entities in an XML markup
		 *
		 * @li **The TOML notation is not considered a separate dialect.** Outwardly it resembles INI,
		 *     but it has its own specification with its own set of types, with its own tables and
		 *     arrays. To stretch it onto the settings of the INI parsing would mean to parse both
		 *     wrongly; its place is in a separate module
		 *
		 * @li **External files are not included.** Directives of the form «include» are not executed by
		 *     the parsing: the parsing performs neither calls to the file system nor to the network.
		 *     The one who needs such an inclusion executes it himself, parsing what has been obtained
		 *     once more — this leaves him both the checking of the path and the protection from the circular references
		 *
		 * \~
		 */
		namespace ini {
			/**
			 * \~russian
			 * @brief Наибольшая допустимая глубина вложенности подразделов
			 *
			 * \~english
			 * @brief Largest admissible depth of the nesting of the subsections
			 *
			 * \~
			 */
			constexpr uint32_t MAX_DEPTH = 64;
			/**
			 * \~russian
			 * @brief Наибольшая допустимая длина имени раздела или свойства в байтах
			 *
			 * \~english
			 * @brief Largest admissible length of the name of a section or of a property in bytes
			 *
			 * \~
			 */
			constexpr uint32_t MAX_NAME = 4096;
			/**
			 * \~russian
			 * @brief Наибольшая допустимая длина логической строки в байтах
			 *
			 * @details Предел считается на строку целиком - вместе со всеми её
			 *          продолжениями, - иначе продолжение строки давало бы обход предела.
			 *
			 * \~english
			 * @brief Largest admissible length of a logical line in bytes
			 *
			 * @details The limit is counted over the line as a whole — together with all its
			 *          continuations — otherwise a continuation of a line would give a bypass of the limit.
			 *
			 * \~
			 */
			constexpr uint32_t MAX_LINE = 0x10000;
			/**
			 * \~russian
			 * @brief Количество пар вместилища, начиная с какого заводится указатель имён
			 *
			 * @details Ниже порога имя разыскивается перебором, и это дешевле всякого
			 *          указателя: сличение имён идёт по памяти подряд, а заведение указателя стоит
			 *          выделения памяти и подсчёта отпечатка на всякое имя. Выше порога перебор
			 *          обращает и сборку вместилища, и чтение его по именам в квадратичные, и
			 *          указатель окупается.
			 *
			 * @note Указатель заводится **по требованию** - при первом обращении по имени, а
			 *       не при разборе. Вместилище, к которому по имени не обращались, не платит ничего
			 *
			 * \~english
			 * @brief Number of the pairs of a container starting from which the index of the names is created
			 *
			 * @details Below this threshold a name is searched for by an enumeration, and this is cheaper than any
			 *          index: the comparison of names runs over memory in a row, while the creating of an
			 *          index costs an allocation of memory and the counting of a fingerprint for every name.
			 *          Above the threshold an enumeration turns both the assembly of a container and the
			 *          reading of it by the names into quadratic ones, and the index pays off.
			 *
			 * @note The index is created **on demand** - at the first access by a name, and not by the
			 *       parsing. A container never addressed by a name pays nothing at all
			 *
			 * \~
			 */
			constexpr uint32_t INDEX_THRESHOLD = 16;
			/**
			 * \~russian
			 * @brief Наибольшее допустимое количество строк продолжения у одной записи
			 *
			 * \~english
			 * @brief Largest admissible number of the continuation lines of a single record
			 *
			 * \~
			 */
			constexpr uint32_t MAX_CONTINUATION = 1024;
			/**
			 * \~russian
			 * @brief Наибольшая допустимая глубина вложенности обращений к значениям
			 *
			 * \~english
			 * @brief Largest admissible depth of the nesting of the references to the values
			 *
			 * \~
			 */
			constexpr uint32_t MAX_REFERENCE_DEPTH = 32;
			/**
			 * \~russian
			 * @brief Наибольший допустимый общий объём подстановки значений в байтах
			 *
			 * @details Предел считается на разбор целиком, а не на отдельную подстановку:
			 *          вложенные друг в друга обращения наращивают объём произведением, и уследить
			 *          за этим можно только по общей сумме.
			 *
			 * @warning Снятие этого предела открывает многократное разрастание текста при
			 *          разборе - способ исчерпать память узла подставным файлом настроек в
			 *          несколько сотен байт
			 *
			 * \~english
			 * @brief Largest admissible total volume of the substitution of the values in bytes
			 *
			 * @details The limit is counted over the parsing as a whole rather than over a separate substitution:
			 *          the references nested into one another increase the volume by a multiplication, and it is possible to keep track
			 *          of this only by the total sum.
			 *
			 * @warning The removal of this limit opens up a multiple expansion of the text at the
			 *          parsing — a way to exhaust the memory of a node with a planted settings file of
			 *          several hundred bytes
			 *
			 * \~
			 */
			constexpr uint64_t MAX_EXPANSION = 0x100000;
			/**
			 * \~russian
			 * @brief Обозначение отсутствующей записи разобранного текста
			 *
			 * \~english
			 * @brief Designation of an absent record of the parsed text
			 *
			 * \~
			 */
			constexpr uint32_t NO_RECORD = static_cast <uint32_t> (~0u);
			/**
			 * \~russian
			 * @brief Обозначение отсутствующего положения в исходном тексте
			 *
			 * \~english
			 * @brief Designation of an absent position in the source text
			 *
			 * \~
			 */
			constexpr uint64_t NO_OFFSET = static_cast <uint64_t> (~0ull);

			/**
			 * \~russian
			 * @warning ОБЪЯВЛЕННЫЕ, НО НИКОГДА НЕ ВЫДАВАЕМЫЕ отказы: замерено 08.09.2026 розыском
			 *          `error_t::<имя>` по исходникам кодека за вычетом `common.cpp`, где стоит
			 *          лишь таблица сообщений. Таковых ДВА из сорока: UNEXPECTED_EOF да OVERFLOW_LIMIT
			 *
			 * @note Перемерено 17.09.2026 тем же розыском: состав прежний, а перечень вырос
			 *       с тридцати шести имён до сорока, и знаменатель записи от него отстал.
			 *       Число называю вместе со знаменателем намеренно - «два мёртвых» без него
			 *       не сличить с новым замером вовсе
			 *
			 * @note Потребителю они видимы наравне с живыми: он вправе ждать их и писать на них
			 *       разбор, какой не сработает никогда. Вынесено отдельным вопросом - снести
			 *       ли их, оживить ли, либо пометить задельными; решается это вне кодека, ибо
			 *       перечень отказов есть договор, потребителю отданный
			 *
			 * @note Число называю вместе с признаком счёта: считаны имена перечня, а выдачей
			 *       признаётся всякое упоминание вне таблицы сообщений. Пересчитывается тем же розыском
			 *
			 * @warning ОТСУТСТВУЮТ два кода СКВОЗНЫХ, какие объявлены у JSON, XML и CSV всеми
			 *          тремя, а у моих трёх - ни одним: `FILE_NOT_READ` (файл прочитать не
			 *          удалось) да `TEXT_ALREADY_ENDED` (подача после конца текста). Замерено
			 *          08.09.2026 сличением перечней девяти кодеков рамки. Отсутствие это не
			 *          наречное, а именно сквозное: `FILE_NOT_WRITTEN` и `STORAGE_EXHAUSTED`
			 *          объявлены ВСЕМИ шестью, и лишь эти два выпадают
			 *
			 * @note Обе находки, за пределы кодека вынесенные, упёрлись ровно в них: подача каталога
			 *       (отвечать нечем, кроме нуля) и подача после конца текста (кодек отвечает
			 *       чужим по смыслу кодом либо успехом). Прочие расхождения перечней НАРЕЧНЫЕ -
			 *       метки XML, поля CSV, куски ABC, - и сличению не подлежат
			 *
			 * @warning Прежний мой довод «перечни отказов у моих трёх УЖЕ - 87 против 98» СНЯТ
			 *          08.09.2026: число 87 верно (различных имён у моих трёх), а 98 не
			 *          воспроизводится ни одним признаком счёта - у прочих трёх выходит 85,
			 *          у прочих четырёх 121, суммою по кодекам 123 против 109. Довод стоял на
			 *          числе без признака счёта и оттого лжив; находки же на нём НЕ стояли -
			 *          они стоят на отсутствии двух имён, названных выше
			 *
			 * \~english
			 * @warning DECLARED YET NEVER ISSUED refusals: measured 2026-09-08 by a search
			 *          for `error_t::<name>` across the sources of the codec, `common.cpp` excepted,
			 *          where only the table of messages stands. There are TWO of them out of forty:
			 *          UNEXPECTED_EOF and OVERFLOW_LIMIT
			 *
			 * @note Re-measured 2026-09-17 by the same search: the composition stays the former
			 *       one, while the list has grown from thirty-six names to forty, and the denominator
			 *       of the record has fallen behind it. The number is named together with its
			 *       denominator on purpose - "two dead ones" without it cannot be matched against a
			 *       new measurement at all
			 *
			 * @note They are as visible to a consumer as the living ones: it is entitled to expect
			 *       them and to build a parse upon them that will never fire. Moved out as a separate
			 *       question - whether to remove them, to bring them to life, or to mark them as
			 *       reserved; this is decided outside the codec, because the list of refusals is a
			 *       contract handed to the consumer
			 *
			 * @note The number is named together with the token of the count: the names of the list
			 *       were counted, and any mention outside the table of messages is taken as an
			 *       issuance. It is re-counted by the same search
			 *
			 * @warning TWO CROSS-CODEC codes are ABSENT, ones declared by JSON, XML and CSV with
			 *          all three, and by my three with none: `FILE_NOT_READ` (a file could not be
			 *          read) and `TEXT_ALREADY_ENDED` (a feeding after the end of the text). Measured
			 *          2026-09-08 by a comparison of the lists of nine codecs of the frame. This
			 *          absence is not a deliberate one, it is exactly a cross-codec one:
			 *          `FILE_NOT_WRITTEN` and `STORAGE_EXHAUSTED` are declared by ALL six, and only
			 *          these two fall out
			 *
			 * @note Both findings, moved outside the codec, ran exactly into these: the feeding of a
			 *       directory (there is nothing to answer with but zero) and the feeding after the end
			 *       of the text (the codec answers with a code foreign in sense, or with success). The
			 *       other divergences of the lists are DELIBERATE - the marks of XML, the fields of
			 *       CSV, the chunks of ABC, - and are not open to comparison
			 *
			 * @warning My former argument that "the lists of refusals at my three already run 87
			 *          against 98" is WITHDRAWN 2026-09-08: the number 87 is right (the distinct names
			 *          at my three), while 98 is reproduced by no token of the count - the other three
			 *          give 85, the other four give 121, and by the sum over the codecs 123 against
			 *          109. The argument stood on a number without a token of the count and was false
			 *          for that; the findings did NOT stand on it - they stand on the absence of the
			 *          two names called above
			 *
			 * \~
			 */
			
			/**
			 * \~russian
			 * @brief Обращение с кавычками вокруг значения свойства
			 *
			 * \~english
			 * @brief Treatment of the quotes around the value of a property
			 *
			 * \~
			 */
			enum class quote_t : uint8_t {
				KEEP  = 0x00, // Кавычки считаются частью значения
				STRIP = 0x01  // Кавычки снимаются, а обвязка внутри них сохраняется
			};
			/**
			 * \~russian
			 * @brief Признаваемая запись логического значения
			 *
			 * \~english
			 * @brief Recognized notation of a logical value
			 *
			 * \~
			 */
			enum class boolean_t : uint8_t {
				STRICT   = 0x00, // Признаются лишь «true», «false», «1» и «0»
				EXTENDED = 0x01  // Признаются сверх того «yes», «no», «on», «off» в любом регистре
			};
			/**
			 * \~russian
			 * @brief Знак конца строки собираемого текста настроек
			 *
			 * \~english
			 * @brief Line ending character of the settings text being assembled
			 *
			 * \~
			 */
			enum class newline_t : uint8_t {
				LF   = 0x00, // Перевод строки, принятый в системах семейства UNIX
				CRLF = 0x01, // Возврат каретки с переводом строки, принятый в MS Windows
				CR   = 0x02  // Одиночный возврат каретки
			};
			/**
			 * \~russian
			 * @brief Расположение примечания в тексте настроек
			 *
			 * \~english
			 * @brief Placement of a comment in a settings text
			 *
			 * \~
			 */
			enum class placement_t : uint8_t {
				OWN    = 0x00, // Примечание занимает строку целиком
				TAIL   = 0x01, // Примечание записано в конце строки свойства
				HEADER = 0x02  // Примечание записано в конце строки объявления раздела
			};
			/**
			 * \~russian
			 * @brief Знаки, разделяющие имя свойства и его значение
			 *
			 * @details Разбор языка Python признаёт наравне со знаком равенства двоеточие,
			 *          прочие наречия - только знак равенства.
			 *
			 * \~english
			 * @brief Characters separating the name of a property and its value
			 *
			 * @details The parsing of the Python language recognizes the colon on a par with the equals sign,
			 *          the other dialects — only the equals sign.
			 *
			 * \~
			 */
			enum class separator_t : uint8_t {
				EQUALS = 0x00, // Имя и значение разделяет знак равенства
				COLON  = 0x01, // Имя и значение разделяет двоеточие
				BOTH   = 0x02  // Имя и значение разделяет любой из двух знаков
			};
			/**
			 * \~russian
			 * @brief Построение обращения к значению другого свойства
			 *
			 * \~english
			 * @brief Construction of a reference to the value of another property
			 *
			 * \~
			 */
			enum class reference_t : uint8_t {
				NONE   = 0x00, // Обращения к значениям не подставляются
				SHELL  = 0x01, // Обращение записывается видом «${имя}» либо «${раздел:имя}»
				PYTHON = 0x02  // Обращение записывается видом «%(имя)s» по образцу configparser
			};
			/**
			 * \~russian
			 * @brief Правила обхождения с негодной последовательностью UTF-8 при записи
			 *
			 * @details Читающий байты, кодировке не отвечающие, отвергает - того требует
			 *          описание. Писавший же их пропускал, и кодек выдавал текст, которого сам
			 *          прочесть не мог. Случай этот не выдуман: значения, взятые из журналов и
			 *          сетевых сообщений, битые байты несут делом обычным.
			 *
			 * @details Замена, а не отказ, взята правилом по умолчанию. Отказ записи режет
			 *          ВЕСЬ текст, а не одно значение, и один битый байт в одном сообщении обратил
			 *          бы в ничто целый документ. Знак же замены предписан самим Юникодом и в
			 *          выданном тексте виден глазом, а не проглатывается молча.
			 *
			 * @note Правило это положено одинаковым у всех кодеков
			 *
			 * @note Единого описания у настроек INI нет, и кодировка их задаётся окружением.
			 *       Правило `PASS` здесь потому не выводит за пределы описания, а лишь
			 *       выдаёт байты такими, какими их подали
			 *
			 * \~english
			 * @brief Rules of the treatment of a malformed UTF-8 sequence at the writing
			 *
			 * @details The reading rejects the bytes not corresponding to the encoding — the specification
			 *          requires that. The writing, however, passed them through, and the codec gave away a text which it itself
			 *          could not read. This case is not invented: the values taken from the logs and
			 *          the network messages carry the broken bytes as a usual matter.
			 *
			 * @details The replacement rather than the refusal is taken as the default rule. A refusal of the writing
			 *          cuts off the **whole** text rather than a single value, and one broken byte in one
			 *          message would nullify an entire document. The replacement character, on the other hand, is prescribed by Unicode itself
			 *          and is visible to the eye in the given text rather than being swallowed silently.
			 *
			 * @note This rule is decided by the owner to be identical for all the codecs
			 *
			 * @note The settings INI have no single specification, and their encoding is set by the
			 *       environment. The `PASS` rule here therefore does not lead beyond the specification,
			 *       but only gives the bytes such as they were fed
			 *
			 * \~
			 */
			enum class malformed_t : uint8_t {
				REPLACE = 0x00, // Негодная последовательность заменяется знаком U+FFFD
				REFUSE  = 0x01, // Запись отвергается, ничего не записав
				PASS    = 0x02  // Байты пропускаются как есть
			};
			/**
			 * \~russian
			 * @brief Построение имени подраздела
			 *
			 * \~english
			 * @brief Construction of the name of a subsection
			 *
			 * \~
			 */
			enum class subsection_t : uint8_t {
				NONE      = 0x00, // Подразделы не выделяются, имя раздела берётся целиком
				DELIMITED = 0x01, // Подраздел отделяется знаком-разделителем: «[раздел.подраздел]»
				QUOTED    = 0x02, // Подраздел заключается в кавычки: «[раздел "подраздел"]»
				BOTH      = 0x03  // Признаются оба построения разом, а запись ведётся кавычками
			};
			/**
			 * \~russian
			 * @brief Обращение с повторным объявлением свойства в разделе
			 *
			 * @details Наречия расходятся и здесь: MS Windows берёт первое объявление,
			 *          разбор языка Python - последнее, а Git и systemd собирают перечень значений.
			 *
			 * \~english
			 * @brief Treatment of a repeated declaration of a property in a section
			 *
			 * @details The dialects diverge here as well: MS Windows takes the first declaration,
			 *          the parsing of the Python language — the last one, while Git and systemd assemble a list of the values.
			 *
			 * \~
			 */
			enum class duplicate_t : uint8_t {
				FIRST = 0x00, // Сохраняется первое объявленное значение
				LAST  = 0x01, // Сохраняется последнее объявленное значение
				MERGE = 0x02, // Значения собираются в перечень в порядке объявления
				ERROR = 0x03  // Повторное объявление прекращает разбор ошибкой
			};
			/**
			 * \~russian
			 * @brief Знаки, начинающие примечание
			 *
			 * @details Наречия расходятся: MS Windows и PHP признают лишь точку с запятой,
			 *          а Git и systemd - оба знака.
			 *
			 * \~english
			 * @brief Characters beginning a comment
			 *
			 * @details The dialects diverge: MS Windows and PHP recognize only the semicolon,
			 *          while Git and systemd — both characters.
			 *
			 * \~
			 */
			enum class marker_t : uint8_t {
				NONE      = 0x00, // Примечания не признаются вовсе
				SEMICOLON = 0x01, // Примечание начинает точка с запятой
				HASH      = 0x02, // Примечание начинает знак решётки
				BOTH      = 0x03  // Примечание начинает любой из двух знаков
			};
			/**
			 * \~russian
			 * @brief Виды значения владеющего типа
			 *
			 * @details Своих видов значения у наречия INI нет вовсе: значение свойства
			 *          есть последовательность знаков, а число ли это, логическое значение либо
			 *          запись как она есть - решает извлечение. Перечисление это описывает не вид
			 *          записи, а устройство владеющего значения: простое оно, перечнем является
			 *          либо вместилищем пар.
			 *
			 * @note Перечисление заведено ради владеющего значения из `value.hpp` и им
			 *       одним употребляется: разбор, запись и дерево настроек видов значения
			 *       не различают вовсе, и вводить их туда незачем
			 *
			 * \~english
			 * @brief Kinds of the value of the owning type
			 *
			 * @details The INI dialect has no kinds of a value of its own at all: the value of a property
			 *          is a sequence of characters, while whether this is a number, a logical value or
			 *          a record as it is — is decided by the extraction. This enumeration describes not the kind of
			 *          the record but the arrangement of the owning value: whether it is a simple one, an array
			 *          or a container of the pairs.
			 *
			 * @note The enumeration is created for the sake of the owning value from `value.hpp` and is used
			 *       by it alone: the parsing, the writing and the settings tree do not distinguish the kinds
			 *       of a value at all, and there is no point in introducing them there
			 *
			 * \~
			 */
			enum class type_t : uint8_t {
				NONE   = 0x00, // Значение не определено
				STRING = 0x01, // Значение свойства последовательностью знаков
				ARRAY  = 0x02, // Перечень значений одноимённого свойства
				TABLE  = 0x03  // Вместилище пар: раздел, подраздел либо корень настроек
			};
			/**
			 * \~russian
			 * @brief Виды событий чтения текста настроек
			 *
			 * @details Чтение выдаёт события по мере разбора текста, не удерживая его целиком.
			 *
			 * \~english
			 * @brief Kinds of the events of the reading of a settings text
			 *
			 * @details The reading issues the events as the text is parsed without holding it in full.
			 *
			 * \~
			 */
			enum class event_t : uint8_t {
				NONE     = 0x00, // Событие не определено
				SECTION  = 0x01, // Объявление раздела
				PROPERTY = 0x02, // Свойство со значением
				COMMENT  = 0x03, // Примечание
				BLANK    = 0x04, // Пустая строка
				FINISH   = 0x05  // Текст разобран до конца, событие видно после цикла разбора
			};
			/**
			 * \~russian
			 * @brief Коды ошибок разбора текста настроек
			 *
			 * @details Разбор не выбрасывает исключений: признаком отказа служит код ошибки
			 *          вместе с положением в исходном тексте, где отказ произошёл.
			 *
			 * \~english
			 * @brief Error codes of the parsing of a settings text
			 *
			 * @details The parsing does not throw exceptions: the error code together with the position
			 *          in the source text where the refusal has occurred serves as the sign of a refusal.
			 *
			 * \~
			 * @note Перечень этот общ у кодеков INI, TOML и YAML ИМЕНАМИ, а не числами, и
			 *       равным держатся именно имена: понятие, у трёх наречий общее, зовётся у всех
			 *       трёх одинаково, и потребитель учит одно имя, а не три
			 *
			 * @warning ЧИСЛА при общих именах РАЗЛИЧНЫ, и прежняя запись - «потребитель,
			 *          разбирающий отказы по КОДУ, иначе учил бы для каждого кодека свой
			 *          перечень» - обещала обратное. Замерено 09.09.2026 сличением перечней
			 *          почленно: имён у всех трёх - 19, из них с РАЗНЫМИ числами - 13
			 *          (среди прочих TEXT_ALREADY_ENDED: ini 37, toml 38, yaml 51).
			 *          Числа и не могут совпасть: перечни разной длины - 40, 41 и 54 члена, -
			 *          а коды у каждого наречия свои сверх общих
			 *
			 * @note Разбирать отказы надлежит ПО ИМЕНИ своего кодека, а не по числу: типы
			 *       `ini::error_t`, `toml::error_t` и `yaml::error_t` разные, и сличение
			 *       чисел между ними смысла не имеет вовсе
			 *
			 * @note Оттого часть кодов кодеком INI не выдаётся:
			 *
			 * @note - `UNEXPECTED_EOF` мест выдачи не имеет вовсе: у наречия INI записи
			 *       многострочной нет, и текст, оборвавшийся на середине строки, есть
			 *       законченная строка, а не обрыв записи;
			 *
			 * @note - `UNSUPPORTED_ENCODING` выдавался опознанием кодировки, а с заведением
			 *       UTF-32 и однобайтовых кодировок опознание отказа более не даёт - заход
			 *       остался заставой на случай кодировки, впредь заведённой;
			 *
			 * @note - `OVERFLOW_LIMIT` мест выдачи не имеет вовсе: пределы, настройками
			 *       заданные, у разбора INI не заведены, а переполнение хранилища знаков
			 *       отвечает своим кодом `STORAGE_EXHAUSTED`;
			 *
			 * @note - `INTERNAL` выдаётся одними лишь заставами: всякое место его помечено
			 *       доводом недостижимости, и выдача его означала бы изъян самого кодека
			 *
			 * @warning Молчание кода означает НЕПРОВЕРЕННОСТЬ пути, а не исправность его:
			 *          снасть молчащих кодов перебирает места выдачи по трём прогонам, и код, ни
			 *          разу не выданный, обещания своего потребителю не даёт
			 *
			 */
			enum class error_t : uint8_t {
				NONE                  = 0x00, // Ошибок не обнаружено
				INTERNAL              = 0x01, // Внутренняя ошибка разбора
				UNEXPECTED_EOF        = 0x02, // Текст оборвался посреди записи
				INVALID_CHARACTER     = 0x03, // Знак недопустим в тексте настроек
				INVALID_ENCODING      = 0x04, // Последовательность байтов не отвечает объявленной кодировке
				UNSUPPORTED_ENCODING  = 0x05, // Объявленная кодировка не поддерживается
				INVALID_SECTION       = 0x06, // Ошибочное построение объявления раздела
				UNCLOSED_SECTION      = 0x07, // Объявление раздела не закрыто квадратной скобкой
				EMPTY_SECTION         = 0x08, // Имя раздела пусто
				DUPLICATE_SECTION     = 0x09, // Раздел с таким именем уже объявлен
				INVALID_SUBSECTION    = 0x0A, // Ошибочное построение имени подраздела
				INVALID_KEY           = 0x0B, // Имя свойства содержит недопустимые знаки
				EMPTY_KEY             = 0x0C, // Имя свойства пусто
				DUPLICATE_KEY         = 0x0D, // Свойство с таким именем в разделе уже объявлено
				NAME_TOO_LONG         = 0x0E, // Длина имени превышает допустимую
				MISSING_SEPARATOR     = 0x0F, // Строка не содержит разделителя имени и значения
				KEY_OUTSIDE_SECTION   = 0x10, // Свойство объявлено до первого раздела
				UNTERMINATED_QUOTE    = 0x11, // Значение в кавычках не закрыто до конца строки
				INVALID_ESCAPE        = 0x12, // Ошибочное построение управляющей последовательности
				UNEXPECTED_CONTENT    = 0x13, // Содержимое за закрывающей скобкой объявления раздела
				LINE_TOO_LONG         = 0x14, // Длина логической строки превышает допустимую
				DEPTH_EXCEEDED        = 0x15, // Превышена допустимая глубина вложенности подразделов
				CONTINUATION_EXCEEDED = 0x16, // Превышено допустимое количество строк продолжения
				UNKNOWN_REFERENCE     = 0x17, // Обращение к необъявленному значению
				RECURSIVE_REFERENCE   = 0x18, // Значение ссылается само на себя
				REFERENCE_DEPTH       = 0x19, // Превышена допустимая глубина вложенности обращений
				EXPANSION_EXCEEDED    = 0x1A, // Превышен допустимый объём подстановки значений
				OVERFLOW_LIMIT        = 0x1B, // Превышен предел, ЗАДАННЫЙ НАСТРОЙКАМИ разбора: разрядность хранилища сюда не входит
				CONFLICTING_SETTINGS  = 0x1C, // Настройки записи противоречат толкованию читающего
				INVALID_REFERENCE     = 0x1D, // Ошибочное построение обращения к значению
				UNKNOWN_SECTION       = 0x1E, // Раздел с таким именем деревом не объявлен
				UNKNOWN_KEY           = 0x1F, // Свойство с таким именем деревом не объявлено
				STORAGE_EXHAUSTED     = 0x20, // Разбираемый текст не помещается в разрядность хранилища
				UNREPRESENTABLE_VALUE = 0x21, // Значение такого вида запись INI выразить не может
				FILE_NOT_OPENED       = 0x22, // Файл настроек открыть не удалось
				FILE_NOT_WRITTEN      = 0x23, // Текст настроек записать в файл не удалось
				FILE_NOT_READ         = 0x24, // Текст настроек из файла прочитать не удалось
				TEXT_ALREADY_ENDED    = 0x25, // Подача текста продолжена после объявленного конца его
				ENCODING_ALREADY_CHOSEN = 0x26, // Кодировка сменена посреди подачи текста
				SETTINGS_ALREADY_APPLIED = 0x27 // Настройки сменены посреди подачи текста
			};

			/**
			 * \~russian
			 * @brief Структура отрезка общего хранилища знаков
			 *
			 * @details Хранилища знаков дописываются по мере разбора и при росте
			 *          перемещаются, обесценивая ссылки на своё содержимое. Хранить положение
			 *          отрезка вместо ссылки на него - единственный способ пережить такое
			 *          перемещение.
			 *
			 * \~english
			 * @brief Structure of a segment of the shared character storage
			 *
			 * @details The storages of the characters are appended to as the parsing goes on and at a growth they
			 *          are moved, invalidating the references to their content. To keep the position of a
			 *          segment instead of a reference to it is the only way to survive such a
			 *          move.
			 *
			 * \~
			 */
			using span_t = codec::span_t;
			/**
			 * \~russian
			 * @brief Структура положения в исходном тексте настроек
			 *
			 * @details Вид этот общий у всех кодеков рамки: он несёт номер строки,
			 *          положение в строке и смещение от начала текста. Служит для указания
			 *          места ошибки и для привязки записей к исходному тексту.
			 *
			 * @note Номер строки и положение в строке считаются в знаках Юникода, а
			 *       смещение - в байтах текста, приведённого к UTF-8
			 *
			 * \~english
			 * @brief Structure of the setting's position in the source configuration text
			 *
			 * @details This kind is common to all the codecs of the framework: it carries the line number,
			 *          the position in the line and the offset from the beginning of the text. Serves for
			 *          indicating the place of an error and for binding the records to the source
			 *          text.
			 *
			 * @note The line number and the position in the line are counted in Unicode characters, while
			 *       the offset — in the bytes of the text converted to UTF-8
			 *
			 * \~
			 */
			using location_t = codec::location_t;
			/**
			 * \~russian
			 * @brief Кодировки исходного текста настроек
			 *
			 * @details Текст настроек кодировку не объявляет, и определяется она по метке
			 *          порядка байтов в начале текста; при её отсутствии текст считается записанным
			 *          в UTF-8.
			 *
			 * @note Кодировки однобайтовые - ISO-8859-1, US-ASCII и Windows-1252 - метки
			 *       порядка байтов не имеют вовсе и опознанию не поддаются: принимаются они
			 *       только навязанными извне
			 *
			 * \~english
			 * @brief Encodings of the source settings text
			 *
			 * @details A settings text does not announce its encoding, and it is determined by the byte
			 *          order mark at the beginning of the text; in its absence the text is considered written
			 *          in UTF-8.
			 *
			 * @note The single-byte encodings - ISO-8859-1, US-ASCII and Windows-1252 - have no byte
			 *       order mark at all and cannot be recognized: they are accepted only when imposed
			 *       from outside
			 *
			 * \~
			 */
			using encoding_t = codec::encoding_t;

			/**
			 * \~russian
			 * @brief Класс имени раздела текста настроек
			 *
			 * @details Имя состоит из имени раздела и необязательного имени подраздела.
			 *          Разделены они бывают знаком-разделителем либо кавычками - в зависимости от
			 *          наречия, - но смысл их от записи не зависит.
			 *
			 * @warning Сличать имена следует по паре из раздела и подраздела, а не по
			 *          записи целиком: наречие Git учитывает регистр подраздела и не учитывает
			 *          регистр раздела, и сличение по записи целиком на таких именах расходится
			 *
			 * @note Поля ссылаются на память, принадлежащую разбираемому тексту либо
			 *       хранилищу имён, и живут не дольше их
			 *
			 * @warning Виды свёртки живут ЛИШЬ до следующего события ТОГО ЖЕ РОДА. Ссылаются
			 *          они не на буфер разбора, а на удержанные строки чтения, и оттого остаются
			 *          ЧИТАЕМЫМИ после - но отдают содержимое чужой записи, пришедшей следом. Надзор
			 *          за памятью такого не ловит вовсе: память жива, лгут одни лишь данные. Замерено
			 *          щупом на трёхстах записях с несхожими именами
			 *
			 * @warning Срок этот ИНОЙ, нежели у свёртки свойства: та ссылается на буфер
			 *          разбора и по подаче указывает на память освобождённую - отказ там явен. Здесь
			 *          же ответ правдоподобен, и оттого беда хуже. Держать надлежит копию, а не вид
			 *
			 * \~english
			 * @brief Class of a settings section name
			 *
			 * @details The name consists of the name of the section and of an optional name of a subsection.
			 *          They happen to be separated by a separator character or by quotes — depending on the
			 *          dialect — but their meaning does not depend on the notation.
			 *
			 * @warning The names should be compared by the pair of the section and the subsection rather than by the
			 *          record as a whole: the Git dialect takes the case of a subsection into account and does not take into account
			 *          the case of a section, and a comparison by the record as a whole diverges on such names
			 *
			 * @note The fields refer to the memory belonging to the text being parsed or to
			 *       the storage of the names, and they live no longer than they do
			 *
			 * @warning The views of the fold live ONLY until the next event OF THE SAME KIND. They refer
			 *          not to the parsing buffer, but to the held strings of the reading, and therefore
			 *          remain READABLE after - yet they give away the content of the foreign record which
			 *          came next. Memory supervision does not catch this at all: the memory is alive, only
			 *          the data lie. Measured by a probe on three hundred records with dissimilar names
			 *
			 * @warning This term is DIFFERENT from that of the fold of a property: that one refers to the
			 *          parsing buffer and upon a feed points to memory FREED - a failure there is plain.
			 *          Here, however, the answer is plausible, and for that reason the trouble is worse.
			 *          One ought to hold a copy, not a view
			 *
			 * \~
			 */
			typedef class __AWH_SHARED_EXPORT__ Name {
				public:
					// Имя раздела без имени подраздела
					string_view section;
					// Имя подраздела, пустое при его отсутствии
					string_view subsection;
				public:
					/**
					 * \~russian
					 * @brief Метод проверки совпадения имени
					 *
					 * @param section    имя раздела для сличения
					 * @param subsection имя подраздела для сличения
					 * @return           результат проверки
					 *
					 * \~english
					 * @brief Method of checking the coincidence of a name
					 *
					 * @param section    name of the section for the comparison
					 * @param subsection name of the subsection for the comparison
					 * @return           result of the check
					 *
					 * \~
					 */
					bool is(const string_view section, const string_view subsection = "") const noexcept;
				public:
					/**
					 * \~russian
					 * @brief Оператор сравнения
					 *
					 * @param name имя для сравнения
					 * @return     результат сравнения
					 *
					 * \~english
					 * @brief Comparison operator
					 *
					 * @param name name for the comparison
					 * @return     result of the comparison
					 *
					 * \~
					 */
					bool operator == (const Name & name) const noexcept;
					/**
					 * \~russian
					 * @brief Оператор сравнения
					 *
					 * @param name имя для сравнения
					 * @return     результат сравнения
					 *
					 * \~english
					 * @brief Comparison operator
					 *
					 * @param name name for the comparison
					 * @return     result of the comparison
					 *
					 * \~
					 */
					bool operator != (const Name & name) const noexcept;
				public:
					/**
					 * \~russian
					 * @brief Конструктор класса имени раздела текста настроек
					 *
					 * \~english
					 * @brief Constructor of the class
					 *
					 * \~
					 */
					explicit Name() noexcept;
			} name_t;
			/**
			 * \~russian
			 * @brief Структура свойства раздела текста настроек
			 *
			 * @details Значение выдаётся уже приведённым к окончательному виду: кавычки
			 *          сняты, управляющие последовательности разобраны, строки продолжения склеены,
			 *          обращения к другим значениям подставлены - в объёме, разрешённом настройками.
			 *
			 * @warning Виды свёртки живут ЛИШЬ до следующего обращения к @c next() либо @c feed(). Ссылаются они на
			 *          буфер разбора, и подача его перевыделяет: вид, удержанный прежде, указывает на память
			 *          ОСВОБОЖДЁННУЮ. Надзор за памятью валит это настоящим обращением к освобождённому - замерено
			 *          щупом на трёхстах записях
			 *
			 * @warning Срок этот ИНОЙ, нежели у свёрток имени раздела и примечания: те
			 *          ссылаются на удержанные строки чтения, остаются читаемыми и молча отдают чужое
			 *          содержимое. Держать надлежит копию, а не вид
			 *
			 * \~english
			 * @brief Structure of a text section property in the settings
			 *
			 * @details The value is issued already brought to its final form: the quotes are
			 *          removed, the escape sequences are parsed, the continuation lines are glued together,
			 *          the references to the other values are substituted — in the volume permitted by the settings.
			 *
			 * @warning The views of the fold live ONLY until the next call to @c next() or @c feed(). They refer to
			 *          the parsing buffer, and its feed reallocates it: a view kept before points to memory FREED.
			 *          Memory supervision takes this for a genuine access to freed memory - measured by a probe on
			 *          three hundred records
			 *
			 * @warning This term is DIFFERENT from that of the folds of the section name and the comment:
			 *          those refer to the held strings of the reading, remain readable and silently give
			 *          away the content of another. One ought to hold a copy, not a view
			 *
			 * \~
			 */
			typedef struct __AWH_SHARED_EXPORT__ Property {
				// Признак того, что значение было заключено в кавычки
				bool quoted;
				/**
				 * \~russian
				 * Признак того, что свойство записано добавлением к перечню
				 *
				 * @note Запись «имя[] = значение» принята разбором языка PHP и означает
				 *       добавление к перечню значений, а не замену прежнего. Скобки в
				 *       имени при этом сняты: отличить такое свойство от обычного можно
				 *       лишь настоящим признаком
				 *
				 * \~english
				 * Flag of the property having been written as an addition to a list
				 *
				 * @note The record «name[] = value» is accepted by the parsing of the PHP language and means
				 *       an addition to a list of the values rather than a replacement of the previous one. The brackets in
				 *       the name are thereby removed: such a property can be distinguished from an ordinary one
				 *       only by the present flag
				 *
				 * \~
				 */
				bool append;
				/**
				 * \~russian
				 * Признак того, что свойство записано без разделителя и значения
				 *
				 * @note Наречие Git признаёт такую запись за истину, прочие наречия
				 *       отвечают на неё отказом. Значение такого свойства пусто, и
				 *       отличить его от свойства с пустым значением можно лишь настоящим
				 *       признаком
				 *
				 * \~english
				 * Flag of the property having been written without a separator and a value
				 *
				 * @note The Git dialect recognizes such a record as truth, the other dialects
				 *       answer it with a refusal. The value of such a property is empty, and
				 *       it can be distinguished from a property with an empty value only by the present
				 *       flag
				 *
				 * \~
				 */
				bool valueless;
				// Имя свойства
				string_view key;
				// Значение свойства, приведённое к окончательному виду
				string_view value;
				// Положение свойства в исходном тексте
				location_t location;
				/**
				 * \~russian
				 * @brief Конструктор структуры свойства раздела текста настроек
				 *
				 * \~english
				 * @brief Constructor of the structure
				 *
				 * \~
				 */
				explicit Property() noexcept;
			} property_t;
			/**
			 * \~russian
			 * @brief Структура примечания текста настроек
			 *
			 * @details Примечания в тексте настроек пишет человек, и при перезаписи файла
			 *          их надлежит сохранять: файл настроек без примечаний своему хозяину
			 *          непонятен. Оттого примечание выдаётся событием со всеми своими признаками,
			 *          а не отбрасывается разбором.
			 *
			 * @warning Виды свёртки живут ЛИШЬ до следующего события ТОГО ЖЕ РОДА. Ссылаются
			 *          они не на буфер разбора, а на удержанные строки чтения, и оттого остаются
			 *          ЧИТАЕМЫМИ после - но отдают содержимое чужой записи, пришедшей следом. Надзор
			 *          за памятью такого не ловит вовсе: память жива, лгут одни лишь данные. Замерено
			 *          щупом на трёхстах записях с несхожими именами
			 *
			 * @warning Срок этот ИНОЙ, нежели у свёртки свойства: та ссылается на буфер
			 *          разбора и по подаче указывает на память освобождённую - отказ там явен. Здесь
			 *          же ответ правдоподобен, и оттого беда хуже. Держать надлежит копию, а не вид
			 *
			 * \~english
			 * @brief Structure of the settings text note
			 *
			 * @details The comments in a settings text are written by a human, and at a rewriting of the file
			 *          they ought to be preserved: a settings file without the comments is incomprehensible to its
			 *          owner. Because of that a comment is issued as an event with all its attributes
			 *          rather than being discarded by the parsing.
			 *
			 * @warning The views of the fold live ONLY until the next event OF THE SAME KIND. They refer
			 *          not to the parsing buffer, but to the held strings of the reading, and therefore
			 *          remain READABLE after - yet they give away the content of the foreign record which
			 *          came next. Memory supervision does not catch this at all: the memory is alive, only
			 *          the data lie. Measured by a probe on three hundred records with dissimilar names
			 *
			 * @warning This term is DIFFERENT from that of the fold of a property: that one refers to the
			 *          parsing buffer and upon a feed points to memory FREED - a failure there is plain.
			 *          Here, however, the answer is plausible, and for that reason the trouble is worse.
			 *          One ought to hold a copy, not a view
			 *
			 * \~
			 */
			typedef struct __AWH_SHARED_EXPORT__ Comment {
				// Знак, которым примечание начато
				char marker;
				// Содержимое примечания без начального знака и без пробельной обвязки
				string_view text;
				// Положение примечания в исходном тексте
				location_t location;
				// Расположение примечания в тексте настроек
				placement_t placement;
				/**
				 * \~russian
				 * @brief Конструктор структуры примечания текста настроек
				 *
				 * \~english
				 * @brief Constructor of the structure
				 *
				 * \~
				 */
				explicit Comment() noexcept;
			} comment_t;
			/**
			 * \~russian
			 * @brief Указатель разделов, открытой пробой держимый
			 *
			 * @details Ключ склеен из двух частей — имени раздела и имени подраздела —
			 *          нулевым байтом между ними, приведение регистра частей учитывает
			 *          по своему флагу каждая. Тело ключа до 40 знаков лежит в самом
			 *          слоте, рядом со значением, и сличение при поиске не ходит в чужую
			 *          память; свыше того ключ переносится хранилищем слота. Разыскиваемые
			 *          части не склеиваются в строку: смешивание и сличение идут по частям,
			 *          с приведением регистра на лету.
			 *
			 * \~english
			 * @brief The index of sections, held by an open probing
			 *
			 * @details The key is glued of two parts — the section name and the subsection
			 *          name — with a null byte between them, and the case folding of the parts
			 *          is governed by a flag of its own for each. The body of the key up to 40
			 *          characters lies in the very slot, next to the value, and the comparison
			 *          at a search does not walk into foreign memory; beyond that the key is
			 *          transferred by the storage of the slot. The parts being searched are not
			 *          glued into a string: the mixing and the comparison go part by part, with
			 *          the case folding on the fly.
			 *
			 * \~
			 */
			typedef class __AWH_SHARED_EXPORT__ Index {
				public:
					/**
					 * \~russian
					 * @brief Слот указателя разделов
					 *
					 * \~english
					 * @brief Partition table slot
					 *
					 * \~
					 */
					class Slot;
				public:
					// Количество слотов указателя разделов
					size_t capacity;
					// Количество занятых слотов указателя разделов
					size_t occupied;
				public:
					// Слоты указателя разделов
					class Slot * slots;
				public:
					/**
					 * \~russian
					 * @brief Очистка указателя разделов
					 *
					 * @details Слоты таблицы не освобождаются: пересборка указателей пишет
					 *          ключи на место прежних, и таблица переживает правку дерева
					 *          без нового выделения памяти.
					 *
					 * \~english
					 * @brief Clearing of the index of sections
					 *
					 * @details The slots of the table are not freed: the rebuilding of the indexes writes
					 *          the keys onto the place of the previous ones, and the table survives an editing
					 *          of the tree without a new allocation of the memory.
					 *
					 * \~
					 */
					void clear() noexcept;
					/**
					 * \~russian
					 * @brief Метод пересборки таблицы слотов указателя разделов
					 *
					 * @param wanted требуемое количество слотов
					 *
					 * \~english
					 * @brief Method of the rebuilding of the table of the slots of the index of sections
					 *
					 * @param wanted the required number of the slots
					 *
					 * \~
					 */
					void rehash(const size_t wanted) noexcept;
					/**
					 * \~russian
					 * @brief Метод розыска раздела по частям имени
					 *
					 * @param first  имя разыскиваемого раздела
					 * @param lowerF признак приведения имени раздела к нижнему регистру
					 * @param second имя разыскиваемого подраздела
					 * @param lowerS признак приведения имени подраздела к нижнему регистру
					 * @return       порядковый номер найденного раздела либо обозначение отсутствующего
					 *
					 * \~english
					 * @brief Method of the search of a section by the parts of the name
					 *
					 * @param first  name of the section being searched
					 * @param lowerF flag of folding the section name to the lower case
					 * @param second name of the subsection being searched
					 * @param lowerS flag of folding the subsection name to the lower case
					 * @return       ordinal number of the section found or the designation of an absent one
					 *
					 * \~
					 */
					uint32_t locate(const string_view first, const bool lowerF, const string_view second, const bool lowerS) const noexcept;
					/**
					 * \~russian
					 * @brief Метод установки раздела частями имени
					 *
					 * @param first  имя устанавливаемого раздела
					 * @param lowerF признак приведения имени раздела к нижнему регистру
					 * @param second имя устанавливаемого подраздела
					 * @param lowerS признак приведения имени подраздела к нижнему регистру
					 * @param value  порядковый номер устанавливаемого раздела
					 * @return       признак того, что раздел установлен этой установкой
					 *
					 * \~english
					 * @brief Method of setting a section by the parts of the name
					 *
					 * @param first  name of the section being set
					 * @param lowerF flag of folding the section name to the lower case
					 * @param second name of the subsection being set
					 * @param lowerS flag of folding the subsection name to the lower case
					 * @param value  ordinal number of the section being set
					 * @return       flag of the section having been set by this very setting
					 *
					 * \~
					 */
					bool emplace(const string_view first, const bool lowerF, const string_view second, const bool lowerS, const uint32_t value) noexcept;
				public:
					/**
					 * \~russian
					 * @brief Оператор присваивания перемещением
					 *
					 * @param index перемещаемый указатель разделов
					 * @return      приёмник присваивания
					 *
					 * \~english
					 * @brief Move assignment operator
					 *
					 * @param index the index of sections being moved
					 * @return      the receiver of the assignment
					 *
					 * \~
					 */
					Index & operator = (Index && index) noexcept;
					/**
					 * \~russian
					 * @brief Оператор присваивания копированием
					 *
					 * @param index копируемый указатель разделов
					 * @return      приёмник присваивания
					 *
					 * \~english
					 * @brief Copy assignment operator
					 *
					 * @param index the index of sections being copied
					 * @return      the receiver of the assignment
					 *
					 * \~
					 */
					Index & operator = (const Index & index) noexcept;
				public:
					/**
					 * \~russian
					 * @brief Конструктор класса Указатель разделов, открытой пробой держимый
					 *
					 * \~english
					 * @brief Constructor of the class
					 *
					 * \~
					 */
					explicit Index() noexcept;
					/**
					 * \~russian
					 * @brief Конструктор перемещения
					 *
					 * @param index перемещаемый указатель разделов
					 *
					 * \~english
					 * @brief Move constructor
					 *
					 * @param index the index of sections being moved
					 *
					 * \~
					 */
					Index(Index && index) noexcept;
					/**
					 * \~russian
					 * @brief Конструктор копирования
					 *
					 * @param index копируемый указатель разделов
					 *
					 * \~english
					 * @brief Copy constructor
					 *
					 * @param index the index of sections being copied
					 *
					 * \~
					 */
					Index(const Index & index) noexcept;
					/**
					 * \~russian
					 * @brief Деструктор класса Указатель разделов, открытой пробой держимый
					 *
					 * \~english
					 * @brief Destructor of the class
					 *
					 * \~
					 */
					~Index() noexcept;
			} index_t;
			/**
			 * \~russian
			 * @brief Перечень объявлений свойства, слотом держимый
			 *
			 * @details Перечень мал — свойство в одном разделе объявляется единожды или
			 *          изредка повтором, — и порядковые номера записей лежат в самом слоте
			 *          числом до четырёх, без отдельного выделения; свыше того перечень
			 *          переносится хранилищем слота. Вид на перечень выдаётся поверх
			 *          слота и владельца не имеет.
			 *
			 * \~english
			 * @brief The list of the declarations of a property, held by the slot
			 *
			 * @details The list is small — a property within one section is declared once or
			 *          rarely by a repetition, — and the ordinal numbers of the records lie in
			 *          the very slot, up to four of them, without a separate allocation; beyond
			 *          that the list is transferred by the storage of the slot. The view onto
			 *          the list is issued over the slot and owns nothing.
			 *
			 * \~
			 */
			typedef class __AWH_SHARED_EXPORT__ Records {
				public:
					/**
					 * \~russian
					 * @brief Вид на перечень объявлений свойства
					 *
					 * @details Вид не владеет данными: покуда слот жив, перечень читаем, при
					 *          перестроении указателей прежние виды теряют силу.
					 *
					 * \~english
					 * @brief The view onto the list of the declarations of a property
					 *
					 * @details The view does not own the data: while the slot lives, the list is
					 *          readable, and at the rebuilding of the indexes the former views
					 *          lose their force.
					 *
					 * \~
					 */
					typedef struct __AWH_SHARED_EXPORT__ Group {
						// Порядковые номера записей перечня объявлений
						const uint32_t * items;
						// Количество записей перечня объявлений
						size_t count;
						/**
						 * \~russian
						 * @brief Метод получения количества записей перечня
						 *
						 * @return количество записей перечня объявлений
						 *
						 * \~english
						 * @brief Method of getting the number of the records of the list
						 *
						 * @return the number of the records of the list of declarations
						 *
						 * \~
						 */
						size_t size() const noexcept;
						/**
						 * \~russian
						 * @brief Метод проверки перечня объявлений на пустоту
						 *
						 * @return признак пустого перечня объявлений
						 *
						 * \~english
						 * @brief Method of checking the list of declarations for emptiness
						 *
						 * @return flag of the list of declarations being empty
						 *
						 * \~
						 */
						bool empty() const noexcept;
						/**
						 * \~russian
						 * @brief Метод получения порядкового номера записи перечня
						 *
						 * @param index порядковый номер записи перечня объявлений
						 * @return      порядковый номер записи дерева настроек
						 *
						 * \~english
						 * @brief Method of getting the ordinal number of a record of the list
						 *
						 * @param index ordinal number of the record of the list of declarations
						 * @return      ordinal number of the record of the settings tree
						 *
						 * \~
						 */
						uint32_t operator [] (const size_t index) const noexcept;
						/**
						 * \~russian
						 * @brief Метод получения начала перечня объявлений
						 *
						 * @return адрес первой записи перечня объявлений
						 *
						 * \~english
						 * @brief Method of getting the beginning of the list of declarations
						 *
						 * @return address of the first record of the list of declarations
						 *
						 * \~
						 */
						const uint32_t * begin() const noexcept;
						/**
						 * \~russian
						 * @brief Метод получения конца перечня объявлений
						 *
						 * @return адрес за последней записью перечня объявлений
						 *
						 * \~english
						 * @brief Method of getting the end of the list of declarations
						 *
						 * @return address past the last record of the list of declarations
						 *
						 * \~
						 */
						const uint32_t * end() const noexcept;
					} group_t;
				public:
					/**
					 * \~russian
					 * @brief Слот указателя свойств
					 *
					 * \~english
					 * @brief Property pointer slot
					 *
					 * \~
					 */
					class Slot;
				public:
					// Количество слотов указателя свойств
					size_t capacity;
					// Количество занятых слотов указателя свойств
					size_t occupied;
					// Количество слотов снятых свойств указателя
					size_t buried;
				public:
					// Слоты указателя свойств
					class Slot * slots;
				public:
					/**
					 * \~russian
					 * @brief Очистка указателя свойств
					 *
					 * @details Слоты таблицы не освобождаются: пересборка указателей пишет
					 *          ключи и перечни на место прежних, и таблица переживает правку
					 *          дерева без нового выделения памяти.
					 *
					 * \~english
					 * @brief Clearing of the index of properties
					 *
					 * @details The slots of the table are not freed: the rebuilding of the indexes writes
					 *          the keys and the lists onto the place of the previous ones, and the table
					 *          survives an editing of the tree without a new allocation of the memory.
					 *
					 * \~
					 */
					void clear() noexcept;
					/**
					 * \~russian
					 * @brief Метод пересборки таблицы слотов указателя свойств
					 *
					 * @param wanted требуемое количество слотов
					 *
					 * \~english
					 * @brief Method of the rebuilding of the table of the slots of the index of properties
					 *
					 * @param wanted the required number of the slots
					 *
					 * \~
					 */
					void rehash(const size_t wanted) noexcept;
					/**
					 * \~russian
					 * @brief Метод розыска перечня объявлений свойства
					 *
					 * @param section порядковый номер раздела, которому свойство принадлежит
					 * @param key     имя разыскиваемого свойства
					 * @param lower   признак приведения имени свойства к нижнему регистру
					 * @param result  вид на перечень объявлений при успехе розыска
					 * @return        признак того, что перечень объявлений разыскан
					 *
					 * \~english
					 * @brief Method of the search of the list of the declarations of a property
					 *
					 * @param section ordinal number of the section the property belongs to
					 * @param key     name of the property being searched
					 * @param lower   flag of folding the property name to the lower case
					 * @param result  view onto the list of declarations at the success of the search
					 * @return        flag of the list of declarations having been found
					 *
					 * \~
					 */
					bool locate(const uint32_t section, const string_view key, const bool lower, group_t & result) const noexcept;
					/**
					 * \~russian
					 * @brief Метод добавления записи к перечню объявлений свойства
					 *
					 * @param section порядковый номер раздела, которому свойство принадлежит
					 * @param key     имя свойства
					 * @param lower   признак приведения имени свойства к нижнему регистру
					 * @param record  добавляемый порядковый номер записи дерева настроек
					 * @return        вид на перечень объявлений свойства после добавления
					 *
					 * \~english
					 * @brief Method of adding a record to the list of the declarations of a property
					 *
					 * @param section ordinal number of the section the property belongs to
					 * @param key     name of the property
					 * @param lower   flag of folding the property name to the lower case
					 * @param record  ordinal number of the record of the settings tree being added
					 * @return        view onto the list of the declarations of the property after the adding
					 *
					 * \~
					 */
					group_t append(const uint32_t section, const string_view key, const bool lower, const uint32_t record) noexcept;
					/**
					 * \~russian
					 * @brief Метод снятия свойства из указателя свойств
					 *
					 * @details Снятый слот помечается могильником, а не освобождается: проба
					 *          линейная, и выброшенный слот оборвал бы цепочку розыска
					 *          стоящих за ним. Могильники снимаются пересборкой таблицы.
					 *
					 * @param section порядковый номер раздела, которому свойство принадлежит
					 * @param key     имя снимаемого свойства
					 * @param lower   признак приведения имени свойства к нижнему регистру
					 * @return        признак того, что свойство снято этим снятием
					 *
					 * \~english
					 * @brief Method of dropping a property out of the index of properties
					 *
					 * @details The dropped slot is marked by a tombstone, and is not freed: the probe
					 *          is linear, and a slot thrown out would break the chain of the search of
					 *          those standing behind it. The tombstones are dropped by the rebuilding
					 *          of the table.
					 *
					 * @param section ordinal number of the section the property belongs to
					 * @param key     name of the property being dropped
					 * @param lower   flag of folding the property name to the lower case
					 * @return        flag of the property having been dropped by this very dropping
					 *
					 * \~
					 */
					bool remove(const uint32_t section, const string_view key, const bool lower) noexcept;
				public:
					/**
					 * \~russian
					 * @brief Оператор присваивания перемещением
					 *
					 * @param records перемещаемый указатель свойств
					 * @return        приёмник присваивания
					 *
					 * \~english
					 * @brief Move assignment operator
					 *
					 * @param records the index of properties being moved
					 * @return        the receiver of the assignment
					 *
					 * \~
					 */
					Records & operator = (Records && records) noexcept;
					/**
					 * \~russian
					 * @brief Оператор присваивания копированием
					 *
					 * @param records копируемый указатель свойств
					 * @return        приёмник присваивания
					 *
					 * \~english
					 * @brief Copy assignment operator
					 *
					 * @param records the index of properties being copied
					 * @return        the receiver of the assignment
					 *
					 * \~
					 */
					Records & operator = (const Records & records) noexcept;
				public:
					/**
					 * \~russian
					 * @brief Конструктор класса Перечень объявлений свойства, слотом держимый
					 *
					 * \~english
					 * @brief Constructor of the class
					 *
					 * \~
					 */
					explicit Records() noexcept;
					/**
					 * \~russian
					 * @brief Конструктор перемещения
					 *
					 * @param records перемещаемый указатель свойств
					 *
					 * \~english
					 * @brief Move constructor
					 *
					 * @param records the index of properties being moved
					 *
					 * \~
					 */
					Records(Records && records) noexcept;
					/**
					 * \~russian
					 * @brief Конструктор копирования
					 *
					 * @param records копируемый указатель свойств
					 *
					 * \~english
					 * @brief Copy constructor
					 *
					 * @param records the index of properties being copied
					 *
					 * \~
					 */
					Records(const Records & records) noexcept;
					/**
					 * \~russian
					 * @brief Деструктор класса Перечень объявлений свойства, слотом держимый
					 *
					 * \~english
					 * @brief Destructor of the class
					 *
					 * \~
					 */
					~Records() noexcept;
			} records_t;

			/**
			 * \~russian
			 * @brief Функция получения описания кода ошибки разбора
			 *
			 * @param error код ошибки разбора
			 * @return      описание кода ошибки на английском языке
			 *
			 * \~english
			 * @brief Function of getting the description of an error code of the parsing
			 *
			 * @param error error code of the parsing
			 * @return      description of the error code in the English language
			 *
			 * \~
			 */
			__AWH_SHARED_EXPORT__ const char * message(const error_t error) noexcept;
			/**
			 * \~russian
			 * @brief Функция получения названия кодировки
			 *
			 * @param encoding кодировка исходного текста
			 * @return         общепринятое название кодировки
			 *
			 * \~english
			 * @brief Function of getting the name of an encoding
			 *
			 * @param encoding encoding of the source text
			 * @return         commonly accepted name of the encoding
			 *
			 * \~
			 */
			__AWH_SHARED_EXPORT__ const char * name(const encoding_t encoding) noexcept;
			/**
			 * \~russian
			 * @brief Функция определения кодировки по её названию
			 *
			 * @param text название кодировки в любом регистре
			 * @return     определённая кодировка исходного текста
			 *
			 * \~english
			 * @brief Function of determining an encoding by its name
			 *
			 * @param text name of the encoding in any case
			 * @return     determined encoding of the source text
			 *
			 * \~
			 */
			__AWH_SHARED_EXPORT__ encoding_t encoding(const string_view text) noexcept;
			/**
			 * \~russian
			 * @brief Функция проверки знака на признак начала примечания
			 *
			 * @warning Приговор здесь один: ПРИНАДЛЕЖИТ ли знак набору признаваемых.
			 *          Начинает ли он примечание в разбираемом тексте, посредник не знает и
			 *          знать не может: у него на входе один знак - ни места его в строке, ни
			 *          настроек. Читающий же судит по трём: примечание в конце строки
			 *          признаётся лишь при `inlineComments`, знак признаётся началом лишь
			 *          стоящим первым либо отделённым пробельным знаком при `spacedComments`.
			 *          Замер: `commented(';')` истинен всегда, а строка «k = a;b» умолчанием
			 *          даёт значение «a;b» целиком, при `inlineComments` - тоже «a;b», при
			 *          `inlineComments` без `spacedComments` - «a», а «k = a ;b» при
			 *          `inlineComments` - «a». Приговор посредника и приговор кодека совпали
			 *          в одном случае из четырёх
			 *
			 * @param letter проверяемый знак
			 * @param marker признаваемые знаки начала примечания
			 * @return       результат проверки
			 *
			 * \~english
			 * @brief Function of checking a character for being the beginning of a comment
			 *
			 * @warning The verdict here is one: whether the character BELONGS to the set of recognized
			 *          ones. Whether it begins a comment in the text being parsed, the intermediary neither
			 *          knows nor can know: at its input there is a single character - neither its place in
			 *          the line, nor the settings. The reading, however, judges by three things: a comment at
			 *          the end of a line is recognized only under `inlineComments`, the character is
			 *          recognized as a beginning only when standing first or separated by a whitespace
			 *          character under `spacedComments`. Measurement: `commented(';')` is true always, and
			 *          the line «k = a;b» by default gives the value «a;b» in full, under `inlineComments`
			 *          - also «a;b», under `inlineComments` without `spacedComments` - «a», and «k = a ;b»
			 *          under `inlineComments` - «a». The verdict of the intermediary and the verdict of the
			 *          codec coincided in one case out of four
			 *
			 * @param letter character being checked
			 * @param marker recognized characters of the beginning of a comment
			 * @return       result of the check
			 *
			 * \~
			 */
			__AWH_SHARED_EXPORT__ bool commented(const char letter, const marker_t marker) noexcept;
			/**
			 * \~russian
			 * @brief Функция проверки знака на признак разделителя имени и значения
			 *
			 * @warning Приговор здесь один: ПРИНАДЛЕЖИТ ли знак набору признаваемых.
			 *          Отделяет ли он имя от значения в разбираемом тексте, посредник не знает:
			 *          читающий берёт ПЕРВЫЙ такой знак строки, а всё, что за ним, есть
			 *          значение. Замер: `separated('=')` истинен всегда, а строка «k = a = b»
			 *          даёт свойству «k» значение «a = b» - второй знак есть данные
			 *
			 * @param letter    проверяемый знак
			 * @param separator признаваемые знаки разделителя имени и значения
			 * @return          результат проверки
			 *
			 * \~english
			 * @brief Function of checking a character for being a separator of a name and a value
			 *
			 * @warning The verdict here is one: whether the character BELONGS to the set of recognized
			 *          ones. Whether it separates the name from the value in the text being parsed, the
			 *          intermediary does not know: the reader takes the FIRST such character of the line,
			 *          and all that is behind it is the value. Measurement: `separated('=')` is true
			 *          always, and the line «k = a = b» gives the property «k» the value «a = b» - the
			 *          second character is data
			 *
			 * @param letter    character being checked
			 * @param separator recognized characters of the separator of a name and a value
			 * @return          result of the check
			 *
			 * \~
			 */
			__AWH_SHARED_EXPORT__ bool separated(const char letter, const separator_t separator) noexcept;
			/**
			 * \~russian
			 * @brief Функция получения знака конца строки
			 *
			 * @param newline вид знака конца строки
			 * @return        последовательность знаков конца строки
			 *
			 * \~english
			 * @brief Function of getting the line ending character
			 *
			 * @param newline kind of the line ending character
			 * @return        sequence of the line ending characters
			 *
			 * \~
			 */
			__AWH_SHARED_EXPORT__ string_view newline(const newline_t newline) noexcept;
			/**
			 * \~russian
			 * @brief Функция разбора целого числа со знаком из значения свойства
			 *
			 * @details Пробельная обвязка по краям отбрасывается, а разобрано обязано быть
			 *          всё значение целиком: остаток за числом считается отказом. Разбор ведётся
			 *          по правилам местности «C» и от установленной в приложении местности не зависит.
			 *
			 * @param text   разбираемое значение свойства
			 * @param result ссылка на результат разбора
			 * @return       признак успешного разбора
			 *
			 * \~english
			 * @brief Function of parsing a signed integer from the value of a property
			 *
			 * @details The whitespace padding at the edges is discarded, while the whole value as a whole is obliged to be
			 *          parsed: a remainder after the number is considered a refusal. The parsing is conducted
			 *          by the rules of the «C» locale and does not depend on the locale set in the application.
			 *
			 * @param text   value of the property being parsed
			 * @param result reference to the result of the parsing
			 * @return       flag of a successful parsing
			 *
			 * \~
			 */
			__AWH_SHARED_EXPORT__ bool integer(const string_view text, int64_t & result) noexcept;
			/**
			 * \~russian
			 * @brief Функция разбора целого числа без знака из значения свойства
			 *
			 * @param text   разбираемое значение свойства
			 * @param result ссылка на результат разбора
			 * @return       признак успешного разбора
			 *
			 * \~english
			 * @brief Function of parsing an unsigned integer from the value of a property
			 *
			 * @param text   value of the property being parsed
			 * @param result reference to the result of the parsing
			 * @return       flag of a successful parsing
			 *
			 * \~
			 */
			__AWH_SHARED_EXPORT__ bool integer(const string_view text, uint64_t & result) noexcept;
			/**
			 * \~russian
			 * @brief Функция разбора числа с плавающей точкой из значения свойства
			 *
			 * @details Разбор совпадает с разбором функции strtod в местности «C» вплоть до
			 *          последнего бита мантиссы.
			 *
			 * @param text   разбираемое значение свойства
			 * @param result ссылка на результат разбора
			 * @return       признак успешного разбора
			 *
			 * \~english
			 * @brief Function of parsing a floating-point number from the value of a property
			 *
			 * @details The parsing coincides with the parsing of the strtod function in the «C» locale down to
			 *          the last bit of the mantissa.
			 *
			 * @param text   value of the property being parsed
			 * @param result reference to the result of the parsing
			 * @return       flag of a successful parsing
			 *
			 * \~
			 */
			__AWH_SHARED_EXPORT__ bool real(const string_view text, double & result) noexcept;
			/**
			 * \~russian
			 * @brief Функция разбора логического значения из значения свойства
			 *
			 * @details Записи «yes», «no», «on» и «off» признаются наравне с «true» и
			 *          «false», пока не запрошена строгая запись. Расширенная запись взята
			 *          умолчанием намеренно: в текстах настроек она встречается чаще строгой, и
			 *          отказ на «on» удивил бы всякого, кто такой файл писал руками.
			 *
			 * @param text   разбираемое значение свойства
			 * @param result ссылка на результат разбора
			 * @param forms  признаваемая запись логического значения
			 * @return       признак успешного разбора
			 *
			 * \~english
			 * @brief Function of parsing a logical value from the value of a property
			 *
			 * @details The records «yes», «no», «on» and «off» are recognized on a par with «true» and
			 *          «false» until the strict notation is requested. The extended notation has been taken as the
			 *          default deliberately: in the settings texts it is met more often than the strict one, and
			 *          a refusal on «on» would surprise anyone who has written such a file by hand.
			 *
			 * @param text   value of the property being parsed
			 * @param result reference to the result of the parsing
			 * @param forms  recognized notation of a logical value
			 * @return       flag of a successful parsing
			 *
			 * \~
			 */
			__AWH_SHARED_EXPORT__ bool boolean(const string_view text, bool & result, const boolean_t forms = boolean_t::EXTENDED) noexcept;
			/**
			 * \~russian
			 * @brief Шаблон Функции разбора числа из значения свойства
			 *
			 * @tparam T тип числа результата разбора
			 *
			 * \~english
			 * @brief Template for functions that parse a number from a property value
			 *
			 * @tparam T number type of the parsing result
			 *
			 * \~
			 */
			template <typename T>
			/**
			 * \~russian
			 * @brief Функция разбора числа из значения свойства
			 *
			 * @details Отказом разбор завершается лишь тогда, когда значение числом не
			 *          является вовсе. Запись значения разбору не указ: дробная запись извлекается
			 *          и целым видом, а целая - и дробным. Тип определяется запрошенным типом
			 *          результата, отдельного указания не требуя.
			 *
			 * @details Дробное, извлекаемое целым видом, округляется по правилам математики
			 *          с уводом половины от нуля: `1.5` выдаётся двойкой, а `-1.5` - минус двойкой.
			 *          Целое, за отрезок затребованного вида выходящее, переносится младшими
			 *          разрядами, а дробное вне его пределов выдаётся пределом: приведение такое
			 *          стандарт зовёт неопределённым поведением, а неопределённого поведения в
			 *          кодеке не будет.
			 *
			 * @note Прежде разбор вёлся с проверкой выхода за пределы запрошенного типа, и
			 *       значение, в тип не помещающееся, отвергалось. Отменено решением
			 *       20.08.2026: договор извлечения общий у всех кодеков рамки, а приведение
			 *       языка не отказывает нигде
			 *
			 * @note Перечень поддерживаемых типов задан заранее и порождается явно в
			 *       файле реализации: логический тип, целые числа со знаком и без знака
			 *       разрядностью от восьми до шестидесяти четырёх, а также числа с плавающей
			 *       точкой одинарной и двойной точности. Запрос иного типа отвечает отказом
			 *       сборки, а не молчаливым приведением
			 *
			 * @param text   разбираемое значение свойства
			 * @param result ссылка на результат разбора
			 * @param forms  признаваемая запись логического значения
			 * @return       признак успешного разбора
			 *
			 * \~english
			 * @brief Function of parsing a number from the value of a property
			 *
			 * @details The parsing ends with a refusal only when the value is not a number at all.
			 *          The notation of the value is not a directive to the parsing: a fractional notation is extracted
			 *          also as an integer kind, and an integer one — also as a fractional. The type
			 *          is determined by the requested type of the result without requiring a separate indication.
			 *
			 * @details A fractional number extracted as an integer kind is rounded by the rules of mathematics
			 *          with a half taken away from zero: `1.5` is issued as a two, while `-1.5` — as a minus two.
			 *          An integer going beyond the range of the requested kind is carried over by the lower bits,
			 *          while a fractional one beyond its limits is issued as the limit: such a conversion is called
			 *          an undefined behaviour by the standard, and there will be no undefined behaviour in the codec.
			 *
			 * @note Formerly the parsing was conducted with a check of going beyond the bounds of the
			 *       requested type, and a value not fitting into the type was rejected. It was cancelled
			 *       by a decision of 2026-08-20: the contract of extraction is common to all the codecs of
			 *       the framework, and a conversion by the language refuses nowhere
			 *
			 * @note The list of the supported types is given beforehand and is generated explicitly in
			 *       the implementation file: the logical type, the signed and unsigned integers
			 *       of a width from eight to sixty-four bits, and also the floating-point
			 *       numbers of a single and a double precision. A request of another type answers with a refusal
			 *       of the build rather than with a silent conversion
			 *
			 * @param text   value of the property being parsed
			 * @param result reference to the result of the parsing
			 * @param forms  recognized notation of a logical value
			 * @return       flag of a successful parsing
			 *
			 * \~
			 */
			__AWH_SHARED_EXPORT__ bool numeric(const string_view text, T & result, const boolean_t forms = boolean_t::EXTENDED) noexcept;
		};
	};
};

/**
 * Возвращаем системные макросы потребителю библиотеки:
 * имена, подавленные в начале файла, снова принадлежат ему
 */
#include "../../sys/macro/restore.hpp"

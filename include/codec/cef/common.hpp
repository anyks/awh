/**
 * @file common.hpp
 * @date 2026-09-04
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
 * @brief Заголовочный файл общих определений контейнера CEF — коды ошибок разбора, виды событий чтения,
 *        области записи, строгость сличения со словарём расширений, виды значений словаря, правила
 *        обращения с пустым значением и с вложенностью, пределы разбора и положение в исходном тексте
 *
 * \~english
 * @brief Header file of the common definitions of the CEF container — the error codes of the parsing, the kinds of the events of the reading,
 *        the areas of a record, the strictness of the matching against the dictionary of the extensions, the kinds of the values of the dictionary, the rules
 *        of the treatment of an empty value and of a nesting, the limits of the parsing and the position in the source text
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
 * Подключаем заголовочный файл модуля
 */
#include "../value.hpp"

/**
 * Подключаем заголовочный файл проекта
 */
#include "../../sys/macro/global.hpp"

/**
 * Подавляем системные макросы, занявшие имена членов перечислений ниже:
 * DELETE и ERROR у MS Windows, IP и TIMESTAMP у Sun Solaris.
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
		 * @brief Пространство имён контейнера CEF
		 *
		 * @details Разбор и запись событий безопасности в записи Common Event Format,
		 *          описанной ArcSight: необязательной приставки syslog, заголовка из семи полей,
		 *          отделённых прямой чертой, и расширения из пар «ключ=значение», отделённых пробелом.
		 *
		 * @par Намеренные решения
		 *
		 *      Перечисленное ниже не является пробелом реализации: это очерченные границы
		 *      задачи, и каждое из решений закреплено проверочным испытанием
		 *
		 * @li **Заголовок и расширение суть РАЗНЫЕ области с разным экранированием.**
		 *     Описание требует отменять в заголовке прямую черту и обратную косую, а в
		 *     расширении - знак равенства, и прямо оговаривает, что черта и косая в
		 *     расширении отмены не требуют, а знак равенства в заголовке не требует её
		 *     тоже. Свести обе области к одному правилу значило бы разбирать неверно обе,
		 *     оттого области разделены и в разборе, и в дереве
		 *
		 * @li **Обход по пути выдаёт СЫРЫЕ ключи, а сведённые имена берутся вторым
		 *     ходом.** Запись есть источник, и потребитель, идущий по пути, обязан видеть
		 *     то, что в записи стоит: «cs1» и «cs1Label» порознь. Сведение пары
		 *     «cs1Label=IDSClass» с «cs1=not-suspicious» в поле с человеческим именем есть
		 *     ПЕРЕВОД, а не разбор, и совершать его молча значило бы отдавать потребителю
		 *     запись, которой в источнике не было. Невыбранное при этом достижимо: длинные
		 *     имена словаря и сведённые метки выдаются отдельными ходами
		 *
		 * @li **Пустое значение есть пустая последовательность знаков.** Запись «cs3=»
		 *     описанием не оговорена вовсе - ни разрешена, ни запрещена, - но в живых
		 *     журналах обычна и образует пару с «cs3Label=CVEID». Обратить её в логическую
		 *     истину значило бы отдать потребителю утверждение, какого в записи не было, и
		 *     лишить его различия «поле пусто» и «поле установлено»; оттого умолчание -
		 *     последовательность знаков, а иные толкования берутся настройкой
		 *
		 * @li **Пустое значение и отсутствие значения запись CEF НЕ различает.** Ключа
		 *     без знака равенства в расширении не бывает, а значения, означающего пустоту,
		 *     наподобие `null` записи JSON, у CEF нет вовсе. Оттого сброс значения выдаёт
		 *     «cs3=» и от поля, пустым записанного в источнике, неотличим; различие «поле
		 *     есть - поля нет» несёт снос пары целиком
		 *
		 * @li **Повтор ключа даёт ОДИН потомок перечнем.** В живых журналах ключ
		 *     повторяется - «ad.prog-id» трижды подряд, «deviceExternalId» дважды, - и
		 *     терять повтор молча нельзя. Устройство взято у кодека INI, где оно уже
		 *     измерено: обход остаётся замкнутым числовыми звеньями пути
		 *
		 * @li **Дерева произвольной глубины у записи CEF нет.** Глубина ограничена
		 *     устройством самой записи: приставка, заголовок, расширение - и всё. Это
		 *     граница формата, а не недоделка кодека; при записи же дерева обратно
		 *     вложенное значение обращается по правилу, настройкой заданному, а не молча
		 *
		 * @li **Разбор пар «ключ=значение» ведётся собственным ходом читателя
		 *     `Reader::extensions`.** Устройство его рассчитано на записи вида CEF: значение
		 *     может нести разделитель записей и кончается перед разделителем ключа следующей
		 *     записи, последняя запись занимает весь остаток, знак считается отменённым при
		 *     нечётном числе предшествующих косых
		 *
		 * @li **Опознание вида значения ведётся словарём, а не угадыванием.** Вид поля
		 *     берётся из словаря расширений по ключу; строгость сличения задаётся
		 *     настройкой. Угадывание вида по виду знаков порождает разночтения: «011»
		 *     разбирается то восьмеричным, то десятичным, а «1.10» числом теряет разряд
		 *
		 * @li **Приведения кодировок кодек не ведёт вовсе.** Описание ArcSight требует
		 *     записи в UTF-8 прямо и иных кодировок не допускает, оттого ни опознания
		 *     кодировки, ни перевода из неё здесь нет - в отличие от кодеков INI, CSV и
		 *     XML, где кодировка исходного текста ничем не задана и потому опознаётся.
		 *     Настройка кодировки была бы обещанием, каким ничто не отвечает: заведённая
		 *     по образцу соседей, она НЕ читалась ни одним местом разбора, и снята она
		 *     именно поэтому
		 *
		 * @li **Внешних обращений разбор не совершает.** Ни к файловой системе, ни к
		 *     сети: разрешение имён устройств, поиск словарей и проверка подписей в задачу
		 *     кодека не входят
		 *
		 * \~english
		 * @brief CEF container namespace
		 *
		 * @details The parsing and the writing of the events of security in the Common Event Format record
		 *          described by ArcSight: of the optional syslog prefix, of the header of seven fields
		 *          separated by a vertical bar, and of the extension of the pairs «key=value» separated by a space.
		 *
		 * @par Deliberate decisions
		 *
		 *      What is listed below is not a gap of the implementation: these are the outlined boundaries of the
		 *      task, and each of the decisions is fixed by a verifying test
		 *
		 * @li **The header and the extension are DIFFERENT areas with different escaping.**
		 *     The specification requires escaping the vertical bar and the backslash in the header, and
		 *     the equals sign in the extension, and it states explicitly that the bar and the backslash in the
		 *     extension require no escaping, and that the equals sign in the header requires none either.
		 *     To reduce both areas to one rule would mean to parse both of them wrongly
		 *
		 * @li **A traversal by a path issues the RAW keys, while the reduced names are taken by a second
		 *     method.** The record is the source, and a consumer going by a path must see
		 *     what stands in the record: «cs1» and «cs1Label» separately. The reduction of the pair
		 *     «cs1Label=IDSClass» with «cs1=not-suspicious» into a field with a human-readable name is a
		 *     TRANSLATION rather than a parsing, and to perform it silently would mean to give the consumer
		 *     a record that was not in the source. What is not chosen remains reachable: the long
		 *     names of the dictionary and the reduced labels are issued by separate methods
		 *
		 * @li **An empty value is an empty sequence of characters.** The record «cs3=»
		 *     is not stipulated by the specification at all — neither allowed nor forbidden — but in the living
		 *     logs it is common and forms a pair with «cs3Label=CVEID». To turn it into a logical
		 *     truth would mean to give the consumer an assertion that was not in the record, and
		 *     to deprive him of the distinction «the field is empty» and «the field is set»; therefore the default is
		 *     a sequence of characters, while other interpretations are taken by a setting
		 *
		 * @li **The CEF record does NOT distinguish an empty value from an absence of a value.** A key
		 *     without an equals sign does not occur in an extension, while a value meaning emptiness,
		 *     like the `null` of the JSON notation, does not exist in CEF at all. Therefore a resetting of a value issues
		 *     «cs3=» and is indistinguishable from a field written empty in the source; the distinction «the field
		 *     exists — the field does not» is carried by the erasing of the pair as a whole
		 *
		 * @li **A repetition of a key gives ONE descendant as a list.** In the living logs a key
		 *     repeats itself — «ad.prog-id» three times in a row, «deviceExternalId» twice — and
		 *     the repetition cannot be lost silently. The construction is taken from the INI codec, where it is
		 *     already measured: the traversal remains closed by the numeric links of a path
		 *
		 * @li **A tree of an arbitrary depth does not exist in a CEF record.** The depth is limited by
		 *     the construction of the record itself: the prefix, the header, the extension — and that is all. This is
		 *     a boundary of the format rather than an incompleteness of the codec; when the tree is written back,
		 *     a nested value is turned by the rule given by a setting, and not silently
		 *
		 * @li **The parsing of the pairs «key=value» is conducted by the own method of the reader
		 *     `Reader::extensions`.** Its construction is designed for the records of the CEF kind: a value may
		 *     carry the separator of records and ends before the separator of the key of the next record,
		 *     the last record occupies the whole remainder, and a sign counts as escaped when an odd number
		 *     of the backslashes precedes it
		 *
		 * @li **The recognition of the kind of a value is conducted by a dictionary rather than by a guessing.**
		 *     The kind of a field is taken from the dictionary of the extensions by the key, and the strictness
		 *     of the matching is given by a setting. A guessing of the kind by the appearance of the characters
		 *     produces misreadings: «011» is parsed now as octal, now as decimal, and «1.10» as a number loses
		 *     a digit
		 *
		 * @li **The codec performs NO conversions of encodings.** The description of ArcSight requires the writing
		 *     in UTF-8 outright and admits no other encoding, so here there is neither the recognition of an encoding
		 *     nor a translation from it — unlike the INI, CSV and XML codecs, where the encoding of the source text
		 *     is fixed by nothing and therefore is recognised. A setting of the encoding would be a promise to which
		 *     nothing answers: introduced by the pattern of the neighbours, it was NOT read by a single place of the
		 *     parsing, and it has been removed for that very reason
		 *
		 * @li **The parsing performs no external calls.** Neither to the file system nor to the network: the resolution
		 *     of the device names, the search of the dictionaries and the verification of the signatures are not part
		 *     of the task of the codec
		 *
		 * \~
		 */
		namespace cef {
			/**
			 * \~russian
			 * @brief Наивысшая редакция описания записи, разбору ведомая
			 *
			 * @details Описание ArcSight знает редакцию 0, живые устройства пишут и 1.
			 *          Редакция высшая отвергается, а не разбирается на удачу: устройство
			 *          заголовка редакцией и задаётся, и неизвестная редакция вправе
			 *          нести иной набор полей.
			 *
			 * \~english
			 * @brief The highest revision of the record notation known to the parsing
			 *
			 * @details ArcSight recognizes revision 0, while live devices write revision 1.
			 *          A higher revision is rejected rather than optimistically parsed;
			 *          the header specifies the revision, and an unknown revision may
			 *          contain a different set of fields.
			 *
			 * \~
			 */
			constexpr uint32_t MAX_VERSION = 1;
			/**
			 * \~russian
			 * @brief Наибольшая допустимая длина имени ключа расширения в байтах
			 *
			 * \~english
			 * @brief Largest admissible length of the name of a key of an extension in bytes
			 *
			 * \~
			 */
			constexpr uint32_t MAX_NAME = 1024;
			/**
			 * \~russian
			 * @brief Количество полей заголовка записи CEF
			 *
			 * @details Полей ровно семь: слово «CEF» с номером редакции, поставщик,
			 *          изделие, его редакция, опознаватель события, имя события и важность.
			 *          Восьмым полем идёт расширение, к заголовку не относящееся.
			 *
			 * \~english
			 * @brief Number of the fields of the header of a CEF record
			 *
			 * @details There are exactly seven fields: the word «CEF» with the number of the version, the vendor,
			 *          the product, its version, the identifier of the event, the name of the event and the severity.
			 *          The eighth field is the extension, which does not belong to the header.
			 *
			 * \~
			 */
			constexpr uint32_t HEADER_FIELDS = 7;
			/**
			 * \~russian
			 * @brief Наибольшее допустимое значение важности события
			 *
			 * @details Описание дозволяет числа от нуля до десяти, где десять означает
			 *          событие наибольшей важности.
			 *
			 * \~english
			 * @brief Largest admissible value of the severity of an event
			 *
			 * @details The specification allows the numbers from zero to ten, where ten means
			 *          an event of the greatest importance.
			 *
			 * \~
			 */
			constexpr uint32_t MAX_SEVERITY = 10;
			/**
			 * \~russian
			 * @brief Количество пар расширения, начиная с какого заводится указатель имён
			 *
			 * @details Ниже порога имя разыскивается перебором, и это дешевле всякого
			 *          указателя: сличение имён идёт по памяти подряд, а заведение указателя стоит
			 *          выделения памяти и подсчёта отпечатка на всякое имя.
			 *
			 * @note Порог держится равным порогу кодека INI намеренно: устройство хранения
			 *       пар у обоих кодеков одно, и расхождение порогов означало бы расхождение
			 *       замеров без всякого к тому основания
			 *
			 * \~english
			 * @brief Number of the pairs of an extension starting from which the index of the names is created
			 *
			 * @details Below this threshold a name is searched for by an enumeration, and this is cheaper than any index:
			 *          the comparison of the names goes over the memory laid out in a row, while the creation of an index
			 *          costs an allocation of memory and the counting of a fingerprint for every name.
			 *
			 * @note The threshold is intentionally kept equal to the codec INI threshold: both codecs share the same
			 *       storage mechanism for these pairs, and a discrepancy between the thresholds would result
			 *       in inconsistent measurements without any valid reason
			 *
			 * \~
			 */
			constexpr uint32_t INDEX_THRESHOLD = 16;
			/**
			 * \~russian
			 * @brief Наибольшая допустимая длина одной записи CEF в байтах
			 *
			 * @details Предел считается на запись целиком - вместе с приставкой, заголовком
			 *          и расширением, - иначе перенос строки внутри значения давал бы обход предела.
			 *
			 * \~english
			 * @brief Largest admissible length of one CEF record in bytes
			 *
			 * @details The limit is counted over the record as a whole — together with the prefix, the header
			 *          and the extension — otherwise a line break inside a value would give a bypass of the limit.
			 *
			 * \~
			 */
			constexpr uint32_t MAX_RECORD = 0x100000;
			/**
			 * \~russian
			 * @brief Наибольшее допустимое количество пар расширения у одной записи
			 *
			 * \~english
			 * @brief Largest admissible number of the pairs of an extension of one record
			 *
			 * \~
			 */
			constexpr uint32_t MAX_EXTENSIONS = 0x10000;
			/**
			 * \~russian
			 * @brief Наибольшая допустимая длина одного поля заголовка в байтах
			 *
			 * \~english
			 * @brief Largest admissible length of one field of the header in bytes
			 *
			 * \~
			 */
			constexpr uint32_t MAX_HEADER_FIELD = 0x4000;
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
			 * @brief Слово, открывающее заголовок записи
			 *
			 * \~english
			 * @brief Word opening the header of a record
			 *
			 * \~
			 */
			constexpr string_view SIGNATURE = "CEF:";
			/**
			 * \~russian
			 * @brief Окончание имени ключа, несущего имя парного ему поля
			 *
			 * @details Пара «cs1Label=IDSClass» и «cs1=not-suspicious» связывается именно
			 *          этим окончанием: ключ, оканчивающийся на него, задаёт человеческое имя
			 *          ключу, тем же началом обозначенному.
			 *
			 * \~english
			 * @brief Ending of the name of a key carrying the name of the field paired with it
			 *
			 * @details The pair "cs1Label=IDSClass" and "cs1=not-suspicious" is linked precisely
			 *          by this suffix: a key ending with it assigns a human-readable name
			 *          to the key identified by the corresponding prefix.
			 *
			 * \~
			 */
			constexpr string_view LABEL_SUFFIX = "Label";
			/**
			 * \~russian
			 * @brief Запись даты, описанием ArcSight назначенная меткам времени
			 *
			 * @details Описание назначает меткам времени запись вида
			 *          «MMM dd yyyy HH:mm:ss.SSS zzz», и разбор её ведётся модулем `chrono_t`
			 *          с этой записью по умолчанию. Запись эта настройкой переопределяема:
			 *          живые устройства пишут метку и иначе, а описанию следуют не все.
			 *
			 * \~english
			 * @brief Notation of a date appointed to the timestamps by the ArcSight specification
			 *
			 * @details The specification appoints to the timestamps the notation of the form
			 *          «MMM dd yyyy HH:mm:ss.SSS zzz», and it is processed by the `chrono_t`
			 *          module using this default record format. This format can be overridden via configuration:
			 *          live devices may write the timestamp differently, and not all of them adhere to the specification.
			 *
			 * \~
			 */
			constexpr string_view TIMESTAMP_FORMAT = "%b %d %Y %H:%M:%S %Z";
			/**
			 * \~russian
			 * @brief Запись даты БЕЗ пояса времени
			 *
			 * @details Описание числит среди видов метки и запись без пояса - «MMM dd yyyy
			 *          HH:mm:ss», - и пояс в ней НЕОБЯЗАТЕЛЕН. Запись эта пробуется после видов,
			 *          настройками заданных, и лишь тогда, когда те не взялись.
			 *
			 * @note Найдено сплошным оборотом по словарю 17.09.2026: метка «Sep 15 2026
			 *       00:00:00» отвергалась строгим сличением, ибо оба вида настроек
			 *       оканчиваются «%Z» и пояса требуют. Отвергались тем самым 33 поля
			 *       словаря разом - все, вид метки времени несущие
			 *
			 * @warning Метка без пояса разбирается как МЕСТНАЯ, а не как всемирная:
			 *          описание толкует непоставленный пояс поясом самого устройства, и
			 *          так же поступает кодек системного журнала с датами RFC 3164.
			 *          Разбор её всемирной сместил бы момент на величину пояса - молча
			 *          и правдоподобно
			 *
			 * \~english
			 * @brief Notation of a date WITHOUT a time zone
			 *
			 * @details The specification lists the format without a time zone—"MMM dd yyyy
			 *          HH:mm:ss"—among the recognized timestamp formats, and the time zone component is optional.
			 *          This format is attempted after the formats specified in the settings, and only if those fail to match.
			 *
			 * @note A continuous dictionary scan on September 17, 2026, revealed that the timestamp "Sep 15 2026
			 *       00:00:00" was rejected during strict validation, as both format variants
			 *       end with "%Z" and require a time zone specification. Consequently, 33 dictionary
			 *       fields—all of which utilize that timestamp format—were rejected simultaneously
			 *
			 * @warning A timestamp lacking a timezone is parsed as local rather than UTC:
			 *          the specification interprets the missing offset as the device's own timezone, and
			 *          the system log code handling RFC 3164 dates follows the same convention.
			 *          Parsing it as UTC would shift the timestamp by the timezone offset—silently and plausibly
			 *
			 * \~
			 */
			constexpr string_view TIMESTAMP_ZONELESS_FORMAT = "%b %d %Y %H:%M:%S";
			/**
			 * \~russian
			 * @brief Запись даты с долей секунды и БЕЗ пояса времени
			 *
			 * @details Довод тот же, каким заведена запись без пояса выше: доля секунды
			 *          описанием необязательна наравне с поясом, и живые устройства пишут все
			 *          четыре сочетания.
			 *
			 * \~english
			 * @brief Notation of a date with a fraction of a second and WITHOUT a time zone
			 *
			 * @details The reasoning is the same as that used for the non-zone recording mentioned earlier:
			 *          a fraction-of-a-second descriptor is just as unnecessary as the zone indicator,
			 *          and real-world devices record all four combinations.
			 *
			 * \~
			 */
			constexpr string_view TIMESTAMP_ZONELESS_FRACTION_FORMAT = "%b %d %Y %H:%M:%S.%s";
			/**
			 * \~russian
			 * @brief Запись даты, метку времени с долей секунды несущую
			 *
			 * @details Живые устройства пишут метку и с долей секунды, и без неё, а
			 *          ОДНА запись обоих видов не покрывает: разбор записи «23:30:15.734 YEKT»
			 *          записью без доли секунды съедает «.734» полем зоны, зона остаётся
			 *          неразобранной, и метка МОЛЧА смещается на величину зоны. Оттого записей
			 *          держится две, а выбор между ними ведётся по самой метке.
			 *
			 * @warning Смещение это молчаливо: отказа разбор не выдаёт, и метка
			 *          недоверенного журнала обращается в иной момент времени, оставаясь на вид
			 *          правдоподобной. Замерено 04.09.2026: «Feb 17 2023 23:30:15.734 YEKT»
			 *          записью без доли секунды дало 18 февраля 02:30 вместо 17 февраля 21:30
			 *
			 * @note Обратный случай ровно так же молчалив: запись С долей секунды на
			 *       метке БЕЗ доли захватывает цифры смещения зоны полем доли - «23:30:15
			 *       +0500» даёт долю «050», зона теряется, момент смещается. Оттого догадка
			 *       по виду метки ПРОВЕРЯЕТСЯ признаком пригодности, а при опущенном признаке
			 *       ведётся вторая попытка иной записью. По той же причине долю секунды
			 *       ВРОЗЬ от момента читать нельзя: в ней может лежать кусок часового пояса
			 *
			 * \~english
			 * @brief Notation of a date carrying a timestamp with a fraction of a second
			 *
			 * @details Live devices write timestamps both with and without fractional seconds,
			 *          yet a *single* record format cannot handle both cases: if a timestamp like "23:30:15.734 YEKT"
			 *          is parsed using a format that lacks fractional seconds, the timezone field consumes
			 *          the ".734" portion, leaving the timezone itself unparsed, and the timestamp silently
			 *          shifts by the timezone offset. Consequently, two record variants are maintained,
			 *          with the choice between them determined by the timestamp itself.
			 *
			 * @warning The shift occurs silently: the parser does not signal a failure,
			 *          and the untrusted log timestamp is interpreted as belonging
			 *          to a different point in time while appearing plausible.
			 *          Measurement taken on September 4, 2026: a timestamp of
			 *          "Feb 17 2023 23:30:15.734 YEKT"—recorded without the fractional
			 *          seconds—resulted in February 18 at 02:30 instead of February 17 at 21:30
			 *
			 * @note The reverse scenario is equally ambiguous: a timestamp recording that
			 *       includes the fractional second but omits the fractional component itself
			 *       captures the zone offset digits within the fraction field—for instance,
			 *       "23:30:15 +0500" yields a fraction of "050," causing the zone information
			 *       to be lost and the timestamp to shift. Consequently, a hypothesis based
			 *       on the timestamp's appearance is verified against a validity flag;
			 *       if the flag is absent, a second attempt is made using a different recording format.
			 *       For the same reason, the fractional second cannot be read in isolation
			 *       from the rest of the timestamp: it may contain part of the time zone data
			 *
			 * \~
			 */
			constexpr string_view TIMESTAMP_FRACTION_FORMAT = "%b %d %Y %H:%M:%S.%s %Z";

			/**
			 * \~russian
			 * @brief Правила обращения с вложенностью при записи дерева в запись CEF
			 *
			 * @details Дерева произвольной глубины запись CEF не несёт, и значение
			 *          вложенное выразить ей нечем. Выбор исхода принадлежит не кодеку, а тому,
			 *          кто пишет: молчаливое обращение в знаки оставляло бы потребителя с
			 *          записью, которая разбирается, но означает иное.
			 *
			 * \~english
			 * @brief Rules of the treatment of a nesting at the writing of a tree into a CEF record
			 *
			 * @details The CEF format does not support trees of arbitrary depth, nor does it
			 *          provide a way to express nested values. The choice of how to handle this
			 *          falls not on the codec, but on the writer: silently converting the data
			 *          into tokens would leave the consumer with a record that is parsable but
			 *          conveys a different meaning.
			 *
			 * \~
			 */
			enum class nested_t : uint8_t {
				STRICT = 0x00, // Отвечать отказом с кодом NESTED_VALUE
				TEXT   = 0x01, // Обращать в последовательность знаков
				SKIP   = 0x02  // Пропускать значение вовсе
			};
			/**
			 * \~russian
			 * @brief Правила обращения с пустым значением расширения
			 *
			 * @details Запись «cs3=» описанием ArcSight не оговорена вовсе - ни разрешена,
			 *          ни запрещена, - но в живых журналах обычна и образует пару с меткой
			 *          «cs3Label=CVEID». Умолчанием берётся пустая последовательность знаков:
			 *          обращение её в логическую истину отдавало бы потребителю утверждение,
			 *          какого в записи не было.
			 *
			 * \~english
			 * @brief Rules of the treatment of an empty value of an extension
			 *
			 * @details The "cs3=" entry is not defined at all in the ArcSight specification—neither
			 *          permitted nor prohibited—yet it is common in actual logs, where it pairs
			 *          with the "cs3Label=CVEID" tag. It defaults to an empty string; treating
			 *          this as logically true would convey an assertion to the consumer that
			 *          was not present in the record.
			 *
			 * \~
			 */
			enum class empty_t : uint8_t {
				STRING  = 0x00, // Пустая последовательность знаков
				BOOLEAN = 0x01, // Логическая истина: ключ признаком присутствия
				NIL     = 0x02, // Значение, означающее пустоту
				SKIP    = 0x03  // Пара в дерево не заносится вовсе
			};
			/**
			 * \~russian
			 * @brief Области записи CEF
			 *
			 * @details Области разделены не для удобства обхода, а по существу: правила
			 *          отмены знаков у них РАЗНЫЕ. В заголовке отменяются прямая черта и обратная
			 *          косая, а знак равенства отмены не требует; в расширении же отменяется знак
			 *          равенства, а черта и косая отмены не требуют.
			 *
			 * \~english
			 * @brief Areas of a CEF record
			 *
			 * @details The regions are distinguished not merely for the sake of traversal,
			 *          but fundamentally: the rules for cancelling their signs differ.
			 *          In the header, the forward slash and backslash are cancelled,
			 *          whereas the equals sign requires no cancellation; in the extension,
			 *          however, the equals sign is cancelled, while the forward slash
			 *          and backslash do not require cancellation.
			 *
			 * \~
			 */
			enum class area_t : uint8_t {
				NONE      = 0x00, // Область не определена
				SYSLOG    = 0x01, // Приставка syslog: отмены знаков не имеет вовсе
				HEADER    = 0x02, // Заголовок: отменяются «\|» и «\\»
				EXTENSION = 0x03  // Расширение: отменяются «\=», «\\», «\n» и «\r»
			};
			/**
			 * \~russian
			 * @brief Строгость сличения ключей расширения со словарём
			 *
			 * @details Словарь расширений задаёт и человеческие имена ключам, и виды их
			 *          значений. Строгость сличения выбирается настройкой, а не зашита: журналы
			 *          живых устройств несут ключи, словарю неизвестные, и отказ на них
			 *          потребителю, собирающему записи с чужого оборудования, мешал бы.
			 *
			 * \~english
			 * @brief Strictness of the matching of the keys of an extension against the dictionary
			 *
			 * @details The dictionary of the extensions gives both the human-readable names to the keys and the kinds of their
			 *          values. The strictness of the matching is chosen by a setting rather than being hardwired:
			 *          the journals of the live devices carry the keys unknown to the dictionary, and a refusal
			 *          on them would hinder the consumer gathering the records from somebody else's equipment.
			 *
			 * \~
			 */
			enum class mode_t : uint8_t {
				NONE   = 0x00, // Сличения не ведётся вовсе: всякий ключ принимается, значение выдаётся знаками
				LOW    = 0x01, // Сличаются одни имена ключей, вид значения не проверяется
				MEDIUM = 0x02, // Сличаются имена ключей и простые виды значений: числа и логические значения
				STRONG = 0x03  // Сличаются имена ключей и все виды значений, включая адреса сети и метки времени
			};
			/**
			 * \~russian
			 * @brief Виды событий чтения записи CEF
			 *
			 * @details Чтение выдаёт события по мере разбора текста, не удерживая его целиком.
			 *
			 * \~english
			 * @brief Kinds of the events of the reading of a CEF record
			 *
			 * @details The reading issues the events as the text is parsed without holding it in full.
			 *
			 * \~
			 */
			enum class event_t : uint8_t {
				NONE      = 0x00, // Событие не определено
				SYSLOG    = 0x01, // Приставка syslog, заголовку предшествующая
				HEADER    = 0x02, // Поле заголовка записи
				EXTENSION = 0x03, // Пара расширения «ключ=значение»
				RECORD    = 0x04, // Запись разобрана до конца, следующая начинается заново
				FINISH    = 0x05  // Текст разобран до конца, событие видно после цикла разбора
			};
			/**
			 * \~russian
			 * @brief Поля заголовка записи CEF
			 *
			 * @details Порядок членов отвечает порядку полей в записи и служит их
			 *          указателем: поле разбирается по счёту, а не по имени, ибо имён у полей
			 *          заголовка запись не несёт вовсе.
			 *
			 * \~english
			 * @brief Fields of the header of a CEF record
			 *
			 * @details The order of the members corresponds to the order of the fields in a record and serves as their
			 *          index: a field is parsed by the count rather than by the name, for the record does not carry
			 *          the names of the fields of the header at all.
			 *
			 * \~
			 */
			enum class field_t : uint8_t {
				VERSION   = 0x00, // Номер редакции записи, следующий за словом «CEF:»
				VENDOR    = 0x01, // Поставщик устройства
				PRODUCT   = 0x02, // Изделие поставщика
				RELEASE   = 0x03, // Редакция изделия
				SIGNATURE = 0x04, // Опознаватель вида события
				NAME      = 0x05, // Имя события, человеку понятное
				SEVERITY  = 0x06  // Важность события
			};
			/**
			 * \~russian
			 * @brief Виды значений словаря расширений
			 *
			 * @details Вид берётся из словаря по ключу, а не угадывается по виду знаков:
			 *          угадывание порождает разночтения - «011» разбирается то восьмеричным, то
			 *          десятичным, а «1.10» числом теряет разряд.
			 *
			 * \~english
			 * @brief Kinds of the values of the dictionary of the extensions
			 *
			 * @details The kind is taken from the dictionary by the key rather than
			 *          guessed by the appearance of the characters: a guessing produces
			 *          misreadings - «011» is parsed now as octal, now as decimal, and
			 *          «1.10» as a number loses a digit.
			 *
			 * \~
			 */
			enum class type_t : uint8_t {
				NONE      = 0x00, // Вид не установлен: значение выдаётся знаками
				STRING    = 0x01, // Последовательность знаков
				INTEGER   = 0x02, // Целое число со знаком
				UNSIGNED  = 0x03, // Целое число без знака
				DOUBLE    = 0x04, // Число дробное
				BOOLEAN   = 0x05, // Логическое значение
				MAC       = 0x06, // Адрес устройства сети
				IPV4      = 0x07, // Адрес IPv4
				IPV6      = 0x08, // Адрес IPv6
				ADDRESS   = 0x09, // Адрес сети любого из двух видов
				TIMESTAMP = 0x0A  // Метка времени
			};
			/**
			 * \~russian
			 * @brief Коды отказов разбора и записи
			 *
			 * @details Всякий код перечня ВЫСТАВЛЯЕТСЯ на деле: код объявленный и нигде
			 *          не выставляемый есть мёртвое обещание - потребитель пишет его
			 *          разбор впустую, и поверить того нечем.
			 *
			 * @note Одиннадцать кодов сняты 05.09.2026 при поверке достижимости, и вот
			 *       по каким доводам: INVALID_ENCODING и UNSUPPORTED_ENCODING остались
			 *       от настройки кодировки, снятой прежде (стандарт требует UTF-8, и
			 *       приведения кодек не ведёт); INVALID_CHARACTER и INVALID_ESCAPE
			 *       противоречат решению принимать всякий октет и оставлять косую перед
			 *       неведомым знаком как есть; MISSING_SEPARATOR и INVALID_KEY недостижимы,
			 *       ибо пара без знака равенства и ключ с недопустимым знаком отвергаются
			 *       сличением как UNKNOWN_KEY, а без сличения принимаются по договору;
			 *       TYPE_MISMATCH покрыт кодами INVALID_NUMBER, INVALID_ADDRESS и
			 *       INVALID_TIMESTAMP; UNEXPECTED_EOF покрыт кодом INCOMPLETE_HEADER, ибо
			 *       расширение оборванным не бывает - пара либо разобрана, либо нет;
			 *       STORAGE_EXHAUSTED недостижим при разрядности размера; INTERNAL и
			 *       CONFLICTING_SETTINGS не выставлялись ни на одном пути вовсе
			 *
			 * \~english
			 * @brief The codes of the refusals of the parsing and the writing
			 *
			 * @details Any code in a specification must be put into practice:
			 *          code that is declared but never actually implemented
			 *          is a dead promise—the consumer wastes effort writing
			 *          code to handle it, yet has no way to verify it.
			 *
			 * @note Eleven codes were removed on September 5, 2026, during a reachability check,
			 *       for the following reasons: INVALID_ENCODING and UNSUPPORTED_ENCODING were
			 *       leftovers from a previously removed encoding setting (the standard mandates UTF-8,
			 *       and no codec conversion is performed); INVALID_CHARACTER and INVALID_ESCAPE conflict
			 *       with the decision to accept any octet and leave a backslash preceding
			 *       an unknown character as-is; MISSING_SEPARATOR and INVALID_KEY are unreachable,
			 *       as a pair lacking an equals sign or a key containing an invalid character
			 *       is rejected during matching as UNKNOWN_KEY, whereas without matching,
			 *       they are accepted by convention; TYPE_MISMATCH is covered by the codes INVALID_NUMBER,
			 *       INVALID_ADDRESS, and INVALID_TIMESTAMP; UNEXPECTED_EOF is covered by INCOMPLETE_HEADER,
			 *       since an extension cannot be truncated—a pair is either parsed or it is not;
			 *       STORAGE_EXHAUSTED is unreachable given the size bit-depth; and INTERNAL
			 *       and CONFLICTING_SETTINGS were never raised on any execution path
			 *
			 * \~
			 */
			enum class error_t : uint8_t {
				NONE                  = 0x00, // Ошибок не обнаружено
				MISSING_SIGNATURE     = 0x01, // Запись не содержит слова «CEF:»
				INVALID_VERSION       = 0x02, // Номер редакции записи построен ошибочно
				UNSUPPORTED_VERSION   = 0x03, // Номер редакции записи не поддерживается
				INCOMPLETE_HEADER     = 0x04, // Полей заголовка меньше положенного
				EMPTY_HEADER_FIELD    = 0x05, // Обязательное поле заголовка пусто
				INVALID_SEVERITY      = 0x06, // Важность события построена ошибочно либо выходит за предел
				EMPTY_KEY             = 0x07, // Имя ключа расширения пусто
				UNKNOWN_KEY           = 0x08, // Ключ расширения словарю неизвестен
				NAME_TOO_LONG         = 0x09, // Длина имени превышает допустимую
				FIELD_TOO_LONG        = 0x0A, // Длина поля заголовка превышает допустимую
				RECORD_TOO_LONG       = 0x0B, // Длина записи превышает допустимую
				INVALID_ADDRESS       = 0x0C, // Значение не является адресом сети
				INVALID_TIMESTAMP     = 0x0D, // Значение не является меткой времени
				INVALID_NUMBER        = 0x0E, // Значение не является числом
				DANGLING_LABEL        = 0x0F, // Имя поля задано меткой, а самого поля в записи нет
				OVERFLOW_LIMIT        = 0x10, // Превышен предел, ЗАДАННЫЙ НАСТРОЙКАМИ разбора
				UNKNOWN_FIELD         = 0x11, // Поле с таким именем записью не объявлено
				UNREPRESENTABLE_VALUE = 0x12, // Значение такого вида запись CEF выразить не может
				NESTED_VALUE          = 0x13, // Вложенное значение записи CEF неведомо
				FILE_NOT_OPENED       = 0x14, // Файл записей открыть не удалось
				FILE_NOT_READ         = 0x15, // Файл записей прочитать не удалось
				VALUE_TOO_LONG        = 0x16, // Длина значения превышает предел, словарём назначенный
				MULTIPLE_RECORDS      = 0x17  // Файл несёт более одной записи, а документ держит одну
			};

			/**
			 * \~russian
			 * @brief Положение в исходном тексте
			 *
			 * @details Положение несёт и смещение в байтах от начала текста, и номер
			 *          строки со столбцом: смещение годится для отсылки к куску текста, а строка
			 *          со столбцом - для сообщения человеку.
			 *
			 * @note Поля строки, столбца и смещения наследуются от общего вида положения.
			 *       Умолчание CEF считает строку и столбец с единицы, а смещение - с нуля
			 *
			 * \~english
			 * @brief Position in the source text
			 *
			 * @details The position includes both the byte offset from the beginning of
			 *          the text and the line and column numbers: the offset is suitable
			 *          for referencing a segment of text, while the line and column are
			 *          for communicating with a human.
			 *
			 * @note The fields of the line, of the column and of the offset are inherited from the common
			 *       kind of a position. The CEF default counts the line and the column from one, and the
			 *       offset — from zero
			 *
			 * \~
			 */
			typedef struct __AWH_SHARED_EXPORT__ Position : codec::location_t {
				/**
				 * \~russian
				 * @brief Конструктор структуры Положение в исходном тексте
				 *
				 * \~english
				 * @brief Constructor of the structure
				 *
				 * \~
				 */
				explicit Position() noexcept;
			} pos_t;

			/**
			 * \~russian
			 * @brief Положение в исходном тексте
			 *
			 * @details Имя это общее у кодеков рамки; у CEF положение записи зовётся
			 *          `pos_t`, и прежнее имя сохранено псевдонимом ради потребителей.
			 *
			 * \~english
			 * @brief Position in the source text
			 *
			 * @details This name is common to the codecs of the framework; at CEF the position of a record is
			 *          called `pos_t`, and the former name is kept as an alias for the sake of the consumers.
			 *
			 * \~
			 */
			using location_t = pos_t;

			/**
			 * \~russian
			 * @brief Функция получения текста сообщения об ошибке разбора
			 *
			 * @details Текст выдаётся на английском языке и предназначен журналу, а не
			 *          потребителю: разбирать отказы надлежит по коду, а не по тексту.
			 *
			 * @param error код ошибки разбора
			 * @return      текст сообщения об ошибке разбора
			 *
			 * \~english
			 * @brief Function of getting the text of the message about an error of the parsing
			 *
			 * @details The text is issued in the English language and is intended for the log rather than for the
			 *          consumer: the refusals ought to be discerned by the code rather than by the text.
			 *
			 * @param error error code of the parsing
			 * @return      text of the message about an error of the parsing
			 *
			 * \~
			 */
			__AWH_SHARED_EXPORT__ const char * message(const error_t error) noexcept;
		}
	};
};

/**
 * Возвращаем имена, системными макросами занятые
 */
#include "../../sys/macro/restore.hpp"

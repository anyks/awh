/**
 * @file writer.hpp
 * @date 2026-08-18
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
 * @brief Заголовочный файл сборки записи бинарного контейнера ABC
 *
 * \~english
 * @brief Header file of the assembling of a record of the ABC binary container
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
#include <vector>
#include <string>
#include <cstdint>
#include <cstddef>
#include <string_view>

/**
 * Подключаем заголовочные файлы модуля
 */
#include "common.hpp"
#include "encoding.hpp"

/**
 * Подключаем заголовочный файл проекта
 */
#include "../../sys/macro/global.hpp"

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
	 * Подписываемся на стандартное пространство имён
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
		 * @brief Пространство имён бинарного контейнера ABC
		 *
		 * \~english
		 * @brief ABC binary container namespace
		 *
		 * \~
		 */
		namespace abc {
			/**
			 * \~russian
			 * @brief Класс сборки бинарной записи
			 *
			 * @details Сборка ведёт учёт вместимых сама: значение сверх объявленной длины,
			 *          незакрытое вместимое и вместимое именем поля отвергаются на месте, а не
			 *          оставляются на разбор.
			 *
			 * @details **Строгий вид записи.** Настройка эта обязывает объявлять длины
			 *          вместимых и вести имена полей по возрастанию. Нужна она там, где запись
			 *          подписывается: одинаковое содержимое обязано давать одинаковые октеты, иначе
			 *          подпись при пересборке перестаёт совпадать.
			 *
			 * @warning **Замком работа НЕ защищена: один объект — один поток.** Замок держит
			 *          лишь `Editor` — ему он нужен ради фиксации по сроку своим потоком, — и
			 *          равняться по нему нельзя. Замер 25.08.2026, один `Fetcher` на четыре потока:
			 *          тринадцать донесений TSan и девятнадцать неверно прочитанных записей из
			 *          четырёхсот, молча. Свой объект у всякого потока над ОБЩИМ источником чтения:
			 *          ноль донесений, ноль расхождений — источник читается, а не правится, и делится
			 *          свободно
			 *
			 * @note **О заслонах сборщика, ни разу не сработавших.** Сплошной щуп нужности
			 *       09.09.2026 обесточил порознь всякий заслон `writer`, сохраняя условие
			 *       вычисляемым (`if((X) && false)`). Под сторожем 68 мест, молчали 14, и молчание
			 *       сведено по существу зовомого:
			 *       - **шесть** в отсеве повторяющихся имён да уточнение сличения их по длине:
			 *       первые стерегут ЦЕНУ, а не правильность (обесточенный порог отдаёт сличение
			 *       указателю, и повтор находится тот же), последнее недостижимо по устройству -
			 *       запись значения САМОРАЗМЕРНА, оттого запись одного имени строгим началом
			 *       записи другого стоять не может. Приговоры эти в точности совпали с
			 *       разбирательскими, писанными порознь, - две работы дали одну карту молчания;
			 *       - **два** суть пределы `uint32`: перечень имён да длина записи. Требуют
			 *       настоящих четырёх гигабайт уложенного и проверкою не берутся;
			 *       - **два** суть скорые выходы при укладке куска (`if(chunk)`), затенённые самим
			 *       учётом: `account` уменьшает счёт значений лишь у вместимого ОПРЕДЕЛЁННОЙ
			 *       длины, а звено собираемого кусками заводится неопределённым. Договор же -
			 *       «собранное кусками есть ОДНО значение вместившего» - закреплён проверками
			 *       `SegmentedBlobInsideContainer` и `SegmentedStringInsideContainer`, и держится
			 *       он `account`, а не выходами этими;
			 *       - **один** - пропуск звена, имени ещё не имевшего: отрезок у такого звена
			 *       бессмыслен и переписывается целиком при первой же укладке имени;
			 *       - **один** предмета проверки НЕ ИМЕЕТ ВОВСЕ и отдан санитайзеру: укладка
			 *       пустого содержимого стережёт вставку промежутка от нулевого указателя, то
			 *       есть неопределённое поведение, на деле неотличимое от бездействия. Заслон
			 *       стоит против самого неопределённого поведения, а не против видимого
			 *       следствия его;
			 *       - **два** были настоящей слепотою и закрыты
			 *       `TheKeySegmentsSurviveTheSpliceOfTheReferencedContent`
			 *
			 * @note **Щуп НУЖНОСТИ (заслон снимается), 08.09.2026.** Обесточены порознь все
			 *       83 заслона части, под сторожем 50. Молчали ТРИДЦАТЬ ТРИ, и молчание сведено
			 *       по существу:
			 *       - **тринадцать** - семья `!prepare(false)` и признак отказавшей сборки у
			 *       закрытия вместимого и конца куска. Все закрыты двумя проверками:
			 *       `TheFailedBuildingAcceptsNothingFurther` и
			 *       `TheFailedBuildingDoesNotCloseASegment`;
			 *       - **пять** - пустой указатель при объявленных октетах у работ укладки
			 *       двоичного вида (`TheAbsentBufferWithDeclaredOctetsIsRefused`); двое из них
			 *       закреплены ПАДЕНИЕМ, привязанным отдельным щупом;
			 *       - **одно** - воронка отказа, доносящая причину журналу
			 *       (`TheWriterFunnelReportsItsCauseToTheJournal`), пятая в своём роду;
			 *       - **прочие четырнадцать** закрытию чёрным ящиком не поддаются и СУЖДЕНЫ:
			 *       скорые пути отсева повторяющихся имён (сличение свёртки прежде октетов,
			 *       обход перечня прежде заведения указателя) правильности не меняют вовсе, а
			 *       меняют лишь цену; блок сличения при перечне шире `uint32` требует четырёх
			 *       миллиардов имён; заслон вида укладки содержимого при пустом буфере отдаёт
			 *       пустоту и без него
			 *
			 * @warning Заслон `frame.hashed == 0` стоит с `else`, и приговор щупа о нём
			 *          читается ИНАЧЕ: подмена условие сохраняет, а ветвь убивает, сиречь заслон не
			 *          снят, а ВЫВЕРНУТ - всегда идёт вторая ветвь. «Не ловит ничего» означает там
			 *          «указатель имён на месте обхода вреда не приносит», а вовсе не «заслон не
			 *          нужен»
			 *
			 * @warning **Врезка чужого содержимого двигает отрезки уложенных имён полей.**
			 *          Крупное значение кладётся ССЫЛКОЙ и вклеивается в запись лишь при извлечении
			 *          её целиком, а отрезки имён отсчитаны от начала буфера: сличение имён после
			 *          вклейки читало бы ЧУЖИЕ октеты, и повтор имени прошёл бы незамеченным. Мест
			 *          сдвига три, и молчали все три - содержимое ссылкой клали в наборе лишь в
			 *          ПЕРЕЧЕНЬ, где имён полей нет вовсе, а извлечения записи посреди сборки не
			 *          делал никто. Сличений же ДВА, и сдвиги у них разные: вне строгого вида имя
			 *          сличается со всеми прежними (перечень `_keys`), при строгом - с одним лишь
			 *          предыдущим (отрезок звена стека). Проверка обязана ходить ОБОИМИ путями, и
			 *          первая её половина, писанная лишь под перечень, второе место оставила молчащим
			 *
			 * \~english
			 * @brief Class of the assembling of a binary record
			 *
			 * @details The assembling keeps the account of the containers itself: a value beyond the declared length,
			 *          an unclosed container and a container as the name of a field are rejected on the spot rather
			 *          than left to the parsing.
			 *
			 * @details **Strict kind of the record.** This setting obliges to declare the lengths
			 *          of the containers and to lead the names of the fields in the ascending order. It is needed where a record
			 *          is signed: an identical content must give identical octets, otherwise
			 *          the signature ceases to coincide at a reassembling.
			 *
			 * @warning **The work is NOT protected by a lock: one object — one thread.** Only `Editor`
			 *          holds a lock - it needs one for the timed fix by its own thread - and one must not judge
			 *          the others by it. A measurement of 2026-08-25, one `Fetcher` over four threads: thirteen
			 *          reports of TSan and nineteen records of four hundred read wrongly, silently. An own
			 *          object per thread over a SHARED source of the reading: zero reports, zero divergences -
			 *          the source is read, not edited, and is shared freely
			 *
			 * @note **Of the guards of the assembler, never once triggered.** The full audit of necessity of
			 *       2026-09-09 de-energized every `writer` guard apart, keeping the condition computable
			 *       (`if((X) && false)`). Under the watch 68 sites, 14 stood silent, and the silence is reduced
			 *       by the substance of what is called:
			 *       - **six** in the filter of repeating names and the sharpening of their comparison by length:
			 *       the former guard the COST, not the correctness (a de-energized threshold hands the comparison
			 *       to the index, and the same repeat is found), the last is unreachable by design - the record
			 *       of a value is SELF-SIZED, so the record of one name cannot stand as the strict beginning of
			 *       the record of another. These verdicts coincided exactly with the parser's ones, written apart
			 *       - two works gave one map of silence;
			 *       - **two** are the limits of `uint32`: the list of names and the length of a record. They
			 *       demand a real four gigabytes of laid data and are not taken by a check;
			 *       - **two** are the fast exits at the laying of a chunk (`if(chunk)`), shadowed by the very
			 *       accounting: `account` reduces the count of the values only for a container of a DEFINED
			 *       length, while a link assembled by chunks is created undefined. Yet the contract - "what is
			 *       assembled by chunks is ONE value of the container" - is fixed by the checks
			 *       `SegmentedBlobInsideContainer` and `SegmentedStringInsideContainer`, and it holds by `account`,
			 *       not by these exits;
			 *       - **one** - the skipping of a link that has not yet had a name: a segment of such a link is
			 *       meaningless and is rewritten in full at the very first laying of a name;
			 *       - **one** has NO subject of a check at all and is given to the sanitizer: the laying of an
			 *       empty content guards the insertion of a gap from a null pointer, that is, an undefined
			 *       behaviour indistinguishable in fact from inaction. The guard stands against the undefined
			 *       behaviour itself, not against its visible consequence;
			 *       - **two** were a genuine blindness and are closed by
			 *       `TheKeySegmentsSurviveTheSpliceOfTheReferencedContent`
			 *
			 * @note **The NEEDNESS audit (a guard is removed), 2026-09-08.** All 83 guards of the part
			 *       were de-energized apart, under the watch 50. THIRTY-THREE stood silent, and the silence
			 *       is reduced by the substance:
			 *       - **thirteen** - the family `!prepare(false)` and the sign of a failed assembly at the
			 *       closing of a container and the end of a chunk. All are closed by two checks:
			 *       `TheFailedBuildingAcceptsNothingFurther` and
			 *       `TheFailedBuildingDoesNotCloseASegment`;
			 *       - **five** - an empty pointer at declared octets for the laying works of a binary kind
			 *       (`TheAbsentBufferWithDeclaredOctetsIsRefused`); two of them are fixed by a CRASH caught
			 *       by a separate probe;
			 *       - **one** - the funnel of a failure, reporting the cause to the journal
			 *       (`TheWriterFunnelReportsItsCauseToTheJournal`), the fifth in its kind;
			 *       - **the other fourteen** cannot be judged as a black box and are DOOMED: the fast paths of
			 *       the filter of repeating names (the comparison of the digest before the octets, the walk of
			 *       the list before the creation of the index) change the correctness not at all, and change
			 *       only the cost; the comparison block for a list wider than `uint32` demands four billion
			 *       names; the guard of the kind of the laying of a content at an empty buffer issues an emptiness
			 *       even without it
			 *
			 * @warning The guard `frame.hashed == 0` stands with an `else`, and the probe's verdict about it is
			 *          read DIFFERENTLY: a substitution by a condition keeps the condition but kills the branch,
			 *          that is, the guard is not removed but INVERTED - the second branch always runs. "Catches
			 *          nothing" there means "the index of names at the walk site does no harm", and by no means
			 *          "the guard is not needed"
			 *
			 * @warning **The insertion of a foreign content shifts the segments of the laid names of the fields.**
			 *          A large value is laid by a REFERENCE and is spliced into the record only when it is extracted
			 *          in full, while the name segments are counted from the beginning of the buffer: a comparison
			 *          of the names after a splice would read FOREIGN octets, and a name repetition would pass
			 *          unnoticed. There are three shift sites, and all three stood silent - a content by reference
			 *          was laid in a set only into a SEQUENCE, where there are no field names at all, and no one
			 *          extracted a record in the middle of an assembly. There are TWO comparisons, and their shifts
			 *          differ: outside the strict kind a name is compared with all the former ones (the list
			 *          `_keys`), under the strict kind - with the single previous one (the segment of a link of the
			 *          stack). A check must travel BOTH roads, and its first half, written only for a sequence, left
			 *          the second site silent
			 *
			 * \~
			 */
			typedef class __AWH_SHARED_EXPORT__ Writer {
				public:
					/**
					 * \~russian
					 * @brief Настройки сборки записи
					 *
					 * \~english
					 * @brief Settings of the assembling of a record
					 *
					 * \~
					 */
					typedef struct __AWH_SHARED_EXPORT__ Settings {
						/**
						 * \~russian
						 * Признак строгого вида записи
						 *
						 * @note Строгий вид отвергает неопределённую длину вместимого и
						 *       обязывает вести имена полей отображения по возрастанию их записи
						 *
						 * \~english
						 * Flag of the strict kind of the record
						 *
						 * @note The strict kind rejects an indefinite length of a container and
						 *       obliges to lead the names of the fields of a mapping in the ascending order of their record
						 *
						 * \~
						 */
						bool canonical;
						// Признак проверки строк на соответствие кодировке UTF-8
						bool validate;
						// Признак отказа на повторяющееся имя поля отображения
						bool duplicates;
						/**
						 * \~russian
						 * Порог укладки содержимого ссылкой в октетах, ноль - копировать всегда
						 *
						 * @note Настройка эта по умолчанию снята: содержимое, уложенное ссылкой,
						 *       обязано пережить выдачу записи, и обязанность эта ложится на потребителя.
						 *       Впрягать её всем без спроса нельзя
						 *
						 * \~english
						 * Threshold of the laying of the content by a reference in octets, zero — to copy always
						 *
						 * @note This setting is removed by default: the content laid by a reference
						 *       is obliged to outlive the issuance of the record, and this obligation lies upon the consumer.
						 *       It cannot be harnessed to everyone without asking
						 *
						 * \~
						 */
						size_t reference;
						// Наибольшая допустимая глубина вложенности, ноль - предел модуля
						uint32_t maxDepth;
						/**
						 * \~russian
						 * Порог объявления размаха вместимого в значениях, ноль - не объявлять
						 *
						 * @details Вместимое, несущее значений не менее порога, укладывается за
						 *          меткой размаха (`extend_t::SPANNED`): чтение вправе пропустить его
						 *          ОДНИМ сложением, вместо обхода всех его значений. Замер 21.08.2026:
						 *          обращение к полю за поддеревом из ста тысяч значений стоило ровно
						 *          столько же, сколько разбор всей записи, - 2 мс.
						 *
						 * @note Настройка эта по умолчанию СНЯТА, и снята намеренно: метка
						 *       размаха есть расширение проволочной записи, и чтение, о ней не
						 *       знающее, такую запись не разберёт. Запись, собранная без настройки,
						 *       не отличается от прежней ни одним октетом
						 *
						 * @note Порог задаётся в ЗНАЧЕНИЯХ, а не в октетах: размах в октетах
						 *       сборке при открытии вместимого ещё не известен, а количество значений
						 *       строгий вид записи объявляет наперёд
						 *
						 * \~english
						 * Threshold of the declaration of the span of a container in values, zero — not to declare
						 *
						 * @details A container carrying no fewer values than the threshold is laid after a tag
						 *          of the span (`extend_t::SPANNED`): a reading is entitled to skip it by ONE addition
						 *          instead of a walk over all of its values. Measured 21.08.2026: an access to
						 *          a field behind a subtree of one hundred thousand values cost exactly as much
						 *          as the parsing of the whole record - 2 ms.
						 *
						 * @note This setting is REMOVED by default, and removed deliberately: the tag of the span
						 *       is an extension of the wire record, and a reading unaware of it will not parse such a record.
						 *       A record assembled without the setting does not differ from the former one by a single octet
						 *
						 * @note The threshold is set in VALUES rather than in octets: the span in octets is not yet
						 *       known to the assembling upon the opening of a container, while the number of the values
						 *       is declared in advance by the strict kind of the record
						 *
						 * \~
						 */
						uint64_t spanned;
						/**
						 * \~russian
						 * @brief Конструктор структуры Настройки сборки записи
						 *
						 *
						 * \~english
						 * @brief Constructor of the structure
						 *
						 * \~
						 */
						explicit Settings() noexcept;
					} settings_t;
				private:
					/**
					 * \~russian
					 * @brief Отрезок записи имени поля отображения вместе со свёрткой его
					 *
					 * @details Свёртка держится РЯДОМ с отрезком, а не считается заново на всяком
					 *          сличении: перебор прежних имён растёт квадратом их количества, и полное
					 *          сличение октетов на всякой паре обходилось дорого. Устройство взято у
					 *          разбора (`Reader`) знак в знак.
					 *
					 * \~english
					 * @brief Segment of the record of the name of a field of a mapping together with its digest
					 *
					 * @details The digest is held NEXT to the segment and is not recomputed at every comparison: an
					 *          enumeration of the former names grows as the square of their number, and a full comparison
					 *          of the octets at every pair cost dearly. The design is taken from the parsing (`Reader`)
					 *          sign for sign.
					 *
					 * \~
					 */
					typedef struct __AWH_SHARED_EXPORT__ Naming {
						// Смещение записи имени поля от начала собираемой записи
						uint32_t offset;
						// Длина записи имени поля в октетах
						uint32_t length;
						// Свёртка записи имени поля
						uint64_t digest;
						/**
						 * \~russian
						 * @brief Конструктор по умолчанию структуры Отрезок записи имени поля отображения вместе со свёрткой его
						 *
						 * @param offset смещение записи имени поля
						 * @param length длина записи имени поля
						 * @param digest свёртка записи имени поля
						 *
						 * \~english
						 * @brief Constructor by default
						 *
						 * @param offset offset of the record of the name of a field
						 * @param length length of the record of the name of a field
						 * @param digest digest of the record of the name of a field
						 *
						 * \~
						 */
						explicit Naming() noexcept;
						/**
						 * \~russian
						 * @brief Конструктор структуры Отрезок записи имени поля отображения вместе со свёрткой его с заданными параметрами
						 *
						 * @param offset смещение записи имени поля
						 * @param length длина записи имени поля
						 * @param digest свёртка записи имени поля
						 *
						 * \~english
						 * @brief Constructor with the specified parameters
						 *
						 * @param offset offset of the record of the name of a field
						 * @param length length of the record of the name of a field
						 * @param digest digest of the record of the name of a field
						 *
						 * \~
						 */
						Naming(const uint32_t offset, const uint32_t length, const uint64_t digest) noexcept;
					} naming_t;
				private:
					/**
					 * \~russian
					 * @brief Звено стека вместимых
					 *
					 * \~english
					 * @brief Link of the stack of the containers
					 *
					 * \~
					 */
					typedef struct __AWH_SHARED_EXPORT__ Frame {
						// Отрезок записи имени поля, уложенного последним
						span_t key;
						/**
						 * \~russian
						 * Вид значения, собираемого кусками, либо UNDEFINED у вместимого
						 *
						 * @note Значение, собираемое кусками, ведётся тем же стеком, что и
						 *       вместимые: закрывается оно тем же концом, а куски его не суть
						 *       значения вместившего
						 *
						 * \~english
						 * Kind of the value assembled by the chunks, or UNDEFINED at a container
						 *
						 * @note A value assembled by the chunks is led by the same stack as the
						 *       containers: it is closed by the same end, while its chunks are not
						 *       the values of the container
						 *
						 * \~
						 */
						type_t segment;
						// Признак того, что имя поля в этом вместимом уже было
						bool marked;
						// Признак того, что вместимое является отображением
						bool mapping;
						// Признак неопределённой длины вместимого
						bool indefinite;
						// Признак того, что следующим ожидается имя поля
						bool expectKey;
						/**
						 * \~russian
						 * Отрезки записей всех имён полей вместимого
						 *
						 * @note Перечень ведётся ЛИШЬ при поверке повторов вне строгого вида: у
						 *       строгого вида имена идут по возрастанию, и сличения с предыдущим довольно,
						 *       а вне его повтор бывает через любое число полей
						 *
						 * @note Отрезки эти лежат НЕ в самом звене, а общим перечнем сборки
						 *       («_keys»), звено же держит лишь начало своей их части. Перечень в звене
						 *       заводил бы память на всякое вместимое: запись из ста тысяч отображений
						 *       стоила бы четырёхсот тысяч выделений против считанных единиц
						 *
						 * \~english
						 * Beginning of the part of the shared list of the segments of the records of the names
						 *
						 * @note The list is kept ONLY at the checking of the repeats outside the canonical kind: under the
						 *       canonical kind the names go in the ascending order, and a comparison with the previous one is
						 *       enough, while outside it a repeat happens through any number of fields
						 *
						 * @note The segments lie NOT in the link itself, but in a shared list of the assembly («_keys»),
						 *       while the link holds only the beginning of its part of them. A list in the link would set up
						 *       memory for every container: a record of a hundred thousand mappings would cost four hundred
						 *       thousand allocations instead of a handful
						 *
						 * \~
						 */
						size_t base;
						/**
						 * \~russian
						 * Вместимость указателя имён полей вместимого, ноль - указатель не заведён
						 *
						 * @note Устройство взято у разбора (`Reader::duplicated`) знак в знак:
						 *       поверка повторов там и здесь решает один и тот же вопрос, и расходиться
						 *       им незачем
						 *
						 * \~english
						 * Capacity of the index of the names of the fields of the container, zero if not created
						 *
						 * @note The design is taken from the parsing (`Reader::duplicated`) sign for sign: the check of the
						 *       repeats there and here solves the very same question, and they have no reason to diverge
						 *
						 * \~
						 */
						size_t hashed;
						/**
						 * \~russian
						 * Смещение отведённого места записи размаха, ноль - размах не объявлен
						 *
						 * @note Ноль признаком отсутствия годится: перед размахом лежит хотя бы
						 *       метка расширения, и нулевым смещение его быть не может никогда
						 *
						 * @note Довод этот поверяется лишь у вместимого, ОТКРЫВАЮЩЕГО запись:
						 *       там метка расширения ложится на смещение ноль, а размах - на единицу,
						 *       и всякое смещение больше того довода не поверяет вовсе. Закреплено
						 *       проверкой `CodecAbcWriter.SpannedAtRecordStart` (01.09.2026); прежде
						 *       проверки размаха открывали запись отображением, и наименьшее смещение
						 *       места размаха у них было велико
						 *
						 * \~english
						 * Offset of the set aside place of the record of the span, zero — the span is not declared
						 *
						 * @note Zero is fit as a sign of an absence: before the span there lies at least the tag
						 *       of the extension, and its offset can never be zero
						 *
						 * @note This argument is verified only for a container OPENING the record: there the tag of an
						 *       extension lies at the offset zero, while the span - at one, and any offset greater than that
						 *       does not verify the argument at all. Fixed by a check `CodecAbcWriter.SpannedAtRecordStart`
						 *       (2026-09-01); before, the span checks opened a record by a mapping, and the least offset of the
						 *       span site was large among them
						 *
						 * \~
						 */
						size_t spanned;
						// Количество оставшихся значений вместимого
						uint64_t remain;
						/**
						 * \~russian
						 * @brief Конструктор структуры Звено стека вместимых
						 *
						 * \~english
						 * @brief Constructor of the structure
						 *
						 * \~
						 */
						explicit Frame() noexcept;
					} frame_t;
					/**
					 * \~russian
					 * @brief Врезка чужого содержимого в собираемую запись
					 *
					 * @details Врезка хранит место в буфере собираемой записи, куда содержимое
					 *          это встаёт, но октетов его не держит: они остаются у потребителя, и
					 *          запись выдаётся кусками, не склеиваясь в один буфер.
					 *
					 * \~english
					 * @brief Insertion of a foreign content into an assembled record
					 *
					 * @details The insertion holds the place in the buffer of the assembled record where
					 *          this content stands, but does not hold its octets: they remain at the consumer, and
					 *          the record is issued by the pieces without being glued into one buffer.
					 *
					 * \~
					 */
					typedef struct __AWH_SHARED_EXPORT__ Cut {
						// Размер октетов врезки
						size_t size;
						// Смещение врезки в буфере собираемой записи
						size_t offset;
						// Буфер октетов врезки
						const void * buffer;
						/**
						 * \~russian
						 * @brief Конструктор структуры Врезка чужого содержимого в собираемую запись
						 *
						 * @param offset смещение врезки в буфере собираемой записи
						 * @param buffer буфер октетов врезки
						 * @param size   размер октетов врезки
						 *
						 * \~english
						 * @brief Constructor of the structure
						 *
						 * @param offset offset of the insertion in the buffer of the assembled record
						 * @param buffer buffer of the octets of the insertion
						 * @param size   size of the octets of the insertion
						 *
						 * \~
						 */
						Cut(const size_t offset, const void * buffer, const size_t size) noexcept;
					} cut_t;
				private:
					// Признак того, что сборка отвечена отказом
					bool _failed;
				private:
					// Количество собранных документов
					uint32_t _documents;
				private:
					// Код отказа сборки
					error_t _error;
					// Настройки сборки записи
					settings_t _settings;
				private:
					// Врезки чужого содержимого в собираемую запись
					mutable vector <cut_t> _cuts;
					/**
					 * \~russian
					 * Стек вместимых сборки
					 *
					 * @note Стек переменен у постоянного вида: вклейка содержимого, уложенного
					 *       ссылкой, сдвигает отрезки имён полей, отсчитанные от начала буфера
					 *
					 * \~english
					 * Stack of the containers of the assembling
					 *
					 * @note The stack is mutable at a constant kind: the gluing of the content laid
					 *       by a reference shifts the segments of the names of the fields counted from the beginning of the buffer
					 *
					 * \~
					 */
					mutable vector <frame_t> _stack;
					/**
					 * \~russian
					 * Отрезки записей имён полей всех вместимых стека
					 *
					 * @details Перечень общий: часть его, принадлежащая звену, начинается со
					 *          смещения «frame_t::base» и тянется до конца, ибо учёт имени ведётся лишь у
					 *          верхнего звена, а снятие звена усекает перечень до его начала.
					 *
					 * @note Перечень общий заведён ради памяти: он держит вместимость между
					 *       вместимыми, тогда как перечень в самом звене заводился бы заново на всякое
					 *       отображение записи
					 *
					 * @note Перечень переменен по той же причине, что и стек: вклейка содержимого,
					 *       уложенного ссылкой, сдвигает отрезки, отсчитанные от начала буфера
					 *
					 * \~english
					 * Segments of the records of the names of the fields of all the containers of the stack
					 *
					 * @details The list is shared: the part belonging to a link begins at the offset «frame_t::base»
					 *          and stretches to the end, for the account of a name is kept only at the top link, and the
					 *          removal of a link truncates the list to its beginning.
					 *
					 * @note The shared list is set up for the sake of the memory: it keeps its capacity between the
					 *       containers, whereas a list in the link itself would be created anew for every mapping of a record
					 *
					 * @note The list is mutable for the same reason as the stack: the splice of a content laid by a
					 *       reference shifts the segments counted from the beginning of the buffer
					 *
					 * \~
					 */
					mutable vector <naming_t> _keys;
				private:
					/**
					 * \~russian
					 * Буфер собираемой записи
					 *
					 * @note Буфер переменен у постоянного вида: выдача цельной записи вправе
					 *       вклеить в него содержимое, уложенное ссылкой, и потребителю от того
					 *       ничего не меняется
					 *
					 * \~english
					 * Buffer of the assembled record
					 *
					 * @note The buffer is mutable at a constant kind: the issuance of a whole record
					 *       has the right to glue into it the content laid by a reference, and for the consumer
					 *       nothing changes from that
					 *
					 * \~
					 */
					mutable vector <uint8_t> _record;
				private:
					/**
					 * \~russian
					 * Указатели имён полей, свои у всякой глубины вложенности
					 *
					 * @details Держатся они СБОРКОЙ, а не звеном стека: звено заводится и
					 *          снимается на всякое вместимое, и указатель при нём стоил бы выделения
					 *          памяти на каждое из них. Держась глубиною, вместилище это переживает
					 *          закрытие вместимого и достаётся следующему той же глубины.
					 *
					 * \~english
					 * Indexes of the names of the fields, own for every depth of the nesting
					 *
					 * @details They are held by the ASSEMBLY, not by a link of the stack: a link is created and removed
					 *          for every container, and an index beside it would cost a memory allocation for each of them.
					 *          Held by the depth, this container outlives the closing of a container and is handed to the
					 *          next one of the same depth.
					 *
					 * \~
					 */
					mutable vector <vector <uint32_t>> _tables;
				private:
					/**
					 * \~russian
					 * @brief Метод объявления отказа сборки
					 *
					 * @param error код отказа сборки
					 * @return      признак успешности сборки, всегда ложь
					 *
					 * \~english
					 * @brief Method of the declaration of a refusal of the assembling
					 *
					 * @param error error code of the assembling
					 * @return      sign of the success of the assembling, always false
					 *
					 * \~
					 */
					bool fail(const error_t error) noexcept;
					/**
					 * \~russian
					 * @brief Метод проверки места, куда укладывается значение
					 *
					 * @param container признак того, что укладывается вместимое
					 * @return          признак успешности сборки
					 *
					 * \~english
					 * @brief Method of the checking of the place a value is laid into
					 *
					 * @param container sign that a container is being laid
					 * @return          sign of the success of the assembling
					 *
					 * \~
					 */
					bool prepare(const bool container) noexcept;
					/**
					 * \~russian
					 * @brief Метод перестроения указателя имён полей вместимого
					 *
					 * @param depth  глубина звена, чей указатель перестраивается
					 * @param frame  звено стека вместимых
					 * @param needed число имён, какое указателю надлежит вместить
					 *
					 * \~english
					 * @brief Method of the rebuilding of the index of the names of the fields of a container
					 *
					 * @param depth  the depth of a link whose index is rebuilt
					 * @param frame  a link of the stack of the containers
					 * @param needed the number of names the index must hold
					 *
					 * \~
					 */
					void rehash(const size_t depth, frame_t & frame, const size_t needed) noexcept;
					/**
					 * \~russian
					 * @brief Метод поверки имени поля отображения на повтор
					 *
					 * @param frame  звено стека вместимых, чьё имя поля поверяется
					 * @param offset смещение записи имени поля от начала собираемой записи
					 * @param length длина записи имени поля отображения
					 * @param digest свёртка записи имени поля отображения
					 * @return       признак того, что имя поля в этом вместимом уже было
					 *
					 * \~english
					 * @brief Method of the checking of the name of a field of a mapping for a repeat
					 *
					 * @param frame  a link of the stack of the containers whose field name is checked
					 * @param offset an offset of the record of a field name from the beginning of the record being assembled
					 * @param length the length of the record of the name of a field of a mapping
					 * @param digest the digest of the record of the name of a field of a mapping
					 * @return       a sign that the field name has already been in this container
					 *
					 * \~
					 */
					bool duplicated(frame_t & frame, const size_t offset, const size_t length, const uint64_t digest) noexcept;
					/**
					 * \~russian
					 * @brief Метод учёта уложенного значения
					 *
					 * @param start смещение начала записи уложенного значения
					 * @return      признак успешности сборки
					 *
					 * \~english
					 * @brief Method of the account of a laid value
					 *
					 * @param start offset of the beginning of the record of the laid value
					 * @return      sign of the success of the assembling
					 *
					 * \~
					 */
					bool account(const size_t start) noexcept;
					/**
					 * \~russian
					 * @brief Метод укладки начала вместимого
					 *
					 * @param mapping    признак того, что вместимое является отображением
					 * @param count      количество значений вместимого
					 * @param indefinite признак неопределённой длины вместимого
					 * @return           признак успешности сборки
					 *
					 * \~english
					 * @brief Method of the laying of the beginning of a container
					 *
					 * @param mapping    sign that the container is a mapping
					 * @param count      number of the values of the container
					 * @param indefinite sign of an indefinite length of the container
					 * @return           sign of the success of the assembling
					 *
					 * \~
					 */
					bool open(const bool mapping, const uint64_t count, const bool indefinite) noexcept;
					/**
					 * \~russian
					 * @brief Метод укладки конца вместимого
					 *
					 * @param mapping признак того, что вместимое является отображением
					 * @return        признак успешности сборки
					 *
					 * \~english
					 * @brief Method of the laying of the end of a container
					 *
					 * @param mapping sign that the container is a mapping
					 * @return        sign of the success of the assembling
					 *
					 * \~
					 */
					bool close(const bool mapping) noexcept;
					/**
					 * \~russian
					 * @brief Метод начала значения, собираемого кусками
					 *
					 * @param string признак того, что собирается строка, а не двоичные данные
					 * @return       признак успешности укладки
					 *
					 * \~english
					 * @brief Method of the beginning of a value assembled by the chunks
					 *
					 * @param string sign that a string is being assembled rather than binary data
					 * @return       sign of the success of the laying
					 *
					 * \~
					 */
					bool segment(const bool string) noexcept;
					/**
					 * \~russian
					 * @brief Метод конца значения, собираемого кусками
					 *
					 * @param string признак того, что собирается строка, а не двоичные данные
					 * @return       признак успешности укладки
					 *
					 * \~english
					 * @brief Method of the end of a value assembled by the chunks
					 *
					 * @param string sign that a string is being assembled rather than binary data
					 * @return       sign of the success of the laying
					 *
					 * \~
					 */
					bool segmentEnd(const bool string) noexcept;
					/**
					 * \~russian
					 * @brief Метод вклейки содержимого, уложенного ссылкой
					 *
					 * @details Врезки вклеиваются в буфер собираемой записи, а отрезки имён
					 *          полей, уложенных ранее, сдвигаются на вклеенное: смещения их отсчитаны от
					 *          начала буфера, и вклейка сдвинула бы их молча.
					 *
					 * \~english
					 * @brief Method of the gluing of the content laid by a reference
					 *
					 * @details The insertions are glued into the buffer of the assembled record, while the segments of the names
					 *          of the fields laid earlier are shifted by the glued: their offsets are counted from
					 *          the beginning of the buffer, and the gluing would shift them silently.
					 *
					 * \~
					 */
					void flatten() const noexcept;
					/**
					 * \~russian
					 * @brief Метод укладки октетов содержимого значения
					 *
					 * @details Содержимое, чей размер порог укладки ссылкой превысил, ложится
					 *          врезкой, а прочее копируется в буфер собираемой записи.
					 *
					 * @param buffer буфер укладываемых октетов
					 * @param size   размер укладываемых октетов
					 * @param copy   признак того, что копировать содержимое обязательно
					 *
					 * \~english
					 * @brief Method of the laying of the octets of the content of a value
					 *
					 * @details The content whose size has exceeded the threshold of the laying by a reference is laid
					 *          by an insertion, while the rest is copied into the buffer of the assembled record.
					 *
					 * @param buffer buffer of the octets being laid
					 * @param size   size of the octets being laid
					 * @param copy   sign that the copying of the content is obligatory
					 *
					 * \~
					 */
					void content(const void * buffer, const size_t size, const bool copy) noexcept;
				public:
					/**
					 * \~russian
					 * @brief Метод укладки пустого значения
					 *
					 * @return признак успешности сборки
					 *
					 * \~english
					 * @brief Method of the laying of an empty value
					 *
					 * @return sign of the success of the assembling
					 *
					 * \~
					 */
					bool nil() noexcept;
					/**
					 * \~russian
					 * @brief Метод укладки логического значения
					 *
					 * @param value укладываемое значение
					 * @return      признак успешности сборки
					 *
					 * \~english
					 * @brief Method of the laying of a logical value
					 *
					 * @param value value being laid
					 * @return      sign of the success of the assembling
					 *
					 * \~
					 */
					bool boolean(const bool value) noexcept;
					/**
					 * \~russian
					 * @brief Метод укладки целого числа со знаком
					 *
					 * @param value укладываемое значение
					 * @return      признак успешности сборки
					 *
					 * \~english
					 * @brief Method of the laying of an integer with a sign
					 *
					 * @param value value being laid
					 * @return      sign of the success of the assembling
					 *
					 * \~
					 */
					bool number(const int64_t value) noexcept;
					/**
					 * \~russian
					 * @brief Метод укладки целого числа без знака
					 *
					 * @param value укладываемое значение
					 * @return      признак успешности сборки
					 *
					 * \~english
					 * @brief Method of the laying of an integer without a sign
					 *
					 * @param value value being laid
					 * @return      sign of the success of the assembling
					 *
					 * \~
					 */
					bool number(const uint64_t value) noexcept;
					/**
					 * \~russian
					 * @brief Метод укладки дробного числа двойной точности
					 *
					 * @param value укладываемое значение
					 * @return      признак успешности сборки
					 *
					 * \~english
					 * @brief Method of the laying of a fractional number of a double precision
					 *
					 * @param value value being laid
					 * @return      sign of the success of the assembling
					 *
					 * \~
					 */
					bool number(const double value) noexcept;
					/**
					 * \~russian
					 * @brief Метод укладки дробного числа одинарной точности
					 *
					 * @param value укладываемое значение
					 * @return      признак успешности сборки
					 *
					 * \~english
					 * @brief Method of the laying of a fractional number of a single precision
					 *
					 * @param value value being laid
					 * @return      sign of the success of the assembling
					 *
					 * \~
					 */
					bool number(const float value) noexcept;
					/**
					 * \~russian
					 * @brief Метод укладки строки
					 *
					 * @param value укладываемое значение
					 * @return      признак успешности сборки
					 *
					 * \~english
					 * @brief Method of the laying of a string
					 *
					 * @param value value being laid
					 * @return      sign of the success of the assembling
					 *
					 * \~
					 */
					bool text(const string_view value) noexcept;
					/**
					 * \~russian
					 * @brief Метод укладки двоичных данных
					 *
					 * @param buffer буфер укладываемых данных
					 * @param size   размер укладываемых данных в октетах
					 * @return       признак успешности сборки
					 *
					 * \~english
					 * @brief Method of the laying of binary data
					 *
					 * @param buffer buffer of the data being laid
					 * @param size   size of the data being laid in octets
					 * @return       sign of the success of the assembling
					 *
					 * \~
					 */
					bool blob(const void * buffer, const size_t size) noexcept;
					/**
					 * \~russian
					 * @brief Метод укладки отметки времени
					 *
					 * @param value укладываемое значение
					 * @return      признак успешности сборки
					 *
					 * \~english
					 * @brief Method of the laying of a time stamp
					 *
					 * @param value value being laid
					 * @return      sign of the success of the assembling
					 *
					 * \~
					 */
					bool timestamp(const int64_t value) noexcept;
					/**
					 * \~russian
					 * @brief Метод укладки опознавателя
					 *
					 * @param buffer буфер укладываемого опознавателя
					 * @param size   размер укладываемого опознавателя в октетах
					 * @return       признак успешности сборки
					 *
					 * \~english
					 * @brief Method of the laying of an identifier
					 *
					 * @param buffer buffer of the identifier being laid
					 * @param size   size of the identifier being laid in octets
					 * @return       sign of the success of the assembling
					 *
					 * \~
					 */
					bool uuid(const void * buffer, const size_t size) noexcept;
					/**
					 * \~russian
					 * @brief Метод укладки целого числа неограниченной ширины
					 *
					 * @details Октеты величины укладываются от младшего к старшему, и старший
					 *          октет нулевым быть не вправе: иначе одно и то же число получило бы
					 *          несколько записей, и строгий вид стал бы невозможен.
					 *
					 * @param buffer   буфер октетов величины
					 * @param size     размер октетов величины
					 * @param negative признак того, что число меньше нуля
					 * @return         признак успешности сборки
					 *
					 * \~english
					 * @brief Method of the laying of an integer of an unlimited width
					 *
					 * @details The octets of the magnitude are laid from the low one to the high one, and the high
					 *          octet has no right to be a zero one: otherwise one and the same number would receive
					 *          several records, and the strict kind would become impossible.
					 *
					 * @param buffer   buffer of the octets of the magnitude
					 * @param size     size of the octets of the magnitude
					 * @param negative sign that the number is less than zero
					 * @return         sign of the success of the assembling
					 *
					 * \~
					 */
					bool bignum(const void * buffer, const size_t size, const bool negative) noexcept;
					/**
					 * \~russian
					 * @brief Метод укладки десятичного числа
					 *
					 * @note Порядок, равный нулю, укладывается целым неограниченной ширины, а
					 *       не десятичным числом: значение у них одно и то же, а строгий вид
					 *       записи обязывает одному значению отвечать одной записи
					 *
					 * @note Закреплено проверками `CodecAbcWriter.ExtensionRoundtrip`,
					 *       `CodecAbcDocument.Extensions` и `CodecAbcValue.AbsorbFromDocument`:
					 *       подмена условия (порядок всегда дробным) краснит все три (04.09.2026)
					 *
					 * @param buffer   буфер октетов величины
					 * @param size     размер октетов величины
					 * @param negative признак того, что число меньше нуля
					 * @param exponent десятичный порядок величины
					 * @return         признак успешности сборки
					 *
					 * \~english
					 * @brief Method of the laying of a decimal number
					 *
					 * @note An exponent equal to zero is laid by an integer of an unlimited width rather
					 *       than by a decimal number: their value is one and the same, while the strict kind
					 *       of the record obliges one record to correspond to one value
					 *
					 * @note Fixed by the checks `CodecAbcWriter.ExtensionRoundtrip`, `CodecAbcDocument.Extensions` and
					 *       `CodecAbcValue.AbsorbFromDocument`: a substitution of the condition (an exponent always by a
					 *       fractional) turns all three red (2026-09-04)
					 *
					 * @param buffer   buffer of the octets of the magnitude
					 * @param size     size of the octets of the magnitude
					 * @param negative sign that the number is less than zero
					 * @param exponent decimal exponent of the magnitude
					 * @return         sign of the success of the assembling
					 *
					 * \~
					 */
					bool decimal(const void * buffer, const size_t size, const bool negative, const int64_t exponent) noexcept;
					/**
					 * \~russian
					 * @brief Метод укладки открытого расширения
					 *
					 * @details Расширение это заводится потребителем, а не модулем: номер подвида
					 *          толкует он сам, а запись несёт его вместе с октетами. Так к записи прибавляется
					 *          свой вид значения, и разбору чужой записи он не мешает ничем - разбиратель
					 *          выдаёт расширение отдельным событием, не пытаясь его толковать.
					 *
					 * @note Номера подвидов модулем не заняты вовсе и потребителю принадлежат
					 *       целиком: соглашение о них есть дело того, кто запись пишет и читает
					 *
					 * @param subtype номер подвида расширения, заведённый потребителем
					 * @param buffer  буфер октетов расширения
					 * @param size    размер октетов расширения
					 * @return        признак успешности сборки
					 *
					 * \~english
					 * @brief Method of the laying of an open extension
					 *
					 * @details This extension is instituted by the consumer rather than by the module: the number of the subtype
					 *          is interpreted by it itself, while the record carries it together with the octets. Thus its own kind
					 *          of a value is added to the record, and it does not hinder the parsing of a foreign record in any way — the parser
					 *          issues the extension by a separate event without attempting to interpret it.
					 *
					 * @note The numbers of the subtypes are not occupied by the module at all and belong to the consumer
					 *       entirely: the agreement about them is the affair of the one who writes and reads the record
					 *
					 * @param subtype number of the subtype of the extension instituted by the consumer
					 * @param buffer  buffer of the octets of the extension
					 * @param size    size of the octets of the extension
					 * @return        sign of the success of the assembling
					 *
					 * \~
					 */
					bool custom(const uint64_t subtype, const void * buffer, const size_t size) noexcept;
				public:
					/**
					 * \~russian
					 * @brief Метод начала строки, собираемой кусками
					 *
					 * @details Строка эта кладётся, когда длина её наперёд неизвестна: куски
					 *          её ложатся один за другим обыкновенными строками, а концом объявляется
					 *          их завершение. Так большой текст уходит в запись потоком, не собираясь
					 *          в памяти целиком.
					 *
					 * @note Строгий вид записи неопределённую длину отвергает: длина обязана
					 *       быть объявлена, иначе запись одного и того же значения выйдет разной
					 *
					 * @note Закреплено проверкой `CodecAbcWriter.Canonical`: снятие заслона
					 *       краснит её (04.09.2026)
					 *
					 * @return признак успешности укладки
					 *
					 * \~english
					 * @brief Method of the beginning of a string assembled by the chunks
					 *
					 * @details This string is laid when its length is not known beforehand: its chunks
					 *          lie one after another as ordinary strings, while their completion is declared by the end.
					 *          Thus a large text goes into the record by a stream without being assembled
					 *          in the memory as a whole.
					 *
					 * @note The strict kind of the record rejects an indefinite length: the length is obliged
					 *       to be declared, otherwise the record of one and the same value will come out different
					 *
					 * @note Fixed by a check `CodecAbcWriter.Canonical`: the removal of the guard turns it red
					 *       (2026-09-04)
					 *
					 * @return sign of the success of the laying
					 *
					 * \~
					 */
					bool textBegin() noexcept;
					/**
					 * \~russian
					 * @brief Метод конца строки, собираемой кусками
					 *
					 * @return признак успешности укладки
					 *
					 * \~english
					 * @brief Method of the end of a string assembled by the chunks
					 *
					 * @return sign of the success of the laying
					 *
					 * \~
					 */
					bool textEnd() noexcept;
					/**
					 * \~russian
					 * @brief Метод начала двоичных данных, собираемых кусками
					 *
					 * @return признак успешности укладки
					 *
					 * \~english
					 * @brief Method of the beginning of binary data assembled by the chunks
					 *
					 * @return sign of the success of the laying
					 *
					 * \~
					 */
					bool blobBegin() noexcept;
					/**
					 * \~russian
					 * @brief Метод конца двоичных данных, собираемых кусками
					 *
					 * @return признак успешности укладки
					 *
					 * \~english
					 * @brief Method of the end of binary data assembled by the chunks
					 *
					 * @return sign of the success of the laying
					 *
					 * \~
					 */
					bool blobEnd() noexcept;
					/**
					 * \~russian
					 * @brief Метод укладки начала массива объявленной длины
					 *
					 * @param count количество значений массива
					 * @return      признак успешности сборки
					 *
					 * \~english
					 * @brief Method of the laying of the beginning of an array of a declared length
					 *
					 * @param count number of the values of the array
					 * @return      sign of the success of the assembling
					 *
					 * \~
					 */
					bool arrayBegin(const uint64_t count) noexcept;
					/**
					 * \~russian
					 * @brief Метод укладки начала массива неопределённой длины
					 *
					 * @return признак успешности сборки
					 *
					 * \~english
					 * @brief Method of the laying of the beginning of an array of an indefinite length
					 *
					 * @return sign of the success of the assembling
					 *
					 * \~
					 */
					bool arrayBegin() noexcept;
					/**
					 * \~russian
					 * @brief Метод укладки конца массива
					 *
					 * @return признак успешности сборки
					 *
					 * \~english
					 * @brief Method of the laying of the end of an array
					 *
					 * @return sign of the success of the assembling
					 *
					 * \~
					 */
					bool arrayEnd() noexcept;
					/**
					 * \~russian
					 * @brief Метод укладки начала отображения объявленной длины
					 *
					 * @param count количество пар отображения
					 * @return      признак успешности сборки
					 *
					 * \~english
					 * @brief Method of the laying of the beginning of a mapping of a declared length
					 *
					 * @param count number of the pairs of the mapping
					 * @return      sign of the success of the assembling
					 *
					 * \~
					 */
					bool mapBegin(const uint64_t count) noexcept;
					/**
					 * \~russian
					 * @brief Метод укладки начала отображения неопределённой длины
					 *
					 * @return признак успешности сборки
					 *
					 * \~english
					 * @brief Method of the laying of the beginning of a mapping of an indefinite length
					 *
					 * @return sign of the success of the assembling
					 *
					 * \~
					 */
					bool mapBegin() noexcept;
					/**
					 * \~russian
					 * @brief Метод укладки конца отображения
					 *
					 * @return признак успешности сборки
					 *
					 * \~english
					 * @brief Method of the laying of the end of a mapping
					 *
					 * @return sign of the success of the assembling
					 *
					 * \~
					 */
					bool mapEnd() noexcept;
				public:
					/**
					 * \~russian
					 * @brief Метод сброса состояния сборки
					 *
					 * @details Сброс опустошает вместилища сборки, СОХРАНЯЯ их запас, и тем
					 *          снимает выдачу памяти со всякой последующей записи. Собирающему
					 *          многие записи подряд надлежит держать одну сборку и звать сброс, а не
					 *          заводить сборку на всякую запись.
					 *
					 * @note Замер 23.08.2026, малая запись, 200 000 кругов: своя сборка на
					 *       всякую запись идёт 0.17 мкс, одна сборка со сбросом - 0.04 мкс, то
					 *       есть в ЧЕТЫРЕ раза быстрее. Плата эта приходится на заведение трёх
					 *       вместилищ и на возврат их системе, а не на саму укладку
					 *
					 * \~english
					 * @brief Method of the reset of the state of the assembling
					 *
					 * @details The reset empties the containers of the assembling KEEPING their reserve,
					 *          and thereby removes the allocation of memory from every subsequent record.
					 *
					 * @note Measurement of 23.08.2026, a small record, 200 000 rounds: an own assembling
					 *       per every record runs at 0.17 us, a single assembling with a reset — at 0.04 us,
					 *       that is FOUR times faster
					 *
					 * \~
					 */
					void reset() noexcept;
					/**
					 * \~russian
					 * @brief Метод проверки завершённости собранной записи
					 *
					 * @details Запись завершена, когда все вместимые закрыты и уложен хотя бы
					 *          один документ.
					 *
					 * @return признак завершённости собранной записи
					 *
					 * \~english
					 * @brief Method of the checking of the completeness of an assembled record
					 *
					 * @details A record is completed when all the containers are closed and at least
					 *          one document is laid.
					 *
					 * @return sign of the completeness of the assembled record
					 *
					 * \~
					 */
					bool complete() const noexcept;
					/**
					 * \~russian
					 * @brief Метод извлечения собранной записи
					 *
					 * @return собранная запись
					 *
					 * \~english
					 * @brief Method of the extraction of an assembled record
					 *
					 * @return assembled record
					 *
					 * \~
					 */
					const vector <uint8_t> & record() const noexcept;
					/**
					 * \~russian
					 * @brief Метод извлечения собранной записи кусками
					 *
					 * @details Куски эти подаются средству записи россыпью - скажем, вызовом
					 *          writev: содержимое, уложенное ссылкой, в буфер записи не копируется вовсе,
					 *          и крупные значения уходят наружу, не быв удвоены в памяти.
					 *
					 * @note Куски ссылаются на память сборки и на память потребителя: живут они
					 *       не дольше и той, и другой
					 *
					 * @return куски собранной записи по порядку
					 *
					 * \~english
					 * @brief Method of the extraction of an assembled record by the pieces
					 *
					 * @details These pieces are submitted to the means of the writing scattered — say, by the call of
					 *          writev: the content laid by a reference is not copied into the buffer of the record at all,
					 *          and the large values go outside without having been doubled in the memory.
					 *
					 * @note The pieces refer to the memory of the assembling and to the memory of the consumer: they live
					 *       no longer than both the one and the other
					 *
					 * @return pieces of the assembled record in order
					 *
					 * \~
					 */
					vector <piece_t> pieces() const noexcept;
					/**
					 * \~russian
					 * @brief Метод извлечения длины собранной записи
					 *
					 * @note Длина эта считает и содержимое, уложенное ссылкой, оттого размеру
					 *       буфера собираемой записи она равна не всегда
					 *
					 * @return длина собранной записи в октетах
					 *
					 * \~english
					 * @brief Method of the extraction of the length of an assembled record
					 *
					 * @note This length counts the content laid by a reference as well, whereby it is not always
					 *       equal to the size of the buffer of the assembled record
					 *
					 * @return length of the assembled record in octets
					 *
					 * \~
					 */
					size_t length() const noexcept;
					/**
					 * \~russian
					 * @brief Метод извлечения кода отказа сборки
					 *
					 * @return код отказа сборки
					 *
					 * \~english
					 * @brief Method of the extraction of the error code of the assembling
					 *
					 * @return error code of the assembling
					 *
					 * \~
					 */
					error_t error() const noexcept;
					/**
					 * \~russian
					 * @brief Метод извлечения глубины вложенности сборки
					 *
					 * @return глубина вложенности сборки
					 *
					 * \~english
					 * @brief Method of the extraction of the depth of the nesting of the assembling
					 *
					 * @return depth of the nesting of the assembling
					 *
					 * \~
					 */
					uint32_t depth() const noexcept;
				public:
					/**
					 * \~russian
					 * @brief Метод извлечения настроек сборки записи
					 *
					 * @return настройки сборки записи
					 *
					 * \~english
					 * @brief Method of the extraction of the settings of the assembling of a record
					 *
					 * @return settings of the assembling of a record
					 *
					 * \~
					 */
					const settings_t & settings() const noexcept;
					/**
					 * \~russian
					 * @brief Метод установки настроек сборки записи
					 *
					 * @param settings устанавливаемые настройки сборки записи
					 * @return         признак принятия настроек записи
					 *
					 * \~english
					 * @brief Method of the setting of the settings of the assembling of a record
					 *
					 * @param settings settings of the assembling of a record being set
					 * @return         sign of the acceptance of the settings of the writing
					 *
					 * \~
					 */
					bool settings(const settings_t & settings) noexcept;
				public:
					/**
					 * \~russian
					 * @brief Конструктор по умолчанию класса сборки бинарной записи
					 *
					 * \~english
					 * @brief Constructor by default
					 *
					 * \~
					 */
					explicit Writer() noexcept;
					/**
					 * \~russian
					 * @brief Конструктор класса сборки бинарной записи с заданными параметрами
					 *
					 * @param settings настройки записи текста
					 *
					 * \~english
					 * @brief Constructor with the specified parameters
					 *
					 * @param settings settings of the writing of a text
					 *
					 * \~
					 */
					explicit Writer(const settings_t & settings) noexcept;
					/**
					 * \~russian
					 * @brief Деструктор класса сборки бинарной записи
					 *
					 * \~english
					 * @brief Destructor of the class
					 *
					 * \~
					 */
					~Writer() noexcept = default;
			} writer_t;
		};
	};
};

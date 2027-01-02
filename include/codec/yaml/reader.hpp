/**
 * @file reader.hpp
 * @date 2026-08-17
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
 * @brief Заголовочный файл потокового чтения текста YAML — разбор блочных построений
 *        стопою отступов с выдачей событий по мере чтения
 *
 * \~english
 * @brief Header file of the streaming reading of a YAML text — the parsing of the block constructions
 *        by a stack of the indentations with the issuance of the events as the reading goes on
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
#include <unordered_map>
#include <unordered_set>

/**
 * Подключаем заголовочные файлы модуля
 */
#include "common.hpp"
#include "encoding.hpp"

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
		 * @brief Пространство имён контейнера YAML
		 *
		 * \~english
		 * @brief YAML container namespace
		 *
		 * \~
		 */
		namespace yaml {
			/**
			 * \~russian
			 * @note Имя `HUNGRY` при значении 0x01 общее со всеми прочими кодеками рамки -
			 *       CSV, INI, JSON, TOML, XML, CEF и syslog, - и значит оно «разбору требуется
			 *       продолжение текста». Прежде у одного лишь YAML оно звалось `PARSING`:
			 *       смысл был тот же, имя разное, и расхождение то случайно
			 *
			 * @note Переименование ведено вместе со снятием записи о расхождении, а не после
			 *       неё: запись, пережившая правку, была бы доводом при коде, коду
			 *       противоречащим, - а таких пар за день нашлось уже две
			 *
			 * \~english
			 * @note The name `HUNGRY` at the value 0x01 is shared with all the other codecs of the frame —
			 *       CSV, INI, JSON, TOML, XML, CEF and syslog, — and it means "the parsing needs a continuation
			 *       of the text". Formerly YAML alone called it `PARSING`: the sense was the same, the name
			 *       was other, and that divergence was accidental
			 *
			 * @note The renaming was carried out together with the removal of the record about the divergence, and
			 *       not after it: a record surviving an edit would be an argument beside the code while
			 *       contradicting the code — and in a single day two such pairs had been found already
			 *
			 * \~
			 */
			enum class state_t : uint8_t {
				READY    = 0x00, // Чтение заведено, текст ещё не подавался
				HUNGRY   = 0x01, // Разбору требуется продолжение текста
				FINISHED = 0x02, // Текст разобран до конца
				FAILED   = 0x03  // Разбор прекращён отказом
			};

			/**
			 * \~russian
			 * @brief Структура значения, выданное событием чтения
			 *
			 * @details Поле содержимого ссылается на память, принадлежащую хранилищу
			 *          чтения, и живёт до получения следующего события.
			 *
			 * \~english
			 * @brief Structure of the value provided by a read event
			 *
			 * @details The field of the content refers to the memory belonging to the storage
			 *          of the reading and lives until the obtaining of the next event.
			 *
			 * \~
			 */
			typedef struct __AWH_SHARED_EXPORT__ Content {
				/**
				 * \~russian
				 * Признак того, что значение собрано внутри поточного построения
				 *
				 * @note Записи поточного построения строкою не отделены: их стоит на строке
				 *       сколько угодно, и привязать значение к отрезку строк нельзя. Держащему
				 *       документ целиком признак этот велит не переносить такое значение
				 *       дословно, а собирать заново
				 *
				 * \~english
				 * Sign that a value was collected inside a flow construction
				 *
				 * @note The records of a flow construction are not separated by a line: any number of them may
				 *       stand on one line, and a value cannot be tied to a span of the lines. For the one holding
				 *       a document in full this sign orders not to carry such a value verbatim, but to collect it anew
				 *
				 * \~
				 */
				bool flow;
				/**
				 * \~russian
				 * Признак того, что документ наречие своё директивой объявил
				 *
				 * @note Признак этот принадлежит документу, а не потоку: директива есть
				 *       принадлежность документа и стоит перед каждою чертою начала своею.
				 *       Держащему документ целиком он велит вернуть директиву перезаписью
				 *       ровно тем документам, у каких она стояла
				 *
				 * \~english
				 * Sign that a document declared its dialect by a directive
				 *
				 * @note This sign belongs to a document rather than to a stream: a directive is an appurtenance of
				 *       a document and stands before each of the dashes of its beginning. For the one holding a document
				 *       in full it orders a rewriting to return the directive exactly to those documents where it
				 *       had stood
				 *
				 * \~
				 */
				bool versioned;
				// Вид значения, разрешённый действующей схемой
				type_t type;
				// Вид записи значения в исходном тексте
				style_t style;
				/**
				 * \~russian
				 * Схема, действовавшая при выдаче события
				 *
				 * @note Схема эта берётся событием, а не чтением целиком: директива `%YAML 1.1`
				 *       переводит на наречие 1.1 один свой документ, а поток вправе нести
				 *       документы обоих наречий. Спроси схему у чтения по концу разбора - и
				 *       получишь наречие документа последнего, каким бы ни был первый
				 *
				 * \~english
				 * The schema in force at the moment of the issuance of an event
				 *
				 * @note This schema is taken by an event rather than by the reading as a whole: the directive `%YAML 1.1`
				 *       switches to the dialect 1.1 one document of its own, while a stream is entitled to carry the
				 *       documents of both dialects. Ask the schema of the reading by the place of the parsing — and you
				 *       receive the dialect of the last document, whichever the first one was
				 *
				 * \~
				 */
				schema_t schema;
				// Положение значения в исходном тексте
				location_t location;
				/**
				 * \~russian
				 * Метка типа, значению предпосланная, приведённая к полному виду
				 *
				 * @note Сокращение раскрывается объявлением своим: `!!str` выдаётся записью
				 *       `tag:yaml.org,2002:str`, а `!свой` - записью `!свой`. Потребителю
				 *       незачем знать, каким сокращением метка записана была
				 *
				 * \~english
				 * A tag placed before a value, brought to its full form
				 *
				 * @note An abbreviation is expanded by its own declaration: `!!str` is issued as the record
				 *       `tag:yaml.org,2002:str`, while `!own` as the record `!own`. A consumer has no need to know
				 *       by which abbreviation the tag had been written
				 *
				 * \~
				 */
				string_view tag;
				// Содержимое значения, приведённое к окончательному виду
				string_view text;
				/**
				 * \~russian
				 * Имя метки, значению предпосланной, пусто при отсутствии её
				 *
				 * @note Событие ссылки несёт имя её полем содержимого, а не полем этим: ссылка
				 *       сама значением не является, и содержимое её есть имя метки, на которую
				 *       она указывает
				 *
				 * \~english
				 * A name of a label placed before a value, empty when there is none
				 *
				 * @note An event of a reference carries its name by the field of the content rather than by this
				 *       field: the reference is not a value of its own, and its content is the name of the label
				 *       it points at
				 *
				 * \~
				 */
				string_view anchor;
				/**
				 * \~russian
				 * @brief Конструктор структуры значения, выданное событием чтения
				 *
				 * \~english
				 * @brief Constructor of the structure
				 *
				 * \~
				 */
				explicit Content() noexcept;
			} content_t;
			/**
			 * \~russian
			 * @brief Класс потокового чтения текста YAML
			 *
			 * @details Текст подаётся кусками и разбирается построчно: событие выдаётся
			 *          лишь тогда, когда строка прочитана целиком и прирасти уже не может. Оттого
			 *          выдача не зависит от того, как текст нарезан на куски при подаче.
			 *
			 * @warning Заводится чтение по частям, и построения, ещё не заведённые -
			 *          составные имена пар, - отвечают отказом, а не молчаливым разбором
			 *          наугад: молчаливый разбор выдал бы дерево, исходному тексту не
			 *          отвечающее. Имя, само построением являющееся, нуждается в дереве, и
			 *          заводится оно вместе с держащим документ целиком
			 *
			 * @note Ссылки чтением не раскрываются: событие ссылки выдаётся как есть, а
			 *       раскрытие её есть забота держащего документ целиком. Потоковое чтение
			 *       памяти под дерево не отводит вовсе, и раскрывать ему нечего, а предел
			 *       раскрытия `MAX_EXPANSION` оттого стережёт не здесь, а там
			 *
			 * @warning КОПИЯ ЧТЕНИЯ УНОСИТ ВИДЫ, В ИСХОДНИК УКАЗЫВАЮЩИЕ. Свёртки событий
			 *          хранятся готовыми видами в строки самого чтения, и заводитель копии, неявный,
			 *          переносит их как есть - виды копии продолжают указывать в память ИСХОДНОГО
			 *          объекта. Покуда исходник жив, копия читается верно; переживи копия исходник -
			 *          обращение к её видам есть обращение к освобождённому. Надзор за памятью валит
			 *          это `stack-use-after-scope`, замерено щупом
			 *
			 * @note Довод принесён от кодеков JSON и XML, где виды хранятся
			 *       УКАЗАНИЯМИ в своё хранилище и копия перебазирует их сама собою. Здесь устройство
			 *       иное, и потому ручательство обратное
			 *
			 * @warning Правка возможна тремя путями - запретить копирование, завести
			 *          перебазирующий заводитель копии либо перейти на указания вместо видов, - и всякий
			 *          из них меняет договор либо устройство. Решение вынесено за пределы кодека
			 *
			 * @note Порок ПОДТВЕРЖДЁН заново 09.09.2026 и держится по-прежнему. Воспроизведение
			 *       УЗКОЕ, и знать его надобно точно: копия снимается с чтения, УЖЕ СТОЯЩЕГО на
			 *       событии, исходник сносится, а у копии читается ТЕКУЩЕЕ событие - `next()` при
			 *       этом НЕ зовётся
			 *
			 * @warning Три щупа из четырёх вернулись чистыми, и все три были поставлены мимо:
			 *          `next()` у копии виды ПЕРЕСЧИТЫВАЕТ, и всякий опыт, зовущий его, порока не
			 *          увидит вовсе. Опасно тут именно чтение без `next()`
			 *
			 * @note Кодеки расходятся ИСХОДОМ, но не корнем - замерено надзором за памятью:
			 *       INI и YAML отвечают `heap-use-after-free` (освобождённое заведено в `feed`),
			 *       а TOML отказа надзора не даёт вовсе и отдаёт значение ПУСТЫМ - при живом
			 *       исходнике та же копия читает его верно. Молчание надзора здесь не значит
			 *       исправности: копия и там от исходника не независима
			 *
			 * \~english
			 * @brief Class for streaming YAML text reading
			 *
			 * @details A text is fed by the chunks and is parsed line by line: an event is issued
			 *          only when a line is read in full and can no longer grow. Whereby the issuance
			 *          does not depend on how the text is cut into the chunks at the feeding.
			 *
			 * @warning The reading is being created by the parts, and the constructions not yet created —
			 *          the complex keys of the pairs — answer with a refusal rather than with a silent parsing
			 *          at random: a silent parsing would issue a tree not corresponding to the source text
			 *
			 * @note The aliases are not expanded by the reading: an event of an alias is issued as it is,
			 *       and the expansion of it is the concern of the one holding a document in full
			 *
			 * @warning THE COPY OF THE READING CARRIES THE VIEWS POINTING INTO THE ORIGINAL. The digests of
			 *          the events are held as ready views into the strings of the reading itself, and the
			 *          copy maker, the implicit one, transfers them as they are — the views of the copy keep
			 *          pointing into the memory of the ORIGINAL object. While the original lives, the copy
			 *          reads correctly; should the copy outlive the original — an access to its views is an
			 *          access to freed memory. The memory supervisor brings this down as
			 *          `stack-use-after-scope`, measured by a probe
			 *
			 * @note The argument is brought from the codecs JSON and XML, where the views are held by
			 *       POINTERS into their own storage and a copy re-bases them of its own accord. Here the
			 *       arrangement is other, and whereby the guarantee is the reverse
			 *
			 * @warning A fix is possible by three paths — to forbid the copying, to make a copy maker that
			 *          re-bases, or to move to pointers instead of views — and each of them changes the
			 *          contract or the arrangement. The decision has been carried beyond the bounds of the
			 *          codec
			 *
			 * @note The flaw was CONFIRMED anew on 2026-09-09 and holds as before. The reproduction is
			 *       NARROW, and one ought to know it exactly: a copy is taken from a reading ALREADY
			 *       STANDING on an event, the original is destroyed, and at the copy the CURRENT event is
			 *       read — `next()` is NOT called thereby
			 *
			 * @warning Three probes of four came back clean, and all the three were placed beside the
			 *          mark: `next()` at a copy RE-COMPUTES the views, and any experiment calling it will
			 *          see no flaw at all. What is dangerous here is exactly the reading without `next()`
			 *
			 * @note The codecs diverge by the OUTCOME, but not by the root — measured by the memory
			 *       supervisor: INI and YAML answer `heap-use-after-free` (the freed is born in `feed`),
			 *       while TOML gives no supervisor refusal at all and issues the value EMPTY — with a
			 *       living original the selfsame copy reads it correctly. The silence of the supervisor
			 *       here does not mean soundness: the copy there is no less dependent on the original
			 *
			 * \~
			 */
			typedef class __AWH_SHARED_EXPORT__ Reader {
				private:
					/**
					 * \~russian
					 * @brief Виды открытых уровней вложенности
					 *
					 * \~english
					 * @brief Kinds of the opened levels of the nesting
					 *
					 * \~
					 */
					enum class nesting_t : uint8_t {
						MAPPING  = 0x00, // Уровень отображения пар
						SEQUENCE = 0x01  // Уровень перечня значений
					};
					/**
					 * \~russian
					 * @brief Состояния разбора поточного построения
					 *
					 * \~english
					 * @brief States of the parsing of a flow construction
					 *
					 * \~
					 */
					enum class flow_t : uint8_t {
						ENTRY = 0x00, // Ожидается очередное значение либо закрывающая скобка
						AFTER = 0x01  // Ожидается запятая, двоеточие либо закрывающая скобка
					};
				public:
					/**
					 * \~russian
					 * @brief Структура настроек разбора текста
					 *
					 * \~english
					 * @brief Structure of text parsing settings
					 *
					 * \~
					 */
					typedef struct __AWH_SHARED_EXPORT__ Settings {
						// Признак выдачи пустых строк отдельным событием
						bool emitBlanks;
						// Признак выдачи примечаний отдельным событием
						bool emitComments;
						// Наибольшая допустимая глубина вложенности, ноль - предел по умолчанию
						uint32_t maxDepth;
						// Наибольшая допустимая длина скалярного значения, ноль - предел по умолчанию
						uint32_t maxScalar;
						// Схема разрешения видов скалярных значений
						schema_t schema;
						// Кодировка, навязанная извне вопреки метке порядка байтов
						encoding_t encoding;
						// Правило обращения с повторяющимся именем пары отображения
						duplicate_t duplicates;
						/**
						 * \~russian
						 * @brief Конструктор структуры настроек разбора текста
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
					 * @brief Структура открытого поточного построения
					 *
					 * \~english
					 * @brief Structure of an open flow-line configuration
					 *
					 * \~
					 */
					typedef struct __AWH_SHARED_EXPORT__ Bracket {
						// Признак того, что построение уже несёт значения
						bool filled;
						/**
						 * \~russian
						 * Признак того, что запись объявлена вопросом составного имени
						 *
						 * @note Вопрос, содержимого за собою не имеющий, даёт пару из двух
						 *       пустот - имени и значения, - тогда как имя без двоеточия даёт
						 *       одну лишь пустоту значения. Различить их можно только этим
						 *       признаком. Случай DFF7 набора yaml-test-suite
						 *
						 * \~english
						 * Sign that a record is declared by the question of a complex key
						 *
						 * @note A question with no content behind it gives a pair of two emptinesses — of a name and of a
						 *       value, — while a name without a colon gives an emptiness of a value alone. Only this sign
						 *       distinguishes the two. Case DFF7 of the yaml-test-suite set
						 *
						 * \~
						 */
						bool asked;
						/**
						 * \~russian
						 * Признак того, что разбирается значение пары, а не имя её
						 *
						 * @note Отображение `{a, b}` описанием дозволено: значения пар пусты. Отличить
						 *       имя без значения от значения можно лишь признаком этим - двоеточие,
						 *       имя от значения отделяющее, стоит уже позади
						 *
						 * \~english
						 * Sign that a value of a pair is being parsed, and not its name
						 *
						 * @note A mapping `{a, b}` is allowed by the description: the values of the pairs are empty. To tell a
						 *       name without a value apart from a value is possible by this sign alone — the colon separating
						 *       a name from a value is already behind
						 *
						 * \~
						 */
						bool valued;
						/**
						 * \~russian
						 * Признак того, что внутри перечня открыто отображение об одной паре
						 *
						 * @details Описание берёт запись `[ имя: значение ]` правилом `ns-flow-pair`:
						 *          запись перечня там есть отображение, одну пару несущее. Отображение это
						 *          скобок своих не имеет вовсе, и закрывается оно запятой либо скобкой перечня.
						 *
						 * \~english
						 * Sign that a mapping of a single pair is opened inside a sequence
						 *
						 * @details The description takes the record `[ name: value ]` by the `ns-flow-pair` rule:
						 *          an entry of a sequence there is a mapping carrying one pair. That mapping has no brackets
						 *          of its own at all, and it is closed by a comma or by the bracket of the sequence.
						 *
						 * \~
						 */
						bool paired;
						/**
						 * \~russian
						 * Признак того, что запись построения начата и разделителем не закрыта
						 *
						 * @details Признак наполнения не годится: он объявляет, что построение
						 *          значения несло когда-либо, а нужно знать, начата ли запись СЕЙЧАС.
						 *          Запись `{a}` пустое значение пары получает, а запись `{a: 1,}` -
						 *          нет: запятая запись закрыла, и закрывающей скобке пары уже не видно.
						 *
						 * @note Прежде обе получали его поровну, и запятая перед скобкою рождала
						 *       лишнюю пустую пару. Случаи 4ABK и FRK4 набора yaml-test-suite
						 *
						 * \~english
						 * Sign that a record of a construction is begun and is not closed by a separator
						 *
						 * @details A sign of the filling does not serve: it declares that a construction of a value carried
						 *          something ever, while what is needed is to know whether a record is begun NOW. The record
						 *          `{a}` receives an empty value of a pair, while the record `{a: 1,}` does not: a comma closed
						 *          the record, and a closing bracket no longer sees a pair.
						 *
						 * @note Formerly both received it alike, and a comma before a bracket gave birth to a superfluous empty
						 *       pair. Cases 4ABK and FRK4 of the yaml-test-suite set
						 *
						 * \~
						 */
						bool entered;
						/**
						 * \~russian
						 * Место начала событий очередной записи в накопителе строки
						 *
						 * @details Отображение об одной паре опознаётся двоеточием, за именем стоящим, -
						 *          а событие имени к тому времени поставлено уже. Место это и позволяет
						 *          вставить событие открытия отображения перед именем, а не за ним.
						 *
						 * \~english
						 * Place of the beginning of the events of the current entry in the accumulator of the line
						 *
						 * @details A mapping of a single pair is recognized by the colon standing after the name — and
						 *          the event of the name is placed by that time already. This place allows the event of the opening
						 *          of the mapping to be inserted before the name rather than after it.
						 *
						 * \~
						 */
						size_t origin;
						// Вид открытого поточного построения
						nesting_t kind;
						/**
						 * \~russian
						 * @brief Конструктор структуры открытого поточного построения
						 *
						 * @param kind вид открытого поточного построения
						 *
						 * \~english
						 * @brief Constructor of the structure
						 *
						 * @param kind kind of the opened flow construction
						 *
						 * \~
						 */
						explicit Bracket(const nesting_t kind) noexcept;
					} bracket_t;
					/**
					 * \~russian
					 * @brief Структура открытого уровеня вложенности
					 *
					 * \~english
					 * @brief Structure of an open nesting level
					 *
					 * \~
					 */
					typedef struct __AWH_SHARED_EXPORT__ Level {
						/**
						 * \~russian
						 * Признак того, что уровень открыт значением пары, стоящим на отступе имени её
						 *
						 * @note Перечень, стоящий на отступе имени своей пары, описанием дозволен, и
						 *       закрытием по отступу он не снимается: снимает его следующая пара того
						 *       же отображения. Уровень же, на том отступе открытый сам по себе, есть
						 *       смешение перечня с отображением, и его надлежит отвергнуть
						 *
						 * \~english
						 * Sign that a level is opened by a value of a pair standing at the indentation of its name
						 *
						 * @note A sequence standing at the indentation of the name of its own pair is allowed by the
						 *       description, and a closing by an indentation does not remove it: it is removed by the next pair
						 *       of the same mapping. A level, however, opened at that indentation on its own is a mixture of
						 *       a sequence with a mapping, and it is to be refused
						 *
						 * \~
						 */
						bool implied;
						// Отступ, на котором уровень открыт
						uint32_t indent;
						// Вид открытого уровня вложенности
						nesting_t kind;
						/**
						 * \~russian
						 * @brief Конструктор структуры открытого уровеня вложенности
						 *
						 * @param kind    вид открытого уровня вложенности
						 * @param indent  отступ, на котором уровень открыт
						 * @param implied признак открытия уровня значением пары на отступе имени её
						 *
						 * \~english
						 * @brief Constructor of the structure
						 *
						 * @param kind    kind of the opened level of the nesting
						 * @param indent  indentation at which the level is opened
						 * @param implied sign of the opening of the level by a value of a pair at the indentation of its name
						 *
						 * \~
						 */
						explicit Level(const nesting_t kind, const uint32_t indent, const bool implied) noexcept;
					} level_t;
					/**
					 * \~russian
					 * @brief Структура события разбора, собранное для выдачи
					 *
					 * \~english
					 * @brief Structure of the parsing event, assembled for output
					 *
					 * \~
					 */
					typedef struct __AWH_SHARED_EXPORT__ Piece {
						// Длина куска в хранилище знаков
						size_t length;
						// Смещение куска в хранилище знаков
						size_t offset;
						/**
						 * \~russian
						 * @brief Конструктор структуры события разбора, собранное для выдачи
						 *
						 * \~english
						 * @brief Constructor of the structure
						 *
						 * \~
						 */
						explicit Piece() noexcept;
					} piece_t;
					/**
					 * \~russian
					 * @brief Структура события разбора, собранное для выдачи
					 *
					 * \~english
					 * @brief Structure of the parsing event, assembled for output
					 *
					 * \~
					 */
					typedef struct __AWH_SHARED_EXPORT__ Item {
						// Признак того, что событие собрано внутри поточного построения
						bool flow;
						// Признак того, что документ наречие своё директивой объявил
						bool versioned;
						// Смещение содержимого события в хранилище знаков
						size_t offset;
						// Длина содержимого события в хранилище знаков
						size_t length;
						// Вид значения, разрешённый действующей схемой
						type_t type;
						// Метка типа, событию предпосланная, в хранилище знаков
						piece_t tag;
						// Имя метки, событию предпосланной, в хранилище знаков
						piece_t anchor;
						// Вид записи значения в исходном тексте
						style_t style;
						// Вид собранного события
						event_t event;
						// Схема, действовавшая при выдаче события
						schema_t schema;
						// Положение события в исходном тексте
						location_t location;
						/**
						 * \~russian
						 * @brief Конструктор структуры события разбора, собранное для выдачи
						 *
						 * \~english
						 * @brief Constructor of the structure
						 *
						 * \~
						 */
						explicit Item() noexcept;
					} item_t;
				private:
					/**
					 * \~russian
					 * Признак того, что имя пары объявлено вопросом составного имени
					 *
					 * @details Составное имя объявляется вопросом, а значение его - двоеточием
					 *          строкою ниже, на том же отступе. Признак этот и отличает двоеточие
					 *          значения от двоеточия пустого имени: без него написание `: значение`
					 *          читалось бы парою с именем пустым.
					 *
					 * @note Признак держится до прихода значения либо до строки, ожидание
					 *       обрывающей: имя без значения своего пустоту получает, ровно как её
					 *       получает имя, двоеточием объявленное
					 *
					 * \~english
					 * Sign that the name of a pair is declared by the question of an explicit key
					 *
					 * @details An explicit key is declared by a question, and its value — by a colon a line below,
					 *          at the same indentation. This sign distinguishes the colon of a value from the colon of
					 *          an empty name: without it the record `: value` would be read as a pair with an empty name.
					 *
					 * @note The sign is held until the arrival of the value or until a line breaking the expectation:
					 *       a name without its value receives an emptiness, exactly as does a name declared by a colon
					 *
					 * \~
					 */
					bool _asked;
					/**
					 * \~russian
					 * Признак получения последнего куска исходного текста
					 *
					 * @note Признак этот заведён затем, чтобы состояние окончания разбора
					 *       ставилось ПОСЛЕ вычерпывания очереди событий, как оно ставится у
					 *       прочих кодеков рамки. Заслон подачи после объявленного конца стоит
					 *       на нём же, а не на состоянии: перенеси состояние, а заслон оставь -
					 *       и подача после конца снова стала бы приниматься
					 *
					 * \~english
					 * Sign of the receiving of the last chunk of the source text
					 *
					 * @note This sign was created so that the state of the end of the parsing is set AFTER the queue of
					 *       the events is drained, as it is set in the other codecs of the frame. The guard of a feeding
					 *       after the declared end stands on this very sign, and not on the state: move the state and keep
					 *       the guard — and a feeding after the end would again be accepted
					 *
					 * \~
					 */
					bool _final;
					// Признак того, что документ открыт
					bool _opened;
					// Признак того, что открытый документ уже нёс содержимое
					bool _filled;
					/**
					 * \~russian
					 * Признак того, что документ открыт чертою начала своего
					 *
					 * @details Документ, чертою открытый и содержимого не получивший, узел свой
					 *          всё же имеет: описание берёт его правилом `e-node` - пустым узлом. Документ
					 *          же, черты не имеющий, без содержимого не заводится вовсе.
					 *
					 * \~english
					 * Sign that a document is opened by the dashes of its beginning
					 *
					 * @details A document opened by the dashes and which has not received a content still has
					 *          its node: the description takes it by the `e-node` rule — by an empty node. A document
					 *          without the dashes, on the contrary, is not created at all without a content.
					 *
					 * \~
					 */
					bool _dashed;
					/**
					 * \~russian
					 * @brief Признак того, что разбирается значение пары, в той же строке стоящее
					 *
					 * @note Описание дозволяет строке блочного построения нести одно имя пары:
					 *       запись `a: b: c` двусмысленна, и разбор её наугад выдал бы дерево,
					 *       исходному тексту не отвечающее
					 *
					 * \~english
					 * @brief A sign that a value of a pair standing in the same line is being parsed
					 *
					 * @note The description allows a line of a block construction to carry one name of a pair: a record
					 *       `a: b: c` is ambiguous, and its parsing at random would issue a tree not answering the
					 *       source text
					 *
					 * \~
					 */
					bool _valued;
					/**
					 * \~russian
					 * @brief Признак разбора содержимого на строке черты начала документа
					 *
					 * @note Блочное построение строки этой не занимает: отступ его
					 *       отсчитывался бы от черты, а не от начала строки
					 *
					 * \~english
					 * @brief A sign of a parsing of a content on the line of the dash of a document beginning
					 *
					 * @note A block construction does not occupy this line: its indentation would be counted from the
					 *       dash, and not from the beginning of a line
					 *
					 * \~
					 */
					bool _headed;
					/**
					 * \~russian
					 * @brief Признак подачи в отступе вложенного построения
					 *
					 * @note Отступ вложенного построения задан правилом `s-indent`
					 *       описания, а тот пробелами набирается: подача отступом не
					 *       является, и вложенному построению отступа не даёт
					 *
					 * \~english
					 * @brief A sign of a feeding inside an indentation of a nested construction
					 *
					 * @note The indentation of a nested construction is set by the rule `s-indent` of the description,
					 *       and that one is filled by the spaces: a feeding is not an indentation and gives no
					 *       indentation to a nested construction
					 *
					 * \~
					 */
					bool _tabbed;
					/**
					 * \~russian
					 * @brief Признак того, что блочное значение стоит содержимым документа целиком
					 *
					 * @note Построений над ним нет, и содержимое его вправе стоять с
					 *       начала строки: описание берёт там отступ мельче нулевого
					 *
					 * \~english
					 * @brief A sign that a block value stands as a content of a document as a whole
					 *
					 * @note There are no constructions above it, and its content is entitled to stand from the beginning
					 *       of a line: the description takes there an indentation smaller than a zero one
					 *
					 * \~
					 */
					bool _rooted;
					// Признак того, что начало потока уже выдано
					bool _started;
					/**
					 * \~russian
					 * @brief Признак того, что строка подаёт значение пары, объявленной прежде
					 *
					 * @note Признак ожидания гасится разбором строки прежде разбора содержимого
					 *       её, и содержимому нечем отличить значение пары, строкою ниже имени
					 *       её стоящее, от записи, глубже уже завершённой пары стоящей.
					 *       Написание первое описанием дозволено, второе - запрещено
					 *
					 * \~english
					 * @brief A sign that a line gives a value of a pair declared earlier
					 *
					 * @note The sign of an expectation is extinguished by the parsing of a line before the parsing of its
					 *       content, and a content has nothing by which to distinguish a value of a pair standing by a
					 *       line below its name from a record standing deeper than an already completed pair. The first
					 *       writing is allowed by the description, the second is forbidden
					 *
					 * \~
					 */
					bool _awaited;
					/**
					 * \~russian
					 * @brief Признак разбора свойств узла в разбираемой строке
					 *
					 * @note Свойства блочного построения отделяются от него переводом
					 *       строки, и признак этот отличает написание `&метка - запись`
					 *       от написания той же метки строкою выше черты
					 *
					 * \~english
					 * @brief A sign of a parsing of the properties of a node in the line being parsed
					 *
					 * @note The properties of a block construction are separated from it by a line feed, and this sign
					 *       distinguishes a writing `&label - record` from a writing of the same label by a line above
					 *       the dash
					 *
					 * \~
					 */
					bool _propped;
					/**
					 * \~russian
					 * @brief Признак того, что ожидаемое значение принадлежит записи перечня, а не паре
					 *
					 * @note Различие это в одном: черта на отступе ожидания есть для пары
					 *       значение её, а для записи перечня - запись следующая, и пустоту
					 *       прежней записи надлежит выдать прежде неё
					 *
					 * \~english
					 * @brief A sign that an expected value belongs to a record of a list, and not to a pair
					 *
					 * @note This distinction is in one thing only: a dash at the indentation of an expectation is a value
					 *       for a pair, while for a record of a list it is the next record, and an emptiness of the
					 *       former record has to be issued before it
					 *
					 * \~
					 */
					bool _entered;
					// Признак того, что отступ содержимого блочного значения определён
					bool _detected;
					// Признак того, что собирается блочное значение
					bool _blocking;
					/**
					 * \~russian
					 * Признак того, что внутри скобок собирается простое значение
					 *
					 * @details Записи поточного построения строкою не отделены, и простое значение
					 *          внутри скобок вправе стоять в несколько строк: обрывает его лишь запятая,
					 *          скобка либо двоеточие. Строка, разделителя не принёсшая, значение продолжает.
					 *
					 * \~english
					 * Sign that a plain value is being collected inside the brackets
					 *
					 * @details The entries of a flow construction are not separated by the lines, and a plain value
					 *          inside the brackets is entitled to stand in several lines: it is broken only by a comma,
					 *          by a bracket or by a colon. A line which has not brought a separator continues the value.
					 *
					 * \~
					 */
					bool _flowning;
					/**
					 * \~russian
					 * @brief Признак того, что последняя присоединённая строка стояла глубже отступа содержимого
					 *
					 * @note Свёртка строк применяется лишь тогда, когда обе строки, перевод
					 *       разделяющий, стоят на отступе содержимого: строка, стоящая глубже,
					 *       свёртке не подлежит ни собою, ни соседкой своей, и переводы вокруг
					 *       неё сохраняются как есть
					 *
					 * \~english
					 * @brief A sign that the last appended line stood deeper than the indentation of the content
					 *
					 * @note A folding of the lines applies only when both lines, a line feed dividing them, stand at the
					 *       indentation of the content: a line standing deeper is not subject to a folding either by
					 *       itself or by its neighbour, and the line feeds around it are preserved as they are
					 *
					 * \~
					 */
					bool _deepened;
					// Признак того, что ожидается значение пары, объявленной прежде
					bool _expected;
					/**
					 * \~russian
					 * @brief Признак того, что собирается простое значение, могущее прирасти
					 *
					 * @note Простое значение, добежавшее до конца строки, вправе продолжиться
					 *       строкою ниже, и оттого выдача его откладывается до строки той:
					 *       выдать его сразу значило бы выдать половину значения
					 *
					 * \~english
					 * @brief A sign that a simple value able to grow is being assembled
					 *
					 * @note A simple value having reached the end of a line is entitled to continue by a line below,
					 *       and therefore its issuance is deferred until that line: to issue it at once would mean to
					 *       issue a half of a value
					 *
					 * \~
					 */
					bool _plaining;
					// Признак того, что документу предпосланы директивы
					bool _directed;
					/**
					 * \~russian
					 * Признак того, что наречие объявлялось директивой хоть раз за текст
					 *
					 * @details Признак `_versioned` сбрасывается закрытием всякого документа, и
					 *          после разбора он всегда ложен. Перезаписи же знать надобно, стояла ли
					 *          директива в тексте вообще, - оттого признак этот и заведён отдельно.
					 *
					 * \~english
					 * Sign that the dialect was declared by a directive at least once over the text
					 *
					 * @details The `_versioned` sign is reset by the closing of every document, and
					 *          after the parsing it is always false. The rewriting, however, needs to know whether
					 *          a directive stood in the text at all — that is why this sign is created separately.
					 *
					 * \~
					 */
					bool _declared;
					// Признак того, что наречие документа объявлено директивой
					bool _versioned;
					// Признак того, что логическая строка несёт огранённое значение в несколько строк
					bool _stretched;
					/**
					 * \~russian
					 * Признак того, что ожидается значение имени, вопросом объявленного
					 *
					 * @details Признак ожидания у имени и у значения его один и тот же, и
					 *          различить их надлежит: пустота имени принадлежит отображению вопроса
					 *          прямо, а пустота значения приходит за закрытием построения имени.
					 *          Двоеточие же ответа пустоту значения откладывает, а пустоту имени
					 *          выдать обязано - иначе метка, имени предпосланная, узла своего не
					 *          получает вовсе.
					 *
					 * @note Прежде признака этого не было, и написание `? &метка` с ответом
					 *       строкою ниже отказ получало: метка имени пустого откладывалась
					 *       вместилищу и его не дожидалась. Случай PW8X набора
					 *       yaml-test-suite
					 *
					 * \~english
					 * Sign that a value of a name declared by a question is expected
					 *
					 * @details The sign of the expectation is one and the same for a name and for its value, and the two
					 *          are to be told apart: an emptiness of a name belongs to a mapping of a question directly, while
					 *          an emptiness of a value comes after the closing of a construction of a name. The colon of an
					 *          answer, however, postpones an emptiness of a value, but an emptiness of a name it is obliged
					 *          to issue — otherwise a label placed before a name does not receive its node at all.
					 *
					 * @note Formerly there was no such sign, and the writing `? &label` with an answer by a line below
					 *       received a refusal: a label of an empty name was deferred to a container and did not wait for
					 *       it. Case PW8X of the yaml-test-suite set
					 *
					 * \~
					 */
					bool _answering;
					// Признак объявления метки типа в разбираемой строке
					bool _taggedHere;
					/**
					 * \~russian
					 * @brief Признак объявления метки узла в разбираемой строке
					 *
					 * @note Признак разбора свойств один на оба вида их, и метка типа,
					 *       строкою выше объявленная, отвергалась бы им при метке узла,
					 *       в этой строке стоящей. Слежение ведётся оттого порознь
					 *
					 * \~english
					 * @brief A sign of a declaration of a label of a node in the line being parsed
					 *
					 * @note The sign of a parsing of the properties is one for both kinds of them, and a label of a
					 *       type, declared by a line above, would be refused by it at a label of a node standing in
					 *       this line. The tracking is conducted separately for that reason
					 *
					 * \~
					 */
					bool _anchoredHere;
				private:
					// Отступ, заданный заголовком блочного значения, ноль - отступ по первой строке
					uint8_t _marked;
				private:
					// Количество пустых строк, содержимого ещё не дождавшихся
					size_t _folds;
					// Смещение начала неразобранного текста в накопителе
					size_t _offset;
					// Количество пустых строк, содержимого ещё не дождавшихся
					size_t _breaks;
					/**
					 * \~russian
					 * Количество открытых уровней на миг объявления имени вопросом
					 *
					 * @details Имя, вопросом объявленное, вправе быть построением, и стоит оно
					 *          на отступе самого вопроса: закрыть его отступом нельзя - отступ у имени
					 *          и у двоеточия один. Оттого закрывается оно счётом уровней: двоеточие
					 *          снимает всё, что открылось за вопросом его.
					 *
					 * @note Прежде перечень имени и перечень значения сливались в один: записи
					 *       второго дописывались к первому. Случай 6PBE набора yaml-test-suite
					 *
					 * \~english
					 * The number of the opened levels at the moment of the declaration of a name by a question
					 *
					 * @details A name declared by a question is entitled to be a construction, and it stands at the
					 *          indentation of the very question: it cannot be closed by an indentation — the indentation of a
					 *          name and of a colon is one. Whereby it is closed by a count of the levels: a colon removes
					 *          all that opened after the question of its own.
					 *
					 * @note Formerly a list of a name and a list of a value merged into one: the records of the second
					 *       were appended to the first. Case 6PBE of the yaml-test-suite set
					 *
					 * \~
					 */
					size_t _asking;
					// Номер очередного события очереди, выдачи ожидающего
					size_t _reading;
					// Положение заголовка блочного значения в строке
					size_t _opening;
				private:
					// Номер разбираемой строки, считая с единицы
					uint32_t _line;
					// Отступ строки, заголовок блочного значения несущей
					uint32_t _outer;
					// Отступ содержимого собираемого блочного значения
					uint32_t _inner;
					// Отступ разбираемой строки
					uint32_t _margin;
					/**
					 * \~russian
					 * Количество строк, к разбираемой присоединённых склейкой
					 *
					 * @details Значение огранённое вправе стоять в несколько строк, и строки те
					 *          сводятся в одну логическую прежде разбора. Счёт строк ведётся по строкам
					 *          телесным, а не логическим, оттого присоединённые и учитываются отдельно.
					 *
					 * @note Место события, за таким значением стоящего, называет строкою ту, в
					 *       какой значение началось: логическая строка одна, и столбец в ней
					 *       считается от начала её
					 *
					 * \~english
					 * Number of the lines joined to the one being parsed
					 *
					 * @details A quoted value is entitled to stand in several lines, and those lines are
					 *          brought into a single logical one before the parsing. The count of the lines is conducted over
					 *          the physical lines rather than over the logical ones, hence the joined ones are counted separately.
					 *
					 * @note The place of an event standing after such a value names the line in which the value
					 *       began: the logical line is one, and the column in it is counted from its beginning
					 *
					 * \~
					 */
					uint32_t _joined;
					// Наименьший отступ строк, склейкой присоединённых
					uint32_t _shallow;
					/**
					 * \~russian
					 * @brief Наибольший отступ пустых строк, содержимому блочного значения предпосланных
					 *
					 * @note Стандарт запрещает предпосланной пустой строке стоять глубже первой
					 *       непустой строки содержимого: отступ содержимого берётся именно по
					 *       ней, и строка, её глубже, оказалась бы содержимым, отступ которого
					 *       заголовком не задан и первою строкой не подтверждён
					 *
					 * \~english
					 * @brief The greatest indentation of the empty lines preceding a content of a block value
					 *
					 * @note The standard forbids a preceding empty line to stand deeper than the first non-empty line of
					 *       the content: the indentation of the content is taken exactly by that line, and a line deeper
					 *       than it would turn into a content whose indentation is neither set by a heading nor confirmed
					 *       by a first line
					 *
					 * \~
					 */
					uint32_t _padding;
					// Отступ, на котором ожидается значение пары либо записи перечня
					uint32_t _pending;
					// Отступ, который обязано превышать продолжение простого значения
					uint32_t _required;
					// Отступ, на котором стоит вопрос составного имени
					uint32_t _questioned;
				private:
					// Смещение от начала текста в байтах
					uint64_t _position;
				private:
					// Собираемое содержимое простого значения внутри скобок
					string _flown;
					// Состояние разбора поточного построения
					flow_t _phase;
					// Состояние потокового чтения текста
					state_t _state;
					// Код ошибки разбора текста
					error_t _error;
					// Вид собираемого блочного значения
					style_t _block;
					// Правило усечения переводов строк собираемого блочного значения
					chomp_t _chomp;
					// Событие, выданное последним
					item_t _current;
					/**
					 * \~russian
					 * @brief Схема разрешения видов, действующая над разбираемым документом
					 *
					 * @note Схема эта берётся из настроек разбора, а директива `%YAML 1.1`
					 *       правит её на схему наречия 1.1 - но лишь тогда, когда потребитель
					 *       схему свою не назначил: назначенное потребителем прямо текст
					 *       перебивать не вправе
					 *
					 * \~english
					 * @brief A scheme of the resolution of the kinds, acting over the document being parsed
					 *
					 * @note This scheme is taken from the settings of the parsing, and a directive `%YAML 1.1` amends it
					 *       to the scheme of the dialect 1.1 — but only then, when a consumer has not appointed his own
					 *       scheme: what a consumer has appointed directly a text has no right to overrule
					 *
					 * \~
					 */
					schema_t _schema;
					// Схема, директивой наречия назначенная
					schema_t _dialect;
					// Значение, выданное последним событием
					content_t _content;
					// Объект приведения кодировки исходного текста
					decoder_t _decoder;
					// Положение начала простого значения в исходном тексте
					location_t _origin;
					// Положение начала простого значения, внутри скобок собираемого
					location_t _flowned;
					// Положение обнаруженного отказа, хранимое отдельно от текущего события
					location_t _failure;
					// Положение разбора в исходном тексте
					location_t _location;
					// Настройки разбора текста
					settings_t _settings;
					/**
					 * \~russian
					 * Положение, на котором ожидается значение записи либо пары
					 *
					 * @details Пустое значение выдаётся не там, где оно ожидалось, а там, где
					 *          ожидание оборвалось - строкою ниже, чертою следующей записи. Место
					 *          события есть место значения, и без этого положения пустота записи `-`
					 *          получала бы место соседа.
					 *
					 * @note Наружу это торчит удержанием исходного текста: начала записей
					 *       узлов сдвигались на строку, и перезапись правки теряла запись перечня
					 *
					 * \~english
					 * Position at which a value of an entry or of a pair is expected
					 *
					 * @details An empty value is issued not where it was expected but where
					 *          the expectation broke off — a line below, at the dash of the next entry. The place
					 *          of the event is the place of the value, and without this position the emptiness of the entry `-`
					 *          would receive the place of its neighbour.
					 *
					 * @note Outwards this sticks out through the retention of the source text: the beginnings of the records
					 *       of the nodes shifted by a line, and a rewriting of an edit lost an entry of the sequence
					 *
					 * \~
					 */
					location_t _awaiting;
				private:
					// Метка типа, узлу предпосланная, ожидающая узла своего
					string _tag;
					// Собираемое содержимое простого значения
					string _plain;
					// Имя метки, узлу предпосланной, ожидающее узла своего
					string _anchor;
					// Накопитель поданного текста, приведённого к UTF-8
					string _buffer;
					// Хранилище содержимого собранных событий
					string _storage;
					/**
					 * \~russian
					 * @brief Имя метки, вместилищу отложенное, строкою выше объявленное
					 *
					 * @details Свойства, узлу строкою выше предпосланные, принадлежат
					 *          вместилищу, какое строка эта открывает, а свойства той же строки -
					 *          имени пары её. Написание `top: &m` со строкою `&k имя: значение`
					 *          ниже несёт обе метки разом, и держать их одним полем нельзя.
					 *
					 * @note Прежде вторая метка отвергалась знаком недопустимым: поле
					 *       было занято первою. Нашло это сличение с набором
					 *       yaml-test-suite
					 *
					 * \~english
					 * @brief A name of a label, deferred to a container, declared by a line above
					 *
					 * @details The properties preceding a node by a line above belong to the container which this very
					 *          line opens, while the properties of the same line belong to the name of its pair. A
					 *          writing `top: &m` with a line `&k name: value` below carries both labels at once, and to
					 *          keep them by one field is impossible.
					 *
					 * @note Formerly the second label was refused by an inadmissible sign: the field was occupied by
					 *       the first one. This was found by a comparison with the set yaml-test-suite
					 *
					 * \~
					 */
					string _delayed;
					// Собираемое содержимое блочного значения
					string _blockText;
					// Метка типа, вместилищу отложенная, строкою выше объявленная
					string _delayedTag;
				private:
					/**
					 * \~russian
					 * Очередь событий, выдачи ожидающих
					 *
					 * @details Держится она перечнем с указателем на выданное, а не двусторонней
					 *          очередью: очередь освобождает опустевший кусок памяти и заводит его заново
					 *          приходом следующего события, отчего разбор крупного текста обходился в
					 *          десятки тысяч выделений. Перечень же память свою переиспользует, и
					 *          выделений на весь разбор приходится десяток.
					 *
					 * \~english
					 * The queue of the events awaiting the issuance
					 *
					 * @details It is held by a list with a pointer onto the issued one, and not by a two-sided
					 *          queue: a queue releases a memory chunk that has emptied and creates it anew at the arrival
					 *          of the next event, whereby the parsing of a large text cost tens of thousands of allocations.
					 *          A list, on the contrary, reuses its memory, and a dozen allocations fall to the whole parsing.
					 *
					 * \~
					 */
					vector <item_t> _events;
					/**
					 * \~russian
					 * События разбираемой строки, выдачи ещё не ожидающие
					 *
					 * @note Строка собирается целиком и лишь затем переносится в очередь выдачи:
					 *       отказ посреди строки не вправе оставить потребителя с началом
					 *       построения без конца его, а исход разбора не вправе зависеть от того,
					 *       на каком куске отказ случился
					 *
					 * \~english
					 * The events of the line being parsed, not awaiting the issuance yet
					 *
					 * @note A line is collected in full and only then transferred into the queue of the issuance: a
					 *       refusal in the middle of a line is not entitled to leave a consumer with a beginning of a
					 *       construction without its end, and the outcome of the parsing is not entitled to depend on which
					 *       chunk the refusal happened at
					 *
					 * \~
					 */
					vector <item_t> _staged;
					// Стопа открытых уровней вложенности
					vector <level_t> _levels;
					// Стопа открытых поточных построений
					vector <bracket_t> _flow;
				private:
					// Имена меток, объявленных разбираемым документом
					unordered_set <string> _anchors;
					// Сокращения меток типов, объявленные директивами документа
					unordered_map <string, string> _handles;	
				private:
					/**
					 * \~russian
					 * @brief Метод объявления отказа разбора
					 *
					 * @param error  код ошибки разбора
					 * @param column положение отказа в разбираемой строке
					 * @return       признак прекращения разбора
					 *
					 * \~english
					 * @brief Method of the declaration of a refusal of the parsing
					 *
					 * @param error  error code of the parsing
					 * @param column position of the refusal in the line being parsed
					 * @return       sign of the termination of the parsing
					 *
					 * \~
					 */
					bool fail(const error_t error, const size_t column) noexcept;
					/**
					 * \~russian
					 * @brief Метод переноса собранных событий строки в очередь выдачи
					 *
					 * \~english
					 * @brief Method of the transfer of the assembled events of a line into the queue of the issuance
					 *
					 * \~
					 */
					void commit() noexcept;
					/**
					 * \~russian
					 * @brief Метод постановки события примечания
					 *
					 * @details Содержимое примечания выдаётся без пробельной обвязки с обеих
					 *          сторон - тем же порядком, каким выдаёт его контейнер TOML: расхождение
					 *          между кодеками в столь мелком вопросе всплыло бы у потребителя, читающего
					 *          оба.
					 *
					 * @param line     разбираемая строка
					 * @param position положение знака примечания в строке
					 *
					 * \~english
					 * @brief Method of the placing of an event of a comment
					 *
					 * @details The content of a comment is issued without the whitespace framing on both
					 *          sides — by the same order by which the TOML container issues it: a divergence
					 *          between the codecs in such a small question would surface at a consumer reading
					 *          both of them.
					 *
					 * @param line     line being parsed
					 * @param position position of the comment character in the line
					 *
					 * \~
					 */
					void remark(const string_view line, const size_t position) noexcept;
					/**
					 * \~russian
					 * @brief Метод постановки собранного события в очередь выдачи
					 *
					 * @param event  вид собранного события
					 * @param column положение события в разбираемой строке
					 * @return       ссылка на поставленное событие
					 *
					 * \~english
					 * @brief Method of the placing of an assembled event into the queue of the issuance
					 *
					 * @param event  kind of the assembled event
					 * @param column position of the event in the line being parsed
					 * @return       reference to the placed event
					 *
					 * \~
					 */
					item_t & emit(const event_t event, const size_t column) noexcept;
					/**
					 * \~russian
					 * @brief Метод постановки события скалярного значения
					 *
					 * @param text   содержимое скалярного значения
					 * @param style  вид записи значения в исходном тексте
					 * @param column положение значения в разбираемой строке
					 * @return       признак успешной постановки события
					 *
					 * \~english
					 * @brief Method of the placing of an event of a scalar value
					 *
					 * @param text   content of the scalar value
					 * @param style  kind of the notation of the value in the source text
					 * @param column position of the value in the line being parsed
					 * @return       sign of the successful placing of the event
					 *
					 * \~
					 */
					bool scalar(const string_view text, const style_t style, const size_t column) noexcept;
					/**
					 * \~russian
					 * @brief Метод закрытия открытых уровней глубже заданного отступа
					 *
					 * @param indent отступ, до которого закрываются уровни
					 * @param column положение закрытия в разбираемой строке
					 * @return       признак успешного закрытия уровней
					 *
					 * \~english
					 * @brief Method of the closing of the opened levels deeper than a given indentation
					 *
					 * @param indent indentation down to which the levels are closed
					 * @param column position of the closing in the line being parsed
					 * @return       sign of the successful closing of the levels
					 *
					 * \~
					 */
					bool collapse(const uint32_t indent, const size_t column) noexcept;
					/**
					 * \~russian
					 * @brief Метод открытия уровня вложенности заданного вида
					 *
					 * @param kind    вид открываемого уровня вложенности
					 * @param indent  отступ, на котором уровень открывается
					 * @param implied признак открытия уровня значением пары на отступе имени её
					 * @param column  положение открытия в разбираемой строке
					 * @return        признак успешного открытия уровня
					 *
					 * \~english
					 * @brief Method of the opening of a level of the nesting of a given kind
					 *
					 * @param kind    kind of the level of the nesting being opened
					 * @param indent  indentation at which the level is opened
					 * @param implied sign of the opening of a level by the value of a pair at the indentation of its name
					 * @param column  position of the opening in the line being parsed
					 * @return        sign of the successful opening of the level
					 *
					 * \~
					 */
					bool expand(const nesting_t kind, const uint32_t indent, const bool implied, const size_t column) noexcept;
					/**
					 * \~russian
					 * @brief Метод сличения метки типа с видом открываемого построения
					 *
					 * @details Сличение это едино для построений блочных и поточных: метка `!!seq`
					 *          над отображением есть расхождение объявленного с записанным где угодно, и
					 *          два свода правил разошлись бы у потребителя, читающего оба написания.
					 *
					 * @param kind   вид открываемого построения
					 * @param column положение открытия в разбираемой строке
					 * @return       признак соответствия метки типа виду построения
					 *
					 * \~english
					 * @brief Method of the matching of a tag against a kind of a construction being opened
					 *
					 * @details This matching is one for the block and the flow constructions: a tag `!!seq` above a
					 *          mapping is a divergence of the declared from the written anywhere, and two sets of the
					 *          rules would diverge at a consumer reading both notations.
					 *
					 * @param kind   kind of the construction being opened
					 * @param column position of the opening in the line being parsed
					 * @return       sign of the correspondence of the tag to the kind of the construction
					 *
					 * \~
					 */
					bool matched(const nesting_t kind, const size_t column) noexcept;
					/**
					 * \~russian
					 * @brief Метод закрытия открытого документа
					 *
					 * @param column положение закрытия в разбираемой строке
					 * @return       признак успешного закрытия документа
					 *
					 * \~english
					 * @brief Method of the closing of an opened document
					 *
					 * @param column position of the closing in the line being parsed
					 * @return       sign of the successful closing of the document
					 *
					 * \~
					 */
					bool finish(const size_t column) noexcept;
					/**
					 * \~russian
					 * @brief Метод снятия ограды со скалярного значения
					 *
					 * @details Ограда снимается вместе с отменяющими последовательностями
					 *          двойной ограды и удвоением кавычки одинарной.
					 *
					 * @param text   разбираемая запись значения вместе с оградою
					 * @param style  вид ограды разбираемого значения
					 * @param column положение значения в разбираемой строке
					 * @param result строка, куда помещается содержимое значения
					 * @return       признак успешного снятия ограды
					 *
					 * \~english
					 * @brief Method of the removal of the quoting from a scalar value
					 *
					 * @details The quoting is removed together with the escape sequences of a double
					 *          quoting and the doubling of the quote of a single one.
					 *
					 * @param text   record of the value being parsed together with the quoting
					 * @param style  kind of the quoting of the value being parsed
					 * @param column position of the value in the line being parsed
					 * @param result string into which the content of the value is placed
					 * @return       sign of the successful removal of the quoting
					 *
					 * \~
					 */
					bool unquote(const string_view text, const style_t style, const size_t column, string & result) noexcept;
					/**
					 * \~russian
					 * @brief Метод поиска конца скалярного значения в разбираемой строке
					 *
					 * @details Правила окончания сведены в одно тело: простое значение
					 *          оканчивается разделителем пары, знаком примечания за пробельным знаком
					 *          либо концом строки, а обнесённое оградою - закрывающей оградой.
					 *
					 * @param line   разбираемая строка
					 * @param offset смещение начала значения в строке
					 * @param style  вид записи значения, определяемый первым знаком
					 * @param length длина записи значения вместе с оградою
					 * @return       признак того, что значение прочитано целиком
					 *
					 * \~english
					 * @brief Method of the search for the end of a scalar value in the line being parsed
					 *
					 * @details The rules of the termination are gathered into one body: a plain value
					 *          ends by the separator of a pair, by the comment character after a whitespace character
					 *          or by the end of the line, while a quoted one — by the closing quoting.
					 *
					 * @param line   line being parsed
					 * @param offset offset of the beginning of the value in the line
					 * @param style  kind of the notation of the value determined by the first character
					 * @param length length of the record of the value together with the quoting
					 * @return       sign of the fact that the value is read in full
					 *
					 * \~
					 */
					bool bounds(const string_view line, const size_t offset, style_t & style, size_t & length) noexcept;
					/**
					 * \~russian
					 * @brief Метод разбора одной логической строки текста
					 *
					 * @param line разбираемая строка без знака конца строки
					 * @return     признак успешного разбора строки
					 *
					 * \~english
					 * @brief Method of the parsing of one logical line of a text
					 *
					 * @param line line being parsed without the line break character
					 * @return     sign of the successful parsing of the line
					 *
					 * \~
					 */
					bool record(const string_view line) noexcept;
					/**
					 * \~russian
					 * @brief Метод разбора имени пары, записью составною являющегося
					 *
					 * @details Именем пары описание дозволяет быть и построению поточному, и
					 *          ссылке на метку: правило `ns-s-implicit-yaml-key` требует от такого имени
					 *          лишь одной строки.
					 *
					 * @param line   разбираемая строка
					 * @param offset смещение разделителя имени пары в строке
					 * @param indent отступ разбираемой строки
					 * @param origin место начала записи имени в накопителе строки
					 * @return       признак успешного разбора имени пары
					 *
					 * \~english
					 * @brief Method of the parsing of a name of a pair being a composite record
					 *
					 * @details The specification allows a name of a pair to be both a flow construction and a
					 *          reference to an anchor: the rule `ns-s-implicit-yaml-key` demands of such a name only
					 *          one line.
					 *
					 * @param line   line being parsed
					 * @param offset offset of the separator of the name of a pair in the line
					 * @param indent indentation of the line being parsed
					 * @param origin place of the beginning of the record of the name in the accumulator
					 * @return       sign of the successful parsing of the name of a pair
					 *
					 * \~
					 */
					bool keyed(const string_view line, size_t offset, const uint32_t indent, const size_t origin) noexcept;
					/**
					 * \~russian
					 * @brief Метод переноса накопленных свойств узла в собранное событие
					 *
					 * @details Метка и метка типа стоят прежде узла своего и ожидают его - быть
					 *          может, и не в той строке, где записаны. Событие узла забирает их себе, и
					 *          ожидание тем прекращается.
					 *
					 * @param item событие, свойства узла принимающее
					 *
					 * \~english
					 * @brief Method of the transfer of the accumulated properties of a node into an assembled event
					 *
					 * @details An anchor and a tag stand before their node and await it — perhaps
					 *          not even in the line where they are written. An event of a node takes them to itself,
					 *          and the awaiting is thereby terminated.
					 *
					 * @param item event accepting the properties of a node
					 *
					 * \~
					 */
					void attach(item_t & item) noexcept;
					/**
					 * \~russian
					 * @brief Метод разрешения вида скалярного значения
					 *
					 * @details Метка типа перебивает разрешение схемою: `!!str 12` есть строка,
					 *          а не число, ибо метка сказана прямо, а схема лишь угадывает по записи.
					 *
					 * @param text   содержимое скалярного значения
					 * @param style  вид записи значения в исходном тексте
					 * @param column положение значения в разбираемой строке
					 * @param type   разрешённый вид скалярного значения
					 * @return       признак успешного разрешения вида
					 *
					 * \~english
					 * @brief Method of the resolution of the kind of a scalar value
					 *
					 * @details A tag overrides the resolution by the schema: `!!str 12` is a string
					 *          rather than a number, for the tag is said directly while the schema only guesses by the notation.
					 *
					 * @param text   content of the scalar value
					 * @param style  kind of the notation of the value in the source text
					 * @param column position of the value in the line being parsed
					 * @param type   resolved kind of the scalar value
					 * @return       sign of the successful resolution of the kind
					 *
					 * \~
					 */
					bool typing(const string_view text, const style_t style, const size_t column, type_t & type) noexcept;
					/**
					 * \~russian
					 * @brief Метод назначения вида пустого значения последнему событию
					 *
					 * @details Пустота есть УМОЛЧАНИЕ, и метке типа она уступает: написание
					 *          `foo: !!str` есть по описанию пустая строка, а не пустое значение.
					 *
					 * \~english
					 * @brief Method of the assignment of the kind of an empty value to the last event
					 *
					 * @details Emptiness is a DEFAULT, and it yields to a tag: the writing `foo: !!str` is by the
					 *          description an empty string, and not an empty value.
					 *
					 * \~
					 */
					void emptied() noexcept;
					/**
					 * \~russian
					 * @brief Метод разбора свойств узла, стоящих прежде него
					 *
					 * @param line   разбираемая строка
					 * @param offset смещение начала свойств в строке, по выходе - смещение за ними
					 * @return       признак успешного разбора свойств узла
					 *
					 * \~english
					 * @brief Method of the parsing of the properties of a node standing before it
					 *
					 * @param line   line being parsed
					 * @param offset offset of the beginning of the properties in the line, at the exit — the offset after them
					 * @return       sign of the successful parsing of the properties of a node
					 *
					 * \~
					 */
					bool property(const string_view line, size_t & offset) noexcept;
					/**
					 * \~russian
					 * @brief Метод разбора ссылки на объявленную метку
					 *
					 * @param line   разбираемая строка
					 * @param offset смещение начала ссылки в строке, по выходе - смещение за нею
					 * @return       признак успешного разбора ссылки
					 *
					 * \~english
					 * @brief Method of the parsing of an alias to a declared anchor
					 *
					 * @param line   line being parsed
					 * @param offset offset of the beginning of the alias in the line, at the exit — the offset after it
					 * @return       sign of the successful parsing of the alias
					 *
					 * \~
					 */
					bool referred(const string_view line, size_t & offset) noexcept;
					/**
					 * \~russian
					 * @brief Метод разбора директивы, документу предпосланной
					 *
					 * @details Директивы, чьё имя не опознано, описанием велено пропускать без
					 *          отказа: наречия последующие вправе завести свои, и текст, ими писанный,
					 *          читающему прежнему понятен остаётся.
					 *
					 * @param line   разбираемая строка
					 * @param offset смещение начала директивы в строке
					 * @return       признак успешного разбора директивы
					 *
					 * \~english
					 * @brief Method of the parsing of a directive placed before a document
					 *
					 * @details The directives whose name is not recognised are ordered by the specification to be skipped
					 *          without a refusal: the subsequent versions are entitled to introduce their own, and a text
					 *          written by them remains understandable to a previous reader.
					 *
					 * @param line   line being parsed
					 * @param offset offset of the beginning of the directive in the line
					 * @return       sign of the successful parsing of the directive
					 *
					 * \~
					 */
					bool directive(const string_view line, const size_t offset) noexcept;
					/**
					 * \~russian
					 * @brief Метод разбора заголовка блочного значения
					 *
					 * @param line   разбираемая строка
					 * @param offset смещение заголовка блочного значения в строке
					 * @param indent отступ строки, заголовок несущей
					 * @return       признак успешного разбора заголовка
					 *
					 * \~english
					 * @brief Method of the parsing of the header of a block scalar
					 *
					 * @param line   line being parsed
					 * @param offset offset of the header of the block scalar in the line
					 * @param indent indentation of the line carrying the header
					 * @return       sign of the successful parsing of the header
					 *
					 * \~
					 */
					bool opening(const string_view line, const size_t offset, const uint32_t indent) noexcept;
					/**
					 * \~russian
					 * @brief Метод присоединения очередной строки к блочному значению
					 *
					 * @details Строка присоединяется, покуда отступ её глубже отступа заголовка;
					 *          строка мельче отступом блочное значение завершает и разбирается затем
					 *          обычным порядком.
					 *
					 * @param line     присоединяемая строка
					 * @param attached признак присоединения строки к блочному значению
					 * @return         признак успешного присоединения строки
					 *
					 * \~english
					 * @brief Method of the attaching of the next line to a block scalar
					 *
					 * @details A line is attached as long as its indentation is deeper than the indentation of the header;
					 *          a line with a smaller indentation terminates the block scalar and is then parsed
					 *          by the usual order.
					 *
					 * @param line     line being attached
					 * @param attached sign of the attaching of the line to the block scalar
					 * @return         sign of the successful attaching of the line
					 *
					 * \~
					 */
					bool blocking(const string_view line, bool & attached) noexcept;
					/**
					 * \~russian
					 * @brief Метод завершения собираемого блочного значения
					 *
					 * @param column положение завершения в разбираемой строке
					 * @return       признак успешного завершения блочного значения
					 *
					 * \~english
					 * @brief Method of the termination of a block scalar being assembled
					 *
					 * @param column position of the termination in the line being parsed
					 * @return       sign of the successful termination of the block scalar
					 *
					 * \~
					 */
					bool closing(const size_t column) noexcept;
					/**
					 * \~russian
					 * @brief Метод разбора поточного построения
					 *
					 * @details Поточные построения записываются скобками, как в JSON, и правила
					 *          окончания значений внутри них иные, нежели в блочных: значение
					 *          оканчивается запятой либо закрывающей скобкой, а не одним лишь концом
					 *          строки.
					 *
					 * @details Стопа открытых скобок держится полем, а не возвратностью вызовов:
					 *          построение вправе растянуться на многие строки, и разбор его обязан
					 *          прерваться концом строки и продолжиться со следующей ровно с того места,
					 *          где прервался.
					 *
					 * @param line   разбираемая строка
					 * @param offset смещение начала разбора в строке, по выходе - смещение за ним
					 * @return       признак успешного разбора построения
					 *
					 * \~english
					 * @brief Method of the parsing of a flow construction
					 *
					 * @details The flow constructions are written by the brackets as in JSON, and the rules
					 *          of the termination of the values inside them are other than in the block ones: a value
					 *          ends by a comma or by a closing bracket rather than by the end of the line
					 *          alone.
					 *
					 * @details The stack of the open brackets is held by a field and not by the returnability of
					 *          the calls: a construction has the right to stretch over many lines, and its parsing
					 *          is obliged to break at the end of a line and to continue from the next one exactly
					 *          from the place where it broke.
					 *
					 * @param line   line being parsed
					 * @param offset offset of the beginning of the parsing in the line, at the exit — the offset after it
					 * @return       sign of the successful parsing of the construction
					 *
					 * \~
					 */
					bool flowing(const string_view line, size_t & offset) noexcept;
					/**
					 * \~russian
					 * @brief Метод свёртки логической строки в собираемое простое значение
					 *
					 * @param text сворачиваемая логическая строка
					 *
					 * \~english
					 * @brief Method of the folding of a logical line into the plain value being collected
					 *
					 * @param text logical line being folded
					 *
					 * \~
					 */
					void folded(const string_view text) noexcept;
					/**
					 * \~russian
					 * @brief Метод откладывания выдачи простого значения
					 *
					 * @details Простое значение, добежавшее до конца строки, вправе
					 *          продолжиться строкою ниже, и знать о том сейчас нечем: узнаётся это лишь
					 *          отступом строки следующей. Выдача оттого откладывается до неё.
					 *
					 * @param text   содержимое простого значения
					 * @param column положение значения в разбираемой строке
					 * @return       признак успешного откладывания выдачи
					 *
					 * \~english
					 * @brief Method of the postponement of the issuance of a plain scalar
					 *
					 * @details A plain scalar which has run to the end of a line is entitled to
					 *          continue on the line below, and there is nothing to know it by now: it is learned
					 *          only by the indentation of the next line. The issuance is therefore postponed until it.
					 *
					 * @param text   content of the plain scalar
					 * @param column position of the value in the line being parsed
					 * @return       sign of the successful postponement of the issuance
					 *
					 * \~
					 */
					bool deferred(const string_view text, const size_t column) noexcept;
					/**
					 * \~russian
					 * @brief Метод выдачи собранного простого значения
					 *
					 * @return признак успешной выдачи значения
					 *
					 * \~english
					 * @brief Method of the issuance of an assembled plain scalar
					 *
					 * @return sign of the successful issuance of the value
					 *
					 * \~
					 */
					bool settle() noexcept;
					/**
					 * \~russian
					 * @brief Метод присоединения очередной строки к простому значению
					 *
					 * @details Строка присоединяется, покуда отступ её глубже отступа
					 *          построения, значение объемлющего; строка мельче отступом значение
					 *          завершает и разбирается затем обычным порядком.
					 *
					 * @param line     присоединяемая строка
					 * @param attached признак присоединения строки к простому значению
					 * @return         признак успешного присоединения строки
					 *
					 * \~english
					 * @brief Method of the attaching of the next line to a plain scalar
					 *
					 * @details A line is attached as long as its indentation is deeper than the indentation
					 *          of the construction enclosing the value; a line with a smaller indentation terminates the value
					 *          and is then parsed by the usual order.
					 *
					 * @param line     line being attached
					 * @param attached sign of the attaching of the line to the plain scalar
					 * @return         sign of the successful attaching of the line
					 *
					 * \~
					 */
					bool plaining(const string_view line, bool & attached) noexcept;
					/**
					 * \~russian
					 * @brief Метод разбора значения внутри поточного построения
					 *
					 * @param line   разбираемая строка
					 * @param offset смещение начала значения в строке, по выходе - смещение за ним
					 * @return       признак успешного разбора значения
					 *
					 * \~english
					 * @brief Method of the parsing of a value inside a flow construction
					 *
					 * @param line   line being parsed
					 * @param offset offset of the beginning of the value in the line, at the exit — the offset after it
					 * @return       sign of the successful parsing of the value
					 *
					 * \~
					 */
					bool flowed(const string_view line, size_t & offset) noexcept;
					/**
					 * \~russian
					 * @brief Метод разбора содержимого строки за отступом
					 *
					 * @param line   разбираемая строка без знака конца строки
					 * @param offset смещение начала содержимого в строке
					 * @param indent отступ, на котором содержимое стоит
					 * @return       признак успешного разбора содержимого
					 *
					 * \~english
					 * @brief Method of the parsing of the content of a line after the indentation
					 *
					 * @param line   line being parsed without the line break character
					 * @param offset offset of the beginning of the content in the line
					 * @param indent indentation at which the content stands
					 * @return       sign of the successful parsing of the content
					 *
					 * \~
					 */
					bool content(const string_view line, const size_t offset, const uint32_t indent) noexcept;
				public:
					/**
					 * \~russian
					 * @brief Метод получения настроек разбора текста
					 *
					 * @return настройки разбора текста
					 *
					 * \~english
					 * @brief Method of the obtaining of the settings of the parsing of a text
					 *
					 * @return settings of the parsing of a text
					 *
					 * \~
					 */
					const settings_t & settings() const noexcept;
					/**
					 * \~russian
					 * @brief Метод установки настроек разбора текста
					 *
					 * @param settings устанавливаемые настройки разбора
					 * @return         признак принятия настроек разбора
					 *
					 * \~english
					 * @brief Method of the setting of the settings of the parsing of a text
					 *
					 * @param settings settings of the parsing being set
					 * @return         sign of the acceptance of the settings of the parsing
					 *
					 * \~
					 */
					bool settings(const settings_t & settings) noexcept;
					/**
					 * \~russian
					 * @brief Метод подачи очередного куска исходного текста
					 *
					 * @param buffer подаваемый кусок исходного текста
					 * @param size   размер подаваемого куска
					 * @param end    признак того, что текст окончен
					 * @return       признак успешного разбора поданного куска
					 *
					 * \~english
					 * @brief Method of the feeding of the next chunk of the source text
					 *
					 * @param buffer chunk of the source text being fed
					 * @param size   size of the chunk being fed
					 * @param end    sign of the fact that the text is ended
					 * @return       sign of the successful parsing of the fed chunk
					 *
					 * \~
					 */
					bool feed(const void * buffer, const size_t size, const bool end = false) noexcept;
					/**
					 * \~russian
					 * @brief Метод подачи исходного текста целиком
					 *
					 * @param text подаваемый исходный текст
					 * @return     признак успешного разбора поданного текста
					 *
					 * \~english
					 * @brief Method of the feeding of the source text in full
					 *
					 * @param text source text being fed
					 * @return     sign of the successful parsing of the fed text
					 *
					 * \~
					 */
					bool feed(const string_view text) noexcept;
					/**
					 * \~russian
					 * @brief Метод получения очередного события разбора
					 *
					 * @return признак того, что событие получено
					 *
					 * \~english
					 * @brief Method of the obtaining of the next event of the parsing
					 *
					 * @return sign of the fact that an event is obtained
					 *
					 * \~
					 */
					bool next() noexcept;
					/**
					 * \~russian
					 * @brief Метод получения вида последнего события разбора
					 *
					 * @return вид последнего события разбора
					 *
					 * \~english
					 * @brief Method of the obtaining of the kind of the last event of the parsing
					 *
					 * @return kind of the last event of the parsing
					 *
					 * \~
					 */
					event_t event() const noexcept;
					/**
					 * \~russian
					 * @brief Метод получения значения последнего события разбора
					 *
					 * @return значение последнего события разбора
					 *
					 * @warning Вид живёт ЛИШЬ до следующего обращения к @c next() либо @c feed().
					 *          Ссылается он на буфер разбора, и подача его перевыделяет: вид, удержанный
					 *          прежде, указывает на память ОСВОБОЖДЁННУЮ. Надзор за памятью валит это
					 *          настоящим обращением к освобождённому - замерено щупом на трёхстах записях.
					 *          Держать надлежит копию, а не вид
					 *
					 * \~english
					 * @brief Method of the obtaining of the value of the last event of the parsing
					 *
					 * @return value of the last event of the parsing
					 *
					 * @warning The view lives ONLY until the next call to @c next() or @c feed(). It refers to the
					 *          buffer of the parsing, and the feeding reallocates it: a view held before points into
					 *          the memory FREED. The memory supervisor brings this down as a real access to the
					 *          freed — measured by a probe on three hundred records. One ought to hold a copy, and
					 *          not the view
					 *
					 * \~
					 */
					const content_t & value() const noexcept;
					/**
					 * \~russian
					 * @brief Метод получения состояния потокового чтения
					 *
					 * @return состояние потокового чтения текста
					 *
					 * \~english
					 * @brief Method of the obtaining of the state of the streaming reading
					 *
					 * @return state of the streaming reading of a text
					 *
					 * \~
					 */
					state_t state() const noexcept;
					/**
					 * \~russian
					 * @brief Метод получения кода ошибки разбора текста
					 *
					 * @return код ошибки разбора текста
					 *
					 * \~english
					 * @brief Method of the obtaining of the error code of the parsing of a text
					 *
					 * @return error code of the parsing of a text
					 *
					 * \~
					 */
					error_t error() const noexcept;
					/**
					 * \~russian
					 * @brief Метод извлечения положения разбора в исходном тексте
					 *
					 * @return положение разбора в исходном тексте
					 *
					 * \~english
					 * @brief Method of the extraction of the position of the parsing in the source text
					 *
					 * @return position of the parsing in the source text
					 *
					 * \~
					 */
					const location_t & location() const noexcept;
					/**
					 * \~russian
					 * @brief Метод получения места обнаружения отказа
					 *
					 * @details Место это стоит НЕ на месте текущего события: события, собранные
					 *          до отказа, снимаются уже после него, и место текущего события ими
					 *          переписывается, а место отказа остаётся.
					 *
					 * @return положение обнаруженного отказа в исходном тексте
					 *
					 * \~english
					 * @brief Method of getting the place of the detection of an error
					 *
					 * @details This place stands NOT at the place of the current event: the events assembled
					 *          before the error are taken already after it, and the place of the current event is
					 *          overwritten by them, while the place of the error remains.
					 *
					 * @return position of the detected error in the source text
					 *
					 * \~
					 */
					const location_t & errorLocation() const noexcept;
					/**
					 * \~russian
					 * @brief Метод получения опознанной кодировки исходного текста
					 *
					 * @return опознанная кодировка исходного текста
					 *
					 * \~english
					 * @brief Method of the obtaining of the recognised encoding of the source text
					 *
					 * @return recognised encoding of the source text
					 *
					 * \~
					 */
					encoding_t encoding() const noexcept;
					/**
					 * \~russian
					 * @brief Метод извлечения схемы, над разбором действующей
					 *
					 * @details Схема эта настройками задана не всегда: директива `%YAML 1.1`
					 *          переводит разбор на схему наречия 1.1, и записи вроде `on` становятся
					 *          логическими. Перезапись такого текста обязана директиву сохранить -
					 *          иначе `on` вернётся строкою, и круговой ход переменит смысл.
					 *
					 * \~english
					 * @brief Method of the extraction of the schema acting over the parsing
					 *
					 * @details This schema is not always set by the settings: the `%YAML 1.1` directive
					 *          switches the parsing to the schema of the 1.1 dialect, and the records like `on` become
					 *          logical ones. A rewriting of such a text must preserve the directive —
					 *          otherwise `on` will return as a string, and the round trip will change the meaning.
					 *
					 * \~
					 * @return схема, над разбором действующая
					 *
					 */
					schema_t dialect() const noexcept;
					/**
					 * \~russian
					 * @brief Метод проверки объявления наречия директивой
					 *
					 * @return признак объявления наречия директивой
					 *
					 * \~english
					 * @brief Method of the check of the declaration of the dialect by a directive
					 *
					 * @return sign of the declaration of the dialect by a directive
					 *
					 * \~
					 */
					bool declared() const noexcept;
					/**
					 * \~russian
					 * @brief Метод сброса состояния потокового чтения
					 *
					 * \~english
					 * @brief Method of the reset of the state of the streaming reading
					 *
					 * \~
					 */
					void reset() noexcept;
				public:
					/**
					 * \~russian
					 * @brief Конструктор по умолчанию класса потокового чтения текста YAML
					 *
					 * \~english
					 * @brief Constructor by default
					 *
					 * \~
					 */
					explicit Reader() noexcept;
					/**
					 * \~russian
					 * @brief Конструктор класса потокового чтения текста YAML с заданными параметрами
					 *
					 * @param settings настройки разбора текста
					 *
					 * \~english
					 * @brief Constructor with the specified parameters
					 *
					 * @param settings settings of the parsing of a text
					 *
					 * \~
					 */
					explicit Reader(const settings_t & settings) noexcept;
			} reader_t;
		};
	};
};

/**
 * Возвращаем системные макросы потребителю библиотеки:
 * имена, подавленные в начале файла, снова принадлежат ему
 */
#include "../../sys/macro/restore.hpp"

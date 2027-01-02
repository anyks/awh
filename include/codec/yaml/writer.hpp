/**
 * @file writer.hpp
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
 * @brief Заголовочный файл записи текста YAML — сборка блочных и поточных построений
 *        с оградою значений по действующей схеме
 *
 * \~english
 * @brief Header file of the writing of a YAML text — the assembling of the block and of the flow
 *        constructions with the quoting of the values by the acting schema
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
#include <type_traits>

/**
 * Подключаем заголовочный файл модуля
 */
#include "common.hpp"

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
			 * @brief Класс записи текста YAML
			 *
			 * @details Текст собирается вызовами по мере обхода записываемого: открытие
			 *          построения, имя пары, значение, закрытие построения. Отступы, ограда значений
			 *          и разделители расставляются сборкой сами.
			 *
			 * @note Ширина отступа задаётся пробелами, и ноль ею быть не может: знак
			 *       горизонтальной подачи описанием в отступе запрещён прямо, и записать им
			 *       отступ означало бы собрать текст, никаким разбором не читаемый. Тем
			 *       запись эта от записи JSON и разнится - там ноль означает подачу
			 *
			 * @note Ноль, поданный настройкою, обращается шириною УМОЛЧАЛЬНОЮ, отказом при
			 *       том не отвечая: текст выходит тот же, что и при двойке. Отказ тут был бы
			 *       вреднее подмены - собранный текст верен всегда, а звавший, ноль подавший
			 *       по невниманию, получил бы отказ записи вместо годного текста
			 *
			 * @warning Прежде записано было «нуля она не принимает», и слово это обещало
			 *          отказ, какого нет: звавший, слову поверивший, ждал бы признака
			 *          неудачи, а получал молчаливую подмену. Расхождение слова с делом
			 *          замерено 17.09.2026 сличением ширин 0, 1, 2 и 3 на одном дереве
			 *
			 * @note Соседи INI да TOML одноимённое поле держат ПРИЗНАКОМ (`bool`), а не
			 *       шириною, и ноль у них значит «отступа не ставить» - сличать их с этим
			 *       полем на одном значении нельзя вовсе. Шириною поле это держат трое:
			 *       YAML, JSON да XML
			 *
			 * @note Устройство XML тут стоит помнить как образец иной: ширина отвечает у
			 *       него за ширину, а ЗНАК отступа вынесен отдельным полем (`separator_t`:
			 *       NONE, TABS, SPACES), и ноль ширины значит там буквально ноль знаков.
			 *       Приём «ноль значит подачу», каким JSON экономит поле, стоит того, что
			 *       настройка перестаёт значить то, как зовётся; нам же приём этот закрыт
			 *       описанием, и оттого ноль у нас несёт смысл третий - умолчание
			 *
			 * \~english
			 * @brief YAML text entry class
			 *
			 * @details A text is assembled by the calls as the traversal of what is being written goes on:
			 *          the opening of a construction, the name of a pair, a value, the closing of a construction.
			 *          The indentations, the quoting of the values and the separators are placed by the assembling itself.
			 *
			 * @note The width of the indentation is set by the spaces and it cannot be a zero: a character of a
			 *       horizontal feeding is forbidden outright in an indentation by the description, and to write
			 *       an indentation by it would mean to assemble a text readable by no parsing. That is where this
			 *       writing differs from the writing of JSON — there a zero means a tabulation
			 *
			 * @note A zero given by the setting turns into the DEFAULT width without answering a refusal
			 *       at that: the text comes out the same as at a two. A refusal here would be more harmful
			 *       than a substitution — the assembled text is always true, while a caller having given a
			 *       zero out of inattention would receive a refusal of the writing instead of a fit text
			 *
			 * @warning Formerly it was written down that "it does not accept a zero", and that word promised
			 *          a refusal which does not exist: a caller having trusted the word would wait for a
			 *          sign of a failure while receiving a silent substitution. The divergence of the word
			 *          from the deed was measured on 2026-09-17 by a comparison of the widths 0, 1, 2 and 3
			 *          upon one tree
			 *
			 * @note The neighbors INI and TOML hold a field of the same name by a SIGN (`bool`) and not by a
			 *       width, and a zero with them means "to place no indentation" — it is not possible at all
			 *       to compare them with this field at one value. Three hold this field by a width: YAML,
			 *       JSON and XML
			 *
			 * @note The arrangement of XML is worth remembering here as a sample of another: the width
			 *       answers for the width with it, while the CHARACTER of the indentation is moved out into
			 *       a separate field (`separator_t`: NONE, TABS, SPACES), and a zero width there means
			 *       literally zero characters. The device "a zero means a tabulation", by which JSON saves a
			 *       field, is worth that the setting ceases to mean what it is named; to us, though, that
			 *       device is closed by the specification, and whereby a zero with us carries a third sense —
			 *       the default
			 *
			 * \~
			 */
			typedef class __AWH_SHARED_EXPORT__ Writer {
				public:
					/**
					 * \~russian
					 * @brief Структура наастроек записи текста
					 *
					 * \~english
					 * @brief Structure of text recording settings
					 *
					 * \~
					 */
					typedef struct __AWH_SHARED_EXPORT__ Settings {
						// Признак записи директивы наречия текста
						bool version;
						// Признак записи черты конца документа
						bool explicitEnd;
						// Признак записи черты начала документа
						bool explicitStart;
						/**
						 * \~russian
						 * @brief Признак отступа перечня, значением пары стоящего
						 *
						 * @note Оба написания описанием дозволены и читаются одинаково, а
						 *       расходятся лишь видом. Умолчанием взято написание без отступа -
						 *       его пишет большинство и его же выдаёт большинство записывающих
						 *
						 * \~english
						 * @brief A sign of the indentation of a list standing as the value of a pair
						 *
						 * @note Both writings are allowed by the description and are read identically, while they diverge
						 *       only by the appearance. The default is taken by the writing without an indentation — the
						 *       majority writes it, and the same majority of the ones writing issues it
						 *
						 * \~
						 */
						bool sequenceIndent;
						// Ширина отступа в пробелах, ноль не принимается
						uint8_t indent;
						// Схема, по которой решается нужда значения в ограде
						schema_t schema;
						// Построение, каким записываются вместилища по умолчанию
						layout_t layout;
						/**
						 * \~russian
						 * @brief Ограда, какою обносятся строковые значения
						 *
						 * @note Значение `PLAIN` означает не запись без ограды всегда, а решение
						 *       по содержимому: ограда ставится там, где без неё запись прочлась бы
						 *       иначе - числом, признаком либо построением
						 *
						 * @warning Виды блочные `LITERAL` и `FOLDED` настройкою этой НЕ ЧТУТСЯ:
						 *          настройка задаёт ОГРАДУ, а блок оградою не является - запись
						 *          отходит к ограде двойной. Вид блочный назначается значению
						 *          своему, а не записи целиком
						 *
						 * \~english
						 * @brief The fence with which the string values are surrounded
						 *
						 * @note The value `PLAIN` means not a writing without a fence always, but a decision by the
						 *       content: a fence is put there where, without it, a record would be read otherwise — as a
						 *       number, as a sign or as a construction
						 *
						 * @warning The block kinds `LITERAL` and `FOLDED` are NOT READ by this setting: the setting
						 *          appoints a FENCE, while a block is not a fence — the writing goes over to the double
						 *          fence. A block kind is appointed to its own value, and not to a writing as a whole
						 *
						 * \~
						 */
						style_t quoting;
						/**
						 * \~russian
						 * Правило обращения с негодной последовательностью UTF-8
						 *
						 * @details Правило это касается лишь записи содержимого, потребителем
						 *          поданного: значения, имени поля, якоря, метки и замечания. Записи,
						 *          потоком собираемые самостоятельно, битых байтов нести не могут вовсе.
						 *
						 * \~english
						 * Rule of the treatment of a malformed UTF-8 sequence
						 *
						 * @details This rule concerns only the writing of the content supplied by the consumer:
						 *          a value, a name of a field, an anchor, a tag and a comment. The records assembled
						 *          by the stream itself cannot carry the broken bytes at all.
						 *
						 * \~
						 */
						malformed_t malformed;
						/**
						 * \~russian
						 * @brief Конструктор структуры наастроек записи текста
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
					 * @brief Структура открытого вместилищя записи
					 *
					 * \~english
					 * @brief Structure of an open record container
					 *
					 * \~
					 */
					typedef struct __AWH_SHARED_EXPORT__ Level {
						// Признак того, что вместилище ещё не получило ни одного значения
						bool empty;
						/**
						 * \~russian
						 * @brief Признак того, что первая запись вместилища строку продолжает
						 *
						 * @note Вместилище, значением перечня стоящее, открывается сразу за
						 *       чертой значения, и первая запись его стоит в той же строке:
						 *       `- имя: значение` есть отображение внутри перечня
						 *
						 * \~english
						 * @brief A sign that the first record of a container continues a line
						 *
						 * @note A container standing as the value of a list opens right behind the dash of the value, and
						 *       the first record of it stands in the same line: `- name: value` is a mapping inside a list
						 *
						 * \~
						 */
						bool attached;
						// Отступ, на котором записывается содержимое вместилища
						uint32_t indent;
						// Вид открытого вместилища
						kind_t kind;
						// Построение, каким записывается вместилище
						layout_t layout;
						/**
						 * \~russian
						 * @brief Конструктор структуры открытого вместилищя записи
						 *
						 * @param kind     вид открытого вместилища
						 * @param layout   построение, каким записывается вместилище
						 * @param indent   отступ содержимого вместилища
						 * @param attached признак продолжения строки первой записью
						 *
						 * \~english
						 * @brief Constructor of the structure
						 *
						 * @param kind     kind of the opened container
						 * @param layout   layout by which the container is written
						 * @param indent   indentation of the content of the container
						 * @param attached sign of the continuation of the line by the first record
						 *
						 * \~
						 */
						Level(const kind_t kind, const layout_t layout, const uint32_t indent, const bool attached) noexcept;
					} level_t;
				private:
					// Признак того, что имя пары записано, а значение её ещё нет
					bool _keyed;
					// Признак того, что документ уже открыт
					bool _opened;
					/**
					 * \~russian
					 * Признак того, что запись отвергнута негодной кодировкой
					 *
					 * @details Признак этот заводится ради изъятия: текст, оборванный на
					 *          половине из-за отказа, негоден **вовсе**, и выдавать его молча поток
					 *          не вправе. Изъятие такого текста отдаёт пустоту.
					 *
					 * @note Ставится он лишь отказом по кодировке, а не всяким отказом:
					 *       отказы прочие потребитель разбирает сам, и запись блочного значения
					 *       внутри скобок, к примеру, законно отступает к иному оформлению
					 *
					 * \~english
					 * Sign that the writing is refused because of a malformed encoding
					 *
					 * @details This sign is created for the sake of the withdrawal: a text cut off in the
					 *          middle because of a refusal is **entirely** unsuitable, and the stream has no right to give it away
					 *          silently. A withdrawal of such a text gives away emptiness.
					 *
					 * @note It is set only by a refusal by the encoding rather than by every refusal:
					 *       the other refusals are handled by the consumer itself, and the writing of a block value
					 *       inside the brackets, for instance, lawfully retreats to another formatting
					 *
					 * \~
					 */
					bool _refused;
					// Признак того, что записанное строку не закрыло
					bool _hanging;
					/**
					 * \~russian
					 * @brief Признак того, что записывается содержимое блочного значения
					 *
					 * @note Пробелы в конце строки снимаются закрытием её: они содержимым не
					 *       являются, и обратное чтение их не увидит. Строки же блочного значения
					 *       суть содержимое само, и снимать в них нечего
					 *
					 * \~english
					 * @brief A sign that the content of a block value is being written
					 *
					 * @note The spaces at the end of a line are removed by the closing of it: they are not a content,
					 *       and a reverse reading would not see them. The lines of a block value, however, are the
					 *       content itself, and there is nothing to remove in them
					 *
					 * \~
					 */
					bool _verbatim;
					/**
					 * \~russian
					 * @brief Признак того, что открытая строка перенесена дословно
					 *
					 * @note Строка эта усечению не подлежит: перенесена она исходными байтами, и
					 *       пробелы в конце её суть те же байты. Признак снимается закрытием
					 *       строки - в отличие от признака блочного значения, живущего всю запись
					 *       содержимого его
					 *
					 * \~english
					 * @brief A sign that an open line has been transferred verbatim
					 *
					 * @note This line is not subject to a truncation: it is transferred by the source bytes, and the
					 *       spaces at its end are those same bytes. The sign is removed by the closing of a line —
					 *       unlike the sign of a block value, which lives through the whole writing of its content
					 *
					 * \~
					 */
					bool _transferred;
				private:
					// Отступ, следующему вместилищу назначенный, ноль - по ширине настроек
					uint32_t _margin;
				private:
					// Количество байтов, изъятых из сборщика за всё время работы
					uint64_t _taken;
				private:
					// Код ошибки последней операции записи
					error_t _error;
					// Настройки записи текста
					settings_t _settings;
				private:
					// Метка типа, узлу предпосланная, ожидающая узла своего
					string _tag;
					// Метка типа, ИМЕНИ ПАРЫ предпосылаемая
					string _keyTag;
					// Результат сформированной записи
					string _result;
					// Имя метки, узлу предпосланной, ожидающее узла своего
					string _anchor;
					// Имя метки, ИМЕНИ ПАРЫ предпосылаемой
					string _keyAnchor;
				private:
					// Стопа открытых вместилищ записи
					vector <level_t> _levels;
				private:
					/**
					 * \~russian
					 * @brief Метод закрытия открытой строки собранного текста
					 *
					 * \~english
					 * @brief Method of the closing of an opened line of the assembled text
					 *
					 * \~
					 */
					void line() noexcept;
					/**
					 * \~russian
					 * @brief Метод добавления разделителя записей к собранному тексту
					 *
					 * @details Разделитель ставится лишь там, где его ещё нет: запись, за
					 *          чертой значения стоящая, пробелом уже отделена, а запись за именем пары -
					 *          ещё нет. Сличать это в каждом месте порознь значило бы развести места
					 *          между собою.
					 *
					 * \~english
					 * @brief Method of the addition of a separator of the records to the assembled text
					 *
					 * @details A separator is placed only where it is not yet: a record standing after
					 *          the dash of a value is already separated by a space, while a record after the name of a pair — not yet.
					 *
					 * \~
					 */
					void spaced() noexcept;
					/**
					 * \~russian
					 * @brief Метод постановки записи на своё место в собираемом тексте
					 *
					 * @details Записывается отступ вместилища и черта значения перечня - в
					 *          объёме, какого требует место записи.
					 *
					 * @return признак допустимости записи в этом месте
					 *
					 * \~english
					 * @brief Method of the placing of a record at its place in the text being assembled
					 *
					 * @details The indentation of the container and the dash of a value of a sequence are written —
					 *          in the volume required by the place of the record.
					 *
					 * @return sign of the permissibility of the record at this place
					 *
					 * \~
					 */
					bool enter() noexcept;
					/**
					 * \~russian
					 * @brief Метод запоминания отказа записи вместе с кодом ошибки
					 *
					 * @details Отказ, потребителю выданный, обязан называть свою причину: голая
					 *          ложь не говорит ни места отказа, ни рода его, и потребитель, её получивший,
					 *          не знает, править ли ему свой довод или строй записи. Судится это здесь
					 *          единственным телом.
					 *
					 * @note Тело это отвечает лишь за отказы, потребителю выданные. Отступления
					 *       внутренние, коими запись выбирает себе оформление, кодом не метятся: они
					 *       законны и потребителю не видны
					 *
					 * @param error код ошибки записи
					 * @return      признак отказа для выхода из записи
					 *
					 * \~english
					 * @brief Method of remembering a refusal of the writing together with the error code
					 *
					 * @details A refusal issued to the consumer is obliged to name its cause: a bare
					 *          falsehood tells neither the place of the refusal nor its kind, and the consumer that
					 *          received it does not know whether to correct its own argument or the order of the
					 *          writing. This is judged here by a single body.
					 *
					 * @note This body answers only for the refusals issued to the consumer. The internal
					 *       retreats by which the writing chooses its own formatting are not marked by a code:
					 *       they are lawful and are not visible to the consumer
					 *
					 * @param error error code of the writing
					 * @return      flag of a refusal for the exit from the writing
					 *
					 * \~
					 */
					bool refuse(const error_t error) noexcept;
					/**
					 * \~russian
					 * @brief Метод записи свойств узла, накопленных прежде него
					 *
					 * \~english
					 * @brief Method of the writing of the properties of a node accumulated before it
					 *
					 * \~
					 */
					void properties() noexcept;
					/**
					 * \~russian
					 * @brief Метод записи скалярного значения выбранной оградою
					 *
					 * @param text  записываемое содержимое значения
					 * @param style ограда, какою обносится значение
					 *
					 * \~english
					 * @brief Method of the writing of a scalar value by a chosen quoting
					 *
					 * @param text  content of the value being written
					 * @param style quoting by which the value is enclosed
					 *
					 * \~
					 */
					void quoted(const string_view text, const style_t style) noexcept;
					/**
					 * \~russian
					 * @brief Метод приведения записи к годной кодировке UTF-8
					 *
					 * @details Приведение ведётся тем же телом разбора, каким его ведёт чтение:
					 *          второе такое тело разошлось бы с первым, и запись выдавала бы то, чего
					 *          чтение не принимает.
					 *
					 * @param text   приводимая запись
					 * @param result переменная, куда помещается приведённая запись
					 * @return       признак пригодности записи к записи
					 *
					 * \~english
					 * @brief Method of the bringing of a record to a valid UTF-8 encoding
					 *
					 * @details The bringing is conducted by the same parsing body by which the reading conducts it:
					 *          a second such body would diverge from the first one, and the writing would give away what
					 *          the reading does not accept.
					 *
					 * @param text   record being brought
					 * @param result variable where the brought record is placed
					 * @return       sign of the suitability of the record for the writing
					 *
					 * \~
					 */
					bool sanitize(const string & text, string & result) noexcept;
					/**
					 * \~russian
					 * @brief Метод приведения записи к годной кодировке UTF-8 с выдачей среза
					 *
					 * @details Выдаётся СРЕЗ, а не строка: запись, негодных последовательностей
					 *          не несущая, изменения не требует вовсе, и переносить её куда-либо незачем.
					 *
					 * @warning Срез живёт ровно столько, сколько живёт исходная запись либо
					 *          накопитель: зовущий обязан держать оба до конца работы со срезом
					 *
					 * @param text   приводимая запись
					 * @param result накопитель под приведённую запись
					 * @param record выдаваемый срез приведённой записи
					 * @return       признак пригодности записи
					 *
					 * \~english
					 * @brief Method of the bringing of a record to a valid UTF-8 encoding with the issuing of a view
					 *
					 * @details A VIEW is issued and not a string: a record carrying no unfit sequences requires no
					 *          change at all, and there is no need to transfer it anywhere.
					 *
					 * @warning The view lives exactly as long as the source record or the accumulator lives: the
					 *          caller is obliged to hold both until the end of the work with the view
					 *
					 * @param text   record being brought
					 * @param result accumulator for the brought record
					 * @param record issued view of the brought record
					 * @return       flag of the suitability of the record
					 *
					 * \~
					 */
					bool brought(const string & text, string & result, string_view & record) noexcept;
					/**
					 * \~russian
					 * @brief Метод записи значения, к годной кодировке уже приведённого
					 *
					 * @details Заведён он ради того, чтобы приведение не выполнялось дважды:
					 *          запись значения без указания ограды приводит его сама - ограда выбирается
					 *          по приведённой записи, - и повторное приведение в записи с оградою было
					 *          бы работой над уже сделанным.
					 *
					 * @note Стоило это выделения памяти на КАЖДОЕ строковое значение сверх
					 *       необходимого: приведение заводит строку под запись, и заводилась
					 *       она дважды. Наружу торчало счётом выделений у libstdc++, где
					 *       короткий запас строки вмещает 15 октетов против 22 у libc++
					 *
					 * @param record приведённая запись значения
					 * @param style  вид ограды записи значения
					 * @return       признак успешной записи значения
					 *
					 * \~english
					 * @brief Method of the writing of a value already brought to a valid encoding
					 *
					 * @details It was made for the conversion not to be performed twice: a writing of a value with
					 *          no quoting indicated converts it itself — the quoting is chosen by the converted
					 *          record — and a repeated conversion in a writing with a quoting would be a work over
					 *          an already done one.
					 *
					 * @note This cost an allocation of the memory for EVERY string value beyond the need: the
					 *       conversion makes a string under the record, and it was made twice. It stuck out as a
					 *       count of allocations at libstdc++, where the short reserve of a string holds 15 octets
					 *       against 22 at libc++
					 *
					 * @param record brought record of the value
					 * @param style  kind of the fence of the record of the value
					 * @return       flag of a successful writing of the value
					 *
					 * \~
					 */
					bool written(const string_view record, const style_t style) noexcept;
					/**
					 * \~russian
					 * @brief Метод открытия вместилища заданного вида
					 *
					 * @param kind   вид открываемого вместилища
					 * @param layout построение, каким записывается вместилище
					 * @return       признак успешного открытия вместилища
					 *
					 * \~english
					 * @brief Method of the opening of a container of a given kind
					 *
					 * @param kind   kind of the container being opened
					 * @param layout layout by which the container is written
					 * @return       sign of the successful opening of the container
					 *
					 * \~
					 */
					bool expand(const kind_t kind, const layout_t layout) noexcept;
				public:
					/**
					 * \~russian
					 * @brief Метод открытия отображения пар
					 *
					 * @return признак успешного открытия отображения
					 *
					 * \~english
					 * @brief Method of the opening of a mapping of the pairs
					 *
					 * @return sign of the successful opening of the mapping
					 *
					 * \~
					 */
					bool mapping() noexcept;
					/**
					 * \~russian
					 * @brief Метод открытия отображения пар заданным построением
					 *
					 * @param layout построение, каким записывается отображение
					 * @return       признак успешного открытия отображения
					 *
					 * \~english
					 * @brief Method of the opening of a mapping of the pairs by a given layout
					 *
					 * @param layout layout by which the mapping is written
					 * @return       sign of the successful opening of the mapping
					 *
					 * \~
					 */
					bool mapping(const layout_t layout) noexcept;
					/**
					 * \~russian
					 * @brief Метод открытия перечня значений
					 *
					 * @return признак успешного открытия перечня
					 *
					 * \~english
					 * @brief Method of the opening of a sequence of the values
					 *
					 * @return sign of the successful opening of the sequence
					 *
					 * \~
					 */
					bool sequence() noexcept;
					/**
					 * \~russian
					 * @brief Метод открытия перечня значений заданным построением
					 *
					 * @param layout построение, каким записывается перечень
					 * @return       признак успешного открытия перечня
					 *
					 * \~english
					 * @brief Method of the opening of a sequence of the values by a given layout
					 *
					 * @param layout layout by which the sequence is written
					 * @return       sign of the successful opening of the sequence
					 *
					 * \~
					 */
					bool sequence(const layout_t layout) noexcept;
					/**
					 * \~russian
					 * @brief Метод закрытия открытого вместилища
					 *
					 * @details Вместилище, значений так и не получившее, записывается скобками:
					 *          блочное построение пустоту выразить не в силах, и `{}` есть единственная
					 *          запись пустого отображения.
					 *
					 * @return признак успешного закрытия вместилища
					 *
					 * \~english
					 * @brief Method of the closing of an opened container
					 *
					 * @details A container which has not received any values is written by the brackets:
					 *          a block layout is not able to express an emptiness, and `{}` is the only
					 *          notation of an empty mapping.
					 *
					 * @return sign of the successful closing of the container
					 *
					 * \~
					 */
					bool close() noexcept;
				public:
					/**
					 * \~russian
					 * @brief Метод записи имени пары отображения
					 *
					 * @param name записываемое имя пары отображения
					 * @return     признак успешной записи имени пары
					 *
					 * \~english
					 * @brief Method of the writing of the name of a pair of a mapping
					 *
					 * @param name name of the pair of the mapping being written
					 * @return     sign of the successful writing of the name of the pair
					 *
					 * \~
					 */
					bool key(const string & name) noexcept;
					/**
					 * \~russian
					 * @brief Метод записи имени пары отображения с меткою, ему предпосланной
					 *
					 * @details Метка эта принадлежит ИМЕНИ пары, а не значению её: написание
					 *          `&m a: b` метит запись `a`. Метка значения ставится обычным способом -
					 *          методом @c anchor, - и путать их нельзя: ссылка на метку имени и ссылка
					 *          на метку значения ведут к разным записям.
					 *
					 * @param name   записываемое имя пары отображения
					 * @param anchor метка, имени пары предпосылаемая
					 * @return       признак успешной записи имени пары
					 *
					 * \~english
					 * @brief Method of the writing of the name of a pair of a mapping with an anchor placed before it
					 *
					 * @details This anchor belongs to the NAME of a pair, and not to its value: the notation `&m a:
					 *          b` marks the record `a`. The anchor of a value is set in the ordinary way — by the @c
					 *          anchor method — and they must not be confused: a reference to a name anchor and a
					 *          reference to a value anchor lead to different records.
					 *
					 * @param name   name of the pair of the mapping being written
					 * @param anchor anchor being placed before the name of the pair
					 * @return       sign of the successful writing of the name of the pair
					 *
					 * \~
					 */
					bool key(const string & name, const string & anchor) noexcept;
					/**
					 * \~russian
					 * @brief Метод записи имени пары отображения со свойствами, ему предпосланными
					 *
					 * @details Свойства эти принадлежат ИМЕНИ пары, а не значению её: написание
					 *          `&m !!str a: b` метит запись `a` меткою узла и меткою типа разом. Свойства
					 *          значения ставятся обычным способом - методами @c anchor да @c tag, - и путать
					 *          их нельзя: они относятся к разным записям.
					 *
					 * @param name   записываемое имя пары отображения
					 * @param anchor метка, имени пары предпосылаемая
					 * @param tag    метка типа, имени пары предпосылаемая
					 * @return       признак успешной записи имени пары
					 *
					 * \~english
					 * @brief Method of the writing of the name of a pair of a mapping with the properties placed before it
					 *
					 * @details These properties belong to the NAME of a pair, and not to its value: the notation
					 *          `&m !!str a: b` marks the record `a` by a node anchor and a type tag at once. The
					 *          properties of a value are set in the ordinary way — by the @c anchor and @c tag
					 *          methods — and they must not be confused: they concern different records.
					 *
					 * @param name   name of the pair of the mapping being written
					 * @param anchor anchor being placed before the name of the pair
					 * @param tag    tag being placed before the name of the pair
					 * @return       sign of the successful writing of the name of the pair
					 *
					 * \~
					 */
					bool key(const string & name, const string & anchor, const string & tag) noexcept;
					/**
					 * \~russian
					 * @brief Метод записи имени пары отображения со свойствами и видом метки типа
					 *
					 * @param name   записываемое имя пары отображения
					 * @param anchor метка, имени пары предпосылаемая
					 * @param tag    метка типа, имени пары предпосылаемая
					 * @param local  признак местного вида метки типа: рукоять её есть один знак `!`
					 * @return       признак успешной записи имени пары
					 *
					 * \~english
					 * @brief Method of the writing of the name of a pair with the properties and the kind of the tag
					 *
					 * @param name   name of the pair of the mapping being written
					 * @param anchor anchor being placed before the name of the pair
					 * @param tag    tag being placed before the name of the pair
					 * @param local  sign of the local kind of the tag: its handle is a single `!`
					 * @return       sign of the successful writing of the name of the pair
					 *
					 * \~
					 */
					bool key(const string & name, const string & anchor, const string & tag, const bool local) noexcept;
					/**
					 * \~russian
					 * @brief Метод записи метки, следующему узлу предпосылаемой
					 *
					 * @param name записываемое имя метки
					 * @return     признак успешной записи метки
					 *
					 * \~english
					 * @brief Method of the writing of an anchor placed before the next node
					 *
					 * @param name name of the anchor being written
					 * @return     sign of the successful writing of the anchor
					 *
					 * \~
					 */
					bool anchor(const string & name) noexcept;
					/**
					 * \~russian
					 * @brief Метод записи метки типа, следующему узлу предпосылаемой
					 *
					 * @details Метка описания, полным видом переданная, записывается
					 *          сокращением: запись `tag:yaml.org,2002:str` выйдет как `!!str`, ибо
					 *          сокращение это описанием закреплено и понятно всякому читающему.
					 *
					 * @param name записываемая метка типа
					 * @return     признак успешной записи метки типа
					 *
					 * \~english
					 * @brief Method of the writing of a tag placed before the next node
					 *
					 * @details A tag of the specification passed by the full notation is written
					 *          by the shorthand: the notation `tag:yaml.org,2002:str` will come out as `!!str`
					 *
					 * @param name tag being written
					 * @return     sign of the successful writing of the tag
					 *
					 * \~
					 */
					bool tag(const string & name) noexcept;
					/**
					 * \~russian
					 * @brief Метод записи метки типа с указанием местного её вида
					 *
					 * @details Метка местная от сокращения описания неотличима записью своею:
					 *          чтение разворачивает сокращение `!!вид` в полный указатель, и всё, что
					 *          приходит обратно со знака `!`, есть метка МЕСТНАЯ - даже когда за первым
					 *          знаком стоит второй такой же. Написание `!%21y` есть метка местная с
					 *          указателем `!y`, и записать её сокращением `!!y` значит выдать метку
					 *          ИНУЮ - описанием закреплённую, - да ещё и молча.
					 *
					 * @param name  записываемая метка типа
					 * @param local признак местного вида метки: рукоять её есть один знак `!`
					 * @return      признак успешной записи метки типа
					 *
					 * \~english
					 * @brief Method of the writing of a tag with the indication of its local kind
					 *
					 * @details A local tag is indistinguishable from a shorthand of the specification by its record:
					 *          the reading unfolds the shorthand `!!kind` into a full pointer, and everything coming
					 *          back from a `!` sign is a LOCAL tag — even when a second such sign stands after the
					 *          first one. The notation `!%21y` is a local tag with the pointer `!y`, and to write it
					 *          by the shorthand `!!y` means to issue a DIFFERENT tag — fixed by the specification —
					 *          and silently besides.
					 *
					 * @param name  tag being written
					 * @param local sign of the local kind of the tag: its handle is a single `!`
					 * @return      sign of the successful writing of the tag
					 *
					 * \~
					 */
					bool tag(const string & name, const bool local) noexcept;
					/**
					 * \~russian
					 * @brief Метод записи ссылки на объявленную метку
					 *
					 * @param name имя метки, на которую указывает ссылка
					 * @return     признак успешной записи ссылки
					 *
					 * \~english
					 * @brief Method of the writing of an alias to a declared anchor
					 *
					 * @param name name of the anchor to which the alias points
					 * @return     sign of the successful writing of the alias
					 *
					 * \~
					 */
					bool alias(const string & name) noexcept;
				public:
					/**
					 * \~russian
					 * @brief Метод записи пустого значения
					 *
					 * @return признак успешной записи значения
					 *
					 * \~english
					 * @brief Method of the writing of an empty value
					 *
					 * @return sign of the successful writing of the value
					 *
					 * \~
					 */
					bool null() noexcept;
					/**
					 * \~russian
					 * @brief Метод записи пустого значения видом, построению доступным
					 *
					 * @details Пустота записывается пустотою же: строка `- ` есть запись перечня
					 *          с пустым значением. Внутри же построения поточного пустота записи не
					 *          имеет вовсе - `[a, ]` есть перечень из ОДНОГО значения, а не из двух, и
					 *          запятая там висячая. Значение, пустотою записанное в скобках, пропадало
					 *          бы из текста, и круговой ход перезаписи терял бы его молча.
					 *
					 * @note Внутри скобок пустота потому записывается словом `null`, а по схеме
					 *       защитной - оградою пустою: слова `null` схема та не знает, и значение
					 *       вернулось бы строкою из четырёх букв. Ограда пустая при ней вернёт строку
					 *       пустую, что пустоте роднее всего - иного вида схема защитная не имеет
					 *
					 * @return признак успешной записи значения
					 *
					 * \~english
					 * @brief Method of the writing of an empty value by the form available to the construction
					 *
					 * @details Emptiness is written by emptiness itself: the line `- ` is a notation of a
					 *          sequence with an empty value. Inside a flow construction, however, emptiness has no
					 *          notation at all — `[a, ]` is a sequence of ONE value rather than of two, and the comma
					 *          there is a trailing one. A value written by emptiness inside the brackets would
					 *          disappear from the text, and the round trip of the rewriting would lose it silently.
					 *
					 * @note Inside the brackets emptiness is therefore written by the word `null`, and by the
					 *       failsafe schema by an empty quoting: that schema does not know the word `null`, and the
					 *       value would come back as a string of four letters. An empty quoting under it will give
					 *       back an empty string, which is the closest kin to emptiness — the failsafe schema has
					 *       no other kind
					 *
					 * @return sign of the successful writing of the value
					 *
					 * \~
					 */
					bool blank() noexcept;
					/**
					 * \~russian
					 * @brief Метод записи логического значения
					 *
					 * @param value записываемое логическое значение
					 * @return      признак успешной записи значения
					 *
					 * \~english
					 * @brief Method of the writing of a boolean value
					 *
					 * @param value boolean value being written
					 * @return      sign of the successful writing of the value
					 *
					 * \~
					 */
					bool value(const bool value) noexcept;
					/**
					 * \~russian
					 * @brief Шаблон вида записываемого целого числа
					 *
					 * @note Приём записи ЗНАКА - `value(const char)` - снят 09.09.2026. Он писал
					 *       знак строкою из одного знака, и довод его гласил, что без него
					 *       `value('z')` молча стало бы числом 122. Довод тот верен, но неполон:
					 *       у систем Sun вид `int8_t` объявлен КАК `char`, а не как `signed char`
					 *       (замерено на 10.100.1.105 через `is_same`), и запись `value(int8_t(-128))`
					 *       уходила туда же - байт `0x80` знаком UTF-8 не является, и правило
					 *       `malformed_t::REPLACE` подменяло его знаком `U+FFFD`. Число обращалось
					 *       в порчу МОЛЧА, и только на двух машинах из восьми
					 *
					 * @note Различить намерение кодек не может в принципе: на тех машинах `int8_t`
					 *       и `char` суть ОДИН вид, и перегрузки по нему неразличимы. Выбор потому
					 *       не между «знаком» и «числом», а между неожиданностью платформенно
					 *       НЕЗАВИСИМОЙ и порчею платформенно ЗАВИСИМОЙ
					 *
					 * @note Взято по кодеку JSON, у какого договор типов наречия перенят ДОСЛОВНО:
					 *       приёма записи знака у его писателя нет вовсе, и `value('z')` пишет там
					 *       122 на всех машинах разом. Расходился здесь YAML, а не JSON
					 *
					 * @note Записать знак по-прежнему можно строкою: `value("z")` либо
					 *       `value(string(1, letter))`. Заведение знака ВЛАДЕЮЩИМ значением
					 *       оставлено как есть - оно у JSON тоже имеется, и трогать его значило бы
					 *       разойтись с образцом
					 *
					 * @tparam T вид записываемого целого числа
					 *
					 * \~english
					 * @brief Template of the kind of the integer being written
					 *
					 * @note The accepting of the writing of a CHARACTER — `value(const char)` — is REMOVED
					 *       2026-09-09. It wrote a character as a string of one character, and its argument said that
					 *       without it `value('z')` would silently become the number 122. That argument is true but
					 *       incomplete: at the systems of Sun the kind `int8_t` is declared AS `char`, and not as
					 *       `signed char` (measured on 10.100.1.105 by `is_same`), and a writing `value(int8_t(-128))`
					 *       went the same way — the byte `0x80` is not a UTF-8 character, and the rule
					 *       `malformed_t::REPLACE` substituted it with the character `U+FFFD`. A number turned into a
					 *       spoil SILENTLY, and only on two machines of eight
					 *
					 * @note A codec cannot distinguish an intention in principle: on those machines `int8_t` and `char`
					 *       are ONE kind, and the overloads by it are indistinguishable. The choice is therefore not
					 *       between «a character» and «a number», but between a surprise platform-inDEPENDENT and a
					 *       spoil platform-DEPENDENT
					 *
					 * @note Taken by the pattern of the JSON codec, whose contract of the types of the language is
					 *       taken over VERBATIM: its writer has no accepting of a character at all, and `value('z')`
					 *       writes there 122 on all the machines at once. It was YAML diverging here, and not JSON
					 *
					 * @note A character can still be written by a string: `value("z")` or `value(string(1, letter))`.
					 *       The institution of a character as an OWNING value is left as it is — JSON has it too, and to
					 *       touch it would mean to diverge from the sample
					 *
					 * @tparam T kind of the integer being written
					 *
					 * \~
					 */
					template <typename T, typename = typename enable_if <is_integral <T>::value>::type>
					/**
					 * \~russian
					 * @brief Метод записи целого числа записи любой
					 *
					 * @details Приём этот отвечает за написания, ширины которым отведено менее
					 *          восьми байтов, - `short`, `int`, `long`, `size_t` и прочие. Без него запись
					 *          `value(1)` расходилась бы между целым со знаком, целым без знака и дробным
					 *          видами приведением равной силы, и сборка отвечала бы двусмысленностью:
					 *          годились ЛИШЬ `int64_t`, `uint64_t` и `double`. Правило то же, каким целое
					 *          число заводится владеющим значением.
					 *
					 * @note Знаковость выбирает вид, которому число доводится: число без знака
					 *       уходит через `uint64_t`, а со знаком через `int64_t`. Обход через
					 *       один лишь `int64_t` обращал бы `4294967295u` в отрицательное
					 *
					 * @param value записываемое целое число
					 * @return      признак успешной записи значения
					 *
					 * \~english
					 * @brief Method of the writing of an integer of any record
					 *
					 * @details This device answers for the notations to which less than eight bytes are allotted —
					 *          `short`, `int`, `long`, `size_t` and the others. Without it the notation `value(1)`
					 *          would diverge between the signed integer, the unsigned integer and the fractional
					 *          kinds by conversions of equal force, and the assembly would answer with an ambiguity:
					 *          ONLY `int64_t`, `uint64_t` and `double` were fit. The rule is the same by which an
					 *          integer is created at an owning value.
					 *
					 * @note The signedness chooses the kind to which the number is promoted: a number without a sign
					 *       goes through `uint64_t`, and one with a sign through `int64_t`. A bypass through one only
					 *       `int64_t` would turn `4294967295u` into a negative one
					 *
					 * @param value integer being written
					 * @return      sign of the successful writing of the value
					 *
					 * \~
					 */
					__AWH_SHARED_EXPORT__ bool value(const T value) noexcept;
					/**
					 * \~russian
					 * @brief Метод записи строкового значения
					 *
					 * @param value записываемое строковое значение
					 * @return      признак успешной записи значения
					 *
					 * \~english
					 * @brief Method of the writing of a string value
					 *
					 * @param value string value being written
					 * @return      sign of the successful writing of the value
					 *
					 * \~
					 */
					bool value(const string & value) noexcept;
					/**
					 * \~russian
					 * @brief Метод записи строкового значения заданной оградою
					 *
					 * @param value записываемое строковое значение
					 * @param style ограда, какою обносится значение
					 * @return      признак успешной записи значения
					 *
					 * \~english
					 * @brief Method of the writing of a string value by a given quoting
					 *
					 * @param value string value being written
					 * @param style quoting by which the value is enclosed
					 * @return      sign of the successful writing of the value
					 *
					 * \~
					 */
					bool value(const string & value, const style_t style) noexcept;
					/**
					 * \~russian
					 * @brief Метод записи строкового значения
					 *
					 * @param value записываемое строковое значение
					 * @return      признак успешной записи значения
					 *
					 * \~english
					 * @brief Method of the writing of a string value
					 *
					 * @param value string value being written
					 * @return      sign of the successful writing of the value
					 *
					 * \~
					 */
					bool value(const char * value) noexcept;
					/**
					 * \~russian
					 * @brief Метод записи целого числа со знаком
					 *
					 * @param value записываемое целое число
					 * @return      признак успешной записи значения
					 *
					 * \~english
					 * @brief Method of the writing of a signed integer
					 *
					 * @param value integer being written
					 * @return      sign of the successful writing of the value
					 *
					 * \~
					 */
					bool value(const int64_t value) noexcept;
					/**
					 * \~russian
					 * @brief Метод записи целого числа без знака
					 *
					 * @param value записываемое целое число
					 * @return      признак успешной записи значения
					 *
					 * \~english
					 * @brief Method of the writing of an unsigned integer
					 *
					 * @param value integer being written
					 * @return      sign of the successful writing of the value
					 *
					 * \~
					 */
					bool value(const uint64_t value) noexcept;
					/**
					 * \~russian
					 * @brief Метод записи дробного числа
					 *
					 * @details Бесконечность и нечисло записываются словами `.inf` и `.nan`:
					 *          описание знает их прямо, и отказывать в них незачем - тем запись эта от
					 *          записи JSON и разнится, ибо там их нет вовсе.
					 *
					 * @param value записываемое дробное число
					 * @return      признак успешной записи значения
					 *
					 * \~english
					 * @brief Method of the writing of a floating point number
					 *
					 * @details The infinity and the not-a-number are written by the words `.inf` and `.nan`:
					 *          the specification knows them directly, and there is no point in refusing them.
					 *
					 * @param value floating point number being written
					 * @return      sign of the successful writing of the value
					 *
					 * \~
					 */
					bool value(const double value) noexcept;
					/**
					 * \~russian
					 * @brief Метод записи блочного значения
					 *
					 * @details Блочным значением записывается многострочный текст: ограда
					 *          двойная передала бы его отменяющими последовательностями, и читающий
					 *          человек в записи той ничего бы не разобрал.
					 *
					 * @note Отказ этого тела кодом ошибки **не** метится, и это решено намеренно:
					 *       записывающий сам зовёт его наудачу, а получив ложь, отступает к ограде
					 *       двойной и записывает значение успешно. Пометь мы отказ кодом - код тот
					 *       пережил бы удачную запись и солгал бы потребителю, её проверившему
					 *
					 * @param text  записываемое содержимое значения
					 * @param style вид блочного значения, дословный либо со свёрткой
					 * @param chomp правило усечения переводов строк в конце значения
					 * @return      признак успешной записи значения
					 *
					 * \~english
					 * @brief Method of the writing of a block scalar
					 *
					 * @details A multiline text is written by a block scalar: a double quoting
					 *          would pass it by the escape sequences, and a reading human would make out nothing in that notation.
					 *
					 * @note A refusal of this body is **not** marked by an error code, and this is decided
					 *       deliberately: the writer itself calls it on the off-chance, and having received a
					 *       falsehood, retreats to a double quoting and writes the value successfully. Were we to
					 *       mark the refusal by a code, that code would outlive the successful writing and would
					 *       lie to the consumer that checked it
					 *
					 * @param text  content of the value being written
					 * @param style kind of the block scalar, literal or folded
					 * @param chomp rule of the chomping of the line breaks at the end of the value
					 * @return      sign of the successful writing of the value
					 *
					 * \~
					 */
					bool block(const string & text, const style_t style, const chomp_t chomp) noexcept;
					/**
					 * \~russian
					 * @brief Метод записи значения дословно, как оно передано
					 *
					 * @details Записанное не проверяется ничем: способ этот отведён под
					 *          перенос кусков исходного текста, разбором уже прочитанных, и проверять
					 *          их вторично незачем.
					 *
					 * @param value записываемое содержимое
					 * @return      признак успешной записи содержимого
					 *
					 * \~english
					 * @brief Method of the writing of a value verbatim as it is passed
					 *
					 * @details What is written is not checked by anything: this way is reserved for
					 *          the transfer of the pieces of a source text already read by the parsing.
					 *
					 * @param value content being written
					 * @return      sign of the successful writing of the content
					 *
					 * \~
					 */
					bool raw(const string & value) noexcept;
				public:
					/**
					 * \~russian
					 * @brief Метод записи примечания собственной строкой
					 *
					 * @param text записываемое содержимое примечания
					 * @return     признак успешной записи примечания
					 *
					 * \~english
					 * @brief Method of the writing of a comment by its own line
					 *
					 * @param text content of the comment being written
					 * @return     sign of the successful writing of the comment
					 *
					 * \~
					 */
					bool comment(const string & text) noexcept;
					/**
					 * \~russian
					 * @brief Метод записи примечания в конце записанной строки
					 *
					 * @param text записываемое содержимое примечания
					 * @return     признак успешной записи примечания
					 *
					 * \~english
					 * @brief Method of the writing of a comment at the end of a written line
					 *
					 * @param text content of the comment being written
					 * @return     sign of the successful writing of the comment
					 *
					 * \~
					 */
					bool trailing(const string & text) noexcept;
					/**
					 * \~russian
					 * @brief Метод открытия очередного документа потока
					 *
					 * @details Документ второй и всякий следующий открывается чертою всегда:
					 *          иначе поток слился бы в один документ.
					 *
					 * @return признак успешного открытия документа
					 *
					 * \~english
					 * @brief Method of the opening of the next document of a stream
					 *
					 * @details The second document and every next one is always opened by the dash:
					 *          otherwise the stream would merge into one document.
					 *
					 * @return sign of the successful opening of the document
					 *
					 * \~
					 */
					bool document() noexcept;
					/**
					 * \~russian
					 * @brief Метод завершения записи текста
					 *
					 * @return признак успешного завершения записи
					 *
					 * \~english
					 * @brief Method of the termination of the writing of a text
					 *
					 * @return sign of the successful termination of the writing
					 *
					 * \~
					 */
					bool finish() noexcept;
				public:
					/**
					 * \~russian
					 * @brief Метод получения собранного текста
					 *
					 * @return собранный текст
					 *
					 * \~english
					 * @brief Method of the obtaining of the assembled text
					 *
					 * @return assembled text
					 *
					 * \~
					 */
					const string & text() const noexcept;
					/**
					 * \~russian
					 * @brief Метод получения кода ошибки записи
					 *
					 * @details Отказ записи ЛИПКИЙ: писатель, отказом задетый, дальнейших записей
					 *          не принимает вовсе, а код отказа держит до сброса. Иначе потребитель, кода
					 *          не сверивший, получил бы текст без отвергнутой части и пропажи не заметил.
					 *
					 * @note Договор этот один у INI, TOML и YAML: расхождение их сведено к одному
					 *       общим решением. Закреплён он проверкой RefusalLocksWriter, перебирающей ВСЕ
					 *       методы записи открытого договора - метод, сторожа не получивший, выпал бы
					 *       из договора молча
					 *
					 * @note Сброс `reset()` код отказа отпускает: переживший его, он указывал бы на
					 *       причину, которой более нет
					 *
					 * @warning ОТСТУПЛЕНИЕ отказом не является и кода не ставит: verbatim() и
					 *          block() отвечают ложью там, где содержимое этим построением не передаётся -
					 *          блочное значение внутри скобок, дословные строки за именем пары, знак
					 *          возврата каретки в блочном значении, - и сборка берёт иное оформление тем
					 *          же содержимым. Писателя такая ложь НЕ заклинивает. Закреплено проверкой
					 *          BlockRetreatLeavesNoReason. Обратив отступление в отказ, роняешь четыре
					 *          проверки дерева и одну записи - замерено
					 *
					 * @return код ошибки последней операции записи
					 *
					 * \~english
					 * @brief Method of getting the error code of the writing
					 *
					 * @details A refusal of the writing is STICKY: a writer touched by a refusal takes no further
					 *          writings at all, and holds the refusal code until a reset. Otherwise a consumer
					 *          having not compared the code would receive a text without the rejected part and would
					 *          not notice the loss.
					 *
					 * @note This contract is one for INI, TOML and YAML: their divergence is brought to one by a
					 *       common decision. It is fixed by the check RefusalLocksWriter, going over ALL the writing
					 *       methods of the open contract — a method left without a guard would drop out of the
					 *       contract silently
					 *
					 * @note The `reset()` call releases the refusal code: having outlived it, the code would point at
					 *       a reason which is no more
					 *
					 * @warning A RETREAT is not a refusal and sets no code: verbatim() and block() answer with
					 *          falsehood there where the content is not carried by this construction — a block value
					 *          inside brackets, literal lines behind the name of a pair, a carriage return sign in a
					 *          block value — and the assembly takes another formatting for the selfsame content. Such
					 *          a falsehood does NOT lock the writer. Fixed by the check BlockRetreatLeavesNoReason.
					 *          Turning a retreat into a refusal, you drop four tree checks and one of the writing —
					 *          measured
					 *
					 * @return error code of the last operation of the writing
					 *
					 * \~
					 */
					error_t error() const noexcept;
					/**
					 * \~russian
					 * @brief Метод изъятия собранного текста из сборщика
					 *
					 * @return изъятый из сборщика текст
					 *
					 * \~english
					 * @brief Method of the taking of the assembled text out of the assembler
					 *
					 * @return text taken out of the assembler
					 *
					 * \~
					 */
					string take() noexcept;
					/**
					 * \~russian
					 * @brief Метод получения размера собранного текста
					 *
					 * @return размер собранного текста в байтах
					 *
					 * \~english
					 * @brief Method of the obtaining of the size of the assembled text
					 *
					 * @return size of the assembled text in the bytes
					 *
					 * \~
					 */
					size_t size() const noexcept;
					/**
					 * \~russian
					 * @brief Метод получения глубины вложенности записи
					 *
					 * @return глубина вложенности открытых вместилищ
					 *
					 * \~english
					 * @brief Method of the obtaining of the depth of the nesting of the writing
					 *
					 * @return depth of the nesting of the opened containers
					 *
					 * \~
					 */
					uint32_t depth() const noexcept;
					/**
					 * \~russian
					 * @brief Метод получения отступа, на каком ложится следующая запись
					 *
					 * @return отступ содержимого открытого вместилища в пробелах
					 *
					 * \~english
					 * @brief Method of the obtaining of the indentation at which the next record is laid
					 *
					 * @return indentation of the content of the opened container in the spaces
					 *
					 * \~
					 */
					uint32_t indent() const noexcept;
					/**
					 * \~russian
					 * @brief Метод назначения отступа следующему вместилищу
					 *
					 * @details Отступ этот отменяет ширину, настройками заданную, для одного лишь
					 *          вместилища, открываемого следующим - ровно как метка да метка типа ждут
					 *          своего узла. Служит это перезаписи с удержанием исходного текста: вместилище,
					 *          правкой тронутое, собирается заново, а дети его нетронутые переносятся
					 *          дословно, и отступ им надобен тот же, на каком они стояли.
					 *
					 * @note Значение нулевое отменяет назначение и возвращает ширину настроек
					 *
					 * @param indent назначаемый отступ содержимого вместилища
					 *
					 * \~english
					 * @brief Method of the appointment of an indentation to the next container
					 *
					 * @details This indentation overrides the width set by the settings for the one container
					 *          being opened next — exactly as a tag and a tag of the type wait for their own node.
					 *          This serves a rewriting with a retention of the source text: a container touched by an
					 *          editing is assembled anew, while its untouched children are transferred verbatim, and
					 *          the indentation they need is the same one at which they stood.
					 *
					 * @note A zero value cancels the appointment and returns the width of the settings
					 *
					 * @param indent indentation of the content of the container being appointed
					 *
					 * \~
					 */
					void margin(const uint32_t indent) noexcept;
					/**
					 * \~russian
					 * @brief Метод дословной записи готовых строк текста
					 *
					 * @details Строки переносятся в собираемый текст как есть, без ограды и разбора:
					 *          переносящий сам отвечает за то, что они лягут на своё место. Служит это
					 *          дословной перезаписи поддеревьев, правкой не тронутых, - и тем сохраняет
					 *          примечания, пустые строки да ограду значений, дереву неведомые.
					 *
					 * @details Отступ переносится целиком, а не построчно: разность между отступом
					 *          исходным и отступом записи прибавляется ко всякой строке, и вложенность строк
					 *          между собою тем сохраняется. Разность нулевая - а таков случай перезаписи
					 *          без правки - оставляет байты нетронутыми вовсе.
					 *
					 * @warning Запись отвергается там, где дословные строки лечь не могут: внутри
					 *          поточного построения, за именем пары, ожидающим значения, и первою
					 *          записью вместилища, строку объемлющей записи продолжающего
					 *
					 * @param text   переносимые строки текста
					 * @param indent отступ, на каком строки стояли в исходном тексте
					 * @return       признак успешного переноса строк
					 *
					 * \~english
					 * @brief Method of the verbatim writing of the ready lines of a text
					 *
					 * @details The lines are transferred into the assembled text as they are, without the quoting
					 *          and the parsing: the one transferring is himself responsible for them falling into their
					 *          place. This serves a verbatim rewriting of the sub-trees untouched by an editing, and
					 *          thereby it preserves the comments, the empty lines and the fence of the values unknown
					 *          to a tree.
					 *
					 * @details The indentation is transferred whole and not line by line: the difference between the
					 *          source indentation and the indentation of the writing is added to every line, and the
					 *          nesting of the lines among themselves is thereby preserved. A zero difference — and
					 *          such is the case of a rewrite without an editing — leaves the bytes untouched at all.
					 *
					 * @warning The writing is refused where the verbatim lines cannot fall: inside a streaming
					 *          construction, behind a name of a pair waiting for a value, and by the first record of a
					 *          container continuing the line of the enclosing record
					 *
					 * @param text   lines of the text being transferred
					 * @param indent indentation at which the lines stood in the source text
					 * @return       sign of the successful transfer of the lines
					 *
					 * \~
					 */
					bool verbatim(const string_view text, const uint32_t indent) noexcept;
					/**
					 * \~russian
					 * @brief Метод сброса состояния записи текста
					 *
					 * \~english
					 * @brief Method of the reset of the state of the writing of a text
					 *
					 * \~
					 */
					void reset() noexcept;
				public:
					/**
					 * \~russian
					 * @brief Метод получения настроек записи текста
					 *
					 * @return настройки записи текста
					 *
					 * \~english
					 * @brief Method of the obtaining of the settings of the writing of a text
					 *
					 * @return settings of the writing of a text
					 *
					 * \~
					 */
					const settings_t & settings() const noexcept;
					/**
					 * \~russian
					 * @brief Метод установки настроек записи текста
					 *
					 * @param settings устанавливаемые настройки записи
					 * @return         признак принятия настроек записи
					 *
					 * \~english
					 * @brief Method of the setting of the settings of the writing of a text
					 *
					 * @param settings settings of the writing being set
					 * @return         sign of the acceptance of the settings of the writing
					 *
					 * \~
					 */
					bool settings(const settings_t & settings) noexcept;
				public:
					/**
					 * \~russian
					 * @brief Конструктор по умолчанию класса записи текста YAML
					 *
					 * \~english
					 * @brief Constructor by default
					 *
					 * \~
					 */
					explicit Writer() noexcept;
					/**
					 * \~russian
					 * @brief Конструктор класса записи текста YAML с заданными параметрами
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
			} writer_t;
		};
	};
};

/**
 * @file lexer.hpp
 * @date 2026-09-02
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
 * @brief Заголовочный файл разборщика параметров запуска и текстовых потоков
 *
 * \~english
 * @brief Header file of the parser of the parameters of the launch and of the text streams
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
#include <functional>

/**
 * Подключаем заголовочные файлы проекта
 */
#include "common.hpp"
#include "../sys/macro/global.hpp"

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
	 * @brief Пространство имён параметров запуска приложения
	 *
	 * \~english
	 * @brief Namespace of the parameters of the launch of an application
	 *
	 * \~
	 */
	namespace args {
		/**
		 * \~russian
		 * @brief Разборщик параметров запуска и текстовых потоков
		 *
		 * @details Выдаёт лексемы одну за другой отзывом, своих копий не держа.
		 *          Оба входа - набор запуска и текстовый поток - разбирает один и тот же код:
		 *          текст сперва режется на слова, а дальше разбор идёт словом за словом.
		 *
		 * @par Намеренные решения
		 *
		 * @li **Слово, начатое тире, значением следующим не берётся - кроме числа.**
		 *     Запись «--count -5» подаёт значение «-5», а запись «--verbose --debug» -
		 *     два параметра без значений. Иначе всякий признак съедал бы следующий за
		 *     ним параметр, и набор менял бы смысл от перестановки
		 *
		 * @li **Разбор отказом не прерывается.** Отказавшая лексема пропускается, а
		 *     код отказа с положением уходит отзыву: набор запуска разбирается целиком,
		 *     чтобы приложение показало сразу все огрехи набора, а не первый из них
		 *
		 * \~english
		 * @brief Parser of the parameters of the launch and of the text streams
		 *
		 * @details Issues the lexemes one after another by a callback, making no copies of the submitted.
		 *          Both inputs — the set of the launch and a text stream — are parsed by one and the same code:
		 *          the text is at first cut into the words, and further the parsing goes word by word.
		 *
		 *
		 * @par Deliberate decisions
		 *
		 * @li **A word begun by a dash is not taken as a next value - except a number.**
		 *     A record `--count -5` submits a value `-5`, and a record `--verbose --debug` -
		 *     two parameters without values. Otherwise every sign would eat the following
		 *     behind it parameter, and a set would change a meaning from a rearrangement
		 *
		 * @li **A parsing is not interrupted by a refusal.** A failed lexeme is passed,
		 *     and a code of a refusal with a position goes to a callback: a launch set is parsed wholly,
		 *     so that an application showed at once all the flaws of a set, and not a first of them
		 *
		 * \~
		 */
		typedef class __AWH_SHARED_EXPORT__ Lexer {
			public:
				/**
				 * \~russian
				 * @brief Настройки разбора параметров
				 *
				 * \~english
				 * @brief Settings of the parsing of the parameters
				 *
				 * \~
				 */
				typedef struct __AWH_SHARED_EXPORT__ Settings {
					// Признак признания записи «--» концом именованных параметров
					bool terminus;
					// Признак взятия слова, начатого тире и видом схожего с числом, значением
					bool negative;
					// Предельная длина имени параметра в октетах
					size_t maxKey;
					// Предельная длина значения параметра в октетах
					size_t maxValue;
					// Предельное число лексем у одного разбора
					size_t maxTokens;
					/**
					 * \~russian
					 * @brief Конструктор структуры Настройки разбора параметров
					 *
					 * \~english
					 * @brief Constructor of the structure
					 *
					 * \~
					 */
					explicit Settings() noexcept;
				} settings_t;
			public:
				/**
				 * \~russian
				 * @brief Отзыв спроса о потребности имени в значении следующим доводом
				 *
				 * @details Спрашивается ЛИШЬ у записи без разделителя `=`: значение,
				 *          поданное тем разделителем, разборщиком берётся без спроса. Ложь
				 *          означает, что следующее за именем слово значением НЕ является и
				 *          остаётся позиционным доводом; истина — что берётся, как бралось всегда.
				 *
				 * @note Лексема подаётся ещё не заполненной по значению: имя, положение и
				 *       число ведущих тире в ней уже есть, `assigned` же стоит ложью -
				 *       именно её отзыв и решает
				 *
				 * @note Оставленным без отзыва разбор остаётся таков, каков был:
				 *       всякое имя вправе тянуть значение следующим словом, ибо
				 *       описание ожидаемых разборщику неведомо
				 *
				 * \~english
				 * @brief Callback of the question whether a name needs a value by the next argument
				 *
				 * @details It is asked ONLY of a record without the `=` separator: a value
				 *          given by that separator is taken by the parser without a question.
				 *          A false means the word behind the name is NOT a value and remains
				 *          a positional operand; a true means it is taken as it always was.
				 *
				 * @note A lexeme is submitted not yet filled by a value: its name, its position
				 *       and the number of leading dashes are there, while `assigned` stands false —
				 *       that is exactly what the callback decides
				 *
				 * @note Left without a callback the parsing stays such as it was: every name may
				 *       draw a value by the next word, for the description of the expected
				 *       parameters is unknown to the parser
				 *
				 * \~
				 */
				using expects_t = function <bool (const lexeme_t &)>;
				/**
				 * \~russian
				 * @brief Отзыв выдачи разобранной лексемы
				 *
				 * @details Возврат ложью останавливает разбор.
				 *
				 * \~english
				 * @brief Callback of the issuance of a parsed lexeme
				 *
				 * @details A return by a false stops the parsing.
				 *
				 * \~
				 */
				using callback_t = function <bool (const lexeme_t &)>;
				/**
				 * \~russian
				 * @brief Отзыв извещения об отказе разбора
				 *
				 * @details Возврат ложью останавливает разбор.
				 *
				 * \~english
				 * @brief Callback of the notification of a refusal of the parsing
				 *
				 * @details A return by a false stops the parsing.
				 *
				 * \~
				 */
				using failure_t = function <bool (const error_t, const location_t &)>;
			private:
				// Настройки разбора параметров
				settings_t _settings;
			private:
				/**
				 * \~russian
				 * @brief Метод определения схожести слова с числом
				 *
				 * @param word слово для проверки
				 * @return     результат проверки
				 *
				 * \~english
				 * @brief Method of the determination of the resemblance of a word to a number
				 *
				 * @param word word for the check
				 * @return     result of the check
				 *
				 * \~
				 */
				[[nodiscard]] bool numeric(const string_view word) const noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод разреза текста на слова
				 *
				 * @details Кавычки одинарные и двойные объединяют слово целиком, а обратная
				 *          косая снимает особое значение у следующего за нею знака.
				 *
				 * @note Правила взяты у оболочек POSIX: внутри кавычки ОДИНАРНОЙ косая
				 *       особого значения не имеет и берётся знаком как есть, ибо кавычку
				 *       эту ставят именно затем, чтобы уберечь косые - пути MS Windows
				 *       и выражения регулярные. Внутри кавычки ДВОЙНОЙ косая работает,
				 *       иначе саму кавычку двойную внести было бы нечем
				 *
				 * @note Последовательностей особых косая не разбирает вовсе: запись
				 *       «\n» даёт знак «n», а не перевод строки. Снимается лишь особое
				 *       значение знака, и ничего не подставляется взамен
				 *
				 * @note Кавычки пустые дают слово ПУСТОЕ, а не отсутствие слова: иначе
				 *       подать довод пустой было бы нечем
				 *
				 * @param text    текст для разреза
				 * @param result  контейнер собранных слов
				 * @param failure отзыв извещения об отказе разбора
				 * @return        результат разреза
				 *
				 * \~english
				 * @brief Method of the cutting of a text into the words
				 *
				 *
				 * @details The quotes of both kinds - single and double - join a word wholly, and a backslash
				 *          removes a special meaning from the sign following behind it.
				 *
				 * @note The rules are taken from the POSIX shells: inside a SINGLE quote a slash has no
				 *       special meaning and is taken as a sign as it is, for this quote is put exactly
				 *       to keep the slashes - the paths of MS Windows and the regular expressions. Inside a DOUBLE
				 *       quote a slash works, otherwise to enter the double quote itself would be by nothing
				 *
				 * @note The special sequences a slash does not parse at all: a record
				 *       `\n` gives a sign `n`, and not a line feed. Only a special
				 *       meaning of a sign is removed, and nothing is substituted instead
				 *
				 * @note The empty quotes give an EMPTY word, and not an absence of a word: otherwise
				 *       to submit an empty argument would be by nothing
				 *
				 * @param text    text for the cutting
				 * @param result  container of the assembled words
				 * @param failure callback of the notification of a refusal of the parsing
				 * @return        result of the cutting
				 *
				 * \~
				 */
				[[nodiscard]] bool split(const string_view text, vector <string> & result, const failure_t & failure = nullptr) const noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод разбора текстового потока
				 *
				 * @param text     текст для разбора
				 * @param callback отзыв выдачи разобранной лексемы
				 * @param failure  отзыв извещения об отказе разбора
				 * @param expects  отзыв спроса о потребности имени в значении следующим
				 *                 доводом; передаётся разбору слов тем же ходом, каким
				 *                 передаётся набору доводов
				 * @return         результат разбора
				 *
				 * \~english
				 * @brief Method of the parsing of a text stream
				 *
				 * @param text     text for the parsing
				 * @param callback callback of the issuance of a parsed lexeme
				 * @param failure  callback of the notification of a refusal of the parsing
				 * @param expects  callback of the question whether a name needs a value by
				 *                 the next argument; passed to the parsing of words the same
				 *                 way as to a set of arguments
				 * @return         result of the parsing
				 *
				 * \~
				 */
				[[nodiscard]] bool parse(const string_view text, const callback_t & callback, const failure_t & failure = nullptr, const expects_t & expects = nullptr) const noexcept;
				/**
				 * \~russian
				 * @brief Метод разбора набора доводов запуска
				 *
				 * @param items    набор доводов запуска
				 * @param callback отзыв выдачи разобранной лексемы
				 * @param failure  отзыв извещения об отказе разбора
				 * @param expects  отзыв спроса о потребности имени в значении следующим
				 *                 доводом; оставленный пустым, оставляет прежнее правило,
				 *                 по которому значение тянет всякое имя
				 * @return         результат разбора
				 *
				 * \~english
				 * @brief Method of the parsing of a set of the arguments of the launch
				 *
				 * @param items    set of the arguments of the launch
				 * @param callback callback of the issuance of a parsed lexeme
				 * @param failure  callback of the notification of a refusal of the parsing
				 * @param expects  callback of the question whether a name needs a value by
				 *                 the next argument; left empty it keeps the old rule, by
				 *                 which any name may draw a value
				 * @return         result of the parsing
				 *
				 * \~
				 */
				[[nodiscard]] bool parse(const vector <string> & items, const callback_t & callback, const failure_t & failure = nullptr, const expects_t & expects = nullptr) const noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод извлечения настроек разбора параметров
				 *
				 * @return настройки разбора параметров
				 *
				 * \~english
				 * @brief Method of the extraction of the settings of the parsing of the parameters
				 *
				 * @return settings of the parsing of the parameters
				 *
				 * \~
				 */
				const settings_t & settings() const noexcept;
				/**
				 * \~russian
				 * @brief Метод установки настроек разбора параметров
				 *
				 * @param settings настройки разбора параметров
				 *
				 * \~english
				 * @brief Method of the setting of the settings of the parsing of the parameters
				 *
				 * @param settings settings of the parsing of the parameters
				 *
				 * \~
				 */
				void settings(const settings_t & settings) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Конструктор класса Разборщик параметров запуска и текстовых потоков
				 *
				 * \~english
				 * @brief Constructor of the class
				 *
				 * \~
				 */
				explicit Lexer() noexcept;
				/**
				 * \~russian
				 * @brief Деструктор класса Разборщик параметров запуска и текстовых потоков
				 *
				 * \~english
				 * @brief Destructor of the class
				 *
				 * \~
				 */
				~Lexer() noexcept;
		} lexer_t;
	};
};

/**
 * @file common.hpp
 * @date 2026-08-04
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
 * @brief Заголовочный файл общих типов модуля Grok —
 *        коды ошибок разбора шаблона, виды значений полей, описание поля
 *        и собранный шаблон
 *
 * \~english
 * @brief Header file of the common types of the Grok module —
 *        the parse error codes of a pattern, the kinds of the field values, the description of a field
 *        and a built pattern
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
#include <string>
#include <vector>
#include <memory>
#include <cstdint>

/**
 * Подключаем заголовочный файл модуля
 */
#include "../regex.hpp"

/**
 * Подключаем заголовочный файл проекта
 */
#include "../../codec/json/json.hpp"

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
	 * @brief Пространство имён модуля Grok
	 *
	 * \~english
	 * @brief Namespace of the Grok module
	 *
	 * \~
	 */
	namespace grok {
		/**
		 * \~russian
		 * @brief Виды значений полей шаблона Grok
		 *
		 * @details Вид задаётся третьей частью ссылки: «%{INT:code:int}». Модуль
		 *          вид запоминает, но приведением значения не занимается: захват
		 *          выдаётся текстом, а истолкование его остаётся за потребителем,
		 *          - кодеку JSON вид нужен для выбора представления значения, а
		 *          выводу в поток не нужен вовсе.
		 *
		 * \~english
		 * @brief Kinds of the field values of a Grok pattern
		 *
		 * @details The kind is set by the third part of a reference: «%{INT:code:int}». The module
		 *          remembers the kind but does not convert the value: the capture
		 *          is yielded as text, and interpreting it is left to the consumer —
		 *          the JSON codec needs the kind to choose the representation of the value, and
		 *          the output to a stream does not need it at all.
		 *
		 * \~
		 */
		enum class kind_t : uint8_t {
			TEXT     = 0x00, // Значение поля выдаётся текстом
			INTEGER  = 0x01, // Значение поля прочитано числом целым
			FLOATING = 0x02  // Значение поля прочитано числом дробным
		};
		/**
		 * \~russian
		 * @brief Коды ошибок разбора шаблона Grok
		 *
		 * \~english
		 * @brief Parse error codes of a Grok pattern
		 *
		 * \~
		 */
		enum class error_t : uint8_t {
			NONE                = 0x00, // Ошибок не обнаружено
			PATTERN_EMPTY       = 0x01, // Текст шаблона пуст
			NAME_EMPTY          = 0x02, // Название шаблона пусто
			REFERENCE_UNCLOSED  = 0x03, // Скобка ссылки на шаблон не закрыта
			REFERENCE_EMPTY     = 0x04, // Ссылка на шаблон не несёт названия
			REFERENCE_UNKNOWN   = 0x05, // Ссылка на шаблон, реестру неизвестный
			REFERENCE_CIRCULAR  = 0x06, // Круговая ссылка шаблонов
			FIELD_EMPTY         = 0x07, // Название поля в ссылке пусто
			KIND_UNKNOWN        = 0x08, // Вид значения поля модулю неизвестен
			NESTING_TOO_DEEP    = 0x09, // Превышена допустимая глубина разворота
			PATTERN_TOO_LARGE   = 0x0A, // Развёрнутый текст превышает допустимый размер
			EXPRESSION          = 0x0B, // Сборка развёрнутого выражения не выполнена
			STORAGE             = 0x0C, // Запись собранных шаблонов не восстановлена
			STORAGE_EMPTY       = 0x0D, // Набор шаблонов записи пуст
			STORAGE_MAGIC       = 0x0E, // Опознание записи собранных шаблонов не совпадает
			STORAGE_VERSION     = 0x0F, // Версия записи собранных шаблонов не поддерживается
			STORAGE_TRUNCATED   = 0x10, // Запись собранных шаблонов оборвана до завершения
			STORAGE_METHOD      = 0x11, // Обработчик метода сжатия записи не установлен
			STORAGE_PACKING     = 0x12, // Сжатие либо разбор сжатого содержимого записи не выполнены
			STORAGE_CHECKSUM    = 0x13  // Контрольная сумма содержимого записи не совпадает
		};

		/**
		 * \~russian
		 * @brief Значение кодека JSON, извлечёнными полями наполняемое
		 *
		 * @details Псевдоним заведён затем, что в этом пространстве имён
		 *          «value_t» уже занято значением поля Grok, а имя «json»
		 *          заняли бы методы вывода. Суффикс же отвечает виду имён,
		 *          во фреймворке принятому.
		 *
		 *          Вывод записи JSON собственноручный из Grok снят: кодек
		 *          ведёт и экранирование, и запись чисел родным их видом,
		 *          и настройки вида записи. Собственный вывод давал запись
		 *          неправильную на краях - ведущие нули, «3.», «.5», «nan»,
		 *          «inf» и байты, кодировке UTF-8 не отвечающие, - что
		 *          и обнаружилось разбором её этим самым кодеком.
		 *
		 * \~english
		 * @brief Value of the JSON codec filled with the extracted fields
		 *
		 * @details The alias is introduced because «value_t» in this namespace is
		 *          already taken by the value of a Grok field, while the name «json»
		 *          would be taken by the methods of the output. The suffix matches
		 *          the style of the names adopted throughout the framework.
		 *
		 *          The output of a JSON record by handwritten code was removed from
		 *          Grok: the codec handles both the escaping and the writing of
		 *          numbers in their native form, and the settings of the form of
		 *          the output. The handwritten output produced a record that was
		 *          incorrect at the edges — leading zeros, «3.», «.5», «nan», «inf»,
		 *          and bytes that do not correspond to the UTF-8 encoding — which
		 *          was discovered by parsing it with the very same codec.
		 *
		 * \~
		 */
		using json_t = codec::json::value_t;

		/**
		 * \~russian
		 * @brief Структура описания поля шаблона Grok
		 *
		 * \~english
		 * @brief Grok template field description structure
		 *
		 * \~
		 */
		typedef struct __AWH_SHARED_EXPORT__ Field {
			// Номер группы захвата развёрнутого выражения
			uint32_t number;
			// Вид значения поля
			kind_t kind;
			// Название поля
			string name;
			/**
			 * \~russian
			 * @brief Конструктор структуры описания поля шаблона Grok
			 *
			 * \~english
			 * @brief Constructor of the structure
			 *
			 * \~
			 */
			explicit Field() noexcept;
		} field_t;
		/**
		 * \~russian
		 * @brief Структура извлечённого значения поля шаблона Grok
		 *
		 * @details Значение выдаётся текстом всегда: вид его нужен потребителю
		 *          для выбора представления, а не модулю для разбора.
		 *
		 * \~english
		 * @brief Structure of the extracted Grok template field value
		 *
		 * @details The value is always yielded as text: its kind is needed by the consumer
		 *          to choose the representation rather than by the module for parsing.
		 *
		 * \~
		 */
		typedef struct __AWH_SHARED_EXPORT__ Value {
			// Вид значения поля
			kind_t kind;
			// Название поля
			string name;
			// Извлечённое значение поля
			string value;
			/**
			 * \~russian
			 * @brief Конструктор структуры извлечённого значения поля шаблона Grok
			 *
			 * \~english
			 * @brief Constructor of the structure
			 *
			 * \~
			 */
			explicit Value() noexcept;
		} value_t;
		/**
		 * \~russian
		 * @brief Структура собранного шаблона Grok
		 *
		 * @details Собранный шаблон после сборки не изменяется и разделяется
		 *          потоками исполнения без согласования доступа.
		 *
		 * \~english
		 * @brief Structure of a assembled Grok template
		 *
		 * @details A built pattern is not changed after building and is shared
		 *          by the threads of execution without coordinating the access.
		 *
		 * \~
		 */
		typedef struct __AWH_SHARED_EXPORT__ Expression {
			// Исходный текст шаблона со ссылками
			string pattern;
			// Развёрнутый текст регулярного выражения
			string expression;
			// Собранное регулярное выражение развёрнутого текста
			regexp_t::exp_t exp;
			// Набор полей шаблона в порядке объявления
			vector <field_t> fields;
			/**
			 * \~russian
			 * @brief Конструктор структуры собранного шаблона Grok
			 *
			 * \~english
			 * @brief Constructor of the structure
			 *
			 * \~
			 */
			explicit Expression() noexcept;
		} expression_t;
	};
};

/**
 * Возвращаем системные макросы потребителю библиотеки:
 * имена, подавленные в начале файла, снова принадлежат ему
 */
#include "../../sys/macro/restore.hpp"

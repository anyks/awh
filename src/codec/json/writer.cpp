/**
 * @file writer.cpp
 * @date 2026-08-14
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
 * @brief Реализация записи текста JSON — сборка исходящего текста значение за
 *        значением с потоковым изъятием собранного
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартные заголовочные файлы
 */
#include <cmath>
#include <cstdio>
#include <limits>

/**
 * Подключаем заголовочные файлы проекта
 */
#include "../../../include/sys/log.hpp"
#include "../../../include/num/lexical/lexical.hpp"

/**
 * Подключаем заголовочные файлы модуля
 */
#include "../../../include/codec/json/writer.hpp"
#include "../../../include/codec/json/encoding.hpp"

/**
 * Подключаем внутренние помощники модуля
 */
#include "internal/helpers.inc"

/**
 * Используем стандартное пространство имён
 */
using namespace std;

/**
 * @brief Безымянное пространство имён вспомогательных объявлений записи текста
 *
 */
namespace {
	/**
	 * Используем пространство имён AWH
	 */
	using namespace awh;

	/**
	 * @brief Функция записи кодовой точки отменяющей последовательностью
	 *
	 * @param code   записываемая кодовая точка
	 * @param result собираемый текст
	 *
	 */
	static void unicode(const uint32_t code, string & result) noexcept {
		// Хранилище записи кодовой точки
		char buffer[16];
		/**
		 * Если кодовая точка помещается в одно 16-битное слово
		 */
		if(code <= 0xFFFF)
			// Выполняем запись кодовой точки одной последовательностью
			result.append(buffer, static_cast <size_t> (::snprintf(buffer, sizeof(buffer), "\\u%04x", code)));
		/**
		 * Если кодовая точка записывается суррогатной парой
		 */
		else {
			// Получаем кодовую точку, уменьшенную на основание суррогатной пары
			const uint32_t value = (code - 0x10000);
			// Выполняем запись старшего суррогата пары
			result.append(buffer, static_cast <size_t> (::snprintf(buffer, sizeof(buffer), "\\u%04x", (0xD800 + (value >> 10)))));
			// Выполняем запись младшего суррогата пары
			result.append(buffer, static_cast <size_t> (::snprintf(buffer, sizeof(buffer), "\\u%04x", (0xDC00 + (value & 0x3FF)))));
		}
	}
	/**
	 * @brief Функция проверки содержимого на соответствие кодировке UTF-8
	 *
	 * @details Проверка ведётся тем же разбором, каким ведётся и запись: два отдельных
	 * разбора одной и той же строки неминуемо разошлись бы пределами
	 *
	 * @param text проверяемое содержимое
	 * @return     признак соответствия содержимого кодировке
	 *
	 */
	static bool conforms(const string & text) noexcept {
		/**
		 * Выполняем перебор всего содержимого последовательность за последовательностью
		 */
		for(size_t i = 0; i < text.size();){
			// Кодовая точка разбираемой последовательности
			uint32_t code = 0;
			// Признак годности разобранной последовательности
			bool valid = false;
			// Выполняем разбор очередной последовательности содержимого
			i += codec::json::readSequence(text, i, code, valid);
			/**
			 * Если разобранная последовательность негодна
			 */
			if(!valid)
				// Выводим признак несоответствия содержимого кодировке
				return false;
		}
		// Выводим признак соответствия содержимого кодировке
		return true;
	}
};

/**
 * @brief Конструктор структуры согласованных параметров SETTINGS (RFC 9113 §6.5.2)
 *
 */
codec::json::Writer::Settings::Settings() noexcept :
 stream(false), allowInfinityAndNan(false), indent(2),
 format(format_t::COMPACT), escape(escape_t::MINIMAL),
 malformed(malformed_t::REPLACE) {}

/**
 * @brief Метод отказа записи с сообщением о доводе его в журнал
 *
 * @param error код отказа записи
 * @return      всегда ложь, ради возврата им из места отказа
 *
 */
bool codec::json::Writer::refuse(const error_t error) noexcept {
	// Запоминаем код отказа записи
	this->_error = error;
	// Выводим отрицательный результат выполнения операции
	return false;
}
/**
 * @brief Метод записи разделителя перед очередным значением
 *
 * @details Записывает запятую, перевод строки и отступ - в объёме,
 *          заданном настройками оформления.
 *
 * @return признак допустимости записи значения в этом месте
 *
 */
bool codec::json::Writer::separate() noexcept {
	/**
	 * Если значение записывается за именем поля объекта
	 *
	 * @note Разделитель при этом уже записан самим именем поля, и записывать его
	 *       второй раз означало бы вставить запятую между именем и значением
	 *
	 */
	if(this->_keyed)
		// Выводим признак допустимости записи значения
		return true;
	/**
	 * Если запись ведётся внутри объекта
	 */
	if(!this->_nesting.empty() && (this->_nesting.back() == kind_t::OBJECT)){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("JSON writing refused: %s", __PRETTY_FUNCTION__, {}, log::flag_t::CRITICAL, codec::json::message(error_t::EXPECTED_KEY));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("JSON writing refused: %s", log::flag_t::CRITICAL, codec::json::message(error_t::EXPECTED_KEY));
		#endif
		// Объявляем отказ записи
		return this->refuse(error_t::EXPECTED_KEY);
	}
	/**
	 * Если запись ведётся вне вместилищ, а значение уже записано
	 *
	 * @note Второе значение подряд образовало бы два документа в одном тексте, а
	 *       такое допустимо лишь потоком NDJSON, отделяющим документы друг от друга
	 *
	 */
	if(this->_nesting.empty() && !this->_empty){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("JSON writing refused: %s", __PRETTY_FUNCTION__, {}, log::flag_t::CRITICAL, codec::json::message(error_t::MULTIPLE_ROOTS));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("JSON writing refused: %s", log::flag_t::CRITICAL, codec::json::message(error_t::MULTIPLE_ROOTS));
		#endif
		// Объявляем отказ записи
		return this->refuse(error_t::MULTIPLE_ROOTS);
	}
	/**
	 * Если вне вместилищ начинается второй документ, а документы ничем не разделены
	 *
	 * @note Без разделителя два документа склеились бы в одну последовательность
	 *       знаков, разбор какой распался бы на границе между ними
	 *
	 */
	if(this->_nesting.empty() && this->_started && !this->_separated){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("JSON writing refused: %s", __PRETTY_FUNCTION__, {}, log::flag_t::CRITICAL, codec::json::message(error_t::TEXT_ALREADY_ENDED));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("JSON writing refused: %s", log::flag_t::CRITICAL, codec::json::message(error_t::TEXT_ALREADY_ENDED));
		#endif
		// Объявляем отказ записи
		return this->refuse(error_t::TEXT_ALREADY_ENDED);
	}
	/**
	 * Если вместилище уже содержит значения
	 */
	if(!this->_empty)
		// Записываем знак-разделитель значений
		this->_result.push_back(',');
	/**
	 * Если текст оформляется отступами, а запись ведётся внутри вместилища
	 */
	if((this->_settings.format == format_t::PRETTY) && !this->_nesting.empty()){
		// Записываем знак перевода строки
		this->_result.push_back('\n');
		// Выполняем запись отступа по глубине вложенности
		this->_result.append((this->_settings.indent > 0 ? (this->_nesting.size() * this->_settings.indent) : this->_nesting.size()), (this->_settings.indent > 0 ? ' ' : '\t'));
	}
	// Выводим признак допустимости записи значения
	return true;
}
/**
 * @brief Метод записи строки с экранированием
 *
 * @details Знаки, отмены не требующие, переносятся в текст отрезками целиком, а не знак
 *          за знаком: строка, из таких знаков и состоящая, переносится одним копированием. В
 *          отрезок входят и правильные последовательности UTF-8, коль скоро запись кодовыми
 *          значениями не затребована, - разбор их при том ведётся всё равно, ибо байты,
 *          кодировке не отвечающие, обязаны быть опознаны при любом правиле экранирования.
 *
 * @param text записываемая строка
 *
 */
void codec::json::Writer::quoted(const string & text) noexcept {
	// Записываем открывающую кавычку
	this->_result.push_back('"');
	/**
	 * Выполняем перебор всех байтов записываемой строки
	 */
	for(size_t i = 0; i < text.size();){
		// Положение конца отрезка знаков, записи как есть подлежащих
		size_t offset = i;
		// Кодовая точка разбираемой последовательности
		uint32_t code = 0;
		// Длина разобранной последовательности
		size_t length = 0;
		// Признак годности разобранной последовательности
		bool valid = false;
		/**
		 * Выполняем поиск конца отрезка знаков, записи как есть подлежащих
		 */
		while(offset < text.size()){
			// Получаем очередной байт записываемой строки
			const uint8_t next = static_cast <uint8_t> (text[offset]);
			/**
			 * Если знак лежит вне US-ASCII
			 */
			if(next > 0x7F){
				/**
				 * Если запись затребована кодовыми значениями
				 */
				if(this->_settings.escape == escape_t::ASCII)
					// Прекращаем поиск конца отрезка
					break;
				// Выполняем разбор последовательности UTF-8
				length = codec::json::readSequence(text, offset, code, valid);
				/**
				 * Если разобранная последовательность негодна
				 */
				if(!valid)
					// Прекращаем поиск конца отрезка
					break;
				// Выполняем переход к следующей последовательности отрезка
				offset += length;
				// Выполняем переход к следующему знаку отрезка
				continue;
			}
			/**
			 * Если знак отмены требует
			 *
			 * @note Косая черта отмены требует лишь тогда, когда отмена её затребована
			 *       настройками: стандарт её отменять не велит
			 *
			 */
			if((next < 0x20) || (next == '"') || (next == '\\') ||
			   ((next == '/') && (this->_settings.escape != escape_t::MINIMAL)))
				// Прекращаем поиск конца отрезка
				break;
			// Выполняем переход к следующему знаку отрезка
			offset++;
		}
		/**
		 * Если отрезок знаков, записи как есть подлежащих, разыскан
		 */
		if(offset > i){
			// Выполняем перенос отрезка знаков в текст документа
			this->_result.append(text.data() + i, (offset - i));
			// Выполняем переход к концу отрезка знаков
			i = offset;
			/**
			 * Если строка исчерпана
			 */
			if(i >= text.size())
				// Прекращаем перебор байтов записываемой строки
				break;
		}
		// Получаем очередной байт записываемой строки
		const uint8_t letter = static_cast <uint8_t> (text[i]);
		/**
		 * Определяем очередной байт записываемой строки
		 */
		switch(letter){
			// Если байт является кавычкой
			case '"':
				// Записываем отменённую кавычку
				this->_result.append("\\\"");
			break;
			// Если байт является знаком отмены
			case '\\':
				// Записываем отменённый знак отмены
				this->_result.append("\\\\");
			break;
			// Если байт является знаком возврата на шаг
			case '\b':
				// Записываем знак возврата на шаг сокращённой записью
				this->_result.append("\\b");
			break;
			// Если байт является знаком перевода страницы
			case '\f':
				// Записываем знак перевода страницы сокращённой записью
				this->_result.append("\\f");
			break;
			// Если байт является знаком перевода строки
			case '\n':
				// Записываем знак перевода строки сокращённой записью
				this->_result.append("\\n");
			break;
			// Если байт является знаком возврата каретки
			case '\r':
				// Записываем знак возврата каретки сокращённой записью
				this->_result.append("\\r");
			break;
			// Если байт является знаком табуляции
			case '\t':
				// Записываем знак табуляции сокращённой записью
				this->_result.append("\\t");
			break;
			/**
			 * Если байт сокращённой записи не имеет
			 */
			default: {
				/**
				 * Если байт является управляющим знаком
				 *
				 * @note Стандарт запрещает такие знаки внутри строки без отмены, и
				 *       сокращённой записи у оставшихся из них нет
				 *
				 */
				if(letter < 0x20)
					// Выполняем запись управляющего знака кодовым значением
					::unicode(static_cast <uint32_t> (letter), this->_result);
				/**
				 * Если байт является косой чертой, а экранирование её затребовано
				 */
				else if((letter == '/') && (this->_settings.escape != escape_t::MINIMAL))
					// Записываем отменённую косую черту
					this->_result.append("\\/");
				/**
				 * Если байт лежит вне US-ASCII
				 *
				 * @note Отрезок оборвался на нём по одной из двух причин: либо запись
				 *       затребована кодовыми значениями, либо последовательность негодна
				 *
				 */
				else if(letter > 0x7F) {
					/**
					 * Если последовательность ещё не разобрана поиском конца отрезка
					 */
					if(this->_settings.escape == escape_t::ASCII)
						// Выполняем разбор последовательности UTF-8
						length = codec::json::readSequence(text, i, code, valid);
					/**
					 * Если разобранная последовательность негодна, а пропуск её не затребован
					 */
					if(!valid && (this->_settings.malformed != malformed_t::PASS)){
						/**
						 * Если запись затребована кодовыми значениями
						 */
						if(this->_settings.escape == escape_t::ASCII)
							// Выполняем запись знака замены отменяющей последовательностью
							::unicode(code, this->_result);
						// Выполняем запись знака замены последовательностью UTF-8
						else this->_result.append("\xEF\xBF\xBD");
						// Выполняем переход к следующей последовательности записываемой строки
						i += length;
						// Выполняем переход к следующему байту записываемой строки
						continue;
					}
					/**
					 * Если запись затребована кодовыми значениями, а последовательность годна
					 */
					if(valid && (this->_settings.escape == escape_t::ASCII))
						// Выполняем запись кодовой точки отменяющей последовательностью
						::unicode(code, this->_result);
					/**
					 * Выполняем запись последовательности знаками, как они поданы
					 *
					 * @note Пропуск негодной последовательности пишет её байт за байтом:
					 *       кодовой точки у неё нет вовсе, и записать её значением нельзя
					 *
					 */
					else this->_result.append(text.data() + i, (valid ? length : 1));
					// Выполняем переход к следующей последовательности записываемой строки
					i += (valid ? length : 1);
					// Выполняем переход к следующему байту записываемой строки
					continue;
				/**
				 * Записываем байт записываемой строки как есть
				 *
				 * @note Ветвь эта НЕДОСТИЖИМА и оттого не покрыта: сюда попадает байт,
				 *       помеченный просмотром отрезка, но обхождения не потребовавший, - а
				 *       просмотр помечает ровно те байты, какие разбор ниже и разбирает:
				 *       управляющие, кавычку, знак отмены, косую черту при её отмене и
				 *       всякий байт вне US-ASCII. Байты же от `20` до `7F`, обхождения не
				 *       требующие, переносятся отрезком целиком и до разбора не доходят
				 *
				 * @warning Снимать ветвь нельзя: она держит просмотр и разбор в согласии, и
				 *          разойдись они - помеченный байт пропал бы из записи молча
				 *
				 * @note Довод проверен ЧТЕНИЕМ обоих условий 08.09.2026, и проверен сличением
				 *       их ПОКРЫТИЯ, а не тождества: просмотр рвёт отрезок на байте ниже `20`,
				 *       на кавычке, на знаке отмены, на косой черте при escape свыше
				 *       `MINIMAL` и на байте свыше `7F` - при записи знаками US-ASCII либо
				 *       при негодной последовательности; разбор же ниже разбирает ровно эти
				 *       пять случаев, и шестого у него нет. Байт `7F` отрезка не рвёт и до
				 *       разбора не доходит - граница у обоих одна
				 *
				 * @warning Условия эти РАЗНЫЕ по записи, и оттого сличать их надо покрытием,
				 *          а не глазом: тождество записей проверяется дёшево, а согласие
				 *          двух разных условий - лишь разбором всех случаев поимённо
				 *
				 */
				} else this->_result.push_back(static_cast <char> (letter));
			}
		}
		// Выполняем переход к следующему байту записываемой строки
		i++;
	}
	// Записываем закрывающую кавычку
	this->_result.push_back('"');
}
/**
 * @brief Метод сброса записи в исходное состояние
 *
 * @details Сброс возвращает сборщик к пустому тексту, а выделенную память удерживает.
 *
 */
void codec::json::Writer::reset() noexcept {
	// Выполняем сброс количества изъятых из сборщика байтов
	this->_taken = 0;
	// Снимаем признак наличия значений у вместилища
	this->_empty = true;
	// Снимаем признак записи имени поля объекта
	this->_keyed = false;
	// Снимаем признак наличия записанных документов
	this->_started = false;
	// Снимаем признак разделённости записанных документов
	this->_separated = false;
	// Выполняем очистку собранного текста
	this->_result.clear();
	// Выполняем очистку стека видов открытых вместилищ
	this->_nesting.clear();
	// Выполняем сброс кода отказа записи
	this->_error = error_t::NONE;
}
/**
 * @brief Метод открытия объекта
 *
 * @return признак успешности записи
 *
 */
bool codec::json::Writer::object() noexcept {
	// Выполняем сброс кода отказа записи
	this->_error = error_t::NONE;
	/**
	 * Если глубина вложенности превышает допустимую
	 */
	if(this->_nesting.size() >= MAX_DEPTH){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("JSON writing refused: %s", __PRETTY_FUNCTION__, {}, log::flag_t::CRITICAL, codec::json::message(error_t::DEPTH_EXCEEDED));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("JSON writing refused: %s", log::flag_t::CRITICAL, codec::json::message(error_t::DEPTH_EXCEEDED));
		#endif
		// Объявляем отказ записи
		return this->refuse(error_t::DEPTH_EXCEEDED);
	}
	/**
	 * Если запись значения в этом месте недопустима
	 */
	if(!this->separate())
		// Выводим признак неуспешности записи
		return false;
	// Записываем знак открытия объекта
	this->_result.push_back('{');
	// Добавляем вид открытого вместилища в стек
	this->_nesting.push_back(kind_t::OBJECT);
	// Устанавливаем признак отсутствия значений у открытого вместилища
	this->_empty = true;
	// Снимаем признак записи имени поля объекта
	this->_keyed = false;
	// Выводим признак успешности записи
	return true;
}
/**
 * @brief Метод открытия массива
 *
 * @return признак успешности записи
 *
 */
bool codec::json::Writer::array() noexcept {
	// Выполняем сброс кода отказа записи
	this->_error = error_t::NONE;
	/**
	 * Если глубина вложенности превышает допустимую
	 */
	if(this->_nesting.size() >= MAX_DEPTH){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("JSON writing refused: %s", __PRETTY_FUNCTION__, {}, log::flag_t::CRITICAL, codec::json::message(error_t::DEPTH_EXCEEDED));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("JSON writing refused: %s", log::flag_t::CRITICAL, codec::json::message(error_t::DEPTH_EXCEEDED));
		#endif
		// Объявляем отказ записи
		return this->refuse(error_t::DEPTH_EXCEEDED);
	}
	/**
	 * Если запись значения в этом месте недопустима
	 */
	if(!this->separate())
		// Выводим признак неуспешности записи
		return false;
	// Записываем знак открытия массива
	this->_result.push_back('[');
	// Добавляем вид открытого вместилища в стек
	this->_nesting.push_back(kind_t::ARRAY);
	// Устанавливаем признак отсутствия значений у открытого вместилища
	this->_empty = true;
	// Снимаем признак записи имени поля объекта
	this->_keyed = false;
	// Выводим признак успешности записи
	return true;
}
/**
 * @brief Метод закрытия открытого вместилища
 *
 * @return признак успешности записи
 *
 */
bool codec::json::Writer::close() noexcept {
	// Выполняем сброс кода отказа записи
	this->_error = error_t::NONE;
	/**
	 * Если открытых вместилищ нет вовсе
	 */
	if(this->_nesting.empty()){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("JSON writing refused: %s", __PRETTY_FUNCTION__, {}, log::flag_t::CRITICAL, codec::json::message(error_t::NO_CONTAINER_OPEN));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("JSON writing refused: %s", log::flag_t::CRITICAL, codec::json::message(error_t::NO_CONTAINER_OPEN));
		#endif
		// Объявляем отказ записи
		return this->refuse(error_t::NO_CONTAINER_OPEN);
	}
	/**
	 * Если имя поля объекта записано, а значение его - ещё нет
	 *
	 * @note Отказ этот - `EXPECTED_VALUE`, а не `DUPLICATE_KEY`: повторено здесь ничего
	 *       не было, объект закрывается с именем, значения так и не получившим. Код
	 *       `DUPLICATE_KEY` договором отведён повторённому ИМЕНИ поля, и разбор
	 *       выставляет его именно в этом смысле: один код на два разных случая лишил бы
	 *       звучащего возможности отличить порчу данных от своей же ошибки обращения
	 *
	 */
	if(this->_keyed){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("JSON writing refused: %s", __PRETTY_FUNCTION__, {}, log::flag_t::CRITICAL, codec::json::message(error_t::EXPECTED_VALUE));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("JSON writing refused: %s", log::flag_t::CRITICAL, codec::json::message(error_t::EXPECTED_VALUE));
		#endif
		// Объявляем отказ записи
		return this->refuse(error_t::EXPECTED_VALUE);
	}
	// Получаем вид закрываемого вместилища
	const kind_t kind = this->_nesting.back();
	// Удаляем вид закрываемого вместилища из стека
	this->_nesting.pop_back();
	/**
	 * Если текст оформляется отступами, а вместилище получило значения
	 *
	 * @note Пустое вместилище закрывается вплотную: перевод строки внутри него
	 *       ничего не разделяет, а место занимает
	 *
	 */
	if((this->_settings.format == format_t::PRETTY) && !this->_empty){
		// Записываем знак перевода строки
		this->_result.push_back('\n');
		// Выполняем запись отступа по глубине вложенности
		this->_result.append((this->_settings.indent > 0 ? (this->_nesting.size() * this->_settings.indent) : this->_nesting.size()), (this->_settings.indent > 0 ? ' ' : '\t'));
	}
	// Записываем знак закрытия вместилища
	this->_result.push_back(kind == kind_t::OBJECT ? '}' : ']');
	// Устанавливаем признак наличия значений у вместилища
	this->_empty = false;
	// Снимаем признак записи имени поля объекта
	this->_keyed = false;
	// Выводим признак успешности записи
	return true;
}
/**
 * @brief Метод записи имени поля объекта
 *
 * @param name записываемое имя поля объекта
 * @return     признак успешности записи
 *
 */
bool codec::json::Writer::key(const string & name) noexcept {
	// Выполняем сброс кода отказа записи
	this->_error = error_t::NONE;
	/**
	 * Если входная строка является собственным выходным буфером
	 *
	 * @note Снимок нужен до записи разделителя: иначе вход меняется во время чтения.
	 *
	 */
	if(&name == &this->_result)
		// Повторяем операцию с независимой копией входной строки
		return this->key(string(name));
	/**
	 * Если ни одно вместилище не открыто
	 *
	 * @note Три довода отказа разведены порознь нарочно: прежде они схлопывались в один
	 *       код, и потребитель, получивший его, не мог отличить записи имени вне
	 *       вместилища от записи внутри массива и от повторной записи имени. Кодек CSV
	 *       чинен в своё время от того же изъяна - причина обязана следовать за бедою,
	 *       а не за местом сличения
	 *
	 */
	if(this->_nesting.empty()){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("JSON writing refused: %s", __PRETTY_FUNCTION__, {name}, log::flag_t::CRITICAL, codec::json::message(error_t::NO_CONTAINER_OPEN));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("JSON writing refused: %s", log::flag_t::CRITICAL, codec::json::message(error_t::NO_CONTAINER_OPEN));
		#endif
		// Объявляем отказ записи
		return this->refuse(error_t::NO_CONTAINER_OPEN);
	}
	/**
	 * Если запись ведётся не внутри объекта
	 */
	if(this->_nesting.back() != kind_t::OBJECT){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("JSON writing refused: %s", __PRETTY_FUNCTION__, {name}, log::flag_t::CRITICAL, codec::json::message(error_t::KEY_OUTSIDE_OBJECT));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("JSON writing refused: %s", log::flag_t::CRITICAL, codec::json::message(error_t::KEY_OUTSIDE_OBJECT));
		#endif
		// Объявляем отказ записи
		return this->refuse(error_t::KEY_OUTSIDE_OBJECT);
	}
	/**
	 * Если имя поля объекта уже записано
	 *
	 * @note Отказ этот - `EXPECTED_VALUE` по тому же доводу, что и у закрытия объекта:
	 *       имена эти могут быть и вовсе разными, а недостаёт здесь значения
	 *
	 */
	if(this->_keyed){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("JSON writing refused: %s", __PRETTY_FUNCTION__, {name}, log::flag_t::CRITICAL, codec::json::message(error_t::EXPECTED_VALUE));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("JSON writing refused: %s", log::flag_t::CRITICAL, codec::json::message(error_t::EXPECTED_VALUE));
		#endif
		// Объявляем отказ записи
		return this->refuse(error_t::EXPECTED_VALUE);
	}
	/**
	 * Если отказ на негодную кодировку затребован, а имя поля ей не отвечает
	 *
	 * @note Имя поля проверяется наравне со значением: оно ложится в текст той же
	 *       записью с экранированием и негодный байт в нём портит текст ровно так же
	 *
	 */
	if((this->_settings.malformed == malformed_t::REFUSE) && !::conforms(name)){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("JSON writing refused: %s", __PRETTY_FUNCTION__, {name}, log::flag_t::CRITICAL, codec::json::message(error_t::INVALID_ENCODING));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("JSON writing refused: %s", log::flag_t::CRITICAL, codec::json::message(error_t::INVALID_ENCODING));
		#endif
		// Объявляем отказ записи
		return this->refuse(error_t::INVALID_ENCODING);
	}
	/**
	 * Если объект уже содержит поля
	 */
	if(!this->_empty)
		// Записываем знак-разделитель полей объекта
		this->_result.push_back(',');
	/**
	 * Если текст оформляется отступами
	 */
	if(this->_settings.format == format_t::PRETTY){
		// Записываем знак перевода строки
		this->_result.push_back('\n');
		// Выполняем запись отступа по глубине вложенности
		this->_result.append((this->_settings.indent > 0 ? (this->_nesting.size() * this->_settings.indent) : this->_nesting.size()), (this->_settings.indent > 0 ? ' ' : '\t'));
	}
	// Выполняем запись имени поля объекта с экранированием
	this->quoted(name);
	// Записываем знак-разделитель имени поля и значения
	this->_result.push_back(':');
	/**
	 * Если текст оформляется отступами
	 */
	if(this->_settings.format == format_t::PRETTY)
		// Записываем знак пробела для отделения значения от имени поля
		this->_result.push_back(' ');
	// Устанавливаем признак записи имени поля объекта
	this->_keyed = true;
	// Выводим признак успешности записи
	return true;
}
/**
 * @brief Метод записи пустого значения
 *
 * @return признак успешности записи
 *
 */
bool codec::json::Writer::null() noexcept {
	// Выполняем сброс кода отказа записи
	this->_error = error_t::NONE;
	/**
	 * Если запись значения в этом месте недопустима
	 */
	if(!this->separate())
		// Выводим признак неуспешности записи
		return false;
	// Устанавливаем признак наличия значений у вместилища
	this->_empty = false;
	// Снимаем признак записи имени поля объекта
	this->_keyed = false;
	// Записываем пустое значение
	this->_result.append("null");
	// Выводим признак успешности записи
	return true;
}
/**
 * @brief Метод записи логического значения
 *
 * @param value записываемое логическое значение
 * @return      признак успешности записи
 *
 */
bool codec::json::Writer::value(const bool value) noexcept {
	// Выполняем сброс кода отказа записи
	this->_error = error_t::NONE;
	/**
	 * Если запись значения в этом месте недопустима
	 */
	if(!this->separate())
		// Выводим признак неуспешности записи
		return false;
	// Устанавливаем признак наличия значений у вместилища
	this->_empty = false;
	// Снимаем признак записи имени поля объекта
	this->_keyed = false;
	// Записываем логическое значение
	this->_result.append(value ? "true" : "false");
	// Выводим признак успешности записи
	return true;
}
/**
 * @brief Метод записи строкового значения, поданного строкой языка Си
 *
 * @param value записываемое строковое значение, ноль - пустое значение
 * @return      признак успешности записи
 *
 */
bool codec::json::Writer::value(const char * value) noexcept {
	// Выполняем сброс кода отказа записи
	this->_error = error_t::NONE;
	/**
	 * Если строковое значение не передано
	 *
	 * @note Пустое указание записывается пустым значением, а не пустой строкой: строки
	 *       в языке Си пустого указания не имеют, и означает оно отсутствие значения
	 *
	 */
	if(value == nullptr)
		// Выполняем запись пустого значения
		return this->null();
	// Выполняем запись строкового значения
	return this->value(string(value));
}
/**
 * @brief Метод записи строкового значения
 *
 * @param value записываемое строковое значение
 * @return      признак успешности записи
 *
 */
bool codec::json::Writer::value(const string & value) noexcept {
	// Выполняем сброс кода отказа записи
	this->_error = error_t::NONE;
	/**
	 * Если входная строка является собственным выходным буфером
	 *
	 * @note Снимок нужен до записи разделителя: иначе вход меняется во время чтения.
	 *
	 */
	if(&value == &this->_result)
		// Повторяем операцию с независимой копией входной строки
		return this->value(string(value));
	/**
	 * Если отказ на негодную кодировку затребован, а содержимое ей не отвечает
	 *
	 * @note Проверка идёт прежде всякой записи намеренно: отказ посреди записи оставил
	 *       бы в тексте имя поля без значения его, а это хуже негодного байта
	 *
	 */
	if((this->_settings.malformed == malformed_t::REFUSE) && !::conforms(value)){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("JSON writing refused: %s", __PRETTY_FUNCTION__, {value}, log::flag_t::CRITICAL, codec::json::message(error_t::INVALID_ENCODING));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("JSON writing refused: %s", log::flag_t::CRITICAL, codec::json::message(error_t::INVALID_ENCODING));
		#endif
		// Объявляем отказ записи
		return this->refuse(error_t::INVALID_ENCODING);
	}
	/**
	 * Если запись значения в этом месте недопустима
	 */
	if(!this->separate())
		// Выводим признак неуспешности записи
		return false;
	// Устанавливаем признак наличия значений у вместилища
	this->_empty = false;
	// Снимаем признак записи имени поля объекта
	this->_keyed = false;
	// Выполняем запись строкового значения с экранированием
	this->quoted(value);
	// Выводим признак успешности записи
	return true;
}
/**
 * @brief Шаблон метода записи целого числа
 *
 * @tparam T вид записываемого целого числа
 *
 */
template <typename T, typename>
/**
 * @brief Метод записи целого числа
 *
 * @param value записываемое целое число
 * @return      признак успешности записи
 *
 */
bool codec::json::Writer::value(const T number) noexcept {
	// Выполняем сброс кода отказа записи
	this->_error = error_t::NONE;
	/**
	 * Выполняем запись числа видом, знаковости его отвечающим
	 *
	 * @note Ветвь решается на СБОРКЕ, а не в работе: `is_signed` есть постоянная
	 *       времени сборки, и лишней ветви в порождённом коде не остаётся
	 *
	 */
	if(std::is_signed <T>::value)
		// Выполняем запись целого числа со знаком
		return this->value(static_cast <int64_t> (number));
	// Выполняем запись целого числа без знака
	return this->value(static_cast <uint64_t> (number));
}
/**
 * Порождение ведётся видами ЯЗЫКА, а не разрядными обозначениями
 *
 * @details Порождение видом `char` заведено 08.09.2026 по находке на стендах Sun.
 *
 * @warning Обозначения `int8_t`…`uint64_t` суть ПСЕВДОНИМЫ: у macOS ARM64 `uint64_t`
 *          есть `unsigned long long`, а `size_t` — `unsigned long`, и перечень
 *          разрядный оставлял бы `size_t` без порождения. Виды языка между собою не
 *          совпадают никогда и одинаковы на всякой системе
 *
 * @note `bool` и `char` не порождаются намеренно: у `bool` есть свой приём точным
 *       видом, а `char` записал бы знак числом молча
 *
 * @warning Вид `char` НЕ СОВПАДАЕТ ни с `signed char`, ни с `unsigned char` - это третий,
 *          самостоятельный вид языка. Обыкновенно `int8_t` есть псевдоним `signed char`, и
 *          порождение без `char` беды не давало; у Solaris же и OpenIndiana `int8_t` есть
 *          `char`, и всякий звучащий, подающий `int8_t`, не связывался вовсе
 *
 * @note Замерено на стенде: `is_same <int8_t, char>` истинно, `is_same <int8_t, signed char>`
 *       ложно. Отказ связывания: `Writer::value <char>` не найден
 *
 * @note Правило отсюда общее: порождать надлежит ВИДАМИ ЯЗЫКА и всеми четырнадцатью, а не
 *       разрядными псевдонимами и не тринадцатью - какому виду отвечает псевдоним, решает
 *       система, и решает по-разному
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ bool codec::json::Writer::value <char, void> (const char) noexcept;
template __AWH_SHARED_TEMPLATE_EXPORT__ bool codec::json::Writer::value <signed char, void> (const signed char) noexcept;
template __AWH_SHARED_TEMPLATE_EXPORT__ bool codec::json::Writer::value <unsigned char, void> (const unsigned char) noexcept;
template __AWH_SHARED_TEMPLATE_EXPORT__ bool codec::json::Writer::value <short, void> (const short) noexcept;
template __AWH_SHARED_TEMPLATE_EXPORT__ bool codec::json::Writer::value <unsigned short, void> (const unsigned short) noexcept;
template __AWH_SHARED_TEMPLATE_EXPORT__ bool codec::json::Writer::value <int, void> (const int) noexcept;
template __AWH_SHARED_TEMPLATE_EXPORT__ bool codec::json::Writer::value <unsigned int, void> (const unsigned int) noexcept;
template __AWH_SHARED_TEMPLATE_EXPORT__ bool codec::json::Writer::value <long, void> (const long) noexcept;
template __AWH_SHARED_TEMPLATE_EXPORT__ bool codec::json::Writer::value <unsigned long, void> (const unsigned long) noexcept;
template __AWH_SHARED_TEMPLATE_EXPORT__ bool codec::json::Writer::value <long long, void> (const long long) noexcept;
template __AWH_SHARED_TEMPLATE_EXPORT__ bool codec::json::Writer::value <unsigned long long, void> (const unsigned long long) noexcept;
/**
 * @brief Метод записи целого числа
 *
 * @param value записываемое целое число
 * @return      признак успешности записи
 *
 */
bool codec::json::Writer::value(const int64_t value) noexcept {
	// Выполняем сброс кода отказа записи
	this->_error = error_t::NONE;
	// Хранилище записи целого числа
	char buffer[32];
	// Выполняем запись целого числа
	const lexical::output_t <char> & output = lexical::toChars(buffer, buffer + sizeof(buffer), value);
	/**
	 * Если запись целого числа выполнить не удалось
	 *
	 * @note Заслон этот НЕДОСТИЖИМ и оттого не покрыт: хранилище записи отведено на
	 *       32 байта, а запись числа любого из видов, здесь записываемых, длиннее
	 *       того быть не может. Молчание карты покрытия означает здесь
	 *       недостижимость, а не непроверенность
	 *
	 * @warning Снимать заслон нельзя: он оберегает от переноса неполной записи числа,
	 *          и уменьшение хранилища сделало бы его достижимым
	 *
	 */
	if(!static_cast <bool> (output))
		// Выводим признак неуспешности записи
		return false;
	// Выполняем перенос собранной записи числа в текст документа
	return this->produced(buffer, static_cast <size_t> (output.ptr - buffer));
}
/**
 * @brief Метод записи беззнакового целого числа
 *
 * @param value записываемое беззнаковое целое число
 * @return      признак успешности записи
 *
 */
bool codec::json::Writer::value(const uint64_t value) noexcept {
	// Выполняем сброс кода отказа записи
	this->_error = error_t::NONE;
	// Хранилище записи беззнакового целого числа
	char buffer[32];
	// Выполняем запись беззнакового целого числа
	const lexical::output_t <char> & output = lexical::toChars(buffer, buffer + sizeof(buffer), value);
	/**
	 * Если запись целого числа выполнить не удалось
	 *
	 * @note Заслон этот НЕДОСТИЖИМ и оттого не покрыт: хранилище записи отведено на
	 *       32 байта, а запись числа любого из видов, здесь записываемых, длиннее
	 *       того быть не может. Молчание карты покрытия означает здесь
	 *       недостижимость, а не непроверенность
	 *
	 * @warning Снимать заслон нельзя: он оберегает от переноса неполной записи числа,
	 *          и уменьшение хранилища сделало бы его достижимым
	 *
	 */
	if(!static_cast <bool> (output))
		// Выводим признак неуспешности записи
		return false;
	// Выполняем перенос собранной записи числа в текст документа
	return this->produced(buffer, static_cast <size_t> (output.ptr - buffer));
}
/**
 * @brief Метод записи числа с плавающей запятой
 *
 * @details Записывается кратчайшей записью, читающейся обратно тем же числом.
 *          Количество значащих цифр вычисляется модулем разбора чисел сразу, без подбора
 *          точности с обратным чтением проб: запись «0.1» выходит как «0.1», а не как
 *          «0.10000000000000001», какую дала бы запись наибольшей точностью.
 *
 * @note Число записывается по правилам местности «C» и от установленной в
 *       приложении местности не зависит: разделитель дробной части местности сделал бы
 *       текст неразбираемым
 *
 * @param value записываемое число с плавающей запятой
 * @return      признак успешности записи
 *
 */
bool codec::json::Writer::value(const double value) noexcept {
	// Выполняем сброс кода отказа записи
	this->_error = error_t::NONE;
	/**
	 * Если число обычным числом не является
	 *
	 * @note Стандарт таких чисел не знает вовсе, и записываются они лишь при
	 *       явном на то дозволении настроек
	 *
	 */
	if(::isnan(value) || ::isinf(value)){
		/**
		 * Если запись таких чисел настройками не дозволена
		 */
		if(!this->_settings.allowInfinityAndNan){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("JSON writing refused: %s", __PRETTY_FUNCTION__, {value}, log::flag_t::CRITICAL, codec::json::message(error_t::UNWRITABLE_VALUE));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("JSON writing refused: %s", log::flag_t::CRITICAL, codec::json::message(error_t::UNWRITABLE_VALUE));
			#endif
			// Объявляем отказ записи
			return this->refuse(error_t::UNWRITABLE_VALUE);
		}
		/**
		 * Если запись значения в этом месте недопустима
		 */
		if(!this->separate())
			// Выводим признак неуспешности записи
			return false;
		// Устанавливаем признак наличия значений у вместилища
		this->_empty = false;
		// Снимаем признак записи имени поля объекта
		this->_keyed = false;
		// Записываем число словами
		this->_result.append(::isnan(value) ? "NaN" : (value > 0. ? "Infinity" : "-Infinity"));
		// Выводим признак успешности записи
		return true;
	}
	// Хранилище записи числа с плавающей запятой
	char buffer[lexical::maxRecordLength <double> ()];
	/**
	 * Выполняем запись числа кратчайшим обратимым представлением
	 *
	 * @details Подбор точности с обратным чтением каждой пробы более не нужен:
	 *          модуль разбора чисел вычисляет количество значащих цифр сразу, отчего запись
	 *          числа обходится одним проходом вместо семнадцати записей и семнадцати разборов.
	 *
	 */
	lexical::output_t <char> output = lexical::toChars(buffer, buffer + sizeof(buffer), value);
	/**
	 * Если запись числа с плавающей запятой выполнить не удалось
	 *
	 * @note Заслон этот НЕДОСТИЖИМ и оттого не покрыт: хранилище записи отведено на
	 *       32 байта, а запись числа любого из видов, здесь записываемых, длиннее
	 *       того быть не может. Молчание карты покрытия означает здесь
	 *       недостижимость, а не непроверенность
	 *
	 * @warning Снимать заслон нельзя: он оберегает от переноса неполной записи числа,
	 *          и уменьшение хранилища сделало бы его достижимым
	 *
	 */
	if(!static_cast <bool> (output))
		// Выводим признак неуспешности записи
		return false;
	// Определяем длину записи числа с плавающей запятой
	int32_t length = static_cast <int32_t> (output.ptr - buffer);
	/**
	 * Выполняем поиск буквы порядка в записи числа
	 *
	 * @details Выбор вида записи идёт по её длине и на числе 100 даёт «1e+02»:
	 *          запись эта короче записи целым. Целому же числу приличествует запись целым -
	 *          и когда она короче записи с порядком, как «100», и когда длиннее, как
	 *          «1000000» против «1e+06»: запись целого порядком отвечает стандарту, но
	 *          обманывает ожидание читающего и ломает тех, кто разбирает целые числа по виду записи.
	 *
	 * @note Проверка эта дешева и делается лишь при наличии буквы порядка: у записей
	 *       без неё вида «-3.5» выбор вида кратчайшую и даёт
	 *
	 */
	const char * power = static_cast <const char *> (::memchr(buffer, 'e', static_cast <size_t> (length)));
	/**
	 * Если запись числа содержит букву порядка
	 */
	if(power != nullptr){
		// Знак значения порядка записи числа
		int32_t sign = 1;
		// Место чтения значения порядка записи числа
		const char * position = (power + 1);
		// Конец записи числа с плавающей запятой
		const char * const finish = (buffer + length);
		/**
		 * Если запись порядка начинается со знака
		 */
		if((position < finish) && ((position[0] == '-') || (position[0] == '+'))){
			// Запоминаем знак значения порядка
			sign = ((position[0] == '-') ? -1 : 1);
			// Выполняем переход к первой цифре порядка
			position++;
		}
		// Признак того, что цифры порядка прочитаны
		bool digits = false;
		// Значение порядка записи числа
		int32_t exponent = 0;
		/**
		 * Выполняем чтение цифр порядка В ГРАНИЦАХ записи числа
		 *
		 * @details Прежде порядок снимался работою «atoi», а та границы не знает и идёт,
		 *          пока встречает цифры. Запись же нулём НЕ ЗАВЕРШАЕТСЯ, и буфер - местный массив,
		 *          ничем не заполненный: чтение уходило за запись, в неопределённую память кадра.
		 *          Замер 01.09.2026 с кадром, заполненным цифрою «7»: запись «1e+06» длиною пять
		 *          октетов давала порядок −1 вместо 6 - «atoi» читал «+0677777…» и переполнялся.
		 *          Сторож «exponent >= 0» такого порядка не пропускал, перезапись в развёрнутый вид
		 *          не звалась вовсе, и наружу шло «1e+06» вместо «1000000.0».
		 *
		 * @note Чтение за концом шло ВНУТРИ границ массива, и слежение за обращениями к
		 *       памяти к нему слепо по устройству: ловится оно слежением за
		 *       НЕОПРЕДЕЛЁННЫМИ значениями либо истолкователем
		 *
		 * @warning Накопление ограничено сверху намеренно: порядок двойной точности
		 *          трёхзначен, и цифры сверх того означают мусор, а не число - продолжать
		 *          счёт по ним значило бы переполнить разрядность повторно
		 *
		 */
		while((position < finish) && (position[0] >= '0') && (position[0] <= '9') && (exponent <= 1000)){
			// Выполняем накопление значения порядка записи числа
			exponent = ((exponent * 10) + (position[0] - '0'));
			// Запоминаем признак прочтения цифр порядка
			digits = true;
			// Выполняем переход к следующей цифре порядка
			position++;
		}
		// Выполняем применение знака к значению порядка
		exponent *= sign;
		/**
		 * Если запись числа без порядка значащих цифр не выдумает
		 *
		 * @note Предел взят по числу значащих цифр вида с плавающей запятой: за ним
		 *       запись без порядка состояла бы из значащих цифр вперемешку с нулями,
		 *       каких в самом числе нет, и вводила бы читающего в заблуждение о точности
		 *
		 */
		if(digits && (exponent >= 0) && (exponent < static_cast <int32_t> (numeric_limits <double>::max_digits10))){
			// Выполняем запись числа без порядка
			output = lexical::toChars(buffer, buffer + sizeof(buffer), value, lexical::format_t::FIXED);
			/**
			 * Если запись числа без порядка выполнена
			 *
			 * @warning Отказ здесь МОЛЧАЛИВ и вида записи не сохраняет: при неудаче
			 *          перезаписи в тексте остаётся запись С ПОРЯДКОМ, то есть «1e+06»
			 *          вместо «1000000.0», - число то же, а вид иной. Замер 01.09.2026 на
			 *          рабочей машине: перезапись удаётся у ВСЕХ порядков от нулевого до
			 *          шестнадцатого, буфер требует 18 байтов при отведённых 346, и путь
			 *          этот недостижим. Иное поведение средства записи чисел даст здесь
			 *          расхождение вида, отказом не отмеченное; при розыске плавающего
			 *          вида записи смотреть надлежит сюда
			 *
			 */
			if(static_cast <bool> (output))
				// Запоминаем длину записи числа без порядка
				length = static_cast <int32_t> (output.ptr - buffer);
		}
	}
	/**
	 * Если запись числа дробной части и порядка не содержит вовсе
	 *
	 * @details Число `1.0` кратчайшей записью выходит как `1`, а это уже не дробное
	 *          число, а целое: потребитель, читающий собранный текст, увидит вид, какого в
	 *          записанном значении не было. Дробное записывается дробным - разделителем с нулём.
	 *
	 * @note Правило это не спорит с предпочтением целой записи перед записью порядком:
	 *       там выбиралось между `1e+06` и `1000000`, то есть между двумя записями
	 *       одного и того же целого, а здесь - между целым и дробным видом
	 *
	 */
	if((length > 0) && (::memchr(buffer, '.', static_cast <size_t> (length)) == nullptr) &&
	   (::memchr(buffer, 'e', static_cast <size_t> (length)) == nullptr) &&
	   (::memchr(buffer, 'E', static_cast <size_t> (length)) == nullptr) &&
	   ((static_cast <size_t> (length) + 2) <= sizeof(buffer))){
		// Дописываем записи разделитель дробной части
		buffer[length++] = '.';
		// Дописываем записи нулевую дробную часть
		buffer[length++] = '0';
	}
	/**
	 * Если запись числа начинается с разделителя дробной части
	 *
	 * @note Запись вида «1e+30» стандарту отвечает, а вот выданная некоторыми
	 *       библиотеками «.5» - уже нет, и целую часть ей приходится дописывать.
	 *       Сличения со стандартом здесь не требуется: недостача целой части видна
	 *       по первому знаку записи, а иных отступлений преобразование не делает
	 *
	 * @note Ветвь эта НЕДОСТИЖИМА и оттого не покрыта: запись дробного числа средствами
	 *       разбора чисел ведущий ноль целой части выставляет сама, и записи вида `.5`
	 *       либо `-.5` она не даёт. Проверено подачею `0.5`, `-0.5` и `1e-320`
	 *
	 * @warning Снимать ветвь нельзя: договор JSON ведущий ноль ТРЕБУЕТ, и запись без него
	 *          дала бы текст, разбору не подлежащий. Ветвь эта и есть страж того, что
	 *          средство записи чисел своего договора не переменит
	 *
	 */
	if((length > 0) && ((buffer[0] == '.') || ((length > 1) && (buffer[0] == '-') && (buffer[1] == '.')))){
		// Собираемая запись числа с плавающей запятой
		string result(buffer, static_cast <size_t> (length));
		// Дописываем записи ведущий ноль целой части
		result.insert(result.begin() + ((result.front() == '-') ? 1 : 0), '0');
		// Выполняем перенос собранной записи числа в текст документа
		return this->produced(result.data(), result.size());
	}
	// Выполняем перенос собранной записи числа в текст документа
	return this->produced(buffer, static_cast <size_t> (length));
}
/**
 * @brief Метод переноса готовой записи числа в текст документа
 *
 * @details Запись переносится без сличения со стандартом: сюда попадает лишь то, что
 *          писатель произвёл сам, а произвести негодную запись преобразование числа не может.
 *          Сличается только запись, пришедшая извне, - для неё есть отдельный способ `raw()`.
 *
 * @note Путь этот заведён замером: перезапись документа сличала со стандартом всякое
 *       собственное число, то есть разбирала заново запись, только что ею собранную
 *
 * @param value переносимая запись числа
 * @param size  длина переносимой записи числа
 * @return      признак успешности записи
 *
 */
bool codec::json::Writer::produced(const char * value, const size_t size) noexcept {
	/**
	 * Если длина записи числа превышает допустимую
	 *
	 * @note Заслон этот НЕДОСТИЖИМ и оттого не покрыт: всякое из четырёх мест вызова подаёт
	 *       запись короче предела в 1024 знака. Молчание карты покрытия означает здесь
	 *       недостижимость, а не непроверенность
	 *
	 * @warning Довод, здесь прежде стоявший, гласил «все четыре подают запись, собранную в
	 *          хранилище на 32 байта», и был НЕТОЧЕН. Проверено чтением всех четырёх мест
	 *          07.09.2026: хранилищ три разных - два по 32 байта у записи целых, одно на
	 *          346 байт (`lexical::maxRecordLength <double> ()`) у записи дробного, а
	 *          четвёртое место подаёт строку, из того же хранилища собранную со вставкою
	 *          ведущего нуля, длиною до 347. Заключение от того не пало - 347 меньше 1024, -
	 *          но рассуждение было ложно в части, и заведи кто вид с записью длиннее предела,
	 *          довод не предупредил бы о том вовсе
	 *
	 * @note Разделение существенно: замер говорит, СРАБАТЫВАЕТ ли заслон, а чтение - верно
	 *       ли рассуждение при нём. Заслон этот проверен обоими путями, и второй нашёл то,
	 *       чего первый найти не мог: неточность довода при верном заключении
	 *
	 * @warning Снимать заслон нельзя: он оберегает предел, общий с разбором, и место
	 *          вызова, подающее запись из хранилища большего размера, обратилось бы к нему
	 *
	 */
	if(size > MAX_NUMBER){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("JSON writing refused: %s", __PRETTY_FUNCTION__, {value, size}, log::flag_t::CRITICAL, codec::json::message(error_t::NUMBER_TOO_LONG));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("JSON writing refused: %s", log::flag_t::CRITICAL, codec::json::message(error_t::NUMBER_TOO_LONG));
		#endif
		// Объявляем отказ записи
		return this->refuse(error_t::NUMBER_TOO_LONG);
	}
	/**
	 * Если запись значения в этом месте недопустима
	 */
	if(!this->separate())
		// Выводим признак неуспешности записи
		return false;
	// Устанавливаем признак наличия значений у вместилища
	this->_empty = false;
	// Снимаем признак записи имени поля объекта
	this->_keyed = false;
	// Записываем запись числа как есть
	this->_result.append(value, size);
	// Выводим признак успешности записи
	return true;
}
/**
 * @brief Метод записи числа его готовой записью
 *
 * @param value записываемая запись числа
 * @return      признак успешности записи
 *
 */
bool codec::json::Writer::raw(const string & value) noexcept {
	// Выполняем сброс кода отказа записи
	this->_error = error_t::NONE;
	/**
	 * Если входная строка является собственным выходным буфером
	 *
	 * @note Снимок нужен до записи разделителя: иначе вход меняется во время чтения.
	 *
	 */
	if(&value == &this->_result)
		// Повторяем операцию с независимой копией входной строки
		return this->raw(string(value));
	/**
	 * Если запись числа стандарту не отвечает
	 */
	if(!numeric(value)){
		/**
		 * Если запись числа словами вовсе не является
		 *
		 * @note Здесь отказ О ДАННЫХ: поданное числом не является ни при каких
		 *       настройках, и `INVALID_NUMBER` суждение верное
		 *
		 */
		if((value != "NaN") && (value != "Infinity") && (value != "-Infinity")){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("JSON writing refused: %s", __PRETTY_FUNCTION__, {value}, log::flag_t::CRITICAL, codec::json::message(error_t::INVALID_NUMBER));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("JSON writing refused: %s", log::flag_t::CRITICAL, codec::json::message(error_t::INVALID_NUMBER));
			#endif
			// Объявляем отказ записи
			return this->refuse(error_t::INVALID_NUMBER);
		}
		/**
		 * Если запись таких чисел настройками не дозволена
		 *
		 * @note А здесь отказ О НАСТРОЙКЕ: слово подано верное, и с поднятым дозволением
		 *       оно пишется исправно. Прежде оба случая сливались в одно условие и
		 *       отвечали `INVALID_NUMBER` - суждением, для второго из них ложным
		 *
		 */
		if(!this->_settings.allowInfinityAndNan){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("JSON writing refused: %s", __PRETTY_FUNCTION__, {value}, log::flag_t::CRITICAL, codec::json::message(error_t::UNWRITABLE_VALUE));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("JSON writing refused: %s", log::flag_t::CRITICAL, codec::json::message(error_t::UNWRITABLE_VALUE));
			#endif
			// Объявляем отказ записи
			return this->refuse(error_t::UNWRITABLE_VALUE);
		}
	}
	/**
	 * Если длина записи числа превышает допустимую
	 */
	if(value.size() > MAX_NUMBER){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("JSON writing refused: %s", __PRETTY_FUNCTION__, {value}, log::flag_t::CRITICAL, codec::json::message(error_t::NUMBER_TOO_LONG));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("JSON writing refused: %s", log::flag_t::CRITICAL, codec::json::message(error_t::NUMBER_TOO_LONG));
		#endif
		// Объявляем отказ записи
		return this->refuse(error_t::NUMBER_TOO_LONG);
	}
	/**
	 * Если запись значения в этом месте недопустима
	 */
	if(!this->separate())
		// Выводим признак неуспешности записи
		return false;
	// Устанавливаем признак наличия значений у вместилища
	this->_empty = false;
	// Снимаем признак записи имени поля объекта
	this->_keyed = false;
	// Записываем запись числа как есть
	this->_result.append(value);
	// Выводим признак успешности записи
	return true;
}
/**
 * @brief Метод завершения документа при потоке NDJSON
 *
 * @return признак успешности записи
 *
 */
bool codec::json::Writer::finish() noexcept {
	// Выполняем сброс кода отказа записи
	this->_error = error_t::NONE;
	/**
	 * Если открытые вместилища ещё не закрыты либо документ пуст
	 */
	if(!this->_nesting.empty() || this->_empty){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("JSON writing refused: %s", __PRETTY_FUNCTION__, {}, log::flag_t::CRITICAL, codec::json::message(error_t::UNEXPECTED_EOF));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("JSON writing refused: %s", log::flag_t::CRITICAL, codec::json::message(error_t::UNEXPECTED_EOF));
		#endif
		// Объявляем отказ записи
		return this->refuse(error_t::UNEXPECTED_EOF);
	}
	/**
	 * Если документы разделяются переводом строки
	 */
	if(this->_settings.stream)
		// Записываем знак-разделитель документов
		this->_result.push_back('\n');
	// Снимаем признак наличия значений у вместилища, открывая запись следующего документа
	this->_empty = true;
	// Устанавливаем признак наличия записанных документов
	this->_started = true;
	/**
	 * Запоминаем, разделён ли записанный документ от следующего
	 *
	 * @note Признак снимается ЗДЕСЬ, где разделитель и пишется, а спрашивается заслоном
	 *       при начале следующего документа: настройка потока к тому мигу вправе быть
	 *       уже иной, и спрашивать её значило бы судить о написанном по несвязанному с
	 *       ним. Замер: включение потока после завершения первого документа давало
	 *       `{"a":1}{` при успехе записи
	 *
	 */
	this->_separated = this->_settings.stream;
	// Выводим признак успешности записи
	return true;
}
/**
 * @brief Метод извлечения собранного текста
 *
 * @return собранный текст
 *
 */
const string & codec::json::Writer::text() const noexcept {
	// Выводим собранный текст
	return this->_result;
}
/**
 * @brief Метод изъятия собранного текста
 *
 * @details Отдаёт собранное и оставляет сборщик готовым продолжать: строение
 *          документа при этом сохраняется, а память освобождается.
 *
 * @return изъятый собранный текст
 *
 */
string codec::json::Writer::take() noexcept {
	// Увеличиваем количество изъятых из сборщика байтов
	this->_taken += static_cast <uint64_t> (this->_result.size());
	// Выполняем изъятие собранного текста
	string result(::move(this->_result));
	// Выполняем очистку собранного текста
	this->_result.clear();
	// Выводим изъятый собранный текст
	return result;
}
/**
 * @brief Метод получения кода отказа записи
 *
 * @return код отказа последней операции записи
 *
 */
codec::json::error_t codec::json::Writer::error() const noexcept {
	// Выводим код отказа последней операции записи
	return this->_error;
}
/**
 * @brief Метод извлечения размера собранного текста
 *
 * @return размер собранного текста в байтах
 *
 */
size_t codec::json::Writer::size() const noexcept {
	// Выводим размер собранного текста
	return this->_result.size();
}
/**
 * @brief Метод извлечения текущей глубины вложенности
 *
 * @return текущая глубина вложенности
 *
 */
uint32_t codec::json::Writer::depth() const noexcept {
	// Выводим текущую глубину вложенности
	return static_cast <uint32_t> (this->_nesting.size());
}
/**
 * @brief Метод извлечения настроек записи текста
 *
 * @return настройки записи текста
 *
 */
const codec::json::Writer::settings_t & codec::json::Writer::settings() const noexcept {
	// Выводим настройки записи текста
	return this->_settings;
}
/**
 * @brief Метод установки настроек записи текста
 *
 * @param settings устанавливаемые настройки записи текста
 * @return         признак принятия настроек записи
 *
 */
bool codec::json::Writer::settings(const settings_t & settings) noexcept {
	// Выполняем установку настроек записи текста
	this->_settings = settings;
	// Выводим признак принятия настроек
	return true;
}
/**
 * @brief Конструктор по умолчанию класса сборки бинарной записи
 *
 */
codec::json::Writer::Writer() noexcept :
 _empty(true), _keyed(false),
 _started(false), _separated(false),
 _error(error_t::NONE), _taken(0) {}
/**
 * @brief Конструктор класса сборки бинарной записи с заданными параметрами
 *
 * @param settings настройки записи текста
 *
 */
codec::json::Writer::Writer(const settings_t & settings) noexcept : Writer() {
	// Выполняем установку настроек записи текста
	this->settings(settings);
}

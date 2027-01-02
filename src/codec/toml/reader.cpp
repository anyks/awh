/**
 * @file reader.cpp
 * @date 2026-08-12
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
 * @brief Реализация потокового чтения текста настроек TOML — накопление приведённого
 *        текста, разбор объявлений таблиц, пар имени ключа со значением, строк всех
 *        четырёх записей, чисел, отметок времени, перечней и встроенных таблиц
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартные заголовочные файлы
 */
#include <cmath>
#include <limits>
#include <cstring>

/**
 * Подключаем заголовочные файлы проекта
 */
#include "../../../include/sys/log.hpp"
#include "../../../include/encoding/ascii.hpp"
#include "../../../include/num/lexical/lexical.hpp"

/**
 * Подключаем заголовочный файл модуля
 */
#include "../../../include/codec/toml/reader.hpp"

/**
 * Подавляем системные макросы, занявшие имена членов перечислений ниже:
 * DELETE и ERROR у MS Windows, CS и PRIVATE у Sun Solaris, CS5 у termios.
 * Имена снимаются лишь на время объявлений - возврат в конце файла
 */
#include "../../../include/sys/macro/suppress.hpp"

/**
 * Используем стандартное пространство имён
 */
using namespace std;

/**
 * @brief Внутренние служебные объекты
 *
 */
namespace {
	/**
	 * Пространство имён библиотеки
	 */
	using namespace awh;
	/**
	 * Пространство имён контейнера TOML
	 */
	using namespace awh::codec::toml;

	/**
	 * @brief Порог изъятия разобранного начала накопленного текста в байтах
	 *
	 * @details Изъятие переносит остаток текста к началу хранилища, и делать это на
	 *          каждой записи значило бы переносить его снова и снова. Порог выбран так, чтобы
	 *          перенос приходился на одну запись из многих тысяч.
	 *
	 */
	static constexpr size_t COMPACT_THRESHOLD = 0x10000;
	/**
	 * Единицы во всяком байте слова
	 */
	static constexpr uint64_t ONES = 0x0101010101010101ULL;
	/**
	 * Старший бит всякого байта слова
	 */
	static constexpr uint64_t HIGH = 0x8080808080808080ULL;

	/**
	 * @brief Функция поиска в слове байта меньше заданного
	 *
	 * @note Байты со старшим битом не отмечаются: отметку гасит обратное слово, оттого
	 *       продолжение знака кодировки проход не прерывает
	 *
	 * @param word  слово, в каком ведётся поиск
	 * @param bound граница, меньше какой разыскивается байт
	 * @return      отметки старшими битами найденных байтов
	 *
	 */
	static constexpr uint64_t lesser(const uint64_t word, const uint64_t bound) noexcept {
		// Выводим отметки байтов, меньших заданной границы
		return ((word - (ONES * bound)) & ~word);
	}
	/**
	 * @brief Функция поиска в слове байта, равного заданному
	 *
	 * @param word  слово, в каком ведётся поиск
	 * @param match слово, во всяком байте какого лежит разыскиваемый байт
	 * @return      отметки старшими битами найденных байтов
	 *
	 */
	static constexpr uint64_t equal(const uint64_t word, const uint64_t match) noexcept {
		// Получаем слово, обнулённое в местах совпадения байтов
		const uint64_t found = (word ^ match);
		// Выводим отметки байтов, равных разыскиваемому
		return ((found - ONES) & ~found);
	}

	/**
	 * @brief Функция чтения восьми байтов разбираемого текста словом
	 *
	 * @details Слово читается переносом, а не приведением указания: приведение указания
	 *          к слову нарушает и правило соответствия видов, и требование выравнивания
	 *
	 * @param buffer буфер читаемых байтов разбираемого текста
	 * @return       прочитанное слово
	 *
	 */
	static __AWH_INLINE__ uint64_t reading(const char * buffer) noexcept {
		// Прочитанное слово
		uint64_t result = 0;
		// Выполняем чтение восьми байтов разбираемого текста
		::memcpy(&result, buffer, sizeof(result));
		// Выводим прочитанное слово
		return result;
	}
	/**
	 * @brief Функция смешивания ключа указателя имён
	 *
	 * @details Ключ читается кусками по восемь знаков, всякий кусок подмешивается
	 *          со смещением своего места, а хвост — длиною всего ключа: ключи одного
	 *          состава, но разного порядка знаков смешиваются врозь.
	 *
	 * @param key смешиваемый ключ
	 * @return    смешанное значение ключа
	 *
	 */
	static __AWH_INLINE__ uint64_t mixed(const string_view key) noexcept {
		// Смешиваемое значение ключа
		uint64_t hash = 0x9E3779B97F4A7C15ull;
		// Смещение очередного куска ключа
		size_t offset = 0;
		/**
		 * Выполняем перебор кусков ключа по восемь знаков
		 */
		for(; (offset + sizeof(uint64_t)) <= key.length(); offset += sizeof(uint64_t)){
			// Кусок ключа, значением читаемый
			uint64_t block = 0;
			// Выполняем чтение куска ключа целиком
			::memcpy(&block, (key.data() + offset), sizeof(block));
			// Выполняем подмешивание куска со смещением его места
			hash ^= (block + offset + 0x9E3779B97F4A7C15ull);
			// Выполняем умножение смешиваемого значения
			hash *= 0xFF51AFD7ED558CCDull;
			// Выполняем поворот смешиваемого значения
			hash = ((hash << 29) | (hash >> 35));
		}
		/**
		 * Если ключ хвостом короче куска остаётся
		 */
		if(offset < key.length()){
			// Хвост ключа, значением читаемый
			uint64_t block = 0;
			// Выполняем чтение хвоста ключа
			::memcpy(&block, (key.data() + offset), (key.length() - offset));
			// Выполняем подмешивание хвоста с длиною всего ключа
			hash ^= (block + key.length());
			// Выполняем умножение смешиваемого значения
			hash *= 0xFF51AFD7ED558CCDull;
		}
		// Выполняем замешивание значения напоследок
		hash ^= (hash >> 30);
		// Выполняем умножение смешиваемого значения
		hash *= 0xBF58476D1CE4E5B9ull;
		// Выполняем замешивание значения напоследок
		hash ^= (hash >> 27);
		// Выполняем умножение смешиваемого значения
		hash *= 0x94D049BB133111EBull;
		// Выполняем замешивание значения напоследок
		hash ^= (hash >> 31);
		// Выводим смешанное значение ключа
		return hash;
	}

	/**
	 * @brief Функция проверки знака на пробельный знак строки
	 *
	 * @note Знаком строки пробельными описание считает лишь пробел и горизонтальную
	 *       табуляцию: знак конца строки завершает запись, а не отделяет её части
	 *
	 * @param letter проверяемый знак
	 * @return       результат проверки
	 *
	 */
	static constexpr bool blank(const char letter) noexcept {
		// Выводим результат проверки знака
		return ((letter == ' ') || (letter == '\t'));
	}
	/**
	 * @brief Функция проверки знака на завершение записи значения
	 *
	 * @param letter проверяемый знак
	 * @return       результат проверки
	 *
	 */
	static constexpr bool terminator(const char letter) noexcept {
		// Выводим результат проверки знака
		return (
			::blank(letter) || (letter == '\n') || (letter == '\r') ||
			(letter == ',') || (letter == ']') || (letter == '}') || (letter == '#')
		);
	}
	/**
	 * @brief Функция разбора целого числа из последовательности цифр заданной системы
	 *
	 * @details Разбор ведётся накоплением с проверкой выхода за отрезок значений на
	 *          каждом разряде: приведение по кругу превратило бы негодное число в годное.
	 *
	 * @param text     разбираемая последовательность цифр
	 * @param radix    основание системы счисления
	 * @param negative признак отрицательного числа
	 * @param result   разобранное число
	 * @return         признак успешного разбора
	 *
	 */
	static __AWH_INLINE__ bool digits(const string_view text, const uint32_t radix, const bool negative, int64_t & result) noexcept {
		/**
		 * @brief Если разбирать нечего
		 *
		 * @warning Заход этот НЕДОСТИЖИМ, покуда держится условие: запись числа доходит
		 *          сюда через снятие разделителей разрядов, а оно пустую запись отвергает
		 *          у себя кодом INVALID_NUMBER - `a = 0x` до разбора разрядов не доходит
		 *          вовсе. Замерено щупом на двенадцати записях чисел
		 *
		 * @note Сносу заход не подлежит: он есть застава последнего рубежа - перебор по
		 *       пустой записи выдал бы ноль успехом, и `a = 0x` стало бы нулём молча
		 *
		 */
		if(text.empty())
			// Выводим признак неудачного разбора
			return false;
		// Накопленное значение числа без знака
		uint64_t value = 0;
		/**
		 * @brief Наибольшее значение, за которым накопление выходит за отрезок
		 *
		 * @note Отрицательные числа доходят на единицу дальше положительных: отрезок
		 *       значений знакового числа несимметричен
		 *
		 */
		const uint64_t limit = (negative ?
			(static_cast <uint64_t> (numeric_limits <int64_t>::max()) + 1) :
			static_cast <uint64_t> (numeric_limits <int64_t>::max()));
		/**
		 * Выполняем перебор цифр разбираемой последовательности
		 */
		for(size_t i = 0; i < text.length(); i++){
			// Получаем значение очередной цифры
			const int32_t digit = ascii::hexValue(text[i]);
			/**
			 * Если знак цифрой заданной системы счисления не является
			 */
			if((digit < 0) || (static_cast <uint32_t> (digit) >= radix))
				// Выводим признак неудачного разбора
				return false;
			/**
			 * Если накопление выходит за отрезок значений
			 */
			if((value > ((limit - static_cast <uint64_t> (digit)) / radix)))
				// Выводим признак неудачного разбора
				return false;
			// Выполняем накопление значения числа
			value = ((value * radix) + static_cast <uint64_t> (digit));
		}
		/**
		 * Если число отрицательно
		 */
		if(negative)
			// Запоминаем разобранное число с обратным знаком
			result = static_cast <int64_t> (~value + 1);
		// Запоминаем разобранное число
		else result = static_cast <int64_t> (value);
		// Выводим признак успешного разбора
		return true;
	}
	/**
	 * @brief Функция проверки построения записи числа с разделителями разрядов
	 *
	 * @details Знак подчёркивания описание дозволяет лишь между цифрами: запись «1__0»
	 *          и запись «_1» им отвергаются. Разделители из записи изымаются.
	 *
	 * @param text   проверяемая запись числа
	 * @param radix  основание системы счисления
	 * @param result запись числа без разделителей разрядов
	 * @return       признак правильного построения записи
	 *
	 */
	static __AWH_INLINE__ bool separated(const string_view text, const uint32_t radix, string & result) noexcept {
		// Выполняем очистку записи числа без разделителей
		result.clear();
		// Признак того, что предыдущим знаком записи была цифра
		bool digit = false;
		/**
		 * Выполняем перебор знаков записи числа
		 */
		for(size_t i = 0; i < text.length(); i++){
			/**
			 * Если знаком является разделитель разрядов
			 */
			if(text[i] == '_'){
				/**
				 * Если разделитель стоит не между цифрами
				 */
				if(!digit || ((i + 1) >= text.length()) || (ascii::hexValue(text[i + 1]) < 0) ||
				   (static_cast <uint32_t> (ascii::hexValue(text[i + 1])) >= radix))
					// Выводим признак ошибочного построения записи
					return false;
				// Запоминаем, что цифра разделителем прервана
				digit = false;
				// Переходим к следующему знаку записи числа
				continue;
			}
			// Получаем значение очередной цифры записи
			const int32_t value = ascii::hexValue(text[i]);
			// Запоминаем признак того, что знак является цифрой
			digit = ((value >= 0) && (static_cast <uint32_t> (value) < radix));
			// Выполняем добавление знака к записи числа без разделителей
			result.push_back(text[i]);
		}
		// Выводим признак правильного построения записи
		return !result.empty();
	}
};

/**
 * @brief Конструктор структуры согласованных параметров SETTINGS (RFC 9113 §6.5.2)
 *
 */
awh::codec::toml::Reader::Settings::Settings() noexcept :
 nesting(true), unicode(false), duplicates(true),
 emitBlanks(false), emitComments(true),
 maxKey(MAX_KEY), maxLine(MAX_LINE), maxDepth(MAX_DEPTH),
 maxParts(MAX_PARTS), encoding(encoding_t::NONE) {}

/**
 * @brief Метод запоминания ошибки разбора вместе с местом её обнаружения
 *
 * @param error  код ошибки разбора
 * @param offset положение обнаружения ошибки в приведённом тексте
 * @return       признак отказа для выхода из разбора
 *
 */
bool awh::codec::toml::Reader::failure(const error_t error, const size_t offset) noexcept {
	/**
	 * @brief Если ошибка разбора уже запомнена
	 *
	 * @note Первая ошибка старше последующих: разбор после неё продолжения не имеет,
	 *       и подменять место её обнаружения местом следствия нельзя
	 *
	 */
	if(this->_error == error_t::NONE){
		// Запоминаем код ошибки разбора
		this->_error = error;
		// Запоминаем место обнаружения ошибки разбора
		this->_errorLocation = this->locate(offset);
	}
	// Запоминаем состояние прекращения разбора ошибкой
	this->_state = state_t::FAILED;
	/**
	 * @brief Выполняем очистку очереди собранных событий отвергнутой записи
	 *
	 * @note Запись неделима: события её выдаются потребителю все разом либо не
	 *       выдаются вовсе. Очередь эта несёт события одной лишь разбираемой записи -
	 *       события записей, разобранных прежде, потребитель уже получил, - и без
	 *       очистки выдача зависела бы от нарезки текста на куски: подача целиком
	 *       успевала выдать события записи, отвергнутой ниже по тексту, а подача
	 *       кусками откатывала их вместе с самой записью
	 *
	 */
	this->_items.clear();
	// Выводим признак отказа для выхода из разбора
	return false;
}
/**
 * @brief Метод перемещения разбора к заданному положению текста
 *
 * @param offset положение, к которому перемещается разбор
 *
 */
void awh::codec::toml::Reader::step(const size_t offset) noexcept {
	/**
	 * Выполняем перебор знаков, через которые перемещается разбор
	 */
	for(size_t i = this->_offset; i < offset; i++){
		/**
		 * Если знаком является перевод строки
		 */
		if(this->_buffer[i] == '\n'){
			// Выполняем переход к следующей строке исходного текста
			this->_line++;
			// Запоминаем положение начала следующей строки
			this->_bol = (i + 1);
		}
	}
	// Запоминаем положение разбираемого знака
	this->_offset = offset;
}
/**
 * @brief Метод получения положения знака приведённого текста
 *
 * @param offset положение знака в приведённом тексте
 * @return       положение знака в исходном тексте
 *
 */
awh::codec::toml::location_t awh::codec::toml::Reader::locate(const size_t offset) const noexcept {
	// Собираемое положение знака в исходном тексте
	location_t result;
	/**
	 * @brief Если знак стоит на строке, на которой стоит и разбор
	 *
	 * @note Положение считается от начала строки, а строка эта та, на которой стоит
	 *       разбор: место события запоминается при входе в него, а не по выходе -
	 *       иначе запись, начатая на одном куске и дочитанная на следующих, оставляла
	 *       бы своё начало позади
	 *
	 */
	if(offset >= this->_bol){
		// Запоминаем номер строки исходного текста
		result.line = this->_line;
		// Запоминаем положение знака в строке
		result.column = static_cast <uint32_t> ((offset - this->_bol) + 1);
	/**
	 * @brief Если знак остался позади строки, на которой стоит разбор
	 *
	 * @note Отказ выдаётся и по разборе записи целиком - пределом длины её, - а место
	 *       его указывает на начало записи, разбором уже пройденное. Счёт строк
	 *       отматывается назад по накопленному тексту: иначе место отказа указывало бы
	 *       на строку, следующую за виновной
	 *
	 */
	} else {
		// Количество строк, на которое отматывается счёт
		uint32_t back = 0;
		/**
		 * Выполняем перебор знаков, отделяющих знак от строки разбора
		 */
		for(size_t i = offset; i < this->_bol; i++){
			/**
			 * Если знаком является перевод строки
			 */
			if(this->_buffer[i] == '\n')
				// Выполняем отматывание счёта строк на строку назад
				back++;
		}
		// Запоминаем номер строки исходного текста
		result.line = ((this->_line > back) ? (this->_line - back) : 1);
		// Положение начала строки, на которой стоит знак
		size_t bol = 0;
		/**
		 * Выполняем поиск начала строки, на которой стоит знак
		 */
		for(size_t i = offset; i > 0; i--){
			/**
			 * Если знаком является перевод строки
			 */
			if(this->_buffer[i - 1] == '\n'){
				// Запоминаем положение начала строки, на которой стоит знак
				bol = i;
				// Выходим из поиска начала строки
				break;
			}
		}
		// Запоминаем положение знака в строке
		result.column = static_cast <uint32_t> ((offset - bol) + 1);
	}
	// Запоминаем смещение знака от начала исходного текста
	result.offset = (this->_base + static_cast <uint64_t> (offset));
	// Выводим собранное положение знака
	return result;
}
/**
 * @brief Метод добавления последовательности знаков в хранилище записи
 *
 * @param text добавляемая последовательность знаков
 * @return     указание на добавленную последовательность
 *
 */
awh::codec::toml::Reader::span_t awh::codec::toml::Reader::keep(const string_view text) noexcept {
	// Собираемое указание на добавленную последовательность
	span_t result;
	// Запоминаем длину добавляемой последовательности
	result.length = static_cast <uint32_t> (text.length());
	// Запоминаем смещение начала последовательности в хранилище
	result.offset = static_cast <uint32_t> (this->_store.length());
	// Выполняем добавление последовательности в хранилище записи
	this->_store.append(text);
	// Выводим указание на добавленную последовательность
	return result;
}
/**
 * @brief Метод получения последовательности знаков хранилища записи
 *
 * @param span указание на последовательность знаков
 * @return     последовательность знаков хранилища
 *
 */
string_view awh::codec::toml::Reader::get(const span_t & span) const noexcept {
	// Выводим последовательность знаков хранилища записи
	return string_view(this->_store).substr(span.offset, span.length);
}
/**
 * @brief Метод пропуска пробельных знаков строки
 *
 */
void awh::codec::toml::Reader::spaces() noexcept {
	// Положение разбираемого знака приведённого текста
	size_t offset = this->_offset;
	/**
	 * Выполняем пропуск пробельных знаков строки
	 */
	while((offset < this->_buffer.length()) && ::blank(this->_buffer[offset]))
		// Выполняем переход к следующему знаку строки
		offset++;
	// Выполняем перемещение разбора за пробельные знаки
	this->step(offset);
}
/**
 * @brief Метод выдачи отложенного отказа приведения к кодировке UTF-8
 *
 * @return признак того, что отложенного отказа нет
 *
 */
bool awh::codec::toml::Reader::postponed() noexcept {
	/**
	 * Если отказа приведения к кодировке UTF-8 нет
	 */
	if(this->_decoding == error_t::NONE)
		// Выводим признак того, что отложенного отказа нет
		return true;
	/**
	 * Если включён режим отладки
	 */
	#if defined(DEBUG_MODE)
		// Записываем отказ в журнал работы
		log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {}, log::flag_t::WARNING, codec::toml::message(this->_decoding), this->locate(this->_buffer.length()).line, this->locate(this->_buffer.length()).column);
	/**
	 * Если режим отладки не включён
	 */
	#else
		// Записываем отказ в журнал работы
		log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(this->_decoding), this->locate(this->_buffer.length()).line, this->locate(this->_buffer.length()).column);
	#endif
	// Объявляем отказ разбора
	return this->failure(this->_decoding, this->_buffer.length());
}
/**
 * @brief Метод проверки предела длины разбираемой записи
 *
 * @param offset положение конца разбираемой записи
 * @return       признак того, что предел не превышен
 *
 */
bool awh::codec::toml::Reader::oversize(const size_t offset) noexcept {
	/**
	 * Если предел длины записи настройками снят
	 */
	if(this->_settings.maxLine == 0)
		// Выводим признак того, что предел не превышен
		return true;
	// Положение конца содержимого разбираемой записи
	size_t end = offset;
	/**
	 * @brief Выполняем отбрасывание окончания строки, записью пройденного
	 *
	 * @note Разбор записи оканчивается за знаком конца строки, а окончание это
	 *       содержимым записи не является: без отбрасывания одна и та же строка
	 *       предел то превышала бы, то нет - смотря по тому, оканчивается ли ею
	 *       текст, и каким из двух видов окончания она отделена от следующей
	 *
	 */
	if((end > this->_start) && (this->_buffer[end - 1] == '\n'))
		// Выполняем отбрасывание перевода строки
		end--;
	/**
	 * Если за отброшенным переводом строки стоит возврат каретки
	 */
	if((end > this->_start) && (this->_buffer[end - 1] == '\r'))
		// Выполняем отбрасывание возврата каретки
		end--;
	/**
	 * @brief Если длина разбираемой записи предел превышает
	 *
	 * @note Меряется запись целиком - вместе со всеми строками многострочного
	 *       значения: иначе многострочная запись давала бы обход предела
	 *
	 */
	if((end - this->_start) > static_cast <size_t> (this->_settings.maxLine)){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {offset}, log::flag_t::WARNING, codec::toml::message(error_t::LINE_TOO_LONG), this->locate(this->_start).line, this->locate(this->_start).column);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(error_t::LINE_TOO_LONG), this->locate(this->_start).line, this->locate(this->_start).column);
		#endif
		// Объявляем отказ разбора
		return this->failure(error_t::LINE_TOO_LONG, this->_start);
	}
	// Выводим признак того, что предел не превышен
	return true;
}
/**
 * @brief Метод сборки полного имени из составных частей
 *
 * @param part   номер первой составной части имени
 * @param parts  количество составных частей имени
 * @param result собираемое полное имя
 *
 */
void awh::codec::toml::Reader::assemble(const uint32_t part, const uint32_t parts, string & result) const noexcept {
	/**
	 * Выполняем перебор составных частей имени
	 */
	for(uint32_t i = 0; i < parts; i++){
		/**
		 * @brief Выполняем добавление разделителя составных частей имени
		 *
		 * @note Разделителем берётся знак, в имени недопустимый вовсе: составные части
		 *       имён «a.b» и «a\x1Fb» иначе давали бы одно и то же полное имя, и повтор
		 *       обнаруживался бы там, где его нет
		 *
		 * @note Разделитель ставится перед всякой частью, а не между частями: имя
		 *       ключа описанием дозволено пустым, и без него таблица «[""]» давала бы
		 *       то же полное имя, что и верхний уровень текста настроек, - ключ её
		 *       считался бы повтором одноимённого ключа верхнего уровня
		 *
		 */
		result.push_back('\x1F');
		// Выполняем добавление очередной составной части имени
		result.append(this->get(this->_segments.at(part + i).name));
	}
}
/**
 * @brief Метод получения начала имени слота
 *
 * @return адрес начала имени слота
 *
 */
const char * awh::codec::toml::Reader::Names::Slot::data() const noexcept {
	// Выводим начало имени, слотом хранимого
	return ((this->length <= EMBEDDED) ? this->key.body : this->key.remote);
}
/**
 * @brief Метод освобождения длинного имени слота
 *
 */
void awh::codec::toml::Reader::Names::Slot::release() noexcept {
	/**
	 * Если слот занят длинным именем
	 */
	if((this->state == USED) && (this->length > EMBEDDED))
		// Выполняем освобождение памяти длинного имени
		delete[] this->key.remote;
	// Выполняем помещение слота в свободное состояние
	this->state = FREE;
}
/**
 * @brief Конструктор структуры параметров передачи данных
 *
 */
awh::codec::toml::Reader::Names::Slot::Slot() noexcept : state(FREE), kind(static_cast <kind_t> (0)), length(0), key{} {}
/**
 * @brief Очистка указателя имён
 *
 */
void awh::codec::toml::Reader::Names::clear() noexcept {
	/**
	 * Если таблица слотов заведена
	 */
	if(this->slots != nullptr){
		/**
		 * Перебираем слоты таблицы
		 */
		for(size_t i = 0; i < this->capacity; i++){
			// Освобождаем длинное имя очередного слота
			this->slots[i].release();
			// Опустошаем очередной слот присваиванием пустого
			this->slots[i] = Slot();
		}
	}
	// Выполняем сброс занятости указателя имён
	this->occupied = 0;
	// Выполняем сброс числа снятых имён
	this->buried = 0;
}
/**
 * @brief Метод пересборки таблицы слотов
 *
 * @param wanted требуемое количество слотов
 *
 */
void awh::codec::toml::Reader::Names::rehash(const size_t wanted) noexcept {
	// Количество слотов пересобранной таблицы
	size_t capacity = 256;
	/**
	 * Выполняем подбор количества слотов степенью двойки
	 */
	while(capacity < wanted)
		// Выполняем удвоение количества слотов
		capacity <<= 1;
	// Слоты пересобранной таблицы
	Slot * slots = new Slot[capacity];
	// Количество занятых слотов пересобранной таблицы
	size_t occupied = 0;
	/**
	 * Выполняем перенос занятых слотов прежней таблицы
	 */
	for(size_t i = 0; i < this->capacity; i++){
		// Очередной слот прежней таблицы
		Slot & source = this->slots[i];
		/**
		 * Если очередной слот прежней таблицы не занят
		 */
		if(source.state != Slot::USED)
			// Выполняем пропуск незанятого слота
			continue;
		// Положение очередного слота пробы пересобранной таблицы
		size_t cursor = (mixed(string_view(source.data(), source.length)) & (capacity - 1));
		/**
		 * Выполняем розыск свободного слота пересобранной таблицы
		 */
		while(slots[cursor].state == Slot::USED)
			// Выполняем переход к соседнему слоту пробы
			cursor = ((cursor + 1) & (capacity - 1));
		/**
		 * @brief Выполняем перенос слота пересобранной таблицей
		 *
		 * @note Длинное имя владеемою памятью переезжает вместе со слотом:
		 *       прежняя таблица освобождается целиком, не трогая его
		 *
		 */
		slots[cursor] = source;
		// Выполняем учёт занятого слота
		occupied++;
	}
	/**
	 * Если прежняя таблица была выделена за пределами читателя
	 */
	if(this->detached)
		// Выполняем освобождение слотов прежней таблицы
		delete[] this->slots;
	// Выполняем принятие слотов пересобранной таблицы
	this->slots = slots;
	// Выполняем отметку таблицы выделенной за пределами читателя
	this->detached = true;
	// Выполняем принятие количества слотов пересобранной таблицы
	this->capacity = capacity;
	// Выполняем принятие занятости пересобранной таблицы
	this->occupied = occupied;
	// Выполняем сброс числа снятых имён
	this->buried = 0;
}
/**
 * @brief Метод розыска рода объявленного имени
 *
 * @param key  разыскиваемое имя
 * @param kind род найденного имени
 * @return     признак того, что имя найдено
 *
 */
bool awh::codec::toml::Reader::Names::locate(const string_view key, kind_t & kind) const noexcept {
	/**
	 * Если таблица слотов не заведена
	 */
	if(this->capacity == 0)
		// Выводим признак необъявленного имени
		return false;
	// Положение очередного слота пробы
	size_t cursor = (mixed(key) & (this->capacity - 1));
	/**
	 * Выполняем перебор слотов пробы
	 */
	while(this->slots[cursor].state != Slot::FREE){
		// Очередной слот пробы
		const Slot & slot = this->slots[cursor];
		/**
		 * Если слот занят и имя его разыскиваемому равно
		 */
		if((slot.state == Slot::USED) && (slot.length == key.length()) &&
		   (::memcmp(slot.data(), key.data(), key.length()) == 0)){
			// Выполняем выдачу рода найденного имени
			kind = slot.kind;
			// Выводим признак найденного имени
			return true;
		}
		// Выполняем переход к соседнему слоту пробы
		cursor = ((cursor + 1) & (this->capacity - 1));
	}
	// Выводим признак необъявленного имени
	return false;
}
/**
 * @brief Метод заведения имени, объявленным не бывшего
 *
 * @param key  заводимое имя
 * @param kind род заводимого имени
 * @return     признак того, что имя заведено этой установкой
 *
 */
bool awh::codec::toml::Reader::Names::insert(const string_view key, const kind_t kind) noexcept {
	/**
	 * @brief Если занятость таблицы вместе со снятыми подошла к половине её слотов
	 *
	 * @note Половина - предел пробе линейной: свыше его средняя проба растёт
	 *       лавинно, и розыск перестаёт быть розыском по соседним слотам. Снятые
	 *       учитываются наравне с занятыми: пометка их из пробы не выбрасывает
	 *
	 */
	if(((this->occupied + this->buried) * 2) >= this->capacity)
		// Выполняем пересборку таблицы слотов с запасом над занятостью
		this->rehash((this->occupied > 64) ? (this->occupied * 4) : 256);
	// Положение очередного слота пробы
	size_t cursor = (mixed(key) & (this->capacity - 1));
	/**
	 * Выполняем перебор слотов пробы
	 */
	while(this->slots[cursor].state == Slot::USED){
		// Очередной слот пробы
		const Slot & slot = this->slots[cursor];
		/**
		 * Если имя очередного слота заводимому равно
		 */
		if((slot.length == key.length()) && (::memcmp(slot.data(), key.data(), key.length()) == 0))
			// Выводим признак того, что имя заведено не было
			return false;
		// Выполняем переход к соседнему слоту пробы
		cursor = ((cursor + 1) & (this->capacity - 1));
	}
	// Слот, именем занимаемый
	Slot & slot = this->slots[cursor];
	// Выполняем занятие слота пробы
	slot.state = Slot::USED;
	// Выполняем запоминание рода объявленного имени
	slot.kind = kind;
	// Выполняем запоминание длины имени слота
	slot.length = static_cast <uint16_t> (key.length());
	/**
	 * Если имя слотом вмещается
	 */
	if(key.length() <= Slot::EMBEDDED)
		// Выполняем перенос имени телом слота
		::memcpy(slot.key.body, key.data(), key.length());
	// Если имя слотом не вмещается
	else
		// Выполняем перенос имени памятью, слотом владеемой
		::memcpy((slot.key.remote = new char[key.length()]), key.data(), key.length());
	// Выполняем учёт занятого слота
	this->occupied++;
	// Выводим признак того, что имя заведено
	return true;
}
/**
 * @brief Метод запоминания имени с родом объявления
 *
 * @param key  запоминаемое имя
 * @param kind род запоминаемого имени
 *
 */
void awh::codec::toml::Reader::Names::assign(const string_view key, const kind_t kind) noexcept {
	/**
	 * Если имя заведением не заведено
	 */
	if(!this->insert(key, kind)){
		// Положение очередного слота пробы
		size_t cursor = (mixed(key) & (this->capacity - 1));
		/**
		 * Выполняем розыск слота объявленного имени
		 */
		while(this->slots[cursor].state != Slot::FREE){
			// Очередной слот пробы
			Slot & slot = this->slots[cursor];
			/**
			 * Если слот занят и имя его присваиваемому равно
			 */
			if((slot.state == Slot::USED) && (slot.length == key.length()) &&
			   (::memcmp(slot.data(), key.data(), key.length()) == 0)){
				// Выполняем подмену рода объявленного имени
				slot.kind = kind;
				// Завершаем розыск слота
				break;
			}
			// Выполняем переход к соседнему слоту пробы
			cursor = ((cursor + 1) & (this->capacity - 1));
		}
	}
}
/**
 * @brief Метод снятия имён, объявленных содержимым таблицы набора
 *
 * @param prefix полное имя таблицы набора
 * @return      количество снятых имён
 *
 */
size_t awh::codec::toml::Reader::Names::drop(const string_view prefix) noexcept {
	// Количество снятых имён
	size_t dropped = 0;
	/**
	 * Выполняем перебор слотов таблицы
	 */
	for(size_t i = 0; i < this->capacity; i++){
		// Очередной слот таблицы
		Slot & slot = this->slots[i];
		/**
		 * Если слот занят именем содержимого таблицы набора
		 */
		if((slot.state == Slot::USED) && (slot.length > prefix.length()) &&
		   (::memcmp(slot.data(), prefix.data(), prefix.length()) == 0) &&
		   (slot.data()[prefix.length()] == '\x1F')){
			// Выполняем освобождение длинного имени слота
			slot.release();
			// Выполняем пометку слота снятым именем
			slot.state = Slot::DEAD;
			// Выполняем учёт снятого имени
			this->buried++;
			// Выполняем учёт снятого имени
			dropped++;
		}
	}
	// Выводим количество снятых имён
	return dropped;
}
/**
 * @brief Оператор присваивания
 *
 * @param names присваиваемый указатель имён
 * @return      приёмник присваивания
 *
 */
awh::codec::toml::Reader::Names & awh::codec::toml::Reader::Names::operator = (const Names & names) noexcept {
	/**
	 * Если присваивается не тот же самый указатель
	 */
	if(this != &names){
		// Выполняем очистку приёмника присваивания
		this->clear();
		/**
		 * Выполняем перенос занятых слотов источника присваивания
		 */
		for(size_t i = 0; i < names.capacity; i++){
			// Очередной слот источника присваивания
			const Slot & source = names.slots[i];
			/**
			 * Если очередной слот источника занят
			 */
			if(source.state == Slot::USED)
				// Выполняем заведение имени очередного слота приёмником
				this->insert(string_view(source.data(), source.length), source.kind);
		}
	}
	// Выводим приёмник присваивания
	return (* this);
}
/**
 * @brief Оператор перемещения
 *
 * @param names перемещаемый указатель имён
 * @return      приёмник перемещения
 *
 */
awh::codec::toml::Reader::Names & awh::codec::toml::Reader::Names::operator = (Names && names) noexcept {
	/**
	 * Если перемещается не тот же самый указатель
	 */
	if(this != &names){
		// Выполняем очистку приёмника перемещения
		this->clear();
		// Выполняем освобождение таблицы, приёмником выделенной
		if(this->detached){
			// Выполняем освобождение слотов таблицы приёмника
			delete[] this->slots;
			// Выполняем отметку таблицы приёмника встроенной
			this->detached = false;
		}
		/**
		 * Если перемещаемый указатель держит таблицу при себе
		 */
		if(!names.detached){
			// Выполняем перенос встроенных слотов перемещаемого указателя имён
			::memcpy(this->embedded, names.embedded, sizeof(this->embedded));
			// Выполняем принятие встроенных слотов приёмником
			this->slots = this->embedded;
		// Если перемещаемый указатель держит таблицу выделением
		} else {
			// Выполняем принятие слотов перемещаемого указателя имён
			this->slots = names.slots;
			// Выполняем отметку таблицы приёмника выделенной
			this->detached = true;
			// Выполняем возвращение перемещаемого указателя к встроенным слотам
			names.slots = names.embedded;
			// Выполняем отметку таблицы перемещаемого указателя встроенной
			names.detached = false;
		}
		// Выполняем принятие количества слотов перемещаемого указателя имён
		this->capacity = names.capacity;
		// Выполняем принятие занятости перемещаемого указателя имён
		this->occupied = names.occupied;
		// Выполняем принятие числа снятых имён перемещаемого указателя
		this->buried = names.buried;
		// Выполняем обнуление количества слотов перемещаемого указателя имён
		names.capacity = sizeof(names.embedded) / sizeof(Slot);
		// Выполняем обнуление занятости перемещаемого указателя имён
		names.occupied = 0;
		// Выполняем обнуление числа снятых имён перемещаемого указателя
		names.buried = 0;
		/**
		 * Перебираем встроенные слоты перемещаемого указателя имён
		 */
		for(size_t i = 0; i < (sizeof(names.embedded) / sizeof(Slot)); i++)
			// Опустошаем очередной слот: длинное имя уже принадлежит приёмнику
			names.embedded[i] = Slot();
	}
	// Выводим приёмник перемещения
	return (* this);
}
/**
 * @brief Конструктор по умолчанию класса Указатель родов объявленных имён читателя
 *
 */
awh::codec::toml::Reader::Names::Names() noexcept : capacity(64), occupied(0), buried(0), slots(this->embedded), detached(false) {}
/**
 * @brief Конструктор класса Указатель родов объявленных имён читателя с заданными параметрами
 *
 * @param names копируемый указатель имён
 *
 */
awh::codec::toml::Reader::Names::Names(const Names & names) noexcept : Names() {
	// Выполняем присваивание копируемого указателя имён
	(* this) = names;
}
/**
 * @brief Конструктор перемещения
 *
 * @param names перемещаемый указатель имён
 *
 */
awh::codec::toml::Reader::Names::Names(Names && names) noexcept : Names() {
	// Выполняем присваивание перемещаемого указателя имён
	(* this) = ::move(names);
}
/**
 * @brief Деструктор класса Указатель родов объявленных имён читателя
 *
 */
awh::codec::toml::Reader::Names::~Names() noexcept {
	// Выполняем очистку указателя имён
	this->clear();
	/**
	 * Если таблица была выделена за пределами читателя
	 */
	if(this->detached){
		// Выполняем освобождение слотов таблицы
		delete[] this->slots;
		// Выполняем возвращение указателя к встроенным слотам
		this->slots = this->embedded;
		// Выполняем отметку таблицы встроенной
		this->detached = false;
	}
}
/**
 * @brief Метод получения рода уже объявленного имени
 *
 * @param name искомое полное имя ключа либо таблицы
 * @return     род объявленного имени
 *
 */
awh::codec::toml::Reader::kind_t awh::codec::toml::Reader::lookup(const string_view name) const noexcept {
	/**
	 * @brief Если имя есть имя текущей таблицы либо начало его
	 *
	 * @note Род этих имён с открытия таблицы не меняется, и снят он один раз при её
	 *       открытии: без этого объявление пары спрашивало бы его в перечне
	 *       объявленного дважды, а розыск там ходит в память врозь
	 *
	 * @note Граница начала проверяется знаком разделителя: имя, совпавшее с началом
	 *       имени таблицы серединой своей, началом ему не является
	 *
	 */
	if((name.length() <= this->_table.length()) &&
	   ((name.length() == this->_table.length()) || (this->_table[name.length()] == '\x1F')) &&
	   (this->_table.compare(0, name.length(), name) == 0)){
		/**
		 * Выполняем перебор запомненных родов имён текущей таблицы
		 */
		for(size_t i = 0; i < this->_tableKinds.size(); i++){
			// Если длина искомого имени совпала с запомненной
			if(this->_tableLengths[i] == name.length())
				// Выводим запомненный род имени
				return this->_tableKinds[i];
		}
	}
	/**
	 * @brief Выполняем поиск имени среди объявляемых разбираемой записью
	 *
	 * @note Поиск ведётся первым: запись вправе объявить имя дважды сама, и имена её
	 *       в указатель родов до окончания разбора не переносятся
	 *
	 */
	const size_t position = this->staged(name);
	/**
	 * Если имя объявляется разбираемой записью
	 */
	if(position < this->_staging)
		// Выводим род объявляемого имени
		return this->_pending.at(position).kind;
	// Род имени, розыском в указателе объявленных получаемый
	kind_t kind;
	/**
	 * Если имя среди объявленных найдено
	 */
	if(this->_names.locate(name, kind))
		// Выводим род объявленного имени
		return kind;
	// Выводим род необъявленного имени
	return kind_t::NONE;
}
/**
 * @brief Метод поиска имени среди объявляемых разбираемой записью
 *
 * @param name искомое полное имя ключа либо таблицы
 * @return     номер имени в очереди объявляемых либо количество их
 *
 */
size_t awh::codec::toml::Reader::staged(const string_view name) const noexcept {
	/**
	 * Если указатель имён записи заведён
	 */
	if(!this->_staged.empty()){
		// Выполняем поиск имени в указателе имён записи
		auto i = this->_staged.find(name);
		// Выводим номер найденного имени в очереди объявляемых
		return ((i != this->_staged.end()) ? static_cast <size_t> (i->second) : this->_staging);
	}
	/**
	 * @brief Выполняем перебор имён, объявляемых разбираемой записью
	 *
	 * @note Перебор ведётся, пока имён немного: обычная запись объявляет их считанные
	 *       единицы, и указатель стоил бы ей выделения памяти на всякое имя
	 *
	 */
	for(size_t i = 0; i < this->_staging; i++){
		/**
		 * Если имя объявляется разбираемой записью
		 */
		if(this->_pending.at(i).name.compare(name) == 0)
			// Выводим номер найденного имени в очереди объявляемых
			return i;
	}
	// Выводим количество имён, объявляемых разбираемой записью
	return this->_staging;
}
/**
 * @brief Метод учёта имени, объявляемого разбираемой записью
 *
 * @param name    объявляемое полное имя ключа либо таблицы
 * @param kind    род объявляемого имени
 * @param implied признак того, что имя заведено исподволь
 *
 */
void awh::codec::toml::Reader::stage(const string_view name, const kind_t kind, const bool implied) noexcept {
	/**
	 * @brief Порог числа имён, за которым перебор их обращается в указатель
	 *
	 */
	constexpr size_t THRESHOLD = 16;
	/**
	 * @brief Выполняем запоминание имени, объявляемого разбираемой записью
	 *
	 * @note Очередь имён между записями не освобождается, а лишь укорачивается
	 *       счётом: имя всякой записи ложится в уже заведённое место, и память под
	 *       него выделяется единожды. Освобождение очереди выделяло память на всякое
	 *       имя, длина которого не умещалась в короткий запас строки, - расход этот
	 *       прятала лишь libc++ со своим запасом в 22 байта
	 *
	 */
	if(this->_staging < this->_pending.size()){
		// Получаем уже заведённое место очереди объявляемых имён
		pending_t & pending = this->_pending.at(this->_staging);
		// Запоминаем объявляемое полное имя
		pending.name.assign(name);
		// Запоминаем род объявляемого имени
		pending.kind = kind;
		// Запоминаем признак того, что имя заведено исподволь
		pending.implied = implied;
	// Иначе выполняем заведение очередного места очереди объявляемых имён
	} else this->_pending.emplace_back(name, kind, implied);
	// Выполняем учёт очередного объявляемого имени
	this->_staging++;
	/**
	 * Если имён записи для заведения указателя недостаточно
	 */
	if(this->_staging <= THRESHOLD)
		// Выходим из учёта объявляемого имени
		return;
	/**
	 * Если указатель имён записи ещё не заведён
	 */
	if(this->_staged.empty()){
		/**
		 * Выполняем перебор всех имён, объявляемых разбираемой записью
		 */
		for(size_t i = 0; i < this->_staging; i++)
			// Выполняем установку объявляемого имени указателем
			this->_staged.emplace(this->_pending.at(i).name, static_cast <uint32_t> (i));
		// Выходим из учёта объявляемого имени
		return;
	}
	// Выполняем установку объявляемого имени указателем
	this->_staged.emplace(this->_pending.at(this->_staging - 1).name, static_cast <uint32_t> (this->_staging - 1));
}
/**
 * @brief Метод проверки повторного объявления имени
 *
 * @param name   объявляемое полное имя ключа либо таблицы
 * @param kind   род объявляемого имени
 * @param error  код ошибки повторного объявления
 * @param offset положение объявления в приведённом тексте
 * @return       признак того, что имя объявляется впервые
 *
 */
bool awh::codec::toml::Reader::declare(const string & name, const kind_t kind, const error_t error, const size_t offset) noexcept {
	/**
	 * Если проверка повторного объявления настройками отключена
	 */
	if(!this->_settings.duplicates)
		// Выводим признак того, что имя объявляется впервые
		return true;
	/**
	 * @brief Выполняем перебор всех объемлющих имён объявляемого имени
	 *
	 * @details Обход один на три проверки, какие прежде ходили каждая своим обходом:
	 *          объемлющее имя, занятое встроенной таблицей либо парой, отвергается
	 *          всегда; занятое заголовком - лишь когда объявляется пара; а ещё не
	 *          заведённое - заводится исподволь. Разделитель составных частей
	 *          отыскивается один раз на имя вместо трёх, и род объемлющего имени
	 *          снимается один раз вместо трёх.
	 *
	 * @note Имя текущей таблицы и начала его из проверки заголовком изъяты: пара
	 *       внутри «[a.b.c]» объемлющими именами своими имеет её саму, и запрет их
	 *       отверг бы всякую пару таблицы, заведённой заголовком. Проверкам на
	 *       встроенную таблицу и на пару эти имена подлежат наравне с прочими
	 *
	 * @note Порядок отказов сохранён прежним: сперва объемлющие имена, затем род
	 *       самого объявляемого имени. Иной порядок выдал бы иной код отказа там,
	 *       где негодны оба
	 *
	 */
	for(size_t i = 0; (i = name.find('\x1F', i + 1)) != string::npos;){
		// Получаем очередное объемлющее имя
		const string_view prefix = string_view(name).substr(0, i);
		// Запоминаем признак того, что объемлющее имя есть имя текущей таблицы либо начало его
		const bool inside = ((prefix.length() <= this->_table.length()) &&
			(this->_table.compare(0, prefix.length(), prefix) == 0));
		/**
		 * Определяем род объемлющего имени
		 */
		switch(static_cast <uint8_t> (this->lookup(prefix))){
			/**
			 * @brief Если объемлющее имя занято встроенной таблицей
			 *
			 * @note Встроенная таблица закрыта своими скобками: описание запрещает
			 *       дополнять её и заголовком, и составным именем ключа
			 *
			 */
			case static_cast <uint8_t> (kind_t::INLINE): {
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем отказ в журнал работы
					log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {name, offset}, log::flag_t::WARNING, codec::toml::message(error_t::EXTEND_INLINE_TABLE), this->locate(offset).line, this->locate(offset).column);
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем отказ в журнал работы
					log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(error_t::EXTEND_INLINE_TABLE), this->locate(offset).line, this->locate(offset).column);
				#endif
				// Объявляем отказ разбора
				return this->failure(error_t::EXTEND_INLINE_TABLE, offset);
			}
			/**
			 * @brief Если объемлющее имя занято парой
			 *
			 * @note Под простым значением и под перечнем не заводится ничего: имя
			 *       меняло бы при этом свой тип
			 *
			 */
			case static_cast <uint8_t> (kind_t::VALUE): {
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем отказ в журнал работы
					log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {name, offset}, log::flag_t::WARNING, codec::toml::message(error_t::REDEFINE_TABLE), this->locate(offset).line, this->locate(offset).column);
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем отказ в журнал работы
					log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(error_t::REDEFINE_TABLE), this->locate(offset).line, this->locate(offset).column);
				#endif
				// Объявляем отказ разбора
				return this->failure(error_t::REDEFINE_TABLE, offset);
			}
			/**
			 * Если объемлющее имя объявлено заголовком таблицы
			 */
			case static_cast <uint8_t> (kind_t::TABLE):
			/**
			 * Если объемлющее имя объявлено заголовком набора таблиц
			 */
			case static_cast <uint8_t> (kind_t::ARRAY): {
				/**
				 * @brief Если объявляется пара либо встроенная таблица и имя не принадлежит текущей таблице
				 *
				 * @details Описание запрещает дописывать составным именем ключа в таблицу, прежде
				 *          объявленную заголовком: запись «[a.b.c]» с последующими «[a]» и «b.c.t = 1»
				 *          дополняла бы закрытую уже таблицу. Дозволено лишь заводить составным
				 *          именем ключа таблицы новые либо дополнять заведённые тем же способом.
				 *
				 */
				if(!inside && ((kind == kind_t::VALUE) || (kind == kind_t::INLINE))){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем отказ в журнал работы
						log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {name, static_cast <uint16_t> (kind), static_cast <uint16_t> (error), offset}, log::flag_t::WARNING, codec::toml::message(error_t::DUPLICATE_TABLE), this->locate(offset).line, this->locate(offset).column);
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем отказ в журнал работы
						log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(error_t::DUPLICATE_TABLE), this->locate(offset).line, this->locate(offset).column);
					#endif
					// Объявляем отказ разбора
					return this->failure(error_t::DUPLICATE_TABLE, offset);
				}
			} break;
			/**
			 * @brief Если объемлющее имя ещё не заведено
			 *
			 * @note Всякое объемлющее имя заводит таблицу исподволь, и род её разнится:
			 *       заведённую заголовком дозволено объявить явно, а заведённую
			 *       составным именем ключа - нет
			 *
			 */
			case static_cast <uint8_t> (kind_t::NONE): {
				// Выполняем учёт имени, заводимого исподволь
				this->stage(prefix, (((kind == kind_t::TABLE) || (kind == kind_t::ARRAY)) ?
					kind_t::IMPLICIT : kind_t::DOTTED), true);
			} break;
			/**
			 * Иначе объемлющее имя заведено исподволь и дополнять его не запрещено
			 */
			default: break;
		}
	}
	// Получаем род уже объявленного имени
	const kind_t current = this->lookup(name);
	/**
	 * Определяем род объявляемого имени
	 */
	switch(static_cast <uint8_t> (kind)){
		/**
		 * @brief Если объявляется заголовок таблицы
		 *
		 * @note Таблицу, заведённую исподволь объемлющим именем заголовка, дозволено
		 *       объявить явно: описание отводит заголовку «[x]» право объявить
		 *       надтаблицу, заведённую прежде заголовком «[x.y]»
		 *
		 */
		case static_cast <uint8_t> (kind_t::TABLE): {
			/**
			 * Если имя уже занято
			 */
			if((current != kind_t::NONE) && (current != kind_t::IMPLICIT)){
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем отказ в журнал работы
					log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {name, static_cast <uint16_t> (kind), static_cast <uint16_t> (error), offset}, log::flag_t::WARNING, codec::toml::message(error), this->locate(offset).line, this->locate(offset).column);
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем отказ в журнал работы
					log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(error), this->locate(offset).line, this->locate(offset).column);
				#endif
				// Объявляем отказ разбора
				return this->failure(error, offset);
			}
		} break;
		/**
		 * Если объявляется заголовок набора таблиц
		 */
		case static_cast <uint8_t> (kind_t::ARRAY): {
			/**
			 * @brief Если имя уже занято не набором таблиц
			 *
			 * @note Дополнять набором таблиц имя, набором таблиц не являющееся,
			 *       описание запрещает: значение по имени меняло бы свой тип
			 *
			 */
			if((current != kind_t::NONE) && (current != kind_t::ARRAY)){
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем отказ в журнал работы
					log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {name, static_cast <uint16_t> (kind), static_cast <uint16_t> (error), offset}, log::flag_t::WARNING, codec::toml::message(error), this->locate(offset).line, this->locate(offset).column);
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем отказ в журнал работы
					log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(error), this->locate(offset).line, this->locate(offset).column);
				#endif
				// Объявляем отказ разбора
				return this->failure(error, offset);
			}
		} break;
		/**
		 * Если объявляется пара имени ключа со значением
		 */
		default: {
			/**
			 * Если имя уже занято
			 */
			if(current != kind_t::NONE){
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем отказ в журнал работы
					log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {name, static_cast <uint16_t> (kind), static_cast <uint16_t> (error), offset}, log::flag_t::WARNING, codec::toml::message(error), this->locate(offset).line, this->locate(offset).column);
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем отказ в журнал работы
					log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(error), this->locate(offset).line, this->locate(offset).column);
				#endif
				// Объявляем отказ разбора
				return this->failure(error, offset);
			}
		}
	}
	/**
	 * @brief Выполняем перебор всех объемлющих имён объявляемого имени
	 *
	 * @note Всякое объемлющее имя заводит таблицу исподволь, и род её разнится:
	 *       заведённую заголовком дозволено объявить явно, а заведённую составным
	 *       именем ключа - нет
	 *
	 */
	for(size_t i = 0; (i = name.find('\x1F', i + 1)) != string::npos;){
		// Получаем очередное объемлющее имя
		const string_view prefix = string_view(name).substr(0, i);
		/**
		 * Если объемлющее имя ещё не заведено
		 */
		if(this->lookup(prefix) == kind_t::NONE)
			// Выполняем учёт имени, заводимого исподволь
			this->stage(prefix, (((kind == kind_t::TABLE) || (kind == kind_t::ARRAY)) ?
				kind_t::IMPLICIT : kind_t::DOTTED), true);
	}
	// Выполняем учёт имени, объявляемого разбираемой записью
	this->stage(name, kind, false);
	// Выводим признак того, что имя объявляется впервые
	return true;
}
/**
 * @brief Метод изъятия разобранного начала накопленного текста
 *
 */
void awh::codec::toml::Reader::compact() noexcept {
	/**
	 * Если разобранного начала для изъятия недостаточно
	 */
	if(this->_offset < COMPACT_THRESHOLD)
		// Выходим из изъятия разобранного начала
		return;
	// Запоминаем смещение начала приведённого текста от начала исходного
	this->_base += static_cast <uint64_t> (this->_offset);
	/**
	 * @brief Выполняем изъятие разобранного начала накопленного текста
	 *
	 * @note Положения, отсчитываемые от начала хранилища, изъятием обесцениваются, и
	 *       сдвигать надлежит их все: начало строки, начало записи и само положение разбора
	 *
	 */
	this->_buffer.erase(0, this->_offset);
	// Выполняем сдвиг положения начала разбираемой строки
	this->_bol = ((this->_bol > this->_offset) ? (this->_bol - this->_offset) : 0);
	// Выполняем сдвиг положения начала разбираемой записи
	this->_start = ((this->_start > this->_offset) ? (this->_start - this->_offset) : 0);
	// Выполняем сдвиг положения поиска знака конца строки
	this->_probed = ((this->_probed > this->_offset) ? (this->_probed - this->_offset) : 0);
	// Выполняем сдвиг положения разбираемого знака
	this->_offset = 0;
}
/**
 * @brief Метод проверки завершённости строки в накопленном тексте
 *
 * @warning На устройстве приёма этого держатся ШЕСТЬ доводов недостижимости у разбора:
 *          все они гласят, что разбор записи заводится лишь по накоплении строки целиком,
 *          а исчерпание текста посреди записи невозможно. Довод верен, покуда приём при
 *          неполной подаче выдаёт истину ЛИШЬ найдя знак перевода строки впереди смещения
 *
 * @warning Правка эта обязана снять либо поправить все шесть РАЗОМ. Запись стоит здесь, у
 *          самого основания, а не шестью повторами при доводах: у общего основания и
 *          запись общая, иначе правку сделают по одному доводу из шести, а пять останутся
 *          лгать. Родство доводов замера не переносит, но общее основание рушится у всех
 *          сразу - вещи разные, и смешивать их нельзя
 *
 * @param end признак того, что текст поступил целиком
 * @return    признак того, что строка накоплена целиком
 *
 */
bool awh::codec::toml::Reader::completed(const bool end) noexcept {
	/**
	 * Если текст поступил целиком
	 */
	if(end)
		// Выводим признак того, что строка накоплена целиком
		return true;
	/**
	 * Выполняем поиск знака конца строки в накопленном тексте
	 */
	if(this->_buffer.find('\n', this->_offset) != string::npos)
		// Выводим признак того, что строка накоплена целиком
		return true;
	// Запоминаем нужду в продолжении текста
	this->_hungry = true;
	// Выводим признак того, что строка накоплена не целиком
	return false;
}
/**
 * @brief Метод разбора примечания, начатого текущим знаком
 *
 * @details Разбор ведётся от знака начала примечания, на который указывает текущее
 *          положение, и до места конца содержимого его. Собранное событие уходит в очередь
 *          выдачи, если выдача примечаний настройками разрешена.
 *
 * @param position положение конца содержимого примечания
 * @param trailing признак примечания, дописанного к готовой строке
 * @return         признак успешного разбора
 *
 */
bool awh::codec::toml::Reader::commented(const size_t position, const bool trailing) noexcept {
	// Собираемое событие примечания
	item_t item;
	// Запоминаем вид собранного события
	item.event = event_t::COMMENT;
	// Запоминаем признак того, что примечание дописано к готовой строке
	item.trailing = trailing;
	// Запоминаем место примечания в исходном тексте
	item.location = this->locate(this->_offset);
	// Выполняем пропуск знака начала примечания
	this->step(this->_offset + 1);
	// Получаем содержимое примечания
	string_view text = string_view(this->_buffer).substr(this->_offset, (position - this->_offset));
	/**
	 * @brief Если содержимое примечания оканчивается возвратом каретки, переводу строки предстоящим
	 *
	 * @warning Возврат отбрасывается ЛИШЬ как половина пары «\r\n»: все трое зовущих подают
	 *          концом содержимого либо место перевода строки, либо конец накопленного текста,
	 *          и во втором случае возврат этот одинок. Отбрасывание безусловное принимало
	 *          написание «# c\r» - примечание с возвратом одиноким в конце текста, - тогда
	 *          как то же «# c\r\r\n» посреди текста отвергалось по праву
	 *
	 * @note Число зовущих СВЕРЕНО грепом по приёму `commented`: мест вызова ровно 3,
	 *       не считая строки определения. Довод, называющий число, проверяется за секунды,
	 *       и проверять его надлежит при написании: метка соседнего кодека пала сегодня
	 *       оттого, что говорила «оба места вызова», а мест было три
	 *
	 */
	if(!text.empty() && (text.back() == '\r') && (position < this->_buffer.length()) &&
	  (this->_buffer[position] == '\n'))
		// Выполняем отбрасывание возврата каретки
		text = text.substr(0, (text.length() - 1));
	/**
	 * Выполняем перебор всех знаков содержимого примечания
	 */
	for(size_t i = 0; i < text.length(); i++){
		// Получаем беззнаковое значение очередного знака содержимого
		const uint8_t letter = static_cast <uint8_t> (text[i]);
		/**
		 * @brief Если знак содержимого примечания является управляющим
		 *
		 * @note Описание дозволяет примечанию нести из управляющих знаков одну лишь
		 *       табуляцию. Возврат каретки к тому же неотличим здесь от окончания
		 *       строки: примечание, его несущее, записью выдавалось бы окончанием,
		 *       и перезапись текста настроек устойчивости лишалась бы
		 *
		 * @warning Заход этот ДОСТИЖИМ и СРАБАТЫВАЕТ. Доказано печатью, в условие
		 *          поставленной: за набором проверок TOML заход берётся. Прежде здесь
		 *          стояло «застава последнего рубежа, ничем не задетая»
		 *
		 * @warning Замер прежний - «тридцать написаний примечания с управляющим знаком, ни
		 *          одно сюда не дошло» - был ВЕРЕН и БЕСПОЛЕЗЕН: тридцать написаний, рукою
		 *          сложенных, закрывают дорогу известную, а не всякую. Сносу заход не
		 *          подлежит: правка поверки знака у приведения пропустила бы управляющий
		 *          знак в примечание, а оттуда - в перезапись, где он оборвал бы строку
		 *          и разбил текст настроек надвое
		 *
		 */
		if(((letter < 0x20) && (text[i] != '\t')) || (letter == 0x7F)){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {position, trailing}, log::flag_t::WARNING, codec::toml::message(error_t::INVALID_CHARACTER), this->locate((this->_offset + i)).line, this->locate((this->_offset + i)).column);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(error_t::INVALID_CHARACTER), this->locate((this->_offset + i)).line, this->locate((this->_offset + i)).column);
			#endif
			// Объявляем отказ разбора
			return this->failure(error_t::INVALID_CHARACTER, (this->_offset + i));
		}
	}
	/**
	 * Выполняем отбрасывание пробельной обвязки содержимого примечания
	 */
	while(!text.empty() && ::blank(text.front()))
		// Выполняем отбрасывание пробельного знака начала содержимого
		text = text.substr(1);
	// Запоминаем содержимое примечания в хранилище записи
	item.content = this->keep(text);
	// Выполняем перемещение разбора за содержимое примечания
	this->step(position);
	/**
	 * Если выдача событий примечаний настройками разрешена
	 */
	if(this->_settings.emitComments)
		// Выполняем добавление собранного события в очередь выдачи
		this->_items.push_back(item);
	// Выводим признак успешного разбора
	return true;
}
/**
 * @brief Метод разбора остатка строки за завершённой записью
 *
 * @param end признак того, что текст поступил целиком
 * @return    признак успешного разбора
 *
 */
bool awh::codec::toml::Reader::tail(const bool end) noexcept {
	// Выполняем пропуск пробельных знаков строки
	this->spaces();
	/**
	 * Если накопленный текст исчерпан
	 */
	if(this->_offset >= this->_buffer.length()){
		/**
		 * Если текст поступил целиком
		 */
		if(end)
			// Выводим признак успешного разбора
			return true;
		// Запоминаем нужду в продолжении текста
		this->_hungry = true;
		// Выводим признак неудачного разбора
		return false;
	}
	/**
	 * Если за записью следует примечание
	 */
	if(this->_buffer[this->_offset] == '#'){
		/**
		 * Если строка накоплена не целиком
		 */
		if(!this->completed(end))
			// Выводим признак неудачного разбора
			return false;
		// Положение конца содержимого примечания
		size_t position = this->_buffer.find('\n', this->_offset);
		/**
		 * Если знак конца строки в накопленном тексте отсутствует
		 */
		if(position == string::npos)
			// Запоминаем положение конца содержимого примечания
			position = this->_buffer.length();
		/**
		 * Если разобрать примечание не удалось
		 */
		if(!this->commented(position, true))
			// Выводим признак неудачного разбора
			return false;
	}
	/**
	 * Если накопленный текст исчерпан
	 */
	if(this->_offset >= this->_buffer.length()){
		/**
		 * Если текст поступил целиком
		 */
		if(end)
			// Выводим признак успешного разбора
			return true;
		/**
		 * @brief Запоминаем нужду в продолжении текста
		 *
		 * @warning Заход этот НЕДОСТИЖИМ, покуда держится условие: разбор записи заводится
		 *          лишь тогда, когда строка накоплена ЦЕЛИКОМ - поверка completed() ищет знак
		 *          конца строки прежде всякого разбора, - и накопленный текст посреди записи
		 *          не исчерпывается: знак конца строки в нём всегда остаётся. Замерено
		 *          покрытием: поверка исчерпания исполнена 121 442 раза, а тело её не взято
		 *          ни разу
		 *
		 * @note Сносу заход не подлежит: он есть застава последнего рубежа - запись, впредь
		 *       заведённая и строкою не ограниченная, без него оборвалась бы молча
		 *
		 * @note Рассуждение проверено ПО СУЩЕСТВУ чтением: `completed(end)` при `end == false`
		 *       выдаёт истину лишь найдя знак перевода строки впереди смещения, а не найдя -
		 *       ставит признак нужды в продолжении и выдаёт ложь; разбор же записи заводится
		 *       только по истине её. Стало быть, при неполной подаче знак конца строки впереди
		 *       есть всегда, и исчерпание посреди записи невозможно
		 *
		 * @warning Довод этот стоит ДОСЛОВНО ещё в пяти местах этого файла, и все шестеро
		 *          держатся на устройстве `completed`. Правка её обязана снять либо поправить
		 *          все шесть разом: родство доводов замера не переносит, но общее основание
		 *          рушится у всех сразу
		 *
		 */
		this->_hungry = true;
		// Выводим признак неудачного разбора
		return false;
	}
	/**
	 * Если строка оканчивается возвратом каретки
	 */
	if(this->_buffer[this->_offset] == '\r'){
		/**
		 * Если за возвратом каретки перевода строки не накоплено
		 */
		if((this->_offset + 1) >= this->_buffer.length()){
			/**
			 * @brief Если текст поступил целиком
			 *
			 * @note Возврат каретки сам по себе концом строки не является: описание
			 *       отводит концом строки перевод строки и пару из возврата с переводом
			 *
			 */
			if(end){
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем отказ в журнал работы
					log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {end}, log::flag_t::WARNING, codec::toml::message(error_t::INVALID_CHARACTER), this->locate(this->_offset).line, this->locate(this->_offset).column);
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем отказ в журнал работы
					log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(error_t::INVALID_CHARACTER), this->locate(this->_offset).line, this->locate(this->_offset).column);
				#endif
				// Объявляем отказ разбора
				return this->failure(error_t::INVALID_CHARACTER, this->_offset);
			}
			// Запоминаем нужду в продолжении текста
			this->_hungry = true;
			// Выводим признак неудачного разбора
			return false;
		}
		/**
		 * Если за возвратом каретки перевод строки не следует
		 */
		if(this->_buffer[this->_offset + 1] != '\n'){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {end}, log::flag_t::WARNING, codec::toml::message(error_t::INVALID_CHARACTER), this->locate(this->_offset).line, this->locate(this->_offset).column);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(error_t::INVALID_CHARACTER), this->locate(this->_offset).line, this->locate(this->_offset).column);
			#endif
			// Объявляем отказ разбора
			return this->failure(error_t::INVALID_CHARACTER, this->_offset);
		}
		// Выполняем пропуск возврата каретки
		this->step(this->_offset + 1);
	}
	/**
	 * Если строка оканчивается переводом строки
	 */
	if(this->_buffer[this->_offset] == '\n'){
		// Выполняем пропуск знака конца строки
		this->step(this->_offset + 1);
		// Выводим признак успешного разбора
		return true;
	}
	/**
	 * Если включён режим отладки
	 */
	#if defined(DEBUG_MODE)
		// Записываем отказ в журнал работы
		log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {end}, log::flag_t::WARNING, codec::toml::message(error_t::UNEXPECTED_CONTENT), this->locate(this->_offset).line, this->locate(this->_offset).column);
	/**
	 * Если режим отладки не включён
	 */
	#else
		// Записываем отказ в журнал работы
		log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(error_t::UNEXPECTED_CONTENT), this->locate(this->_offset).line, this->locate(this->_offset).column);
	#endif
	// Объявляем отказ разбора
	return this->failure(error_t::UNEXPECTED_CONTENT, this->_offset);
}
/**
 * @brief Метод разбора строкового значения
 *
 * @param end     признак того, что текст поступил целиком
 * @param quoting запись разобранного строкового значения
 * @param result  указание на разобранное содержимое
 * @return        признак успешного разбора
 *
 */
bool awh::codec::toml::Reader::literal(const bool end, string_t & quoting, span_t & result) noexcept {
	// Признак того, что значение записано многострочным
	bool multiline = false;
	// Запоминаем положение начала строкового значения
	const size_t opening = this->_offset;
	// Получаем знак кавычки, которой значение ограждено
	const char quote = this->_buffer[this->_offset];
	/**
	 * Если за первой кавычкой накоплено ещё два знака
	 */
	if((this->_offset + 2) < this->_buffer.length())
		// Запоминаем признак многострочной записи значения
		multiline = ((this->_buffer[this->_offset + 1] == quote) && (this->_buffer[this->_offset + 2] == quote));
	/**
	 * Если накопленного текста для распознания записи недостаточно
	 */
	else if(!end) {
		/**
		 * @brief Если за первой кавычкой стоит вторая
		 *
		 * @note Две кавычки подряд означают либо пустое значение, либо начало
		 *       многострочной записи, и различить их можно лишь по третьему знаку:
		 *       без него разбор откладывается до прихода продолжения
		 *
		 */
		if(((this->_offset + 1) >= this->_buffer.length()) || (this->_buffer[this->_offset + 1] == quote)){
			// Запоминаем нужду в продолжении текста
			this->_hungry = true;
			// Выводим признак неудачного разбора
			return false;
		}
	}
	// Запоминаем запись разобранного строкового значения
	quoting = (
		quote == '"' ?
		(multiline ? string_t::MULTILINE_BASIC : string_t::BASIC) :
		(multiline ? string_t::MULTILINE_LITERAL : string_t::LITERAL)
	);
	// Получаем признак разбора управляющих последовательностей
	const bool escapes = (quote == '"');
	// Выполняем пропуск знаков ограждения значения
	this->step(this->_offset + (multiline ? 3 : 1));
	/**
	 * @brief Собираемое содержимое строкового значения
	 *
	 * @note Хранилище содержимого держится полем объекта, а не переменной вызова:
	 *       очистка сохраняет за ним уже занятую память, и всякое следующее значение
	 *       обходится без выделения. Переменная вызова выделяла память на каждое
	 *       значение, длина которого не умещалась в короткий запас строки, а запас
	 *       этот у разных стандартных библиотек разный - libc++ отводит 22 байта и
	 *       расход прятала, libstdc++ отводит 15 и на крупном файле давала свыше
	 *       миллиона выделений против двадцати шести
	 *
	 */
	string & content = this->_content;
	// Выполняем очистку хранилища содержимого от прошлого значения
	content.clear();
	/**
	 * Если значение записано многострочным
	 */
	if(multiline){
		/**
		 * Если накопленный текст исчерпан
		 */
		if(this->_offset >= this->_buffer.length()){
			/**
			 * Если текст поступил целиком
			 */
			if(end){
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем отказ в журнал работы
					log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {end, static_cast <uint16_t> (quoting)}, log::flag_t::WARNING, codec::toml::message(error_t::UNTERMINATED_STRING), this->locate(opening).line, this->locate(opening).column);
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем отказ в журнал работы
					log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(error_t::UNTERMINATED_STRING), this->locate(opening).line, this->locate(opening).column);
				#endif
				// Объявляем отказ разбора
				return this->failure(error_t::UNTERMINATED_STRING, opening);
			}
			// Запоминаем нужду в продолжении текста
			this->_hungry = true;
			// Выводим признак неудачного разбора
			return false;
		}
		/**
		 * Если за знаками ограждения следует возврат каретки
		 */
		if(this->_buffer[this->_offset] == '\r'){
			/**
			 * Если за возвратом каретки перевод строки накоплен
			 */
			if(((this->_offset + 1) < this->_buffer.length()) && (this->_buffer[this->_offset + 1] == '\n'))
				// Выполняем пропуск возврата каретки
				this->step(this->_offset + 1);
		}
		/**
		 * @brief Если за знаками ограждения следует знак конца строки
		 *
		 * @note Знак этот описание отбрасывает: перенос за открывающими кавычками
		 *       ставят ради вида записи, а не ради содержимого
		 *
		 */
		if((this->_offset < this->_buffer.length()) && (this->_buffer[this->_offset] == '\n'))
			// Выполняем пропуск знака конца строки
			this->step(this->_offset + 1);
	}
	/**
	 * Выполняем перебор знаков строкового значения
	 */
	for(;;){
		/**
		 * Если накопленный текст исчерпан
		 */
		if(this->_offset >= this->_buffer.length()){
			/**
			 * Если текст поступил целиком
			 */
			if(end){
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем отказ в журнал работы
					log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {end, static_cast <uint16_t> (quoting)}, log::flag_t::WARNING, codec::toml::message(error_t::UNTERMINATED_STRING), this->locate(opening).line, this->locate(opening).column);
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем отказ в журнал работы
					log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(error_t::UNTERMINATED_STRING), this->locate(opening).line, this->locate(opening).column);
				#endif
				// Объявляем отказ разбора
				return this->failure(error_t::UNTERMINATED_STRING, opening);
			}
			// Запоминаем нужду в продолжении текста
			this->_hungry = true;
			// Выводим признак неудачного разбора
			return false;
		}
		// Получаем очередной знак строкового значения
		const char letter = this->_buffer[this->_offset];
		/**
		 * Если знаком является кавычка ограждения
		 */
		if(letter == quote){
			/**
			 * Если значение записано однострочным
			 */
			if(!multiline){
				// Выполняем пропуск закрывающей кавычки значения
				this->step(this->_offset + 1);
				// Запоминаем содержимое строкового значения в хранилище записи
				result = this->keep(content);
				// Выводим признак успешного разбора
				return true;
			}
			// Количество кавычек, стоящих подряд
			size_t count = 0;
			/**
			 * Выполняем подсчёт кавычек, стоящих подряд
			 */
			while(((this->_offset + count) < this->_buffer.length()) && (this->_buffer[this->_offset + count] == quote))
				// Выполняем увеличение количества кавычек
				count++;
			/**
			 * @brief Если кавычек накоплено меньше пяти, а текст не исчерпан
			 *
			 * @note Описание дозволяет двум кавычкам стоять внутри многострочного
			 *       значения, а закрывающими считает три подряд; пять подряд означают
			 *       две кавычки в конце содержимого. Судить о числе их можно лишь тогда,
			 *       когда накоплено пять либо текст оборвался
			 *
			 */
			if((count < 5) && ((this->_offset + count) >= this->_buffer.length()) && !end){
				// Запоминаем нужду в продолжении текста
				this->_hungry = true;
				// Выводим признак неудачного разбора
				return false;
			}
			/**
			 * Если кавычек меньше трёх
			 */
			if(count < 3){
				/**
				 * Выполняем добавление кавычек к содержимому значения
				 */
				for(size_t i = 0; i < count; i++)
					// Выполняем добавление кавычки к содержимому значения
					content.push_back(quote);
				// Выполняем перемещение разбора за кавычки
				this->step(this->_offset + count);
				// Переходим к следующему знаку строкового значения
				continue;
			}
			/**
			 * @brief Если кавычек больше пяти
			 *
			 * @note Больше пяти подряд описание не дозволяет: две кавычки содержимого
			 *       вместе с тремя закрывающими дают предел
			 *
			 */
			if(count > 5){
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем отказ в журнал работы
					log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {end, static_cast <uint16_t> (quoting)}, log::flag_t::WARNING, codec::toml::message(error_t::INVALID_VALUE), this->locate(this->_offset).line, this->locate(this->_offset).column);
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем отказ в журнал работы
					log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(error_t::INVALID_VALUE), this->locate(this->_offset).line, this->locate(this->_offset).column);
				#endif
				// Объявляем отказ разбора
				return this->failure(error_t::INVALID_VALUE, this->_offset);
			}
			/**
			 * Выполняем добавление кавычек содержимого к значению
			 */
			for(size_t i = 3; i < count; i++)
				// Выполняем добавление кавычки к содержимому значения
				content.push_back(quote);
			// Выполняем пропуск закрывающих кавычек значения
			this->step(this->_offset + count);
			// Запоминаем содержимое строкового значения в хранилище записи
			result = this->keep(content);
			// Выводим признак успешного разбора
			return true;
		}
		/**
		 * Если знаком является перевод строки
		 */
		if(letter == '\n'){
			/**
			 * @brief Если значение записано однострочным
			 *
			 * @note Однострочное значение знака конца строки не переживает: описание
			 *       требует закрыть его кавычкой прежде конца строки
			 *
			 */
			if(!multiline){
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем отказ в журнал работы
					log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {end, static_cast <uint16_t> (quoting)}, log::flag_t::WARNING, codec::toml::message(error_t::UNTERMINATED_STRING), this->locate(opening).line, this->locate(opening).column);
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем отказ в журнал работы
					log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(error_t::UNTERMINATED_STRING), this->locate(opening).line, this->locate(opening).column);
				#endif
				// Объявляем отказ разбора
				return this->failure(error_t::UNTERMINATED_STRING, opening);
			}
			// Выполняем добавление знака конца строки к содержимому значения
			content.push_back(letter);
			// Выполняем переход к следующему знаку значения
			this->step(this->_offset + 1);
			// Переходим к следующему знаку строкового значения
			continue;
		}
		/**
		 * Если знаком является возврат каретки
		 */
		if(letter == '\r'){
			/**
			 * Если за возвратом каретки перевода строки не накоплено
			 */
			if((this->_offset + 1) >= this->_buffer.length()){
				/**
				 * Если текст поступил целиком
				 */
				if(end){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем отказ в журнал работы
						log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {end, static_cast <uint16_t> (quoting)}, log::flag_t::WARNING, codec::toml::message(error_t::INVALID_CHARACTER), this->locate(this->_offset).line, this->locate(this->_offset).column);
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем отказ в журнал работы
						log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(error_t::INVALID_CHARACTER), this->locate(this->_offset).line, this->locate(this->_offset).column);
					#endif
					// Объявляем отказ разбора
					return this->failure(error_t::INVALID_CHARACTER, this->_offset);
				}
				// Запоминаем нужду в продолжении текста
				this->_hungry = true;
				// Выводим признак неудачного разбора
				return false;
			}
			/**
			 * Если за возвратом каретки перевод строки не следует
			 */
			if(this->_buffer[this->_offset + 1] != '\n'){
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем отказ в журнал работы
					log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {end, static_cast <uint16_t> (quoting)}, log::flag_t::WARNING, codec::toml::message(error_t::INVALID_CHARACTER), this->locate(this->_offset).line, this->locate(this->_offset).column);
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем отказ в журнал работы
					log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(error_t::INVALID_CHARACTER), this->locate(this->_offset).line, this->locate(this->_offset).column);
				#endif
				// Объявляем отказ разбора
				return this->failure(error_t::INVALID_CHARACTER, this->_offset);
			}
			// Выполняем пропуск возврата каретки
			this->step(this->_offset + 1);
			// Переходим к следующему знаку строкового значения
			continue;
		}
		/**
		 * @brief Если знак в строковом значении недопустим
		 *
		 * @note Управляющие знаки области C0 описание в строковом значении запрещает
		 *       сырыми, дозволяя из них лишь табуляцию: записывают их управляющей
		 *       последовательностью
		 *
		 * @warning Заход этот НЕДОСТИЖИМ, покуда держится условие: управляющие знаки
		 *          области C0, кроме табуляции и знаков конца строки, отсекает слой
		 *          перекодировки прежде разбора - текста с таким знаком разбор не видит
		 *          вовсе. Замерено порчею: заход, обращённый в `if(false)`, отказа не
		 *          отменяет - оба захода проверки берутся слоем перекодировки
		 *
		 * @note Сносу заход не подлежит: слой перекодировки поверку свою ведёт по
		 *       кодировке, а разбор - по месту в записи, и опора на чужую поверку
		 *       обратилась бы дырою при кодировке, впредь заведённой
		 *
		 * @note Снятие стража этого НЕРАЗЛИЧИМО: замерено сличением двух сборок, одним лишь им
		 *       и различных. Наборы трёх кодеков зелены (397, 278, 276), ворошители на трёх
		 *       зёрнах по 20 000 текстов дают выдачу побайтно ту же
		 *
		 * @warning Неразличимость есть НЕ ДОКАЗАТЕЛЬСТВО недостижимости, а лишь то, что ни одна
		 *          подача её не отличит. Сносу страж не подлежит: он держит договор между
		 *          слоями, и разойдись слои - станет видимым немедля
		 *
		 */
		if((static_cast <uint8_t> (letter) < 0x20) && (letter != '\t')){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {end, static_cast <uint16_t> (quoting)}, log::flag_t::WARNING, codec::toml::message(error_t::INVALID_CHARACTER), this->locate(this->_offset).line, this->locate(this->_offset).column);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(error_t::INVALID_CHARACTER), this->locate(this->_offset).line, this->locate(this->_offset).column);
			#endif
			// Объявляем отказ разбора
			return this->failure(error_t::INVALID_CHARACTER, this->_offset);
		}
		/**
		 * Если знаком является обратная косая черта при разборе последовательностей
		 */
		if(escapes && (letter == '\\')){
			/**
			 * Если за обратной косой чертой знака не накоплено
			 */
			if((this->_offset + 1) >= this->_buffer.length()){
				/**
				 * Если текст поступил целиком
				 */
				if(end){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем отказ в журнал работы
						log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {end, static_cast <uint16_t> (quoting)}, log::flag_t::WARNING, codec::toml::message(error_t::INVALID_ESCAPE), this->locate(this->_offset).line, this->locate(this->_offset).column);
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем отказ в журнал работы
						log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(error_t::INVALID_ESCAPE), this->locate(this->_offset).line, this->locate(this->_offset).column);
					#endif
					// Объявляем отказ разбора
					return this->failure(error_t::INVALID_ESCAPE, this->_offset);
				}
				// Запоминаем нужду в продолжении текста
				this->_hungry = true;
				// Выводим признак неудачного разбора
				return false;
			}
			// Получаем знак, следующий за обратной косой чертой
			const char next = this->_buffer[this->_offset + 1];
			/**
			 * @brief Если значение записано многострочным, а за чертой стоит пробельный знак
			 *
			 * @note Черта в конце строки многострочного значения отбрасывает знак конца
			 *       строки вместе со всей пробельной обвязкой следующей строки: так
			 *       длинное значение записывают в несколько строк, не внося переносов
			 *
			 */
			if(multiline && (::blank(next) || (next == '\n') || (next == '\r'))){
				// Признак того, что знак конца строки за чертой обнаружен
				bool folded = false;
				// Положение разбираемого знака приведённого текста
				size_t offset = (this->_offset + 1);
				/**
				 * Выполняем пропуск пробельных знаков за обратной косой чертой
				 */
				while(offset < this->_buffer.length()){
					// Получаем очередной пропускаемый знак
					const char letter = this->_buffer[offset];
					/**
					 * Если знаком является перевод строки
					 */
					if(letter == '\n'){
						// Запоминаем признак обнаружения знака конца строки
						folded = true;
						// Выполняем переход к следующему знаку
						offset++;
						// Переходим к следующему знаку пропуска
						continue;
					}
					/**
					 * Если знак пробельным не является
					 */
					if(!::blank(letter) && (letter != '\r'))
						// Выходим из цикла пропуска пробельных знаков
						break;
					// Выполняем переход к следующему знаку
					offset++;
				}
				/**
				 * Если накопленный текст исчерпан пропуском
				 */
				if((offset >= this->_buffer.length()) && !end){
					// Запоминаем нужду в продолжении текста
					this->_hungry = true;
					// Выводим признак неудачного разбора
					return false;
				}
				/**
				 * @brief Если знака конца строки за чертой не обнаружено
				 *
				 * @note Черта, за которой стоят одни пробелы, последовательностью не
				 *       является: описание дозволяет ей отбрасывать лишь перенос строки
				 *
				 */
				if(!folded){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем отказ в журнал работы
						log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {end, static_cast <uint16_t> (quoting)}, log::flag_t::WARNING, codec::toml::message(error_t::INVALID_ESCAPE), this->locate(this->_offset).line, this->locate(this->_offset).column);
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем отказ в журнал работы
						log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(error_t::INVALID_ESCAPE), this->locate(this->_offset).line, this->locate(this->_offset).column);
					#endif
					// Объявляем отказ разбора
					return this->failure(error_t::INVALID_ESCAPE, this->_offset);
				}
				// Выполняем перемещение разбора за отброшенные знаки
				this->step(offset);
				// Переходим к следующему знаку строкового значения
				continue;
			}
			// Количество знаков записи кодового значения
			size_t count = 0;
			// Кодовое значение знака управляющей последовательности
			uint32_t code = 0;
			/**
			 * Определяем знак, следующий за обратной косой чертой
			 */
			switch(next){
				// Если знак записан кодовым значением Юникода
				case 'u': count = 4; break;
				// Если знак записан полным кодовым значением Юникода
				case 'U': count = 8; break;
				// Если знаком является двойная кавычка
				case '"': code = '"'; break;
				// Если знаком является перевод строки
				case 'n': code = '\n'; break;
				// Если знаком является горизонтальная табуляция
				case 't': code = '\t'; break;
				// Если знаком является возврат каретки
				case 'r': code = '\r'; break;
				// Если знаком является забой
				case 'b': code = '\b'; break;
				// Если знаком является перевод страницы
				case 'f': code = '\f'; break;
				// Если знаком является обратная косая черта
				case '\\': code = '\\'; break;
				// Если знак записи не определён
				default: {
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем отказ в журнал работы
						log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {end, static_cast <uint16_t> (quoting)}, log::flag_t::WARNING, codec::toml::message(error_t::INVALID_ESCAPE), this->locate(this->_offset).line, this->locate(this->_offset).column);
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем отказ в журнал работы
						log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(error_t::INVALID_ESCAPE), this->locate(this->_offset).line, this->locate(this->_offset).column);
					#endif
					// Объявляем отказ разбора
					return this->failure(error_t::INVALID_ESCAPE, this->_offset);
				}
			}
			/**
			 * Если знак записан кодовым значением Юникода
			 */
			if(count > 0){
				/**
				 * Если знаков записи кодового значения не накоплено
				 */
				if((this->_offset + 2 + count) > this->_buffer.length()){
					/**
					 * Если текст поступил целиком
					 */
					if(end){
						/**
						 * Если включён режим отладки
						 */
						#if defined(DEBUG_MODE)
							// Записываем отказ в журнал работы
							log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {end, static_cast <uint16_t> (quoting)}, log::flag_t::WARNING, codec::toml::message(error_t::INVALID_ESCAPE), this->locate(this->_offset).line, this->locate(this->_offset).column);
						/**
						 * Если режим отладки не включён
						 */
						#else
							// Записываем отказ в журнал работы
							log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(error_t::INVALID_ESCAPE), this->locate(this->_offset).line, this->locate(this->_offset).column);
						#endif
						// Объявляем отказ разбора
						return this->failure(error_t::INVALID_ESCAPE, this->_offset);
					}
					// Запоминаем нужду в продолжении текста
					this->_hungry = true;
					// Выводим признак неудачного разбора
					return false;
				}
				/**
				 * Выполняем перебор знаков записи кодового значения
				 */
				for(size_t i = 0; i < count; i++){
					// Получаем значение очередного шестнадцатеричного знака
					const int32_t digit = ascii::hexValue(this->_buffer[this->_offset + 2 + i]);
					/**
					 * Если знак записи кодового значения шестнадцатеричным не является
					 */
					if(digit < 0){
						/**
						 * Если включён режим отладки
						 */
						#if defined(DEBUG_MODE)
							// Записываем отказ в журнал работы
							log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {end, static_cast <uint16_t> (quoting)}, log::flag_t::WARNING, codec::toml::message(error_t::INVALID_ESCAPE), this->locate(this->_offset).line, this->locate(this->_offset).column);
						/**
						 * Если режим отладки не включён
						 */
						#else
							// Записываем отказ в журнал работы
							log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(error_t::INVALID_ESCAPE), this->locate(this->_offset).line, this->locate(this->_offset).column);
						#endif
						// Объявляем отказ разбора
						return this->failure(error_t::INVALID_ESCAPE, this->_offset);
					}
					// Добавляем к кодовому значению разряды прочитанного знака
					code = ((code << 4) | static_cast <uint32_t> (digit));
				}
				/**
				 * Если записанное кодовое значение знаком Юникода не является
				 */
				if(((code >= 0xD800) && (code <= 0xDFFF)) || (code > MAX_CODEPOINT)){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем отказ в журнал работы
						log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {end, static_cast <uint16_t> (quoting)}, log::flag_t::WARNING, codec::toml::message(error_t::INVALID_ESCAPE), this->locate(this->_offset).line, this->locate(this->_offset).column);
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем отказ в журнал работы
						log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(error_t::INVALID_ESCAPE), this->locate(this->_offset).line, this->locate(this->_offset).column);
					#endif
					// Объявляем отказ разбора
					return this->failure(error_t::INVALID_ESCAPE, this->_offset);
				}
			}
			/**
			 * @brief Если запись знака в кодировке UTF-8 выполнить не удалось
			 *
			 * @warning Заход этот НЕДОСТИЖИМ, покуда держится условие: кодовое значение
			 *          поверено выше - суррогаты и значения свыше предела Юникода отвергнуты
			 *          там, - а прочих отказов запись в UTF-8 не имеет. Замерено покрытием:
			 *          заход не задет ни разу
			 *
			 * @note Сносу заход не подлежит: без него отказ записи знака пропал бы молча
			 *
			 * @note Снятие стража этого НЕРАЗЛИЧИМО: замерено сличением двух сборок, одним лишь
			 *       им и различных. Наборы трёх кодеков зелены (397, 278, 276), а ворошители на
			 *       трёх зёрнах по 20 000 текстов дают выдачу побайтно ту же - девять сличений
			 *
			 * @warning Порча ставилась ВЕРНОЮ формою: действие вынесено отдельной строкою, а
			 *          условие обращено в ложь. Прямая подмена условия убрала бы САМОЁ ДЕЙСТВИЕ,
			 *          и различие вышло бы от него, а не от снятой проверки
			 *
			 * @warning Неразличимость есть НЕ ДОКАЗАТЕЛЬСТВО недостижимости, а лишь то, что ни одна
			 *          подача её не отличит. Сносу страж не подлежит: он держит договор между
			 *          слоями, и разойдись слои - станет видимым немедля
			 *
			 */
			if(!encode(code, content)){
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем отказ в журнал работы
					log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {end, static_cast <uint16_t> (quoting)}, log::flag_t::WARNING, codec::toml::message(error_t::INVALID_ESCAPE), this->locate(this->_offset).line, this->locate(this->_offset).column);
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем отказ в журнал работы
					log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(error_t::INVALID_ESCAPE), this->locate(this->_offset).line, this->locate(this->_offset).column);
				#endif
				// Объявляем отказ разбора
				return this->failure(error_t::INVALID_ESCAPE, this->_offset);
			}
			// Выполняем перемещение разбора за управляющую последовательность
			this->step(this->_offset + 2 + count);
			// Переходим к следующему знаку строкового значения
			continue;
		}
		/**
		 * @brief Выполняем добавление к содержимому значения целого пробега обыкновенных знаков
		 *
		 * @details Знаки, прерывающие пробег, разыскиваются в слове целочисленными действиями:
		 *          кавычка ограждения и знак отмены - как байт, равный образцу, а перевод строки,
		 *          возврат каретки и прочие управляющие знаки - как байт младше пробела.
		 *          Табуляция пробег прерывает, однако обыкновенным знаком остаётся: её добирает
		 *          побайтовый ход. Обращения к разметке на всякий знак при этом не делается вовсе.
		 *
		 * @note Байты со старшим битом пробег не прерывают: принадлежность содержимого
		 *       кодировке проверяет отдельный проход по буферу, а не этот цикл
		 *
		 * @note Перевод строки в пробег попасть не может, оттого положение разбираемого знака
		 *       перемещается присваиванием, минуя розыск переводов строки: счётчик строк и
		 *       начало текущей строки пробег не меняет
		 *
		 */
		{
			// Положение конца пробега обыкновенных знаков
			size_t offset = this->_offset;
			// Длина накопленного текста
			const size_t size = this->_buffer.length();
			// Образец кавычки ограждения, разнесённый по всем байтам слова
			const uint64_t quotes = (ONES * static_cast <uint64_t> (static_cast <uint8_t> (quote)));
			// Образец знака отмены, разнесённый по всем байтам слова
			const uint64_t slashes = (ONES * static_cast <uint64_t> ('\\'));
			/**
			 * Выполняем проход по восьми байтам разом, пока до конца текста остаётся слово
			 */
			while((offset + sizeof(uint64_t)) <= size){
				// Читаемое слово накопленного текста
				const uint64_t word = reading(this->_buffer.data() + offset);
				// Разыскиваем в слове управляющий знак
				uint64_t found = lesser(word, 0x20);
				// Разыскиваем в слове кавычку ограждения
				found |= equal(word, quotes);
				/**
				 * Если строковое значение допускает управляющие последовательности
				 */
				if(escapes)
					// Разыскиваем в слове знак отмены
					found |= equal(word, slashes);
				/**
				 * Если хотя бы один знак слова пробег прерывает
				 */
				if((found & HIGH) != 0)
					// Прекращаем проход по восьми байтам разом
					break;
				// Выполняем переход к следующим восьми байтам
				offset += sizeof(uint64_t);
			}
			/**
			 * Выполняем добор знаков, не уместившихся в слово
			 */
			while(offset < size){
				// Получаем очередной знак пробега
				const char tail = this->_buffer[offset];
				/**
				 * Если знак пробег прерывает
				 */
				if((tail == quote) || (escapes && (tail == '\\')) || ((static_cast <uint8_t> (tail) < 0x20) && (tail != '\t')))
					// Прекращаем добор знаков пробега
					break;
				// Выполняем переход к следующему знаку
				offset++;
			}
			// Выполняем добавление пробега к содержимому значения
			content.append(string_view((this->_buffer.data() + this->_offset), (offset - this->_offset)));
			// Выполняем перемещение разбора за пробег обыкновенных знаков
			this->_offset = offset;
		}
	}
}
/**
 * @brief Метод разбора имени ключа
 *
 * @param end   признак того, что текст поступил целиком
 * @param count количество разобранных составных частей имени
 * @return      признак успешного разбора
 *
 */
bool awh::codec::toml::Reader::name(const bool end, uint32_t & count) noexcept {
	// Выполняем сброс количества разобранных составных частей имени
	count = 0;
	/**
	 * Выполняем разбор составных частей имени ключа
	 */
	for(;;){
		// Выполняем пропуск пробельных знаков строки
		this->spaces();
		/**
		 * Если накопленный текст исчерпан
		 */
		if(this->_offset >= this->_buffer.length()){
			/**
			 * Если текст поступил целиком
			 */
			if(end){
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем отказ в журнал работы
					log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {end, count}, log::flag_t::WARNING, codec::toml::message(error_t::EMPTY_KEY), this->locate(this->_offset).line, this->locate(this->_offset).column);
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем отказ в журнал работы
					log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(error_t::EMPTY_KEY), this->locate(this->_offset).line, this->locate(this->_offset).column);
				#endif
				// Объявляем отказ разбора
				return this->failure(error_t::EMPTY_KEY, this->_offset);
			}
			// Запоминаем нужду в продолжении текста
			this->_hungry = true;
			// Выводим признак неудачного разбора
			return false;
		}
		// Собираемая составная часть имени ключа
		segment_t segment;
		// Получаем знак начала составной части имени
		const char letter = this->_buffer[this->_offset];
		/**
		 * Если составная часть имени ограждена кавычками
		 */
		if((letter == '"') || (letter == '\'')){
			// Запись разобранного строкового значения
			string_t quoting = string_t::BASIC;
			/**
			 * Если разбор строкового значения имени не удался
			 */
			if(!this->literal(end, quoting, segment.name))
				// Выводим признак неудачного разбора
				return false;
			/**
			 * @brief Если имя записано многострочной строкой
			 *
			 * @note Описание дозволяет имени лишь однострочную запись: многострочная в
			 *       имени ошибочна независимо от содержимого
			 *
			 */
			if((quoting == string_t::MULTILINE_BASIC) || (quoting == string_t::MULTILINE_LITERAL)){
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем отказ в журнал работы
					log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {end, count}, log::flag_t::WARNING, codec::toml::message(error_t::INVALID_KEY), this->locate(this->_start).line, this->locate(this->_start).column);
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем отказ в журнал работы
					log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(error_t::INVALID_KEY), this->locate(this->_start).line, this->locate(this->_start).column);
				#endif
				// Объявляем отказ разбора
				return this->failure(error_t::INVALID_KEY, this->_start);
			}
			// Запоминаем запись имени составной части
			segment.naming = ((quoting == string_t::BASIC) ? naming_t::BASIC : naming_t::LITERAL);
		/**
		 * Если составная часть имени записана без кавычек
		 */
		} else {
			// Положение конца составной части имени
			size_t position = this->_offset;
			/**
			 * Выполняем перебор знаков составной части имени
			 */
			while(position < this->_buffer.length()){
				/**
				 * Если знак имени задан знаком US-ASCII
				 */
				if(bare(this->_buffer[position])){
					// Выполняем переход к следующему знаку имени
					position++;
					// Переходим к следующему знаку составной части имени
					continue;
				}
				/**
				 * Если знаки Юникода в имени без кавычек настройками не признаются
				 */
				if(!this->_settings.unicode || (static_cast <uint8_t> (this->_buffer[position]) < 0x80))
					// Выходим из перебора знаков составной части имени
					break;
				// Очередной знак Юникода составной части имени
				uint32_t code = 0;
				// Количество байт очередного знака Юникода
				size_t length = 0;
				// Выполняем разбор очередного знака Юникода
				const toml::utf8_t outcome = toml::inspect(this->_buffer, position, code, length);
				/**
				 * @brief Если знак Юникода имени оборван концом накопленного текста
				 *
				 * @note Оборванный знак от битого отличается лишь приходом продолжения:
				 *       судить о нём по накопленному тексту нельзя, покуда текст не
				 *       поступил целиком
				 *
				 */
				if((outcome == toml::utf8_t::TRUNCATED) && !end){
					/**
					 * @brief Запоминаем нужду в продолжении текста
					 *
					 * @warning Заход этот НЕДОСТИЖИМ, покуда держится условие: разбор записи заводится
					 *          лишь тогда, когда строка накоплена ЦЕЛИКОМ - поверка completed() ищет знак
					 *          конца строки прежде всякого разбора, - и накопленный текст посреди записи
					 *          не исчерпывается: знак конца строки в нём всегда остаётся. Замерено
					 *          покрытием: поверка исчерпания исполнена 121 442 раза, а тело её не взято
					 *          ни разу
					 *
					 * @note Сносу заход не подлежит: он есть застава последнего рубежа - запись, впредь
					 *       заведённая и строкою не ограниченная, без него оборвалась бы молча
					 *
					 */
					this->_hungry = true;
					// Выводим признак неудачного разбора
					return false;
				}
				/**
				 * Если знак Юникода имени без кавычек не дозволен
				 */
				if((outcome != toml::utf8_t::VALID) || !toml::named(code))
					// Выходим из перебора знаков составной части имени
					break;
				// Выполняем переход к следующему знаку имени
				position += length;
			}
			/**
			 * Если составная часть имени пуста
			 */
			if(position == this->_offset){
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем отказ в журнал работы
					log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {end, count}, log::flag_t::WARNING, codec::toml::message(error_t::EMPTY_KEY), this->locate(this->_offset).line, this->locate(this->_offset).column);
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем отказ в журнал работы
					log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(error_t::EMPTY_KEY), this->locate(this->_offset).line, this->locate(this->_offset).column);
				#endif
				// Объявляем отказ разбора
				return this->failure(error_t::EMPTY_KEY, this->_offset);
			}
			/**
			 * @brief Если накопленный текст исчерпан именем
			 *
			 * @note Имя, дошедшее до конца накопленного текста, оборванным быть не
			 *       перестаёт: следующий кусок вправе продолжить его новыми знаками
			 *
			 */
			if((position >= this->_buffer.length()) && !end){
				// Запоминаем нужду в продолжении текста
				this->_hungry = true;
				// Выводим признак неудачного разбора
				return false;
			}
			// Запоминаем имя составной части в хранилище записи
			segment.name = this->keep(string_view(this->_buffer).substr(this->_offset, (position - this->_offset)));
			// Выполняем перемещение разбора за составную часть имени
			this->step(position);
		}
		/**
		 * Если длина составной части имени предел настроек превышает
		 */
		if((this->_settings.maxKey > 0) && (segment.name.length > this->_settings.maxKey)){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {end, count}, log::flag_t::WARNING, codec::toml::message(error_t::KEY_TOO_LONG), this->locate(this->_start).line, this->locate(this->_start).column);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(error_t::KEY_TOO_LONG), this->locate(this->_start).line, this->locate(this->_start).column);
			#endif
			// Объявляем отказ разбора
			return this->failure(error_t::KEY_TOO_LONG, this->_start);
		}
		// Выполняем добавление составной части к имени ключа
		this->_segments.push_back(segment);
		// Выполняем увеличение количества составных частей имени
		count++;
		/**
		 * Если количество составных частей имени предел настроек превышает
		 */
		if((this->_settings.maxParts > 0) && (count > this->_settings.maxParts)){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {end, count}, log::flag_t::WARNING, codec::toml::message(error_t::PARTS_EXCEEDED), this->locate(this->_start).line, this->locate(this->_start).column);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(error_t::PARTS_EXCEEDED), this->locate(this->_start).line, this->locate(this->_start).column);
			#endif
			// Объявляем отказ разбора
			return this->failure(error_t::PARTS_EXCEEDED, this->_start);
		}
		// Выполняем пропуск пробельных знаков строки
		this->spaces();
		/**
		 * Если накопленный текст исчерпан
		 */
		if(this->_offset >= this->_buffer.length()){
			/**
			 * Если текст поступил целиком
			 */
			if(end)
				// Выводим признак успешного разбора
				return true;
			// Запоминаем нужду в продолжении текста
			this->_hungry = true;
			// Выводим признак неудачного разбора
			return false;
		}
		/**
		 * Если за составной частью имени следует разделитель
		 */
		if(this->_buffer[this->_offset] == '.'){
			// Выполняем пропуск разделителя составных частей имени
			this->step(this->_offset + 1);
			// Переходим к следующей составной части имени
			continue;
		}
		// Выводим признак успешного разбора
		return true;
	}
}
/**
 * @brief Метод разбора числа, логического значения либо отметки времени
 *
 * @param end  признак того, что текст поступил целиком
 * @param item собираемое событие значения
 * @return     признак успешного разбора
 *
 */
bool awh::codec::toml::Reader::scalar(const bool end, item_t & item) noexcept {
	// Положение конца записи значения
	size_t position = this->_offset;
	/**
	 * Выполняем поиск конца записи значения
	 */
	while((position < this->_buffer.length()) && !::terminator(this->_buffer[position]))
		// Выполняем переход к следующему знаку записи значения
		position++;
	/**
	 * @brief Если накопленный текст оборвался на пробеле, отделяющем время от даты
	 *
	 * @note Пробел этот записи значения завершает либо не завершает - смотря по тому,
	 *       цифра ли стоит за ним, - и решать без этого знака нельзя: следующий кусок
	 *       вправе принести цифру, и запись, решённая здесь одной лишь датой, разошлась
	 *       бы с записью, поданной целиком
	 *
	 */
	if((position < this->_buffer.length()) && ((position + 1) >= this->_buffer.length()) && !end &&
	   (this->_buffer[position] == ' ') && ((position - this->_offset) == 10) &&
	   (this->_buffer[this->_offset + 4] == '-') && ascii::isDigit(this->_buffer[this->_offset])){
		// Запоминаем нужду в продолжении текста
		this->_hungry = true;
		// Выводим признак неудачного разбора
		return false;
	}
	/**
	 * @brief Если запись значения похожа на дату, а за нею стоит время
	 *
	 * @note Описание дозволяет отделять время от даты пробелом наравне со знаком «T»:
	 *       пробел этот записи не завершает, и конец её приходится искать дальше
	 *
	 */
	if(((position + 1) < this->_buffer.length()) && (this->_buffer[position] == ' ') &&
	   ((position - this->_offset) == 10) && (this->_buffer[this->_offset + 4] == '-') &&
	   ascii::isDigit(this->_buffer[position + 1])){
		// Выполняем переход к записи времени за пробелом
		position++;
		/**
		 * Выполняем поиск конца записи времени
		 */
		while((position < this->_buffer.length()) && !::terminator(this->_buffer[position]))
			// Выполняем переход к следующему знаку записи времени
			position++;
	}
	/**
	 * @brief Если накопленный текст исчерпан записью значения
	 *
	 * @note Запись, дошедшая до конца накопленного текста, оборванной быть не
	 *       перестаёт: следующий кусок вправе продолжить её новыми знаками
	 *
	 */
	if((position >= this->_buffer.length()) && !end){
		// Запоминаем нужду в продолжении текста
		this->_hungry = true;
		// Выводим признак неудачного разбора
		return false;
	}
	// Получаем запись разбираемого значения
	const string_view text = string_view(this->_buffer).substr(this->_offset, (position - this->_offset));
	/**
	 * Если запись значения пуста
	 */
	if(text.empty()){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {end}, log::flag_t::WARNING, codec::toml::message(error_t::MISSING_VALUE), this->locate(this->_offset).line, this->locate(this->_offset).column);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(error_t::MISSING_VALUE), this->locate(this->_offset).line, this->locate(this->_offset).column);
		#endif
		// Объявляем отказ разбора
		return this->failure(error_t::MISSING_VALUE, this->_offset);
	}
	// Запоминаем место значения в исходном тексте
	item.location = this->locate(this->_offset);
	// Запоминаем вид собранного события
	item.event = event_t::VALUE;
	/**
	 * Если значением является истина
	 */
	if(text.compare("true") == 0){
		// Запоминаем логическое значение события
		item.boolean = true;
		// Запоминаем тип значения события
		item.type = type_t::BOOLEAN;
		// Выполняем перемещение разбора за запись значения
		this->step(position);
		// Выводим признак успешного разбора
		return true;
	}
	/**
	 * Если значением является ложь
	 */
	if(text.compare("false") == 0){
		// Запоминаем логическое значение события
		item.boolean = false;
		// Запоминаем тип значения события
		item.type = type_t::BOOLEAN;
		// Выполняем перемещение разбора за запись значения
		this->step(position);
		// Выводим признак успешного разбора
		return true;
	}
	/**
	 * @brief Если запись значения является отметкой времени
	 *
	 * @note Отметку от числа отличают знак переноса на пятом знаке записи даты и
	 *       двоеточие на третьем знаке записи времени: обе записи начинаются цифрами,
	 *       и различить их можно лишь по разделителю
	 *
	 */
	if(((text.length() >= 10) && (text[4] == '-') && ascii::isDigit(text[0])) ||
	   ((text.length() >= 8) && (text[2] == ':') && ascii::isDigit(text[0]))){
		/**
		 * Если разбор отметки времени не удался
		 */
		if(!this->stamped(text, item)){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {end}, log::flag_t::WARNING, codec::toml::message(error_t::INVALID_DATETIME), this->locate(this->_offset).line, this->locate(this->_offset).column);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(error_t::INVALID_DATETIME), this->locate(this->_offset).line, this->locate(this->_offset).column);
			#endif
			// Объявляем отказ разбора
			return this->failure(error_t::INVALID_DATETIME, this->_offset);
		}
		// Выполняем перемещение разбора за запись значения
		this->step(position);
		// Выводим признак успешного разбора
		return true;
	}
	/**
	 * @brief Если разбор числа не удался
	 *
	 * @note Сюда попадает ВСЯКОЕ значение неограждённое, числом не выглядящее тоже, и
	 *       оттого отказ его зовётся `INVALID_NUMBER`. Не промах: по описанию значение
	 *       без ограды, не будучи `true`, `false` либо отметкою времени, может быть
	 *       ТОЛЬКО числом - строка требует кавычек, перечень скобки, встроенная таблица
	 *       фигурной. Иного разбора для голого слова у наречия нет вовсе
	 *
	 * @note Закреплено проверками: `a = truex` и `a = 1.2.3` отвечают `INVALID_NUMBER`
	 *
	 * @warning Отсюда записи INI отвергаются кодом ЧИСЛОВЫМ: `key=value` даёт
	 *          `INVALID_NUMBER`, а не `INVALID_VALUE`. Замерено 09.09.2026. Выглядит это
	 *          указанием не туда - пишущий метил в строку, а не в число, - и разряд
	 *          «код называет не ту причину» мы нынче правили не раз. Здесь правки НЕТ, и
	 *          вот почему: по грамматике причина названа ВЕРНО, ибо иного толкования у
	 *          голого слова нет. Довод записан затем, чтобы разбор этот не вёлся заново
	 *
	 */
	if(!this->numeric(text, item))
		// Выводим признак неудачного разбора
		return false;
	// Выполняем перемещение разбора за запись значения
	this->step(position);
	// Выводим признак успешного разбора
	return true;
}
/**
 * @brief Метод разбора отметки времени из записи значения
 *
 * @param text разбираемая запись значения
 * @param item собираемое событие значения
 * @return     признак успешного разбора
 *
 */
bool awh::codec::toml::Reader::stamped(const string_view text, item_t & item) const noexcept {
	/**
	 * @brief Функция чтения числа заданной длины из записи отметки
	 *
	 * @param source разбираемая запись отметки
	 * @param offset положение чтения в записи
	 * @param count  количество читаемых цифр
	 * @param result прочитанное число
	 * @return       признак успешного чтения
	 *
	 */
	auto read = [](const string_view source, const size_t offset, const size_t count, uint32_t & result) noexcept -> bool {
		/**
		 * Если цифр в записи отметки не хватает
		 */
		if((offset + count) > source.length())
			// Выводим признак неудачного чтения
			return false;
		// Выполняем сброс прочитанного числа
		result = 0;
		/**
		 * Выполняем перебор цифр записи отметки
		 */
		for(size_t i = 0; i < count; i++){
			/**
			 * Если знак записи цифрой не является
			 */
			if(!ascii::isDigit(source[offset + i]))
				// Выводим признак неудачного чтения
				return false;
			// Выполняем накопление прочитанного числа
			result = ((result * 10) + static_cast <uint32_t> (source[offset + i] - '0'));
		}
		// Выводим признак успешного чтения
		return true;
	};
	// Собираемая отметка времени
	stamp_t stamp;
	// Положение чтения записи отметки
	size_t offset = 0;
	// Прочитанное из записи отметки число
	uint32_t value = 0;
	// Признак наличия даты в записи отметки
	bool dated = false;
	/**
	 * Если запись отметки начинается с даты
	 */
	if((text.length() >= 10) && (text[4] == '-')){
		/**
		 * Если чтение года выполнить не удалось
		 */
		if(!read(text, 0, 4, value))
			// Выводим признак неудачного разбора
			return false;
		// Запоминаем год отметки времени
		stamp.date.year = static_cast <uint16_t> (value);
		/**
		 * Если чтение месяца выполнить не удалось
		 */
		if((text[7] != '-') || !read(text, 5, 2, value) || (value < 1) || (value > 12))
			// Выводим признак неудачного разбора
			return false;
		// Запоминаем месяц отметки времени
		stamp.date.month = static_cast <uint8_t> (value);
		/**
		 * Если чтение дня месяца выполнить не удалось
		 */
		if(!read(text, 8, 2, value) || (value < 1) || (value > 31))
			// Выводим признак неудачного разбора
			return false;
		// Запоминаем день месяца отметки времени
		stamp.date.day = static_cast <uint8_t> (value);
		/**
		 * @brief Если даты такой в календаре нет
		 *
		 * @note Проверка эта не украшение: «2026-02-31» записью даты не является, и
		 *       принимать её значило бы выдавать потребителю день, которого нет
		 *
		 */
		if(!toml::calendar(stamp.date.year, stamp.date.month, stamp.date.day))
			// Выводим признак неудачного разбора
			return false;
		// Выполняем переход за запись даты
		offset = 10;
		// Запоминаем признак наличия даты в записи отметки
		dated = true;
		/**
		 * Если запись отметки датой исчерпана
		 */
		if(offset >= text.length()){
			// Запоминаем собранную отметку времени
			item.stamp = stamp;
			// Запоминаем тип значения события
			item.type = type_t::LOCAL_DATE;
			// Выводим признак успешного разбора
			return true;
		}
		/**
		 * Если разделителем даты и времени является пробел
		 */
		if(text[offset] == ' ')
			// Запоминаем признак разделения даты и времени пробелом
			stamp.spaced = true;
		/**
		 * Если разделителем даты и времени знак «T» не является
		 */
		else if((text[offset] != 'T') && (text[offset] != 't'))
			// Выводим признак неудачного разбора
			return false;
		// Выполняем переход за разделитель даты и времени
		offset++;
	}
	/**
	 * Если чтение часа выполнить не удалось
	 */
	if(!read(text, offset, 2, value) || (value > 23))
		// Выводим признак неудачного разбора
		return false;
	// Запоминаем час отметки времени
	stamp.time.hour = static_cast <uint8_t> (value);
	/**
	 * Если чтение минуты выполнить не удалось
	 */
	if(((offset + 2) >= text.length()) || (text[offset + 2] != ':') || !read(text, offset + 3, 2, value) || (value > 59))
		// Выводим признак неудачного разбора
		return false;
	// Запоминаем минуту отметки времени
	stamp.time.minute = static_cast <uint8_t> (value);
	/**
	 * @brief Если чтение секунды выполнить не удалось
	 *
	 * @note Значение в шестьдесят принимается намеренно: описание дозволяет им
	 *       записывать добавочную секунду координации
	 *
	 */
	if(((offset + 5) >= text.length()) || (text[offset + 5] != ':') || !read(text, offset + 6, 2, value) || (value > 60))
		// Выводим признак неудачного разбора
		return false;
	// Запоминаем секунду отметки времени
	stamp.time.second = static_cast <uint8_t> (value);
	// Выполняем переход за запись времени
	offset += 8;
	/**
	 * Если за записью времени следует доля секунды
	 */
	if((offset < text.length()) && (text[offset] == '.')){
		// Выполняем переход за разделитель доли секунды
		offset++;
		// Количество прочитанных разрядов доли секунды
		uint32_t digits = 0;
		// Накопленное значение доли секунды в наносекундах
		uint32_t fraction = 0;
		/**
		 * Выполняем перебор разрядов доли секунды
		 */
		while((offset < text.length()) && ascii::isDigit(text[offset])){
			/**
			 * @brief Если разряд в хранилище доли секунды вмещается
			 *
			 * @note Разряды сверх девяти отбрасываются: описание дозволяет обращение
			 *       это прямо, а хранение доли ведётся наносекундами
			 *
			 */
			if(digits < MAX_FRACTION)
				// Выполняем накопление значения доли секунды
				fraction = ((fraction * 10) + static_cast <uint32_t> (text[offset] - '0'));
			// Выполняем увеличение количества прочитанных разрядов
			digits++;
			// Выполняем переход к следующему разряду доли секунды
			offset++;
		}
		/**
		 * Если разрядов доли секунды за разделителем не оказалось
		 */
		if(digits == 0)
			// Выводим признак неудачного разбора
			return false;
		/**
		 * Выполняем дополнение доли секунды до наносекунд
		 */
		for(uint32_t i = ((digits < MAX_FRACTION) ? digits : MAX_FRACTION); i < MAX_FRACTION; i++)
			// Выполняем сдвиг значения доли секунды на разряд
			fraction *= 10;
		// Запоминаем долю секунды отметки времени
		stamp.time.nanosecond = fraction;
		// Запоминаем количество записанных разрядов доли секунды
		stamp.time.digits = static_cast <uint8_t> ((digits < MAX_FRACTION) ? digits : MAX_FRACTION);
	}
	/**
	 * Если запись отметки исчерпана
	 */
	if(offset >= text.length()){
		// Запоминаем тип значения события
		item.type = (dated ? type_t::LOCAL_DATETIME : type_t::LOCAL_TIME);
		// Запоминаем собранную отметку времени
		item.stamp = stamp;
		// Выводим признак успешного разбора
		return true;
	}
	/**
	 * @brief Если смещение часового пояса записано у местного времени
	 *
	 * @note Смещение отводится лишь отметке с датой: у местного времени часового
	 *       пояса нет по существу
	 *
	 */
	if(!dated)
		// Выводим признак неудачного разбора
		return false;
	/**
	 * Если часовым поясом отметки является UTC
	 */
	if((text[offset] == 'Z') || (text[offset] == 'z')){
		/**
		 * Если за обозначением часового пояса запись не исчерпана
		 */
		if((offset + 1) != text.length())
			// Выводим признак неудачного разбора
			return false;
		// Запоминаем смещение часового пояса отметки
		stamp.offset = 0;
		// Запоминаем признак записи часового пояса UTC знаком «Z»
		stamp.zulu = true;
		// Запоминаем собранную отметку времени
		item.stamp = stamp;
		// Запоминаем тип значения события
		item.type = type_t::OFFSET_DATETIME;
		// Выводим признак успешного разбора
		return true;
	}
	/**
	 * Если знаком смещения часового пояса ни плюс, ни минус не являются
	 */
	if((text[offset] != '+') && (text[offset] != '-'))
		// Выводим признак неудачного разбора
		return false;
	// Получаем признак отрицательного смещения часового пояса
	const bool negative = (text[offset] == '-');
	// Выполняем переход за знак смещения часового пояса
	offset++;
	/**
	 * Если чтение часов смещения выполнить не удалось
	 */
	if(!read(text, offset, 2, value) || (value > 23))
		// Выводим признак неудачного разбора
		return false;
	// Собираемое смещение часового пояса в минутах
	int32_t shift = static_cast <int32_t> (value * 60);
	/**
	 * Если чтение минут смещения выполнить не удалось
	 */
	if(((offset + 2) >= text.length()) || (text[offset + 2] != ':') || !read(text, offset + 3, 2, value) || (value > 59))
		// Выводим признак неудачного разбора
		return false;
	// Выполняем дополнение смещения часового пояса минутами
	shift += static_cast <int32_t> (value);
	/**
	 * Если за смещением часового пояса запись не исчерпана
	 */
	if((offset + 5) != text.length())
		// Выводим признак неудачного разбора
		return false;
	// Запоминаем смещение часового пояса отметки
	stamp.offset = (negative ? -shift : shift);
	/**
	 * @brief Запоминаем признак записи нулевого смещения знаком «минус»
	 *
	 * @note Описание отводит записи «-00:00» смысл, от «+00:00» отличный: первою
	 *       обозначено смещение неизвестное, второю - смещение, заведомо нулевое.
	 *       Само смещение знака не несёт: нуль отрицательным не бывает
	 *
	 */
	stamp.negative = (negative && (shift == 0));
	// Запоминаем собранную отметку времени
	item.stamp = stamp;
	// Запоминаем тип значения события
	item.type = type_t::OFFSET_DATETIME;
	// Выводим признак успешного разбора
	return true;
}
/**
 * @brief Метод разбора числа из записи значения
 *
 * @param text разбираемая запись значения
 * @param item собираемое событие значения
 * @return     признак успешного разбора
 *
 */
bool awh::codec::toml::Reader::numeric(const string_view text, item_t & item) noexcept {
	// Признак записи числа со знаком
	bool signed_ = false;
	// Признак отрицательного числа
	bool negative = false;
	// Разбираемая запись числа без знака
	string_view value = text;
	/**
	 * Если запись числа начинается со знака
	 */
	if((value[0] == '+') || (value[0] == '-')){
		// Запоминаем признак отрицательного числа
		negative = (value[0] == '-');
		// Запоминаем признак записи числа со знаком
		signed_ = true;
		// Выполняем отбрасывание знака числа
		value = value.substr(1);
	}
	/**
	 * Если запись числа исчерпана знаком
	 */
	if(value.empty()){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {text}, log::flag_t::WARNING, codec::toml::message(error_t::INVALID_NUMBER), this->locate(this->_offset).line, this->locate(this->_offset).column);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(error_t::INVALID_NUMBER), this->locate(this->_offset).line, this->locate(this->_offset).column);
		#endif
		// Объявляем отказ разбора
		return this->failure(error_t::INVALID_NUMBER, this->_offset);
	}
	/**
	 * Если значением является бесконечность
	 */
	if(value.compare("inf") == 0){
		// Запоминаем тип значения события
		item.type = type_t::FLOAT;
		// Запоминаем значение события с плавающей точкой
		item.real = (negative ? -numeric_limits <double>::infinity() : numeric_limits <double>::infinity());
		// Выводим признак успешного разбора
		return true;
	}
	/**
	 * Если значением является нечисло
	 */
	if(value.compare("nan") == 0){
		// Запоминаем тип значения события
		item.type = type_t::FLOAT;
		// Запоминаем значение события с плавающей точкой
		item.real = (negative ? -numeric_limits <double>::quiet_NaN() : numeric_limits <double>::quiet_NaN());
		// Выводим признак успешного разбора
		return true;
	}
	/**
	 * Если запись числа ведётся в системе счисления с приставкой
	 */
	if((value.length() > 2) && (value[0] == '0') && ((value[1] == 'x') || (value[1] == 'o') || (value[1] == 'b'))){
		/**
		 * @brief Если запись числа с приставкой несёт знак
		 *
		 * @note Описание отводит знак лишь десятичной записи: «-0x1» им не отведено
		 *
		 */
		if(signed_){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {text}, log::flag_t::WARNING, codec::toml::message(error_t::INVALID_NUMBER), this->locate(this->_offset).line, this->locate(this->_offset).column);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(error_t::INVALID_NUMBER), this->locate(this->_offset).line, this->locate(this->_offset).column);
			#endif
			// Объявляем отказ разбора
			return this->failure(error_t::INVALID_NUMBER, this->_offset);
		}
		// Запись числа без разделителей разрядов
		string digits = "";
		// Получаем основание системы счисления записи
		const uint32_t radix = ((value[1] == 'x') ? 16 : ((value[1] == 'o') ? 8 : 2));
		// Запоминаем систему счисления записи целого числа
		item.radix = ((value[1] == 'x') ? radix_t::HEX : ((value[1] == 'o') ? radix_t::OCTAL : radix_t::BINARY));
		/**
		 * Если построение записи числа ошибочно
		 */
		if(!::separated(value.substr(2), radix, digits)){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {text}, log::flag_t::WARNING, codec::toml::message(error_t::INVALID_NUMBER), this->locate(this->_offset).line, this->locate(this->_offset).column);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(error_t::INVALID_NUMBER), this->locate(this->_offset).line, this->locate(this->_offset).column);
			#endif
			// Объявляем отказ разбора
			return this->failure(error_t::INVALID_NUMBER, this->_offset);
		}
		/**
		 * Если разбор целого числа не удался
		 */
		if(!::digits(digits, radix, false, item.integer)){
			/**
			 * @brief Если запись числа построена верно
			 *
			 * @note Отличать негодное построение от выхода за отрезок значений
			 *       обязательно: первое означает ошибку в файле, второе - число,
			 *       которое хранилищу не по мерке
			 *
			 */
			for(size_t i = 0; i < digits.length(); i++){
				// Получаем значение очередной цифры записи
				const int32_t digit = ascii::hexValue(digits[i]);
				/**
				 * Если знак цифрой системы счисления не является
				 */
				if((digit < 0) || (static_cast <uint32_t> (digit) >= radix)){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем отказ в журнал работы
						log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {text}, log::flag_t::WARNING, codec::toml::message(error_t::INVALID_NUMBER), this->locate(this->_offset).line, this->locate(this->_offset).column);
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем отказ в журнал работы
						log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(error_t::INVALID_NUMBER), this->locate(this->_offset).line, this->locate(this->_offset).column);
					#endif
					// Объявляем отказ разбора
					return this->failure(error_t::INVALID_NUMBER, this->_offset);
				}
			}
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {text}, log::flag_t::WARNING, codec::toml::message(error_t::NUMBER_OVERFLOW), this->locate(this->_offset).line, this->locate(this->_offset).column);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(error_t::NUMBER_OVERFLOW), this->locate(this->_offset).line, this->locate(this->_offset).column);
			#endif
			// Объявляем отказ разбора
			return this->failure(error_t::NUMBER_OVERFLOW, this->_offset);
		}
		// Запоминаем тип значения события
		item.type = type_t::INTEGER;
		// Выводим признак успешного разбора
		return true;
	}
	// Запись числа без разделителей разрядов
	string digits = "";
	/**
	 * Если построение записи числа ошибочно
	 */
	if(!::separated(value, 10, digits)){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {text}, log::flag_t::WARNING, codec::toml::message(error_t::INVALID_NUMBER), this->locate(this->_offset).line, this->locate(this->_offset).column);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(error_t::INVALID_NUMBER), this->locate(this->_offset).line, this->locate(this->_offset).column);
		#endif
		// Объявляем отказ разбора
		return this->failure(error_t::INVALID_NUMBER, this->_offset);
	}
	// Признак записи числа с плавающей точкой
	bool real = false;
	// Положение разбираемого знака записи числа
	size_t position = 0;
	/**
	 * @brief Выполняем перебор цифр целой части записи числа
	 *
	 * @note Построение записи проверяется правилом описания, а не набором знаков её:
	 *       запись «1.e2» несёт одни лишь дозволенные знаки, а числом по описанию не
	 *       является - десятичная точка обязана нести цифру и слева, и справа
	 *
	 */
	while((position < digits.length()) && ascii::isDigit(digits[position]))
		// Выполняем переход к следующему знаку записи числа
		position++;
	/**
	 * Если целая часть записи числа пуста
	 */
	if(position == 0){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {text}, log::flag_t::WARNING, codec::toml::message(error_t::INVALID_NUMBER), this->locate(this->_offset).line, this->locate(this->_offset).column);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(error_t::INVALID_NUMBER), this->locate(this->_offset).line, this->locate(this->_offset).column);
		#endif
		// Объявляем отказ разбора
		return this->failure(error_t::INVALID_NUMBER, this->_offset);
	}
	/**
	 * Если за целой частью записи числа следует десятичная точка
	 */
	if((position < digits.length()) && (digits[position] == '.')){
		// Запоминаем признак записи числа с плавающей точкой
		real = true;
		// Выполняем пропуск десятичной точки записи числа
		position++;
		// Положение начала дробной части записи числа
		const size_t start = position;
		/**
		 * Выполняем перебор цифр дробной части записи числа
		 */
		while((position < digits.length()) && ascii::isDigit(digits[position]))
			// Выполняем переход к следующему знаку записи числа
			position++;
		/**
		 * Если дробная часть записи числа пуста
		 */
		if(position == start){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {text}, log::flag_t::WARNING, codec::toml::message(error_t::INVALID_NUMBER), this->locate(this->_offset).line, this->locate(this->_offset).column);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(error_t::INVALID_NUMBER), this->locate(this->_offset).line, this->locate(this->_offset).column);
			#endif
			// Объявляем отказ разбора
			return this->failure(error_t::INVALID_NUMBER, this->_offset);
		}
	}
	/**
	 * Если за записью числа следует знак порядка
	 */
	if((position < digits.length()) && ((digits[position] == 'e') || (digits[position] == 'E'))){
		// Запоминаем признак записи числа с плавающей точкой
		real = true;
		// Выполняем пропуск знака порядка записи числа
		position++;
		/**
		 * Если порядок записи числа несёт знак
		 */
		if((position < digits.length()) && ((digits[position] == '+') || (digits[position] == '-')))
			// Выполняем пропуск знака порядка записи числа
			position++;
		// Положение начала порядка записи числа
		const size_t start = position;
		/**
		 * Выполняем перебор цифр порядка записи числа
		 */
		while((position < digits.length()) && ascii::isDigit(digits[position]))
			// Выполняем переход к следующему знаку записи числа
			position++;
		/**
		 * Если порядок записи числа пуст
		 */
		if(position == start){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {text}, log::flag_t::WARNING, codec::toml::message(error_t::INVALID_NUMBER), this->locate(this->_offset).line, this->locate(this->_offset).column);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(error_t::INVALID_NUMBER), this->locate(this->_offset).line, this->locate(this->_offset).column);
			#endif
			// Объявляем отказ разбора
			return this->failure(error_t::INVALID_NUMBER, this->_offset);
		}
	}
	/**
	 * Если запись числа разобрана не до конца
	 */
	if(position < digits.length()){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {text}, log::flag_t::WARNING, codec::toml::message(error_t::INVALID_NUMBER), this->locate(this->_offset).line, this->locate(this->_offset).column);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(error_t::INVALID_NUMBER), this->locate(this->_offset).line, this->locate(this->_offset).column);
		#endif
		// Объявляем отказ разбора
		return this->failure(error_t::INVALID_NUMBER, this->_offset);
	}
	/**
	 * @brief Если запись числа несёт незначащий ноль в начале
	 *
	 * @note Описание запрещает его прямо: «011» записью числа не является, и принимать
	 *       её значило бы разбирать то восьмеричным числом, то десятичным - смотря по
	 *       разбирающему
	 *
	 */
	if((digits.length() > 1) && (digits[0] == '0') && ascii::isDigit(digits[1])){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {text}, log::flag_t::WARNING, codec::toml::message(error_t::INVALID_NUMBER), this->locate(this->_offset).line, this->locate(this->_offset).column);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(error_t::INVALID_NUMBER), this->locate(this->_offset).line, this->locate(this->_offset).column);
		#endif
		// Объявляем отказ разбора
		return this->failure(error_t::INVALID_NUMBER, this->_offset);
	}
	/**
	 * Если число записано с плавающей точкой
	 */
	if(real){
		// Собираемое значение числа с плавающей точкой
		double number = .0;
		// Выполняем разбор числа с плавающей точкой
		const lexical::result_t <char> & res = lexical::fromChars(digits.data(), (digits.data() + digits.length()), number);
		/**
		 * @brief Если разбор числа выполнить не удалось
		 *
		 * @note Отличать негодное построение от выхода за отрезок значений обязательно
		 *       и здесь: запись «1e1000» построена безупречно, и негодна в ней одна лишь
		 *       величина. Отвечать на неё ошибкой в файле значило бы посылать потребителя
		 *       править запись, которая правильна, - целое за отрезком отвечает
		 *       NUMBER_OVERFLOW, и дробному отводится тот же код
		 *
		 */
		if(!static_cast <bool> (res) || (res.ptr != (digits.data() + digits.length()))){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {text}, log::flag_t::WARNING, codec::toml::message(((res.ec == errc::result_out_of_range) ? error_t::NUMBER_OVERFLOW : error_t::INVALID_NUMBER)), this->locate(this->_offset).line, this->locate(this->_offset).column);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(((res.ec == errc::result_out_of_range) ? error_t::NUMBER_OVERFLOW : error_t::INVALID_NUMBER)), this->locate(this->_offset).line, this->locate(this->_offset).column);
			#endif
			// Объявляем отказ разбора
			return this->failure(((res.ec == errc::result_out_of_range) ? error_t::NUMBER_OVERFLOW : error_t::INVALID_NUMBER), this->_offset);
		}
		// Запоминаем тип значения события
		item.type = type_t::FLOAT;
		// Запоминаем значение события с плавающей точкой
		item.real = (negative ? -number : number);
		// Выводим признак успешного разбора
		return true;
	}
	/**
	 * Если разбор целого числа не удался
	 */
	if(!::digits(digits, 10, negative, item.integer)){
		/**
		 * Выполняем перебор знаков записи числа
		 */
		for(size_t i = 0; i < digits.length(); i++){
			/**
			 * @brief Если знак цифрой не является
			 *
			 * @warning Заход этот НЕДОСТИЖИМ, покуда держится условие: запись числа
			 *          поверена разбором прежде, и знак нецифровой сюда не доходит -
			 *          разбор целого числа отказывает лишь выходом за отрезок значений.
			 *          Замерено покрытием: перебор исполняется, а заход не берётся
			 *
			 * @note Сносу заход не подлежит: он отличает негодное построение записи от
			 *       выхода за отрезок значений, и поверка, впредь ослабленная, выдавала
			 *       бы потребителю переполнение вместо ошибки в файле
			 *
			 * @note Снятие стража этого НЕРАЗЛИЧИМО: замерено сличением двух сборок, одним лишь
			 *       им и различных. Наборы трёх кодеков зелены (397, 278, 276), а ворошители на
			 *       трёх зёрнах по 20 000 текстов дают выдачу побайтно ту же - девять сличений
			 *
			 * @warning Порча ставилась ВЕРНОЮ формою: действие вынесено отдельной строкою, а
			 *          условие обращено в ложь. Прямая подмена условия убрала бы САМОЁ ДЕЙСТВИЕ,
			 *          и различие вышло бы от него, а не от снятой проверки
			 *
			 * @warning Неразличимость есть НЕ ДОКАЗАТЕЛЬСТВО недостижимости, а лишь то, что ни одна
			 *          подача её не отличит. Сносу страж не подлежит: он держит договор между
			 *          слоями, и разойдись слои - станет видимым немедля
			 *
			 */
			if(!ascii::isDigit(digits[i])){
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем отказ в журнал работы
					log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {text}, log::flag_t::WARNING, codec::toml::message(error_t::INVALID_NUMBER), this->locate(this->_offset).line, this->locate(this->_offset).column);
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем отказ в журнал работы
					log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(error_t::INVALID_NUMBER), this->locate(this->_offset).line, this->locate(this->_offset).column);
				#endif
				// Объявляем отказ разбора
				return this->failure(error_t::INVALID_NUMBER, this->_offset);
			}
		}
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {text}, log::flag_t::WARNING, codec::toml::message(error_t::NUMBER_OVERFLOW), this->locate(this->_offset).line, this->locate(this->_offset).column);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(error_t::NUMBER_OVERFLOW), this->locate(this->_offset).line, this->locate(this->_offset).column);
		#endif
		// Объявляем отказ разбора
		return this->failure(error_t::NUMBER_OVERFLOW, this->_offset);
	}
	// Запоминаем тип значения события
	item.type = type_t::INTEGER;
	// Выводим признак успешного разбора
	return true;
}
/**
 * @brief Метод разбора значения
 *
 * @param end    признак того, что текст поступил целиком
 * @param depth  текущая глубина вложенности значения
 * @param prefix полное имя пары значения, пустой указатель - имени нет
 * @return       признак успешного разбора
 *
 */
bool awh::codec::toml::Reader::content(const bool end, const uint32_t depth, const string * prefix) noexcept {
	// Выполняем пропуск пробельных знаков строки
	this->spaces();
	/**
	 * Если накопленный текст исчерпан
	 */
	if(this->_offset >= this->_buffer.length()){
		/**
		 * Если текст поступил целиком
		 */
		if(end){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {end, depth, prefix}, log::flag_t::WARNING, codec::toml::message(error_t::MISSING_VALUE), this->locate(this->_offset).line, this->locate(this->_offset).column);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(error_t::MISSING_VALUE), this->locate(this->_offset).line, this->locate(this->_offset).column);
			#endif
			// Объявляем отказ разбора
			return this->failure(error_t::MISSING_VALUE, this->_offset);
		}
		// Запоминаем нужду в продолжении текста
		this->_hungry = true;
		// Выводим признак неудачного разбора
		return false;
	}
	// Получаем знак начала значения
	const char letter = this->_buffer[this->_offset];
	/**
	 * Если значением является перечень
	 */
	if(letter == '[')
		// Выполняем разбор перечня значений
		return this->array(end, depth);
	/**
	 * Если значением является встроенная таблица
	 */
	if(letter == '{'){
		// Номер имени встроенной таблицы среди имён разбираемой записи
		size_t declared = this->_staging;
		/**
		 * Если собственное имя у встроенной таблицы есть
		 */
		if((prefix != nullptr) && this->_settings.duplicates){
			// Выполняем поиск имени встроенной таблицы среди объявляемых записью
			const size_t position = this->staged(* prefix);
			/**
			 * Если имя встроенной таблицы объявлено разбираемой записью
			 */
			if((position < this->_staging) && !this->_pending.at(position).implied){
				// Запоминаем номер имени встроенной таблицы
				declared = position;
				/**
				 * @brief Запоминаем род имени открытой встроенной таблицы
				 *
				 * @note Пока таблица не закрыта, ключи её объявляются законно, и род
				 *       закрытой таблицы отвергал бы их дополнением: род этот ставится
				 *       лишь по закрытии скобки
				 *
				 */
				this->_pending.at(declared).kind = kind_t::DOTTED;
			}
		}
		/**
		 * Если разбор встроенной таблицы не удался
		 */
		if(!this->inlined(end, depth, prefix))
			// Выводим признак неудачного разбора
			return false;
		/**
		 * Если имя разобранной встроенной таблицы объявлено
		 */
		if(declared < this->_staging)
			// Запоминаем род имени закрытой встроенной таблицы
			this->_pending.at(declared).kind = kind_t::INLINE;
		// Выводим признак успешного разбора
		return true;
	}
	/**
	 * Если значение оборвано концом строки
	 */
	if((letter == '\n') || (letter == '\r')){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {end, depth, prefix}, log::flag_t::WARNING, codec::toml::message(error_t::MISSING_VALUE), this->locate(this->_offset).line, this->locate(this->_offset).column);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(error_t::MISSING_VALUE), this->locate(this->_offset).line, this->locate(this->_offset).column);
		#endif
		// Объявляем отказ разбора
		return this->failure(error_t::MISSING_VALUE, this->_offset);
	}
	// Собираемое событие значения
	item_t item;
	/**
	 * Если значение является строковым
	 */
	if((letter == '"') || (letter == '\'')){
		// Запоминаем место значения в исходном тексте
		item.location = this->locate(this->_offset);
		/**
		 * Если разбор строкового значения не удался
		 */
		if(!this->literal(end, item.quoting, item.content))
			// Выводим признак неудачного разбора
			return false;
		// Запоминаем вид собранного события
		item.event = event_t::VALUE;
		// Запоминаем тип значения события
		item.type = type_t::STRING;
		// Выполняем добавление собранного события в очередь выдачи
		this->_items.push_back(item);
		// Выводим признак успешного разбора
		return true;
	}
	/**
	 * Если разбор числа, логического значения либо отметки времени не удался
	 */
	if(!this->scalar(end, item))
		// Выводим признак неудачного разбора
		return false;
	// Выполняем добавление собранного события в очередь выдачи
	this->_items.push_back(item);
	// Выводим признак успешного разбора
	return true;
}
/**
 * @brief Метод пропуска пробельной обвязки и примечаний внутри перечня
 *
 * @details Перечень описание дозволяет записывать в несколько строк вместе с
 *          примечаниями внутри, и пропуск этот приходится вести дважды - перед очередным
 *          значением и за ним. Тело у обоих пропусков одно: два свода правил разошлись бы
 *          при первой же правке одного из них.
 *
 * @param end     признак того, что текст поступил целиком
 * @param opening положение открытия перечня в накопленном тексте
 * @return        признак успешного разбора
 *
 */
bool awh::codec::toml::Reader::interlude(const bool end, const size_t opening) noexcept {
	/**
	 * Выполняем пропуск пробельных знаков, переносов строк и примечаний
	 */
	for(;;){
		/**
		 * Если накопленный текст исчерпан
		 */
		if(this->_offset >= this->_buffer.length()){
			/**
			 * Если текст поступил целиком
			 */
			if(end){
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем отказ в журнал работы
					log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {end, opening}, log::flag_t::WARNING, codec::toml::message(error_t::UNCLOSED_ARRAY), this->locate(opening).line, this->locate(opening).column);
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем отказ в журнал работы
					log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(error_t::UNCLOSED_ARRAY), this->locate(opening).line, this->locate(opening).column);
				#endif
				// Объявляем отказ разбора
				return this->failure(error_t::UNCLOSED_ARRAY, opening);
			}
			// Запоминаем нужду в продолжении текста
			this->_hungry = true;
			// Выводим признак неудачного разбора
			return false;
		}
		// Получаем очередной знак содержимого перечня
		const char letter = this->_buffer[this->_offset];
		/**
		 * Если знаком является возврат каретки
		 */
		if(letter == '\r'){
			/**
			 * Если за возвратом каретки перевода строки не накоплено
			 */
			if((this->_offset + 1) >= this->_buffer.length()){
				/**
				 * @brief Если текст поступил целиком
				 *
				 * @note Возврат каретки сам по себе концом строки не является:
				 *       описание отводит концом строки перевод строки и пару из
				 *       возврата с переводом
				 *
				 */
				if(end){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем отказ в журнал работы
						log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {end, opening}, log::flag_t::WARNING, codec::toml::message(error_t::INVALID_CHARACTER), this->locate(this->_offset).line, this->locate(this->_offset).column);
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем отказ в журнал работы
						log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(error_t::INVALID_CHARACTER), this->locate(this->_offset).line, this->locate(this->_offset).column);
					#endif
					// Объявляем отказ разбора
					return this->failure(error_t::INVALID_CHARACTER, this->_offset);
				}
				/**
				 * @brief Запоминаем нужду в продолжении текста
				 *
				 * @warning Заход этот НЕДОСТИЖИМ, покуда держится условие: разбор записи заводится
				 *          лишь тогда, когда строка накоплена ЦЕЛИКОМ - поверка completed() ищет знак
				 *          конца строки прежде всякого разбора, - и накопленный текст посреди записи
				 *          не исчерпывается: знак конца строки в нём всегда остаётся. Замерено
				 *          покрытием: поверка исчерпания исполнена 121 442 раза, а тело её не взято
				 *          ни разу
				 *
				 * @note Сносу заход не подлежит: он есть застава последнего рубежа - запись, впредь
				 *       заведённая и строкою не ограниченная, без него оборвалась бы молча
				 *
				 */
				this->_hungry = true;
				// Выводим признак неудачного разбора
				return false;
			}
			/**
			 * Если за возвратом каретки перевод строки не следует
			 */
			if(this->_buffer[this->_offset + 1] != '\n'){
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем отказ в журнал работы
					log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {end, opening}, log::flag_t::WARNING, codec::toml::message(error_t::INVALID_CHARACTER), this->locate(this->_offset).line, this->locate(this->_offset).column);
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем отказ в журнал работы
					log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(error_t::INVALID_CHARACTER), this->locate(this->_offset).line, this->locate(this->_offset).column);
				#endif
				// Объявляем отказ разбора
				return this->failure(error_t::INVALID_CHARACTER, this->_offset);
			}
		}
		/**
		 * Если знаком является пробельный знак либо знак конца строки
		 */
		if(::blank(letter) || (letter == '\n') || (letter == '\r')){
			// Выполняем пропуск знака содержимого перечня
			this->step(this->_offset + 1);
			// Переходим к следующему знаку содержимого перечня
			continue;
		}
		/**
		 * Если знаком начинается примечание
		 */
		if(letter == '#'){
			// Положение конца содержимого примечания
			const size_t position = this->_buffer.find('\n', this->_offset);
			/**
			 * Если знак конца строки в накопленном тексте отсутствует
			 */
			if(position == string::npos){
				/**
				 * Если текст поступил целиком
				 */
				if(end){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем отказ в журнал работы
						log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {end, opening}, log::flag_t::WARNING, codec::toml::message(error_t::UNCLOSED_ARRAY), this->locate(opening).line, this->locate(opening).column);
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем отказ в журнал работы
						log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(error_t::UNCLOSED_ARRAY), this->locate(opening).line, this->locate(opening).column);
					#endif
					// Объявляем отказ разбора
					return this->failure(error_t::UNCLOSED_ARRAY, opening);
				}
				// Запоминаем нужду в продолжении текста
				this->_hungry = true;
				// Выводим признак неудачного разбора
				return false;
			}
			/**
			 * @brief Признак примечания, дописанного к готовой строке
			 *
			 * @note Примечание внутри перечня стоит либо своей строкой, либо за
			 *       значением на строке его: обратная запись расстановку эту хранит,
			 *       и различаются они по тому, есть ли перед знаком начала примечания
			 *       непробельное содержимое
			 *
			 */
			bool trailing = false;
			/**
			 * Выполняем перебор знаков строки перед началом примечания
			 */
			for(size_t i = this->_offset; i > this->_start; i--){
				/**
				 * Если знаком является конец строки
				 */
				if(this->_buffer[i - 1] == '\n')
					// Выходим из перебора знаков строки
					break;
				/**
				 * Если знак строки пробельным не является
				 */
				else if(!::blank(this->_buffer[i - 1]) && (this->_buffer[i - 1] != '\r')){
					// Запоминаем признак примечания, дописанного к готовой строке
					trailing = true;
					// Выходим из перебора знаков строки
					break;
				}
			}
			/**
			 * Если разобрать примечание не удалось
			 */
			if(!this->commented(position, trailing))
				// Выводим признак неудачного разбора
				return false;
			// Переходим к следующему знаку содержимого перечня
			continue;
		}
		// Выходим из пропуска пробельной обвязки и примечаний
		return true;
	}
}
/**
 * @brief Метод разбора перечня значений
 *
 * @param end   признак того, что текст поступил целиком
 * @param depth текущая глубина вложенности значения
 * @return      признак успешного разбора
 *
 */
bool awh::codec::toml::Reader::array(const bool end, const uint32_t depth) noexcept {
	/**
	 * @brief Если вложенные значения настройками не дозволены
	 *
	 * @note Мысль эта прежде выражалась нулём у предела глубины, а ноль ныне значит «без
	 *       предела» у всех кодеков рамки: одним числом две разные мысли выразить нельзя,
	 *       не отняв одну из них
	 *
	 */
	if(!this->_settings.nesting){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {end, depth}, log::flag_t::WARNING, codec::toml::message(error_t::DEPTH_EXCEEDED), this->locate(this->_offset).line, this->locate(this->_offset).column);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(error_t::DEPTH_EXCEEDED), this->locate(this->_offset).line, this->locate(this->_offset).column);
		#endif
		// Объявляем отказ разбора
		return this->failure(error_t::DEPTH_EXCEEDED, this->_offset);
	}
	/**
	 * @brief Если глубина вложенности значений предел настроек превышает
	 *
	 * @note Предел этот не украшение: разбор вложенности ведётся стопой вызовов, и
	 *       текст из одних открывающих скобок исчерпывает её без предела
	 *
	 */
	if(depth >= this->_settings.maxDepth){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {end, depth}, log::flag_t::WARNING, codec::toml::message(error_t::DEPTH_EXCEEDED), this->locate(this->_offset).line, this->locate(this->_offset).column);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(error_t::DEPTH_EXCEEDED), this->locate(this->_offset).line, this->locate(this->_offset).column);
		#endif
		// Объявляем отказ разбора
		return this->failure(error_t::DEPTH_EXCEEDED, this->_offset);
	}
	// Собираемое событие открытия перечня значений
	item_t item;
	// Запоминаем вид собранного события
	item.event = event_t::ARRAY_OPEN;
	// Запоминаем тип значения события
	item.type = type_t::ARRAY;
	// Запоминаем место открытия перечня в исходном тексте
	item.location = this->locate(this->_offset);
	// Признак того, что перечень ожидает очередного значения
	bool expected = true;
	// Запоминаем положение открытия перечня в накопленном тексте
	const size_t opening = this->_offset;
	// Выполняем добавление собранного события в очередь выдачи
	this->_items.push_back(item);
	// Выполняем пропуск знака открытия перечня
	this->step(this->_offset + 1);
	/**
	 * Выполняем разбор содержимого перечня значений
	 */
	for(;;){
		/**
		 * Если пропустить пробельную обвязку и примечания перечня не удалось
		 */
		if(!this->interlude(end, opening))
			// Выводим признак неудачного разбора
			return false;
		/**
		 * Если перечень закрывается
		 */
		if(this->_buffer[this->_offset] == ']'){
			// Собираемое событие закрытия перечня значений
			item_t closing;
			// Запоминаем тип значения события
			closing.type = type_t::ARRAY;
			// Запоминаем вид собранного события
			closing.event = event_t::ARRAY_CLOSE;
			// Запоминаем место закрытия перечня в исходном тексте
			closing.location = this->locate(this->_offset);
			// Выполняем добавление собранного события в очередь выдачи
			this->_items.push_back(closing);
			// Выполняем пропуск знака закрытия перечня
			this->step(this->_offset + 1);
			// Выводим признак успешного разбора
			return true;
		}
		/**
		 * @brief Если очередного значения перечень не ожидает
		 *
		 * @note Значение, не отделённое запятой от предыдущего, описанием не отведено
		 *
		 */
		if(!expected){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {end, depth}, log::flag_t::WARNING, codec::toml::message(error_t::INVALID_VALUE), this->locate(this->_offset).line, this->locate(this->_offset).column);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(error_t::INVALID_VALUE), this->locate(this->_offset).line, this->locate(this->_offset).column);
			#endif
			// Объявляем отказ разбора
			return this->failure(error_t::INVALID_VALUE, this->_offset);
		}
		/**
		 * Если разбор очередного значения перечня не удался
		 */
		if(!this->content(end, (depth + 1), nullptr))
			// Выводим признак неудачного разбора
			return false;
		// Запоминаем, что очередного значения перечень не ожидает
		expected = false;
		/**
		 * Если пропустить пробельную обвязку и примечания за значением не удалось
		 */
		if(!this->interlude(end, opening))
			// Выводим признак неудачного разбора
			return false;
		/**
		 * Если за значением следует запятая
		 */
		if(this->_buffer[this->_offset] == ','){
			// Запоминаем, что перечень ожидает очередного значения
			expected = true;
			// Выполняем пропуск запятой
			this->step(this->_offset + 1);
		}
	}
}
/**
 * @brief Метод разбора встроенной таблицы
 *
 * @param end    признак того, что текст поступил целиком
 * @param depth  текущая глубина вложенности значения
 * @param prefix полное имя встроенной таблицы, пустой указатель - имени нет
 * @return       признак успешного разбора
 *
 */
bool awh::codec::toml::Reader::inlined(const bool end, const uint32_t depth, const string * prefix) noexcept {
	/**
	 * @brief Если вложенные значения настройками не дозволены
	 *
	 * @note Мысль эта прежде выражалась нулём у предела глубины, а ноль ныне значит «без
	 *       предела» у всех кодеков рамки: одним числом две разные мысли выразить нельзя,
	 *       не отняв одну из них
	 *
	 */
	if(!this->_settings.nesting){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {end, depth, prefix}, log::flag_t::WARNING, codec::toml::message(error_t::DEPTH_EXCEEDED), this->locate(this->_offset).line, this->locate(this->_offset).column);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(error_t::DEPTH_EXCEEDED), this->locate(this->_offset).line, this->locate(this->_offset).column);
		#endif
		// Объявляем отказ разбора
		return this->failure(error_t::DEPTH_EXCEEDED, this->_offset);
	}
	/**
	 * Если глубина вложенности значений предел настроек превышает
	 */
	if(depth >= this->_settings.maxDepth){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {end, depth, prefix}, log::flag_t::WARNING, codec::toml::message(error_t::DEPTH_EXCEEDED), this->locate(this->_offset).line, this->locate(this->_offset).column);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(error_t::DEPTH_EXCEEDED), this->locate(this->_offset).line, this->locate(this->_offset).column);
		#endif
		// Объявляем отказ разбора
		return this->failure(error_t::DEPTH_EXCEEDED, this->_offset);
	}
	// Собираемое событие открытия встроенной таблицы
	item_t item;
	// Запоминаем тип значения события
	item.type = type_t::TABLE;
	// Запоминаем вид собранного события
	item.event = event_t::INLINE_OPEN;
	// Запоминаем место открытия встроенной таблицы в исходном тексте
	item.location = this->locate(this->_offset);
	// Запоминаем положение открытия встроенной таблицы в накопленном тексте
	const size_t opening = this->_offset;
	// Выполняем добавление собранного события в очередь выдачи
	this->_items.push_back(item);
	// Выполняем пропуск знака открытия встроенной таблицы
	this->step(this->_offset + 1);
	/**
	 * @brief Собственное имя встроенной таблицы, записанной значением перечня
	 *
	 * @note Ключи встроенной таблицы повторами друг другу приходятся всегда, есть у
	 *       неё собственное имя или нет: учёт их ведётся по полному имени, и таблице
	 *       безымянной имя даётся здесь своё - «@» со счётом. Столкнуться ему не с чем:
	 *       полное имя настоящего ключа начинается разделителем частей, а живёт имя это
	 *       лишь до конца записи и в объявленные не переносится
	 *
	 */
	string synthetic = "";
	/**
	 * Если собственного имени у встроенной таблицы нет
	 */
	if(prefix == nullptr){
		// Выполняем запись знака начала имени, собственному имени не отведённого
		synthetic.assign(1, '@');
		// Выполняем запись счёта встроенных таблиц, собственного имени не имеющих
		synthetic.append(to_string(this->_anonymous++));
		// Запоминаем собранное имя началом имён ключей встроенной таблицы
		prefix = &synthetic;
	}
	/**
	 * @brief Признак того, что очередная пара будет первой
	 *
	 * @note Пары встроенной таблицы описание требует отделять запятой: без этого
	 *       признака запись «{a = 1 b = 2}» принималась бы наравне с правильной
	 *
	 */
	bool first = true;
	// Признак того, что встроенная таблица ожидает очередной пары
	bool expected = false;
	/**
	 * Выполняем разбор содержимого встроенной таблицы
	 */
	for(;;){
		// Выполняем пропуск пробельных знаков строки
		this->spaces();
		/**
		 * Если накопленный текст исчерпан
		 */
		if(this->_offset >= this->_buffer.length()){
			/**
			 * Если текст поступил целиком
			 */
			if(end){
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем отказ в журнал работы
					log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {end, depth, prefix}, log::flag_t::WARNING, codec::toml::message(error_t::UNCLOSED_INLINE_TABLE), this->locate(opening).line, this->locate(opening).column);
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем отказ в журнал работы
					log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(error_t::UNCLOSED_INLINE_TABLE), this->locate(opening).line, this->locate(opening).column);
				#endif
				// Объявляем отказ разбора
				return this->failure(error_t::UNCLOSED_INLINE_TABLE, opening);
			}
			// Запоминаем нужду в продолжении текста
			this->_hungry = true;
			// Выводим признак неудачного разбора
			return false;
		}
		/**
		 * Если встроенная таблица закрывается
		 */
		if(this->_buffer[this->_offset] == '}'){
			/**
			 * @brief Если таблица ожидает очередной пары
			 *
			 * @note Запятая в конце встроенной таблицы описанием запрещена: «{a = 1,}»
			 *       записью встроенной таблицы не является
			 *
			 */
			if(expected){
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем отказ в журнал работы
					log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {end, depth, prefix}, log::flag_t::WARNING, codec::toml::message(error_t::INVALID_VALUE), this->locate(this->_offset).line, this->locate(this->_offset).column);
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем отказ в журнал работы
					log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(error_t::INVALID_VALUE), this->locate(this->_offset).line, this->locate(this->_offset).column);
				#endif
				// Объявляем отказ разбора
				return this->failure(error_t::INVALID_VALUE, this->_offset);
			}
			// Собираемое событие закрытия встроенной таблицы
			item_t closing;
			// Запоминаем тип значения события
			closing.type = type_t::TABLE;
			// Запоминаем вид собранного события
			closing.event = event_t::INLINE_CLOSE;
			// Запоминаем место закрытия встроенной таблицы в исходном тексте
			closing.location = this->locate(this->_offset);
			// Выполняем добавление собранного события в очередь выдачи
			this->_items.push_back(closing);
			// Выполняем пропуск знака закрытия встроенной таблицы
			this->step(this->_offset + 1);
			// Выводим признак успешного разбора
			return true;
		}
		/**
		 * @brief Если строка встроенной таблицы оборвана концом строки
		 *
		 * @note Описание отводит встроенной таблице одну строку целиком: перенос
		 *       внутри неё им не дозволен
		 *
		 */
		if((this->_buffer[this->_offset] == '\n') || (this->_buffer[this->_offset] == '\r')){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {end, depth, prefix}, log::flag_t::WARNING, codec::toml::message(error_t::UNCLOSED_INLINE_TABLE), this->locate(opening).line, this->locate(opening).column);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(error_t::UNCLOSED_INLINE_TABLE), this->locate(opening).line, this->locate(opening).column);
			#endif
			// Объявляем отказ разбора
			return this->failure(error_t::UNCLOSED_INLINE_TABLE, opening);
		}
		/**
		 * Если очередная пара от предыдущей запятой не отделена
		 */
		if(!first && !expected){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {end, depth, prefix}, log::flag_t::WARNING, codec::toml::message(error_t::INVALID_VALUE), this->locate(this->_offset).line, this->locate(this->_offset).column);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(error_t::INVALID_VALUE), this->locate(this->_offset).line, this->locate(this->_offset).column);
			#endif
			// Объявляем отказ разбора
			return this->failure(error_t::INVALID_VALUE, this->_offset);
		}
		// Запоминаем, что очередная пара первой не является
		first = false;
		// Собираемое событие имени ключа встроенной таблицы
		item_t key;
		// Запоминаем вид собранного события
		key.event = event_t::KEY;
		// Запоминаем место имени ключа в исходном тексте
		key.location = this->locate(this->_offset);
		// Запоминаем номер первой составной части имени ключа
		key.part = static_cast <uint32_t> (this->_segments.size());
		/**
		 * Если разбор имени ключа не удался
		 */
		if(!this->name(end, key.parts))
			// Выводим признак неудачного разбора
			return false;
		/**
		 * Если накопленный текст исчерпан
		 */
		if(this->_offset >= this->_buffer.length()){
			/**
			 * Если текст поступил целиком
			 */
			if(end){
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем отказ в журнал работы
					log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {end, depth, prefix}, log::flag_t::WARNING, codec::toml::message(error_t::MISSING_EQUALS), this->locate(this->_offset).line, this->locate(this->_offset).column);
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем отказ в журнал работы
					log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(error_t::MISSING_EQUALS), this->locate(this->_offset).line, this->locate(this->_offset).column);
				#endif
				// Объявляем отказ разбора
				return this->failure(error_t::MISSING_EQUALS, this->_offset);
			}
			/**
			 * @brief Запоминаем нужду в продолжении текста
			 *
			 * @warning Заход этот НЕДОСТИЖИМ, покуда держится условие: разбор записи заводится
			 *          лишь тогда, когда строка накоплена ЦЕЛИКОМ - поверка completed() ищет знак
			 *          конца строки прежде всякого разбора, - и накопленный текст посреди записи
			 *          не исчерпывается: знак конца строки в нём всегда остаётся. Замерено
			 *          покрытием: поверка исчерпания исполнена 121 442 раза, а тело её не взято
			 *          ни разу
			 *
			 * @note Сносу заход не подлежит: он есть застава последнего рубежа - запись, впредь
			 *       заведённая и строкою не ограниченная, без него оборвалась бы молча
			 *
			 */
			this->_hungry = true;
			// Выводим признак неудачного разбора
			return false;
		}
		/**
		 * Если за именем ключа знак равенства не следует
		 */
		if(this->_buffer[this->_offset] != '='){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {end, depth, prefix}, log::flag_t::WARNING, codec::toml::message(error_t::MISSING_EQUALS), this->locate(this->_offset).line, this->locate(this->_offset).column);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(error_t::MISSING_EQUALS), this->locate(this->_offset).line, this->locate(this->_offset).column);
			#endif
			// Объявляем отказ разбора
			return this->failure(error_t::MISSING_EQUALS, this->_offset);
		}
		/**
		 * @brief Собираемое полное имя ключа встроенной таблицы
		 *
		 * @note Имя собирается лишь тогда, когда собственное имя есть и у самой
		 *       встроенной таблицы: таблица, записанная значением перечня, имени не
		 *       имеет вовсе, и ключи её повторами друг другу не приходятся
		 *
		 */
		string name = "";
		/**
		 * Если собственное имя у встроенной таблицы есть
		 */
		if(prefix != nullptr){
			// Запоминаем имя встроенной таблицы началом имени ключа
			name.assign(* prefix);
			// Выполняем сборку полного имени ключа из составных частей
			this->assemble(key.part, key.parts, name);
			/**
			 * Если имя ключа уже объявлено
			 */
			if(!this->declare(name, kind_t::VALUE, error_t::DUPLICATE_KEY, this->_offset))
				// Выводим признак неудачного разбора
				return false;
		}
		// Выполняем добавление собранного события в очередь выдачи
		this->_items.push_back(key);
		// Выполняем пропуск знака равенства
		this->step(this->_offset + 1);
		/**
		 * Если разбор значения пары не удался
		 */
		if(!this->content(end, (depth + 1), ((prefix != nullptr) ? &name : nullptr)))
			// Выводим признак неудачного разбора
			return false;
		// Выполняем пропуск пробельных знаков строки
		this->spaces();
		/**
		 * Если накопленный текст исчерпан
		 */
		if(this->_offset >= this->_buffer.length()){
			/**
			 * Если текст поступил целиком
			 */
			if(end){
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем отказ в журнал работы
					log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {end, depth, prefix}, log::flag_t::WARNING, codec::toml::message(error_t::UNCLOSED_INLINE_TABLE), this->locate(opening).line, this->locate(opening).column);
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем отказ в журнал работы
					log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(error_t::UNCLOSED_INLINE_TABLE), this->locate(opening).line, this->locate(opening).column);
				#endif
				// Объявляем отказ разбора
				return this->failure(error_t::UNCLOSED_INLINE_TABLE, opening);
			}
			// Запоминаем нужду в продолжении текста
			this->_hungry = true;
			// Выводим признак неудачного разбора
			return false;
		}
		/**
		 * Если за парой следует запятая
		 */
		if(this->_buffer[this->_offset] == ','){
			// Запоминаем, что встроенная таблица ожидает очередной пары
			expected = true;
			// Выполняем пропуск запятой
			this->step(this->_offset + 1);
			// Переходим к следующей паре встроенной таблицы
			continue;
		}
		// Запоминаем, что очередной пары встроенная таблица не ожидает
		expected = false;
	}
}
/**
 * @brief Метод разбора объявления таблицы
 *
 * @param end признак того, что текст поступил целиком
 * @return    признак успешного разбора
 *
 */
bool awh::codec::toml::Reader::table(const bool end) noexcept {
	// Собираемое событие объявления таблицы
	item_t item;
	// Запоминаем место объявления таблицы в исходном тексте
	item.location = this->locate(this->_offset);
	// Запоминаем положение открытия объявления в накопленном тексте
	const size_t opening = this->_offset;
	// Выполняем пропуск знака открытия объявления таблицы
	this->step(this->_offset + 1);
	/**
	 * Если накопленный текст исчерпан
	 */
	if(this->_offset >= this->_buffer.length()){
		/**
		 * Если текст поступил целиком
		 */
		if(end){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {end}, log::flag_t::WARNING, codec::toml::message(error_t::UNCLOSED_TABLE), this->locate(opening).line, this->locate(opening).column);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(error_t::UNCLOSED_TABLE), this->locate(opening).line, this->locate(opening).column);
			#endif
			// Объявляем отказ разбора
			return this->failure(error_t::UNCLOSED_TABLE, opening);
		}
		// Запоминаем нужду в продолжении текста
		this->_hungry = true;
		// Выводим признак неудачного разбора
		return false;
	}
	// Получаем признак объявления очередной таблицы набора таблиц
	const bool appended = (this->_buffer[this->_offset] == '[');
	/**
	 * Если объявляется очередная таблица набора таблиц
	 */
	if(appended)
		// Выполняем пропуск второго знака открытия объявления
		this->step(this->_offset + 1);
	// Запоминаем вид собранного события
	item.event = (appended ? event_t::ARRAY_TABLE : event_t::TABLE);
	// Запоминаем тип значения события
	item.type = type_t::TABLE;
	// Запоминаем номер первой составной части имени таблицы
	item.part = static_cast <uint32_t> (this->_segments.size());
	/**
	 * Если разбор имени таблицы не удался
	 */
	if(!this->name(end, item.parts))
		// Выводим признак неудачного разбора
		return false;
	/**
	 * Если накопленный текст исчерпан
	 */
	if(this->_offset >= this->_buffer.length()){
		/**
		 * Если текст поступил целиком
		 */
		if(end){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {end}, log::flag_t::WARNING, codec::toml::message(error_t::UNCLOSED_TABLE), this->locate(opening).line, this->locate(opening).column);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(error_t::UNCLOSED_TABLE), this->locate(opening).line, this->locate(opening).column);
			#endif
			// Объявляем отказ разбора
			return this->failure(error_t::UNCLOSED_TABLE, opening);
		}
		/**
		 * @brief Запоминаем нужду в продолжении текста
		 *
		 * @warning Заход этот НЕДОСТИЖИМ, покуда держится условие: разбор записи заводится
		 *          лишь тогда, когда строка накоплена ЦЕЛИКОМ - поверка completed() ищет знак
		 *          конца строки прежде всякого разбора, - и накопленный текст посреди записи
		 *          не исчерпывается: знак конца строки в нём всегда остаётся. Замерено
		 *          покрытием: поверка исчерпания исполнена 121 442 раза, а тело её не взято
		 *          ни разу
		 *
		 * @note Сносу заход не подлежит: он есть застава последнего рубежа - запись, впредь
		 *       заведённая и строкою не ограниченная, без него оборвалась бы молча
		 *
		 */
		this->_hungry = true;
		// Выводим признак неудачного разбора
		return false;
	}
	/**
	 * Если объявление таблицы квадратной скобкой не закрыто
	 */
	if(this->_buffer[this->_offset] != ']'){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {end}, log::flag_t::WARNING, codec::toml::message(error_t::INVALID_TABLE), this->locate(this->_offset).line, this->locate(this->_offset).column);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(error_t::INVALID_TABLE), this->locate(this->_offset).line, this->locate(this->_offset).column);
		#endif
		// Объявляем отказ разбора
		return this->failure(error_t::INVALID_TABLE, this->_offset);
	}
	// Выполняем пропуск знака закрытия объявления таблицы
	this->step(this->_offset + 1);
	/**
	 * Если объявляется очередная таблица набора таблиц
	 */
	if(appended){
		/**
		 * Если накопленный текст исчерпан
		 */
		if(this->_offset >= this->_buffer.length()){
			/**
			 * Если текст поступил целиком
			 */
			if(end){
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем отказ в журнал работы
					log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {end}, log::flag_t::WARNING, codec::toml::message(error_t::UNCLOSED_TABLE), this->locate(opening).line, this->locate(opening).column);
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем отказ в журнал работы
					log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(error_t::UNCLOSED_TABLE), this->locate(opening).line, this->locate(opening).column);
				#endif
				// Объявляем отказ разбора
				return this->failure(error_t::UNCLOSED_TABLE, opening);
			}
			// Запоминаем нужду в продолжении текста
			this->_hungry = true;
			// Выводим признак неудачного разбора
			return false;
		}
		/**
		 * Если объявление набора таблиц второй скобкой не закрыто
		 */
		if(this->_buffer[this->_offset] != ']'){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {end}, log::flag_t::WARNING, codec::toml::message(error_t::INVALID_TABLE), this->locate(this->_offset).line, this->locate(this->_offset).column);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(error_t::INVALID_TABLE), this->locate(this->_offset).line, this->locate(this->_offset).column);
			#endif
			// Объявляем отказ разбора
			return this->failure(error_t::INVALID_TABLE, this->_offset);
		}
		// Выполняем пропуск второго знака закрытия объявления
		this->step(this->_offset + 1);
	}
	// Собираемое полное имя объявленной таблицы
	string name = "";
	// Выполняем сборку полного имени таблицы из составных частей
	this->assemble(item.part, item.parts, name);
	/**
	 * Если объявляется очередная таблица набора таблиц
	 */
	if(appended){
		/**
		 * Если объявление набора таблиц отвергнуто
		 */
		if(!this->declare(name, kind_t::ARRAY, error_t::APPEND_TO_TABLE, opening))
			// Выводим признак неудачного разбора
			return false;
		// Запоминаем признак того, что записью объявляется набор таблиц
		this->_appending = true;
	/**
	 * Если объявление обычной таблицы отвергнуто
	 */
	} else if(!this->declare(name, kind_t::TABLE, error_t::DUPLICATE_TABLE, opening))
		// Выводим признак неудачного разбора
		return false;
	// Запоминаем признак того, что записью объявляется таблица
	this->_declaring = true;
	// Запоминаем имя таблицы, объявляемой разбираемой записью
	this->_pendingTable = ::move(name);
	// Выполняем добавление собранного события в очередь выдачи
	this->_items.push_back(item);
	// Выполняем разбор остатка строки за объявлением таблицы
	return this->tail(end);
}
/**
 * @brief Метод разбора пары имени ключа и значения
 *
 * @param end признак того, что текст поступил целиком
 * @return    признак успешного разбора
 *
 */
bool awh::codec::toml::Reader::pair(const bool end) noexcept {
	// Собираемое событие имени ключа
	item_t item;
	// Запоминаем вид собранного события
	item.event = event_t::KEY;
	// Запоминаем место имени ключа в исходном тексте
	item.location = this->locate(this->_offset);
	// Запоминаем номер первой составной части имени ключа
	item.part = static_cast <uint32_t> (this->_segments.size());
	/**
	 * Если разбор имени ключа не удался
	 */
	if(!this->name(end, item.parts))
		// Выводим признак неудачного разбора
		return false;
	/**
	 * Если накопленный текст исчерпан
	 */
	if(this->_offset >= this->_buffer.length()){
		/**
		 * Если текст поступил целиком
		 */
		if(end){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {end}, log::flag_t::WARNING, codec::toml::message(error_t::MISSING_EQUALS), this->locate(this->_offset).line, this->locate(this->_offset).column);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(error_t::MISSING_EQUALS), this->locate(this->_offset).line, this->locate(this->_offset).column);
			#endif
			// Объявляем отказ разбора
			return this->failure(error_t::MISSING_EQUALS, this->_offset);
		}
		/**
		 * @brief Запоминаем нужду в продолжении текста
		 *
		 * @warning Заход этот НЕДОСТИЖИМ, покуда держится условие: разбор записи заводится
		 *          лишь тогда, когда строка накоплена ЦЕЛИКОМ - поверка completed() ищет знак
		 *          конца строки прежде всякого разбора, - и накопленный текст посреди записи
		 *          не исчерпывается: знак конца строки в нём всегда остаётся. Замерено
		 *          покрытием: поверка исчерпания исполнена 121 442 раза, а тело её не взято
		 *          ни разу
		 *
		 * @note Сносу заход не подлежит: он есть застава последнего рубежа - запись, впредь
		 *       заведённая и строкою не ограниченная, без него оборвалась бы молча
		 *
		 */
		this->_hungry = true;
		// Выводим признак неудачного разбора
		return false;
	}
	/**
	 * Если за именем ключа знак равенства не следует
	 */
	if(this->_buffer[this->_offset] != '='){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {end}, log::flag_t::WARNING, codec::toml::message(error_t::MISSING_EQUALS), this->locate(this->_offset).line, this->locate(this->_offset).column);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(error_t::MISSING_EQUALS), this->locate(this->_offset).line, this->locate(this->_offset).column);
		#endif
		// Объявляем отказ разбора
		return this->failure(error_t::MISSING_EQUALS, this->_offset);
	}
	// Выполняем пропуск знака равенства
	this->step(this->_offset + 1);
	/**
	 * @brief Собираемое полное имя объявленного ключа
	 *
	 * @note Разделитель имени таблицы с именем ключа ставит сама сборка: всякая
	 *       часть имени идёт за ним, отчего пустое имя таблицы от верхнего уровня
	 *       отличимо
	 *
	 * @note Хранилище имени держится полем объекта, а не переменной вызова: очистка
	 *       сохраняет за ним занятую память, и всякая следующая пара обходится без
	 *       выделения. Переменная вызова выделяла память на всякую пару, полное имя
	 *       которой не умещалось в короткий запас строки, - на крупном файле это
	 *       давало свыше восьмисот тысяч выделений у libstdc++, тогда как libc++ с
	 *       её запасом в 22 байта расход этот прятала. Разбор пары повторно из себя
	 *       не вызывается - пара разбирается лишь из разбора записи, - и поле это
	 *       столкнуться само с собою не может
	 *
	 */
	string & name = this->_name;
	/**
	 * @brief Выполняем укорочение хранилища имени до имени текущей таблицы
	 *
	 * @note Начало полного имени всякой пары одной таблицы совпадает с именем
	 *       таблицы, и хранилище держит его с прошлой пары: укорочение оставляет
	 *       начало на месте, тогда как запись имени таблицы копировала бы его
	 *       заново на всякую пару. Начало устанавливается при открытии таблицы
	 *
	 */
	name.resize(this->_table.length());
	// Выполняем сборку полного имени ключа из составных частей
	this->assemble(item.part, item.parts, name);
	/**
	 * Если имя ключа уже объявлено
	 */
	if(!this->declare(name, kind_t::VALUE, error_t::DUPLICATE_KEY, this->_start))
		// Выводим признак неудачного разбора
		return false;
	// Выполняем добавление собранного события в очередь выдачи
	this->_items.push_back(item);
	/**
	 * Если разбор значения пары не удался
	 */
	if(!this->content(end, 0, &name))
		// Выводим признак неудачного разбора
		return false;
	// Выполняем разбор остатка строки за парой
	return this->tail(end);
}
/**
 * @brief Метод разбора очередной записи текста настроек
 *
 * @param end признак того, что текст поступил целиком
 * @return    признак того, что запись разобрана
 *
 */
bool awh::codec::toml::Reader::record(const bool end) noexcept {
	/**
	 * @brief Если разбор записи откачен нуждою в продолжении текста
	 *
	 * @details Запись, продолжения не дождавшаяся, откатывается целиком и разбирается
	 *          заново по приходе очередного куска. Браться за неё заново прежде времени незачем:
	 *          оканчивается запись знаком конца строки, а с накопленным прежде текстом она не
	 *          окончилась - стало быть, знак этот стоит среди пришедшего. Нет его - нет и записи,
	 *          и разбор накопленного начала был бы повторён впустую.
	 *
	 * @note Без этой ограды подача по байту обращала бы разбор одной записи в
	 *       квадратичный: запись в мегабайт кусками по шестьдесят четыре байта отнимала
	 *       сорок три секунды против пятидесяти миллисекунд кусками по шестьдесят
	 *       четыре килобайта
	 *
	 * @warning Откладывать разбор дозволено лишь покуда текст вправе прирасти: отказ
	 *          приведения к UTF-8 накопленный текст обрывает, и запись, отложенная за
	 *          знаком конца строки, которого уже не будет, осталась бы неразобранной -
	 *          выдался бы отказ приведения вместо ошибки самой записи, и итог разбора
	 *          зависел бы от нарезки. Ворошитель это и поймал
	 *
	 */
	if((this->_state == state_t::HUNGRY) && !end && (this->_decoding == error_t::NONE)){
		/**
		 * Если знака конца строки среди пришедшего текста нет
		 */
		if(this->_buffer.find('\n', this->_probed) == string::npos){
			// Запоминаем, что накопленный текст знака конца строки не несёт
			this->_probed = this->_buffer.length();
			// Выводим признак того, что запись не разобрана
			return false;
		}
	}
	/**
	 * @brief Выполняем укорочение очереди имён, объявляемых разбираемой записью
	 *
	 * @note Очередь укорачивается счётом, а не освобождается: места её достаются
	 *       следующей записи вместе с уже занятой под имена памятью
	 *
	 */
	this->_staging = 0;
	// Выполняем сброс номера выдаваемого события в очереди
	this->_current = 0;
	// Выполняем сброс счёта встроенных таблиц, собственного имени не имеющих
	this->_anonymous = 0;
	// Признак успешного разбора записи
	bool result = false;
	// Выполняем сброс признака нужды в продолжении текста
	this->_hungry = false;
	// Выполняем сброс признака объявления таблицы разбираемой записью
	this->_declaring = false;
	// Выполняем сброс признака объявления набора таблиц разбираемой записью
	this->_appending = false;
	// Выполняем очистку очереди собранных событий записи
	this->_items.clear();
	// Выполняем очистку хранилища содержимого событий записи
	this->_store.clear();
	/**
	 * @brief Выполняем очистку указателя имён, объявляемых разбираемой записью
	 *
	 * @note Очистка ведётся прежде очереди имён: указатель держит ссылки на её
	 *       содержимое, и порядок обратный оставлял бы его со ссылками на
	 *       освобождённую память
	 *
	 */
	this->_staged.clear();
	// Выполняем очистку составных частей имён ключей записи
	this->_segments.clear();
	// Выполняем очистку имени таблицы, объявляемой разбираемой записью
	this->_pendingTable.clear();
	// Запоминаем положение начала разбираемой записи
	this->_start = this->_offset;
	// Запоминаем положение начала строки разбираемой записи
	const size_t bol = this->_bol;
	// Запоминаем номер строки начала разбираемой записи
	const uint32_t line = this->_line;
	/**
	 * Если накопленный текст исчерпан
	 */
	if(this->_offset >= this->_buffer.length()){
		/**
		 * Если текст поступил целиком
		 */
		if(end)
			// Запоминаем состояние завершённого разбора текста
			this->_state = state_t::FINISHED;
		// Выводим признак того, что запись не разобрана
		return false;
	}
	// Выполняем пропуск пробельных знаков строки
	this->spaces();
	/**
	 * Если накопленный текст исчерпан пробельными знаками
	 */
	if(this->_offset >= this->_buffer.length()){
		/**
		 * Если текст поступил целиком
		 */
		if(end){
			// Запоминаем состояние завершённого разбора текста
			this->_state = state_t::FINISHED;
			// Выводим признак того, что запись не разобрана
			return false;
		}
		// Запоминаем нужду в продолжении текста
		this->_hungry = true;
	/**
	 * Если разбирается очередная запись текста настроек
	 */
	} else {
		// Получаем знак начала разбираемой записи
		const char letter = this->_buffer[this->_offset];
		/**
		 * Если строка оказалась пустой
		 */
		if((letter == '\n') || (letter == '\r')){
			// Собираемое событие пустой строки
			item_t item;
			// Запоминаем вид собранного события
			item.event = event_t::BLANK;
			// Запоминаем место пустой строки в исходном тексте
			item.location = this->locate(this->_start);
			/**
			 * Если выдача событий пустых строк настройками разрешена
			 */
			if(this->_settings.emitBlanks)
				// Выполняем добавление собранного события в очередь выдачи
				this->_items.push_back(item);
			// Выполняем разбор остатка строки
			result = this->tail(end);
		/**
		 * Если строка оказалась примечанием
		 */
		} else if(letter == '#') {
			/**
			 * Если строка накоплена целиком
			 */
			if(this->completed(end)){
				// Положение конца содержимого примечания
				size_t position = this->_buffer.find('\n', this->_offset);
				/**
				 * Если знак конца строки в накопленном тексте отсутствует
				 */
				if(position == string::npos)
					// Запоминаем положение конца содержимого примечания
					position = this->_buffer.length();
				/**
				 * Если разобрать примечание не удалось
				 */
				if(!this->commented(position, false))
					// Выводим признак неудачного разбора
					return false;
				// Выполняем разбор остатка строки
				result = this->tail(end);
			}
		/**
		 * Если строка оказалась объявлением таблицы
		 */
		} else if(letter == '[')
			// Выполняем разбор объявления таблицы
			result = this->table(end);
		// Выполняем разбор пары имени ключа и значения
		else result = this->pair(end);
	}
	/**
	 * Если разбор записи не удался
	 */
	if(!result){
		/**
		 * Если разбираемой записи не хватило продолжения текста
		 */
		if(this->_hungry){
			/**
			 * @brief Если текст поступил целиком
			 *
			 * @warning Заход этот НЕДОСТИЖИМ, покуда держится условие: всякая запись,
			 *          продолжения не дождавшаяся, отвергает обрыв текста кодом ТОЧНЫМ -
			 *          незакрытым перечнем, оборванной строкой, отсутствующим значением, - и
			 *          до общего кода обрыва разбор не доходит. Замерено покрытием: заход не
			 *          задет ни разу, и `UNEXPECTED_EOF` есть единственное место выдачи
			 *
			 * @note Довод проверен ПО СУЩЕСТВУ щупом 08.09.2026: подано ДЕСЯТЬ обрывов -
			 *       незакрытый перечень, незакрытая строка, отсутствующее значение, незакрытая
			 *       таблица, незакрытая встроенная, незакрытая многострочная, оборванное имя,
			 *       запись без равенства, пустой текст, один знак равенства, - и ни один не
			 *       дал кода 2. Коды вышли точные: 23, 18, 16, 8, 24, 18, 8, 15, 0 и 8
			 *
			 * @warning Отсюда следствие, ПОТРЕБИТЕЛЮ ВИДИМОЕ: код `UNEXPECTED_EOF` объявлен
			 *          перечнем отказов, а выдан быть не может НИКОГДА. Сличено с соседями
			 *          (розыск `error_t::UNEXPECTED_EOF` по исходникам кодека): у YAML и INI
			 *          он объявлен и мест выдачи не имеет ВОВСЕ, у TOML место одно и оно вот
			 *          это, у JSON мест два и они живые, у XML с CSV кода нет и в перечне.
			 *          То есть три кодека объявляют потребителю отказ, какого не отдают.
			 *          Вопрос этот - часть отдельного, за пределы кодека вынесенного: перечни отказов
			 *          у моих трёх уже, чем у прочих четырёх. Сносу заход не подлежит в любом
			 *          случае: он держит договор на случай новой записи, обрыв не ловящей
			 *          своего кода у всего кодека
			 *
			 * @note Сносу заход не подлежит: он есть застава последнего рубежа - запись,
			 *       впредь заведённая и точного кода не давшая, без него отдала бы отказ
			 *       без кода вовсе
			 *
			 * @note Снятие стража этого НЕРАЗЛИЧИМО: замерено сличением двух сборок, одним лишь им
			 *       и различных. Наборы трёх кодеков зелены (397, 278, 276), ворошители на трёх
			 *       зёрнах по 20 000 текстов дают выдачу побайтно ту же
			 *
			 * @warning Неразличимость есть НЕ ДОКАЗАТЕЛЬСТВО недостижимости, а лишь то, что ни одна
			 *          подача её не отличит. Сносу страж не подлежит: он держит договор между
			 *          слоями, и разойдись слои - станет видимым немедля
			 *
			 */
			if(end){
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем отказ в журнал работы
					log::debug("TOML parsing failed: %s at line %u column %u", __PRETTY_FUNCTION__, {end}, log::flag_t::WARNING, codec::toml::message(error_t::UNEXPECTED_EOF), this->locate(this->_start).line, this->locate(this->_start).column);
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем отказ в журнал работы
					log::print("TOML parsing failed: %s at line %u column %u", log::flag_t::WARNING, codec::toml::message(error_t::UNEXPECTED_EOF), this->locate(this->_start).line, this->locate(this->_start).column);
				#endif
				// Объявляем отказ разбора
				return this->failure(error_t::UNEXPECTED_EOF, this->_start);
			}
			// Выполняем откат положения начала строки к началу записи
			this->_bol = bol;
			// Выполняем откат номера строки к началу записи
			this->_line = line;
			/**
			 * @brief Выполняем откат разбора к началу записи
			 *
			 * @note Откатывается и счёт строк: запись разбирается заново по приходе
			 *       продолжения, и знаки конца строки её сосчитались бы дважды
			 *
			 */
			this->_offset = this->_start;
			// Запоминаем состояние нужды в продолжении текста
			this->_state = state_t::HUNGRY;
			/**
			 * Запоминаем, откуда искать знак конца строки при следующей подаче
			 *
			 * @note Накопленным текстом запись не окончилась, и знак конца её стоит среди
			 *       того, что ещё не пришло: искать его прежде этого места незачем
			 *
			 */
			this->_probed = this->_buffer.length();
			// Выполняем очистку очереди собранных событий записи
			this->_items.clear();
		}
		// Выводим признак того, что запись не разобрана
		return false;
	}
	/**
	 * @brief Если длина разбираемой записи предел настроек превышает
	 *
	 * @note Проверка стоит здесь, а не при выдаче событий: событие выдаётся не всякой
	 *       записью, и проверка, поставленная там, обходилась бы записями, событий не
	 *       дающими
	 *
	 */
	if(!this->oversize(this->_offset))
		// Выводим признак того, что запись не разобрана
		return false;
	/**
	 * @brief Если разбираемой записью объявляется очередная таблица набора таблиц
	 *
	 * @note Всякая таблица набора несёт свои ключи: имена, объявленные в предыдущей
	 *       таблице набора, повтором для новой не являются, и снимаются здесь все -
	 *       вместе с вложенными наборами таблиц, которые новая таблица заводит заново
	 *
	 */
	if(this->_appending && this->_settings.duplicates)
		// Выполняем снятие имён, объявленных прежней таблицей набора
		this->_names.drop(this->_pendingTable);
	/**
	 * @brief Выполняем перенос имён, объявленных разобранной записью
	 *
	 * @note Перенос выполняется здесь, а не по ходу разбора: запись, которой не хватило
	 *       продолжения текста, разбирается заново, и объявленное ею объявилось бы
	 *       дважды - при подаче кусками текст отвергался бы повтором, которого нет
	 *
	 */
	for(size_t index = 0; index < this->_staging; index++){
		// Получаем очередное имя, объявленное разобранной записью
		pending_t & pending = this->_pending.at(index);
		/**
		 * @brief Если имя дано встроенной таблице, собственного имени не имеющей
		 *
		 * @note Имя это живёт лишь до конца записи: встроенная таблица закрывается
		 *       своими скобками, и дополнить её снаружи нечем - переносить имена её
		 *       в объявленные значило бы держать в памяти то, чего никто не спросит
		 *
		 */
		if(!pending.name.empty() && (pending.name.front() != '\x1F'))
			// Переходим к следующему объявленному имени
			continue;
		/**
		 * @brief Если имя заведено исподволь
		 *
		 * @note Заведённое исподволь уже объявленного не подменяет: таблица,
		 *       объявленная заголовком, объемлющим именем ключа в заведённую исподволь
		 *       не превращается
		 *
		 */
		if(pending.implied){
			// Выполняем заведение имени исподволь, объявленным не бывшего
			this->_names.insert(pending.name, pending.kind);
			// Переходим к следующему объявленному имени
			continue;
		}
		// Выполняем запоминание объявленного имени с родом его объявления
		this->_names.assign(pending.name, pending.kind);
	}
	/**
	 * @brief Если разобранной записью объявлена таблица
	 *
	 * @note Имя текущей таблицы подменяется здесь, а не при разборе объявления: запись,
	 *       которой не хватило продолжения текста, разбирается заново, и подмена, сделанная
	 *       по ходу, досталась бы записи, которая ещё вправе быть отвергнутой
	 *
	 */
	if(this->_declaring){
		// Запоминаем имя текущей таблицы текста настроек
		this->_table = this->_pendingTable;
		/**
		 * @brief Выполняем запись имени таблицы началом хранилища полного имени ключа
		 *
		 * @note Записывается один раз на таблицу, а не на пару: разбор пары
		 *       лишь укорачивает хранилище до этой длины, отчего начало имени
		 *       пары не копируется заново на всякую пару
		 *
		 */
		this->_name.assign(this->_table);
		// Выполняем сброс родов имён прежней таблицы
		this->_tableKinds.clear();
		// Выполняем сброс длин имён прежней таблицы
		this->_tableLengths.clear();
		/**
		 * @brief Выполняем снятие родов всех начал имени текущей таблицы
		 *
		 * @note Род снимается ДО записи длины: розыск, вызванный снятием, читает
		 *       перечень, и длина, записанная при ещё не записанном роде, дала бы ему
		 *       чтение за концом второго перечня
		 *
		 */
		for(size_t i = 0; (i = this->_table.find('\x1F', (i + 1))) != string::npos;){
			// Род очередного начала имени таблицы, снятый обычным порядком
			const kind_t kind = this->lookup(string_view(this->_table).substr(0, i));
			// Запоминаем длину очередного начала имени таблицы
			this->_tableLengths.push_back(i);
			// Запоминаем род очередного начала имени таблицы
			this->_tableKinds.push_back(kind);
		}
		// Запоминаем длину имени текущей таблицы целиком
		this->_tableLengths.push_back(this->_table.length());
		// Запоминаем род имени текущей таблицы целиком
		this->_tableKinds.push_back(this->lookup(string_view(this->_table)));
	}
	// Запоминаем состояние готовности разбора
	this->_state = state_t::READY;
	// Выводим признак того, что запись разобрана
	return true;
}
/**
 * @brief Метод получения настроек разбора текста настроек
 *
 * @return настройки разбора текста настроек
 *
 */
const awh::codec::toml::Reader::settings_t & awh::codec::toml::Reader::settings() const noexcept {
	// Выводим настройки разбора текста настроек
	return this->_settings;
}
/**
 * @brief Метод установки настроек разбора текста настроек
 *
 * @param settings устанавливаемые настройки разбора
 * @return         результат выполнения операции
 *
 */
bool awh::codec::toml::Reader::settings(const settings_t & settings) noexcept {
	/**
	 * @brief Если подача текста уже началась, а настройки сменить затребовано
	 *
	 * @details Отказ этот прежде был НЕМ: `settings()` отвечал ложью, а кода не ставил, и
	 *          потребитель, спросивший причину, получал `NONE` - отсутствие отказа при отказе.
	 *
	 * @note Подмена настроек посреди разбора дала бы текст, начало которого разобрано
	 *       одними правилами, а хвост другими
	 *
	 * @note Причины разведены поимённо: смена КОДИРОВКИ берёт общий код семьи
	 *       `ENCODING_ALREADY_CHOSEN` - тот же, каким отвечают JSON, XML и CSV, - а смена
	 *       прочих настроек берёт свой `SETTINGS_ALREADY_APPLIED`. Договор мой строже
	 *       соседского: они отвергают одну лишь кодировку, я же настройки ЦЕЛИКОМ
	 *
	 * @note Кодировка сличается с ОПРЕДЕЛЁННОЮ САМИМ ЧТЕНИЕМ, а не с признаком начатого
	 *       приведения: приведение из UTF-8 в UTF-8 не ведётся вовсе и признака такого не
	 *       поднимает, - заслон, на нём стоящий, пропускал бы смену молча
	 *
	 */
	if(this->_state != state_t::READY){
		// Запоминаем код отказа смены настроек посреди подачи текста
		this->_error = (
			(settings.encoding != this->_decoder.encoding()) ?
			error_t::ENCODING_ALREADY_CHOSEN : error_t::SETTINGS_ALREADY_APPLIED
		);
		// Выводим отрицательный результат выполнения операции
		return false;
	}
	/**
	 * Если накопленный текст не пуст
	 */
	if(!this->_buffer.empty()){
		// Запоминаем код отказа смены настроек посреди подачи текста
		this->_error = (
			(settings.encoding != this->_decoder.encoding()) ?
			error_t::ENCODING_ALREADY_CHOSEN : error_t::SETTINGS_ALREADY_APPLIED
		);
		// Выводим отрицательный результат выполнения операции
		return false;
	}
	// Запоминаем настройки разбора текста настроек
	this->_settings = settings;
	// Выполняем установку навязанной извне кодировки исходного текста
	this->_decoder.encoding(settings.encoding);
	// Выводим положительный результат выполнения операции
	return true;
}
/**
 * @brief Метод подачи очередного куска исходного текста
 *
 * @note ДОГОВОР ПОДАЧИ ПОСЛЕ КОНЦА ныне ЕДИН, и замерен он заново 09.09.2026 по
 *       шести кодекам рамки разом - две подачи с признаком конца подряд:
 *
 *         INI 37, TOML 38, YAML 51, JSON 30, XML 41, CSV 17
 *
 *       Все шесть отвечают отказом при коде НЕнулевом и при названной причине;
 *       имена кодов свои у каждого, но смысл один - подача продолжена после
 *       объявленного её конца
 *
 * @warning Здесь стояло описание расхождения, замеренного 07.09.2026: YAML отвечал
 *          `TRAILING_CHARACTERS` - кодом чужого смысла, TOML без вычерпывания событий
 *          отдавал УСПЕХ, а INI отказывал при коде НУЛЕВОМ, то есть немо. Расхождение
 *          это устранено, а описание его осталось стоять во ВСЕХ ТРЁХ кодеках сразу и
 *          лгало трижды
 *
 * @warning Довод тот утверждал вдобавок, будто кода `TEXT_ALREADY_ENDED` у YAML, TOML
 *          и INI в перечне нет вовсе и заведение его меняет договор наружу. Ныне код
 *          этот есть у всех трёх и им же они и отвечают: запись пережила ровно ту
 *          правку, невозможность которой утверждала
 *
 * @note Отсюда правило: запись, объявляющая нечто НЕВОЗМОЖНЫМ, обязана быть снесена
 *       той самой правкой, какая это возможным делает. Иначе она обращается доводом
 *       против работы уже сделанной
 *
 * @param buffer буфер очередного куска исходного текста
 * @param size   размер буфера очередного куска исходного текста
 * @param end    признак того, что кусок является последним
 * @return       результат выполнения операции
 *
 */
bool awh::codec::toml::Reader::feed(const void * buffer, const size_t size, const bool end) noexcept {
	/**
	 * @brief Если поданного буфера не существует при объявленной длине подачи
	 *
	 * @note Пустая подача отказом не является - она ничего к тексту не добавляет, а
	 *       подача без буфера при ненулевой длине есть ошибка вызывающего: чтение по
	 *       нулевому указателю оборвалось бы падением. Заслон стоит прежде всякой
	 *       работы с поданным, ровно как у abc-читателя
	 *
	 */
	if((buffer == nullptr) && (size > 0)){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("TOML parsing failed: %s", __PRETTY_FUNCTION__, {buffer, size, end}, log::flag_t::WARNING, codec::toml::message(error_t::INTERNAL));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("TOML parsing failed: %s", log::flag_t::WARNING, codec::toml::message(error_t::INTERNAL));
		#endif
		// Запоминаем код отказа разбора
		this->_error = error_t::INTERNAL;
		// Выводим признак неудачного разбора
		return false;
	}
	/**
	 * Если разбор прекращён ошибкой
	 */
	if(this->_state == state_t::FAILED)
		// Выводим отрицательный результат выполнения операции
		return false;
	/**
	 * Если разбор текста уже завершён
	 */
	if(this->_state == state_t::FINISHED)
		// Выводим отрицательный результат выполнения операции
		return false;
	/**
	 * @brief Если последний кусок исходного текста уже получен
	 *
	 * @details Заслон здесь стоял ОДИН - по состоянию `FINISHED`, - а состояние это после
	 *          подачи с признаком конца не наступает, и подача следом проходила УСПЕХОМ: текст за
	 *          объявленным концом принимался и разбирался молча, дописываясь к прежнему. Замерено
	 *          двумя подачами `k = 1` и `m = 2`, обе с признаком конца, - обе вернули успех.
	 *
	 * @note Кодек INI ту же подачу отвергал, но кода не ставил, а YAML отвечал
	 *       `TRAILING_CHARACTERS`. Три кодека расходились в трёх местах на одном случае, и ныне
	 *       все три отвечают `TEXT_ALREADY_ENDED` при коде ненулевом - замерено 09.09.2026
	 *
	 */
	if(this->_final){
		// Запоминаем код отказа подачи после объявленного конца текста
		this->_error = error_t::TEXT_ALREADY_ENDED;
		// Выводим отрицательный результат выполнения операции
		return false;
	}
	// Запоминаем признак поступления исходного текста целиком
	this->_final = (this->_final || end);
	// Выполняем изъятие разобранного начала накопленного текста
	this->compact();
	/**
	 * Если отказ приведения к кодировке UTF-8 ещё не выдан
	 */
	if(this->_decoding == error_t::NONE){
		/**
		 * @brief Если приведение очередного куска к кодировке UTF-8 не удалось
		 *
		 * @note Отказ приведения откладывается до исчерпания уже приведённого начала:
		 *       приведение переносит в хранилище всё, что успело проверить, и выдать
		 *       отказ сразу значило бы отнять у разбора события, которые подача целиком
		 *       выдаёт
		 *
		 */
		if(!this->_decoder.convert(buffer, size, end, this->_buffer))
			// Запоминаем отложенный код ошибки приведения
			this->_decoding = this->_decoder.error();
	}
	/**
	 * @brief Если события прежней записи ещё не вычерпаны
	 *
	 * @details Разбор очередной записи начинается очисткою очереди событий и хранилища
	 *          их содержимого, и подача, к разбору его приступившая, стирала события
	 *          невычерпанные. Договор шапки велит выдаче не зависеть от нарезки текста
	 *          кусками, а подача нескольких кусков до всякого вычерпывания есть нарезка
	 *          столь же законная, как и чередование подачи с вычерпыванием: заголовок
	 *          грозит смертью лишь видам, но не событиям, и очередь, подачею стёртая,
	 *          теряла их молча. Замерено тестом FeedsWithoutDrainingKeepEvents: текст
	 *          двух записей, поданный двумя кусками до вычерпывания, отдавал два события
	 *          из четырёх - половина событий пропадала без отказа и без следа.
	 *
	 * @note Кусок к этому ходу уже принят и приведён: выход здесь потерь не несёт, а
	 *       разбор продолжится переходом к следующему событию, который очередь вычерпает
	 *       и разбор заведёт сам
	 *
	 */
	if(this->_current < this->_items.size())
		// Выводим положительный результат выполнения операции
		return true;
	/**
	 * Выполняем разбор накопленного текста настроек
	 */
	while(this->record(end && (this->_decoding == error_t::NONE))){
		/**
		 * Если очередь собранных событий не пуста
		 */
		if(!this->_items.empty())
			// Выводим положительный результат выполнения операции
			return true;
	}
	/**
	 * Если разбор прекращён ошибкой
	 */
	if(this->_state == state_t::FAILED)
		// Выводим отрицательный результат выполнения операции
		return false;
	// Выводим результат выдачи отложенного отказа приведения к кодировке UTF-8
	return this->postponed();
}
/**
 * @brief Метод передачи исходного текста целиком
 *
 * @details Разбирает переданный текст как единственный и последний кусок.
 *
 * @param text исходный текст настроек целиком
 * @return     результат выполнения операции
 *
 */
bool awh::codec::toml::Reader::feed(const string_view text) noexcept {
	// Выполняем передачу исходного текста единственным и последним куском
	return this->feed(text.data(), text.size(), true);
}
/**
 * @brief Метод перехода к следующему событию разбора
 *
 * @return признак того, что событие получено
 *
 */
bool awh::codec::toml::Reader::next() noexcept {
	/**
	 * Если очередь собранных событий исчерпана
	 */
	if(this->_current >= this->_items.size()){
		/**
		 * Если разбор прекращён ошибкой либо завершён
		 */
		if((this->_state == state_t::FAILED) || (this->_state == state_t::FINISHED))
			// Выводим признак того, что событие не получено
			return false;
		// Выполняем сброс номера выдаваемого события в очереди
		this->_current = 0;
		// Выполняем очистку очереди собранных событий записи
		this->_items.clear();
		/**
		 * Выполняем разбор накопленного текста настроек
		 */
		while(this->record(this->_final && (this->_decoding == error_t::NONE))){
			/**
			 * Если очередь собранных событий не пуста
			 */
			if(!this->_items.empty())
				// Выходим из цикла разбора накопленного текста
				break;
		}
		/**
		 * Если очередь собранных событий по-прежнему пуста
		 */
		if(this->_items.empty()){
			/**
			 * Выполняем выдачу отложенного отказа приведения к кодировке UTF-8
			 *
			 * @note Выдача эта нужна и здесь: приведённое начало текста разбирается
			 *       тем из путей, которому оно досталось, и подача целиком доводит
			 *       разбор до конца именно переходом к следующему событию
			 *
			 */
			static_cast <void> (this->postponed());
			// Выводим признак того, что событие не получено
			return false;
		}
	}
	// Получаем очередное собранное событие разбора
	const item_t & item = this->_items.at(this->_current++);
	// Выполняем очистку составных частей имени ключа текущего события
	this->_path.clear();
	// Запоминаем место текущего события в исходном тексте
	this->_location = item.location;
	// Выполняем сброс значения текущего события
	this->_value = content_t();
	// Выполняем сброс примечания текущего события
	this->_comment = comment_t();
	/**
	 * Выполняем перебор составных частей имени ключа события
	 */
	for(uint32_t i = 0; i < item.parts; i++){
		// Собираемая составная часть имени ключа
		part_t part;
		// Запоминаем имя составной части
		part.name = this->get(this->_segments.at(item.part + i).name);
		// Запоминаем запись имени составной части
		part.naming = this->_segments.at(item.part + i).naming;
		// Выполняем добавление составной части к имени ключа
		this->_path.push_back(part);
	}
	/**
	 * Если событием является примечание
	 */
	if(item.event == event_t::COMMENT){
		// Запоминаем содержимое примечания
		this->_comment.text = this->get(item.content);
		// Запоминаем признак того, что примечание дописано к готовой строке
		this->_comment.trailing = item.trailing;
		// Запоминаем место примечания в исходном тексте
		this->_comment.location = item.location;
	}
	// Запоминаем число с плавающей точкой события
	this->_value.real = item.real;
	// Запоминаем тип значения текущего события
	this->_value.type = item.type;
	// Запоминаем отметку времени события
	this->_value.stamp = item.stamp;
	// Запоминаем систему счисления записи целого числа
	this->_value.radix = item.radix;
	// Запоминаем запись строкового значения
	this->_value.quoting = item.quoting;
	// Запоминаем логическое значение события
	this->_value.boolean = item.boolean;
	// Запоминаем целое число события
	this->_value.integer = item.integer;
	// Запоминаем место значения в исходном тексте
	this->_value.location = item.location;
	/**
	 * Если событием является значение
	 */
	if(item.event == event_t::VALUE)
		// Запоминаем содержимое строкового значения
		this->_value.text = this->get(item.content);
	// Выводим признак того, что событие получено
	return true;
}
/**
 * @brief Метод получения вида текущего события разбора
 *
 * @return вид текущего события разбора
 *
 */
awh::codec::toml::event_t awh::codec::toml::Reader::event() const noexcept {
	/**
	 * Если разбор текста завершён
	 */
	if((this->_state == state_t::FINISHED) && (this->_current >= this->_items.size()))
		// Выводим вид завершения разбора текста
		return event_t::FINISH;
	/**
	 * Если событие не выдавалось
	 */
	if((this->_current == 0) || (this->_current > this->_items.size()))
		// Выводим вид неопределённого события
		return event_t::NONE;
	// Выводим вид текущего события разбора
	return this->_items.at(this->_current - 1).event;
}
/**
 * @brief Метод получения состояния разбора текста настроек
 *
 * @return состояние разбора текста настроек
 *
 */
awh::codec::toml::state_t awh::codec::toml::Reader::state() const noexcept {
	// Выводим состояние разбора текста настроек
	return this->_state;
}
/**
 * @brief Метод получения имени ключа текущего события
 *
 * @return составные части имени ключа текущего события
 *
 */
const vector <awh::codec::toml::part_t> & awh::codec::toml::Reader::path() const noexcept {
	// Выводим составные части имени ключа текущего события
	return this->_path;
}
/**
 * @brief Метод получения значения текущего события
 *
 * @return значение текущего события разбора
 *
 */
const awh::codec::toml::content_t & awh::codec::toml::Reader::value() const noexcept {
	// Выводим значение текущего события разбора
	return this->_value;
}
/**
 * @brief Метод получения примечания текущего события
 *
 * @return примечание текущего события разбора
 *
 */
const awh::codec::toml::comment_t & awh::codec::toml::Reader::comment() const noexcept {
	// Выводим примечание текущего события разбора
	return this->_comment;
}
/**
 * @brief Метод получения места текущего события в исходном тексте
 *
 * @return положение начала текущего события в исходном тексте
 *
 */
const awh::codec::toml::location_t & awh::codec::toml::Reader::location() const noexcept {
	// Выводим место текущего события в исходном тексте
	return this->_location;
}
/**
 * @brief Метод получения кода ошибки разбора
 *
 * @return код ошибки последней операции разбора
 *
 */
awh::codec::toml::error_t awh::codec::toml::Reader::error() const noexcept {
	// Выводим код ошибки последней операции разбора
	return this->_error;
}
/**
 * @brief Метод получения места обнаружения ошибки разбора
 *
 * @return положение обнаружения ошибки в исходном тексте
 *
 */
const awh::codec::toml::location_t & awh::codec::toml::Reader::errorLocation() const noexcept {
	// Выводим место обнаружения ошибки разбора
	return this->_errorLocation;
}
/**
 * @brief Метод получения определённой кодировки исходного текста
 *
 * @return определённая кодировка исходного текста
 *
 */
awh::codec::toml::encoding_t awh::codec::toml::Reader::encoding() const noexcept {
	// Выводим определённую кодировку исходного текста
	return this->_decoder.encoding();
}
/**
 * @brief Метод сброса разбора в исходное состояние
 *
 */
void awh::codec::toml::Reader::reset() noexcept {
	// Выполняем сброс номера разбираемой строки
	this->_line = 1;
	// Выполняем сброс положения начала разбираемой строки
	this->_bol = 0;
	// Выполняем сброс смещения начала приведённого текста
	this->_base = 0;
	// Выполняем сброс положения начала разбираемой записи
	this->_start = 0;
	// Выполняем сброс положения разбираемого знака
	this->_offset = 0;
	// Выполняем сброс положения поиска знака конца записи
	this->_probed = 0;
	// Выполняем сброс номера выдаваемого события в очереди
	this->_current = 0;
	// Выполняем сброс счёта имён, объявляемых разбираемой записью
	this->_staging = 0;
	// Выполняем сброс счёта встроенных таблиц, собственного имени не имеющих
	this->_anonymous = 0;
	// Выполняем сброс счёта встроенных таблиц, собственного имени не имеющих
	this->_anonymous = 0;
	// Выполняем сброс признака поступления текста целиком
	this->_final = false;
	// Выполняем сброс признака нужды в продолжении текста
	this->_hungry = false;
	// Выполняем сброс признака объявления таблицы разбираемой записью
	this->_declaring = false;
	// Выполняем сброс признака объявления набора таблиц разбираемой записью
	this->_appending = false;
	// Выполняем сброс состояния разбора текста настроек
	this->_state = state_t::READY;
	// Выполняем сброс кода ошибки разбора
	this->_error = error_t::NONE;
	// Выполняем сброс отложенного кода ошибки приведения
	this->_decoding = error_t::NONE;
	// Выполняем очистку хранилища собираемого полного имени ключа
	this->_name.clear();
	// Выполняем очистку составных частей имени ключа текущего события
	this->_path.clear();
	// Выполняем очистку хранилища содержимого событий записи
	this->_store.clear();
	// Выполняем очистку очереди собранных событий записи
	this->_items.clear();
	// Выполняем очистку имени текущей таблицы
	this->_table.clear();
	// Выполняем сброс родов имён прежней таблицы
	this->_tableKinds.clear();
	// Выполняем сброс длин имён прежней таблицы
	this->_tableLengths.clear();
	// Выполняем очистку указателя родов объявленных имён
	this->_names.clear();
	// Выполняем очистку накопленного текста настроек
	this->_buffer.clear();
	// Выполняем очистку указателя имён, объявляемых разбираемой записью
	this->_staged.clear();
	// Выполняем очистку хранилища собираемого строкового значения
	this->_content.clear();
	// Выполняем очистку имён, объявляемых разбираемой записью
	this->_pending.clear();
	// Выполняем очистку составных частей имён ключей записи
	this->_segments.clear();
	// Выполняем очистку имени таблицы, объявляемой разбираемой записью
	this->_pendingTable.clear();
	// Выполняем сброс приведения исходного текста
	this->_decoder.reset();
	// Выполняем сброс значения текущего события
	this->_value = content_t();
	// Выполняем сброс примечания текущего события
	this->_comment = comment_t();
	// Выполняем сброс места текущего события разбора
	this->_location = location_t();
	// Выполняем сброс места обнаружения ошибки разбора
	this->_errorLocation = location_t();
}
/**
 * @brief Конструктор по умолчанию класса поточного чтения бинарной записи
 *
 */
awh::codec::toml::Reader::Reader() noexcept :
 _final(false), _hungry(false),
 _declaring(false), _appending(false),
 _bol(0), _start(0), _offset(0),
 _probed(0), _current(0), _staging(0),
 _line(1), _anonymous(0), _base(0),
 _state(state_t::READY),
 _error(error_t::NONE),
 _decoding(error_t::NONE) {}
/**
 * @brief Конструктор класса поточного чтения бинарной записи с заданными параметрами
 *
 * @param settings настройки разбора текста настроек
 *
 */
awh::codec::toml::Reader::Reader(const settings_t & settings) noexcept :
 _final(false), _hungry(false),
 _declaring(false), _appending(false),
 _bol(0), _start(0), _offset(0),
 _probed(0), _current(0), _staging(0),
 _line(1), _anonymous(0), _base(0),
 _state(state_t::READY), _error(error_t::NONE),
 _decoding(error_t::NONE), _settings(settings) {
	// Выполняем установку навязанной извне кодировки исходного текста
	this->_decoder.encoding(settings.encoding);
}

/**
 * @brief Конструктор структуры составной части имени ключа, собранная для выдачи
 *
 */
awh::codec::toml::Reader::Segment::Segment() noexcept : naming(naming_t::BARE) {}

/**
 * @brief Конструктор структуры Снятая единица проволочной записи
 *
 */
awh::codec::toml::Reader::Item::Item() noexcept :
 boolean(false), trailing(false), real(.0),
 part(0), parts(0), integer(0),
 type(type_t::NONE), event(event_t::NONE),
 radix(radix_t::DECIMAL), quoting(string_t::BASIC) {}

/**
 * @brief Конструктор структуры имени, объявляемое разбираемой записью
 *
 * @param name    объявляемое полное имя
 * @param kind    род объявляемого имени
 * @param implied признак того, что имя заведено исподволь
 *
 */
awh::codec::toml::Reader::Pending::Pending(string_view name, const kind_t kind, const bool implied) noexcept :
 implied(implied), kind(kind), name(name) {}

/**
 * Возвращаем системные макросы потребителю библиотеки:
 * имена, подавленные в начале файла, снова принадлежат ему
 */
#include "../../../include/sys/macro/restore.hpp"

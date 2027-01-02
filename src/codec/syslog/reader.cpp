/**
 * @file reader.cpp
 * @date 2026-09-07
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
 * @brief Реализация потокового чтения сообщений системного журнала — разбора приставки приоритета,
 *        самоопределения описания записи, разбора заголовков RFC 3164 и RFC 5424, структурированных
 *        данных и текста сообщения
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Подключаем заголовочный файл проекта
 */
#include "../../../include/sys/log.hpp"

/**
 * Подключаем заголовочный файл модуля
 */
#include "../../../include/codec/syslog/reader.hpp"

/**
 * Подключаем заголовочный файл средств UTF-8
 *
 * @note Годность текста кодировке поверяется ходом рамки, а не своим разбором: держать
 *       один договор в двух местах значило бы разводить их молча при правке одного
 *
 */
#include "../../../include/encoding/unicode/utf8.hpp"

/**
 * Подавляем системные макросы, занявшие имена членов перечислений ниже
 */
#include "../../../include/sys/macro/suppress.hpp"

/**
 * Используем стандартное пространство имён
 */
using namespace std;

/**
 * @brief Пространство имён внутренних определений разбора
 *
 */
namespace {
	/**
	 * @brief Наибольшее число знаков в долях секунды, какое допускает RFC 5424
	 *
	 * @details Раздел 6.2.3.1 назначает предел прямо: приложение системного журнала
	 *          НЕ ДОЛЖНО писать более шести знаков после точки.
	 *
	 */
	constexpr size_t MAX_SECFRAC = 6;
	/**
	 * @brief Количество полей заголовка записи RFC 5424, структурированным данным предшествующих
	 *
	 * @details Описание назначает их шесть и порядок их закрепляет: номер описания, дата,
	 *          узел, приложение, работа и опознаватель сообщения.
	 *
	 */
	constexpr size_t MODERN_FIELDS = 6;
	/**
	 * @brief Смещение разбора, начиная с какого хранилище уплотняется
	 *
	 * @details Уплотнение стоит перекладывания хвоста, и делать его на всякий поданный
	 *          кусок было бы дороже самого разбора.
	 *
	 */
	constexpr size_t COMPACT_THRESHOLD = 0x10000;
	/**
	 * @brief Запись даты с пробелом вместо знака «T»
	 *
	 * @details Описаниями системного журнала вид этот НЕ назначен вовсе, но живыми
	 *          устройствами пишется: так дату записывает, к примеру, syslog-ng.
	 *
	 */
	constexpr string_view SPACED_DATE_FORMAT = "%Y-%m-%d %H:%M:%S";
	
	/**
	 * @brief Функция поверки поля заголовка на набор знаков, описанием назначенный
	 *
	 * @details Разделы 6.2.4-6.2.7 назначают полям заголовка - имени узла, названию
	 *          приложения, опознавателю работы и опознавателю сообщения - набор PRINTUSASCII:
	 *          знаки от 33 до 126 включительно. Пробел, управляющие знаки и всё, что вне ASCII,
	 *          описанием запрещены.
	 *
	 * @warning Поверка эта зовётся ЛИШЬ при строгом сличении: живые устройства пишут в
	 *          имени узла и знаки своей письменности, и отвергать их при слабом сличении
	 *          значило бы терять события. Заведено 15.09.2026 по щупу набора знаков:
	 *          строгое сличение длины полей стерегло, а набор знаков - нет, и запись с
	 *          управляющим знаком внутри имени узла принималась молча
	 *
	 * @param field поле заголовка записи
	 * @return      признак соответствия поля набору знаков описания
	 *
	 */
	static bool printable(const string_view field) noexcept {
		/**
		 * Выполняем перебор всех знаков поля заголовка
		 */
		for(size_t i = 0; i < field.size(); i++){
			// Получаем очередной знак поля заголовка беззнаковым
			const uint8_t letter = static_cast <uint8_t> (field[i]);
			// Если знак поля за набор PRINTUSASCII выходит
			if((letter < 33) || (letter > 126))
				// Выводим отказ поверки: знак этот описанием запрещён
				return false;
		}
		// Выводим признак соответствия поля набору знаков описания
		return true;
	}
	/**
	 * @brief Функция поверки имени структурированных данных на набор знаков описания
	 *
	 * @details RFC 5424, раздел 6.3.3, задаёт именам свой набор, от заголовочных полей
	 *          отличный: `SD-NAME = 1*32 PRINTUSASCII`, за вычетом знака равенства, пробела,
	 *          закрывающей скобки и кавычки. Все четыре изъятия поверяются здесь, а не
	 *          возлагаются на разбор.
	 *
	 * @note Поверка эта отдельная, а не `printable`: набор тут УЖЕ печатного, и слить
	 *       их в один ход значило бы отвергать кавычку в полях заголовка, где она
	 *       описанием дозволена
	 *
	 * @warning Довод «разделители разбором отсеяны» верен НЕ ДЛЯ ВСЕХ четырёх и
	 *          опорою служить не может: имя поля разбор обрывает знаком равенства,
	 *          пробелом и скобкой, а имя БЛОКА - лишь пробелом и скобкой, отчего знак
	 *          равенства в опознаватель блока проходит свободно. Первая редакция этой
	 *          поверки 16.09.2026 на том доводе и стояла, и `[exa=mple@1 ...]`
	 *          принималось ею по-прежнему. Щуп поймал; впредь изъятия поверять все,
	 *          не полагаясь на устройство разбора
	 *
	 * @param name имя структуры либо поля структурированных данных
	 * @return     признак соответствия имени набору знаков описания
	 *
	 */
	static bool named(const string_view name) noexcept {
		/**
		 * Выполняем перебор всех знаков имени
		 */
		for(size_t i = 0; i < name.size(); i++){
			// Получаем очередной знак имени беззнаковым
			const uint8_t letter = static_cast <uint8_t> (name[i]);
			// Если знак имени за набор PRINTUSASCII выходит
			if((letter < 33) || (letter > 126))
				// Выводим отказ поверки: знак этот описанием запрещён
				return false;
			/**
			 * Если знак имени есть одно из четырёх изъятий описания
			 */
			switch(letter){
				// Если знак имени есть кавычка, описанием изъятая
				case static_cast <uint8_t> ('"'):
				// Если знак имени есть знак равенства, описанием изъятый
				case static_cast <uint8_t> ('='):
				// Если знак имени есть пробел, описанием изъятый
				case static_cast <uint8_t> (' '):
				// Если знак имени есть закрывающая скобка, описанием изъятая
				case static_cast <uint8_t> (']'):
					// Выводим отказ поверки: знак этот описанием изъят
					return false;
			}
		}
		// Выводим признак соответствия имени набору знаков описания
		return true;
	}
	/**
	 * @brief Функция поверки числа, записанного двумя знаками, на попадание в границы
	 *
	 * @param text  запись даты сообщения
	 * @param begin смещение первого знака числа
	 * @param least наименьшее допустимое значение
	 * @param most  наибольшее допустимое значение
	 * @return      признак того, что число записано двумя цифрами и в границы попадает
	 *
	 */
	static bool bounded(const string_view text, const size_t begin, const uint32_t least, const uint32_t most) noexcept {
		// Если знаков числа в записи не хватает
		if((begin + 1) >= text.size())
			// Выводим отказ поверки: запись числа усечена
			return false;
		// Если знаки числа цифрами не являются
		if((text[begin] < '0') || (text[begin] > '9') || (text[begin + 1] < '0') || (text[begin + 1] > '9'))
			// Выводим отказ поверки: число записано не цифрами
			return false;
		// Собираем значение числа из двух его цифр
		const uint32_t value = (static_cast <uint32_t> (text[begin] - '0') * 10) + static_cast <uint32_t> (text[begin + 1] - '0');
		// Выводим признак попадания числа в назначенные границы
		return ((value >= least) && (value <= most));
	}
	/**
	 * @brief Функция поверки записи даты на требования RFC 5424, разделу 6.2.3.1 сверх RFC 3339
	 *
	 * @details Описание системного журнала берёт от RFC 3339 подмножество и добавляет
	 *          к нему четыре запрета своих: буквы «T» и «Z» обязаны быть прописными, скачущая
	 *          секунда запрещена, знаков долей не более шести, смещение «-00:00» не допускается.
	 *          Ход разбора каркаса знает RFC 3339 целиком и потому принимает всё перечисленное.
	 *
	 * @warning Поверка эта зовётся ЛИШЬ при строгом сличении: живые устройства пишут и
	 *          строчную «z», и скачущую секунду, и отвергать их при слабом сличении
	 *          значило бы терять события. Заведено 15.09.2026 по щупу оборота дат:
	 *          строгое сличение принимало пять записей из восьми, описанию противных,
	 *          и расходилось само с собою - строчную «t» оно отвергало, а «z» нет
	 *
	 * @param timestamp запись даты сообщения
	 * @return          признак соответствия записи требованиям описания
	 *
	 */
	static bool strictTimestamp(const string_view timestamp) noexcept {
		// Наименьшая запись даты описания: «1985-04-12T23:20:50Z»
		if(timestamp.size() < 20)
			// Выводим отказ поверки: записи короче наименьшей описанию не отвечают
			return false;
		/**
		 * Если числа записи за границы, описанием назначенные, выходят
		 *
		 * @details Границы эти назначает ABNF раздела 6.2.3.1: месяц 01-12, день 01-31,
		 *          час 00-23, минута и секунда 00-59. Секунда 60 отвергается отдельно ниже, ибо
		 *          скачущую секунду описание запрещает особо.
		 *
		 * @warning Поверка эта стоит ЗДЕСЬ, а не у модуля дат, намеренно, и заведена
		 *          15.09.2026 намеренно. Прежде границы эти стерёг разбор
		 *          каркаса, и строгое сличение было зелено ЧУЖОЮ строгостью: модуль дат
		 *          держит несколько описаний разом, единого полного описания дат не
		 *          существует вовсе, и правка одной его части способна изменить поведение
		 *          прочих. Полагаться на его отказ значило бы ставить своё сличение в
		 *          зависимость от чужого разведения описаний
		 *
		 * @note Год не поверяется границами: описание требует лишь четырёх цифр, и всякое
		 *       их сочетание ему отвечает
		 *
		 */
		if(!::bounded(timestamp, 5, 1, 12) || !::bounded(timestamp, 8, 1, 31) ||
		   !::bounded(timestamp, 11, 0, 23) || !::bounded(timestamp, 14, 0, 59) ||
		   !::bounded(timestamp, 17, 0, 59))
			// Выводим отказ поверки: число записи в границы описания не попадает
			return false;
		/**
		 * Если разделитель даты и времени суток строчным записан
		 *
		 * @note Поверка эта завелась 15.09.2026, когда у модуля дат было снято
		 *       различение регистра в литералах образца: прежде строчная «t» отвергалась
		 *       разбором сама, и кодеку стеречь было нечего. Раздел 6.2.3.1 требует
		 *       прописных обеих букв, и теперь запрет ставит кодек
		 *
		 */
		if(timestamp[10] != 'T')
			// Выводим отказ поверки: раздел 6.2.3.1 требует прописной буквы
			return false;
		// Если секунды записи скачущую секунду означают
		if((timestamp[17] == '6') && (timestamp[18] == '0'))
			// Выводим отказ поверки: раздел 6.2.3.1 скачущую секунду запрещает
			return false;
		// Смещение конца времени суток записи
		size_t offset = 19;
		// Если за временем суток следуют доли секунды
		if(timestamp[offset] == '.'){
			// Смещение начала знаков долей секунды
			const size_t begin = ++offset;
			/**
			 * Выполняем перебор знаков долей секунды
			 */
			while((offset < timestamp.size()) && (timestamp[offset] >= '0') && (timestamp[offset] <= '9'))
				// Сдвигаем смещение поверки за знак долей секунды
				offset++;
			// Если знаков долей секунды нет вовсе либо их больше допустимого
			if((offset == begin) || ((offset - begin) > MAX_SECFRAC))
				// Выводим отказ поверки: раздел 6.2.3.1 пределом ставит шесть знаков
				return false;
		}
		// Если знаков за временем суток не осталось вовсе
		if(offset >= timestamp.size())
			// Выводим отказ поверки: пояс времени описанием обязателен
			return false;
		// Если пояс времени записан буквою всемирного времени
		if((timestamp[offset] == 'Z') || (timestamp[offset] == 'z'))
			/**
			 * Выводим итог поверки прописностью буквы
			 *
			 * @note Строчная «z» отвергается наравне со строчной «t»: раздел 6.2.3.1
			 *       требует прописных обеих, и разнобой здесь был бы хуже запрета
			 *
			 */
			return ((timestamp[offset] == 'Z') && ((offset + 1) == timestamp.size()));
		// Если смещение пояса времени записано отрицательным нулём
		if((timestamp.compare(offset, string_view::npos, "-00:00") == 0))
			// Выводим отказ поверки: раздел 6.2.3.1 смещение «-00:00» запрещает
			return false;
		/**
		 * Если смещение пояса времени описанию не отвечает
		 *
		 * @details Вид смещения назначен ABNF: знак, два знака часов, двоеточие, два знака
		 *          минут. Часы смещения 00-23, минуты 00-59.
		 *
		 */
		if(((timestamp[offset] != '+') && (timestamp[offset] != '-')) ||
		   ((offset + 6) != timestamp.size()) || (timestamp[offset + 3] != ':') ||
		   !::bounded(timestamp, (offset + 1), 0, 23) || !::bounded(timestamp, (offset + 4), 0, 59))
			// Выводим отказ поверки: смещение пояса времени построено ошибочно
			return false;
		// Выводим итог поверки: прочее сличено ходом разбора каркаса
		return true;
	}
};

/**
 * @brief Метод прекращения разбора ошибкой
 *
 * @param error  код ошибки разбора
 * @param offset смещение места ошибки в хранилище разбора
 * @return       признак наличия очередного события разбора
 *
 */
bool awh::codec::syslog::Reader::fail(const error_t error, const size_t offset) noexcept {
	// Запоминаем код ошибки разбора
	this->_error = error;
	// Сбрасываем вид текущего события разбора
	this->_event = event_t::NONE;
	// Устанавливаем состояние прекращения разбора ошибкой
	this->_state = state_t::FAILED;
	// Выполняем определение положения места ошибки в исходном тексте
	this->place(offset, this->_errorLocation);
	// Выводим отсутствие очередного события разбора
	return false;
}
/**
 * @brief Метод определения положения смещения в исходном тексте
 *
 * @param offset смещение в хранилище разбора
 * @param result положение, вычисляемое по смещению
 *
 */
void awh::codec::syslog::Reader::place(const size_t offset, pos_t & result) const noexcept {
	// Учитываем строки, удалённые при уплотнении хранилища
	result.line = this->_origin.line;
	// Устанавливаем номер столбца начала хранилища
	result.column = this->_origin.column;
	// Устанавливаем смещение в байтах от начала текста
	result.offset = (this->_origin.offset + static_cast <uint64_t> (offset));
	/**
	 * Выполняем перебор знаков хранилища до искомого смещения
	 */
	for(size_t i = 0; (i < offset) && (i < this->_buffer.size()); i++){
		// Если знак является переводом строки
		if(this->_buffer[i] == '\n'){
			// Увеличиваем номер строки
			result.line++;
			// Сбрасываем номер столбца
			result.column = 1;
		// Если знак переводом строки не является
		} else result.column++;
	}
}
/**
 * @brief Метод отыскания конца текущей записи
 *
 * @param length длина найденной записи без знака конца строки
 * @param next   смещение начала следующей записи
 * @return       признак того, что запись найдена целиком
 *
 */
bool awh::codec::syslog::Reader::measure(size_t & length, size_t & next) const noexcept {
	// Выполняем поиск перевода строки, запись завершающего
	const size_t pos = this->_buffer.find('\n', this->_offset);
	// Если перевод строки найден
	if(pos != string::npos){
		// Устанавливаем длину найденной записи
		length = (pos - this->_offset);
		// Устанавливаем смещение начала следующей записи
		next = (pos + 1);
		// Если запись оканчивается возвратом каретки
		if((length > 0) && (this->_buffer[this->_offset + length - 1] == '\r'))
			// Уменьшаем длину записи на знак возврата каретки
			length--;
		// Выводим признак того, что запись найдена целиком
		return true;
	}
	// Если подан последний кусок текста
	if(this->_end){
		// Устанавливаем длину остатка текста записью
		length = (this->_buffer.size() - this->_offset);
		// Устанавливаем смещение начала следующей записи концом текста
		next = this->_buffer.size();
		// Выводим признак того, что запись найдена целиком
		return (length > 0);
	}
	// Выводим признак того, что запись целиком не найдена
	return false;
}
/**
 * @brief Метод разбора очередной записи целиком
 *
 * @param record текст очередной записи без знака конца строки
 * @return       признак успешного разбора записи
 *
 */
bool awh::codec::syslog::Reader::prepare(const string_view record) noexcept {
	// Сбрасываем номер описания предыдущей записи
	this->_version = 0;
	// Сбрасываем приоритет предыдущей записи
	this->_priority = 0;
	// Сбрасываем признак объявленности текста сообщения
	this->_messaged = false;
	// Сбрасываем признак объявленности приоритета
	this->_prioritized = false;
	// Выполняем очистку полей заголовка предыдущей записи
	this->_fields.clear();
	// Выполняем очистку текста сообщения предыдущей записи
	this->_message.clear();
	// Выполняем очистку блоков структурированных данных предыдущей записи
	this->_structures.clear();
	// Если длина записи допустимую превышает
	if(record.size() > static_cast <size_t> (this->_settings.maxRecord)){
		// Выполняем определение положения места ошибки в исходном тексте
		this->place(this->_record, this->_errorLocation);
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("SysLog parsing failed: %s at line %llu column %llu", __PRETTY_FUNCTION__, {record}, log::flag_t::WARNING, codec::syslog::message(error_t::RECORD_TOO_LONG), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("SysLog parsing failed: %s at line %llu column %llu", log::flag_t::WARNING, codec::syslog::message(error_t::RECORD_TOO_LONG), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
		#endif
		// Объявляем отказ разбора
		return this->fail(error_t::RECORD_TOO_LONG, this->_record);
	}
	// Смещение, за приставкой приоритета следующее
	size_t offset = 0;
	// Если разбор приставки приоритета отказом завершился
	if(!this->priority(record, offset))
		// Выводим признак неудачного разбора записи
		return false;
	/**
	 * Определяем описание, каким надлежит читать запись
	 *
	 * @note Описание, самоопределением найденное, ЗАПОМИНАЕТСЯ: спрос его после
	 *       разбора отвечает опознанным, а не настройкой, - то есть так же, как если
	 *       бы описание задали вручную
	 *
	 */
	this->_standard = (this->_settings.standard == standard_t::AUTO ? this->detect(record, offset) : this->_settings.standard);
	/**
	 * Определяем описание записи
	 */
	switch(static_cast <uint8_t> (this->_standard)){
		// Если запись читается устаревшим описанием
		case static_cast <uint8_t> (standard_t::RFC3164):
			// Выводим итог разбора записи устаревшим описанием
			return this->legacy(record, offset);
		// Если запись читается нынешним описанием
		case static_cast <uint8_t> (standard_t::RFC5424):
			// Выводим итог разбора записи нынешним описанием
			return this->modern(record, offset);
	}
	// Выполняем определение положения места ошибки в исходном тексте
	this->place(this->_record, this->_errorLocation);
	/**
	 * Если включён режим отладки
	 */
	#if defined(DEBUG_MODE)
		// Записываем отказ в журнал работы
		log::debug("SysLog parsing failed: %s at line %llu column %llu", __PRETTY_FUNCTION__, {record}, log::flag_t::WARNING, codec::syslog::message(error_t::UNKNOWN_STANDARD), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
	/**
	 * Если режим отладки не включён
	 */
	#else
		// Записываем отказ в журнал работы
		log::print("SysLog parsing failed: %s at line %llu column %llu", log::flag_t::WARNING, codec::syslog::message(error_t::UNKNOWN_STANDARD), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
	#endif
	// Объявляем отказ разбора
	return this->fail(error_t::UNKNOWN_STANDARD, this->_record);
}
/**
 * @brief Метод разбора приставки приоритета
 *
 * @param record разбираемая запись
 * @param offset смещение, за приставкой следующее
 * @return       признак успешного разбора приставки
 *
 */
bool awh::codec::syslog::Reader::priority(const string_view record, size_t & offset) noexcept {
	// Сбрасываем смещение разбора приставки
	offset = 0;
	/**
	 * Если запись приставкой приоритета не открывается
	 *
	 * @note Отказом это НЕ является: описание приставку требует, живые же устройства
	 *       шлют записи и без неё, а сборщики журналов такие записи принимают
	 *
	 */
	if(record.empty() || (record.front() != '<'))
		// Выводим признак успешного разбора приставки
		return true;
	// Выполняем поиск знака, приставку закрывающего
	const size_t pos = record.find('>', 1);
	// Если знак, приставку закрывающий, не найден
	if(pos == string_view::npos){
		// Выполняем определение положения места ошибки в исходном тексте
		this->place(this->_record, this->_errorLocation);
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("SysLog parsing failed: %s at line %llu column %llu", __PRETTY_FUNCTION__, {record, offset}, log::flag_t::WARNING, codec::syslog::message(error_t::INVALID_PRIORITY), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("SysLog parsing failed: %s at line %llu column %llu", log::flag_t::WARNING, codec::syslog::message(error_t::INVALID_PRIORITY), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
		#endif
		// Объявляем отказ разбора
		return this->fail(error_t::INVALID_PRIORITY, this->_record);
	}
	// Если приставка приоритета пуста
	if(pos == 1){
		// Выполняем определение положения места ошибки в исходном тексте
		this->place(this->_record + 1, this->_errorLocation);
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("SysLog parsing failed: %s at line %llu column %llu", __PRETTY_FUNCTION__, {record, offset}, log::flag_t::WARNING, codec::syslog::message(error_t::INVALID_PRIORITY), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("SysLog parsing failed: %s at line %llu column %llu", log::flag_t::WARNING, codec::syslog::message(error_t::INVALID_PRIORITY), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
		#endif
		// Объявляем отказ разбора
		return this->fail(error_t::INVALID_PRIORITY, this->_record + 1);
	}
	/**
	 * Если сличение ведётся строго, отвергаем ведущие нули значения приоритета
	 *
	 * @details Оба описания запрещают их прямо: RFC 3164 разделом 4.1.1 и RFC 5424
	 *          разделом 6.2.1 - значение записывается целым числом без ведущих нулей. Сам нуль
	 *          записью «<0>» при этом законен, и запрет его не касается.
	 *
	 * @warning Запрет ставится ЛИШЬ при строгом сличении: живые устройства шлют «<01>»,
	 *          и отвергать такие записи при слабом сличении значило бы терять события.
	 *          Прежде запись эта принималась всяким сличением и молча обращалась в
	 *          «<1>» - искажение тихое, ибо запись остаётся правдоподобной. Найдено
	 *          щупом приоритета 15.09.2026
	 *
	 */
	if((this->_settings.mode == mode_t::STRONG) && (record[1] == '0') && (pos > 2)){
		// Выполняем определение положения места ошибки в исходном тексте
		this->place(this->_record + 1, this->_errorLocation);
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("SysLog parsing failed: %s at line %llu column %llu", __PRETTY_FUNCTION__, {record, offset}, log::flag_t::WARNING, codec::syslog::message(error_t::INVALID_PRIORITY), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("SysLog parsing failed: %s at line %llu column %llu", log::flag_t::WARNING, codec::syslog::message(error_t::INVALID_PRIORITY), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
		#endif
		// Объявляем отказ разбора
		return this->fail(error_t::INVALID_PRIORITY, this->_record + 1);
	}
	// Собираемое значение приоритета
	uint32_t result = 0;
	/**
	 * Выполняем перебор знаков приставки приоритета
	 */
	for(size_t i = 1; i < pos; i++){
		// Если знак приставки цифрой не является
		if((record[i] < '0') || (record[i] > '9')){
			// Выполняем определение положения места ошибки в исходном тексте
			this->place(this->_record + i, this->_errorLocation);
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("SysLog parsing failed: %s at line %llu column %llu", __PRETTY_FUNCTION__, {record, offset}, log::flag_t::WARNING, codec::syslog::message(error_t::INVALID_PRIORITY), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("SysLog parsing failed: %s at line %llu column %llu", log::flag_t::WARNING, codec::syslog::message(error_t::INVALID_PRIORITY), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
			#endif
			// Объявляем отказ разбора
			return this->fail(error_t::INVALID_PRIORITY, this->_record + i);
		}
		// Наращиваем значение приоритета очередной цифрой
		result = ((result * 10) + static_cast <uint32_t> (record[i] - '0'));
		// Если значение приоритета за допустимый предел вышло
		if(result > MAX_PRIORITY){
			// Выполняем определение положения места ошибки в исходном тексте
			this->place(this->_record + i, this->_errorLocation);
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("SysLog parsing failed: %s at line %llu column %llu", __PRETTY_FUNCTION__, {record, offset}, log::flag_t::WARNING, codec::syslog::message(error_t::INVALID_PRIORITY), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("SysLog parsing failed: %s at line %llu column %llu", log::flag_t::WARNING, codec::syslog::message(error_t::INVALID_PRIORITY), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
			#endif
			// Объявляем отказ разбора
			return this->fail(error_t::INVALID_PRIORITY, this->_record + i);
		}
	}
	// Запоминаем приоритет записи
	this->_priority = result;
	// Запоминаем признак объявленности приоритета
	this->_prioritized = true;
	// Устанавливаем смещение, за приставкой следующее
	offset = (pos + 1);
	// Выводим признак успешного разбора приставки
	return true;
}
/**
 * @brief Метод получения приоритета текущей записи
 *
 * @return приоритет текущей записи
 *
 */
uint32_t awh::codec::syslog::Reader::priority() const noexcept {
	// Выводим приоритет текущей записи
	return this->_priority;
}
/**
 * @brief Метод определения описания записи по её виду
 *
 * @param record разбираемая запись
 * @param offset смещение, за приставкой приоритета следующее
 * @return       определённое описание записи
 *
 */
awh::codec::syslog::standard_t awh::codec::syslog::Reader::detect(const string_view record, const size_t offset) const noexcept {
	// Указатель перебора знаков номера описания
	size_t i = offset;
	/**
	 * Выполняем перебор цифр, за приставкой приоритета стоящих
	 *
	 * @note Описание RFC 5424 задаёт номер описания цифрами в количестве от одной до
	 *       трёх, за какими обязан следовать пробел. Признак этот назначен самим
	 *       описанием, а не выведен из наблюдений
	 *
	 */
	while((i < record.size()) && (i < (offset + 3)) && (record[i] >= '0') && (record[i] <= '9'))
		// Сдвигаем указатель перебора знаков
		i++;
	// Если цифры найдены и за ними следует пробел
	if((i > offset) && (i < record.size()) && (record[i] == ' '))
		// Выводим описание записи нынешним
		return standard_t::RFC5424;
	// Выводим описание записи устаревшим
	return standard_t::RFC3164;
}
/**
 * @brief Метод разбора записи описания RFC 3164
 *
 * @param record разбираемая запись
 * @param offset смещение, за приставкой приоритета следующее
 * @return       признак успешного разбора записи
 *
 */
bool awh::codec::syslog::Reader::legacy(const string_view record, size_t offset) noexcept {
	/**
	 * Отделяем дату сообщения счётом слов, а не постоянной длиной
	 *
	 * @details Описание RFC 3164 назначает дате вид «Mmm dd hh:mm:ss» длиною ровно в
	 *          пятнадцать октетов, и по длине её отделять было бы дешевле всего. Но живые
	 *          устройства пишут в этом месте ещё три вида - «Www Mmm dd hh:mm:ss yyyy» записи
	 *          asctime, «2024-10-04 13:29:47» и дату RFC 3339, - и отделение по длине разбирало
	 *          бы их неверно МОЛЧА, отдавая часть даты именем узла. Оттого дата отделяется по
	 *          слову, ЗНАК ВРЕМЕНИ несущему: оно у всех четырёх видов последнее, а за ним
	 *          дозволен лишь год четырьмя цифрами.
	 *
	 * @note Предел в пять слов взят не украшения ради: без него запись без даты вовсе
	 *       съедала бы под дату весь текст сообщения, в каком двоеточие непременно найдётся
	 *
	 */
	constexpr size_t LEGACY_DATE_WORDS = 5;
	// Запоминаем смещение начала даты сообщения
	const size_t begin = offset;
	// Количество разобранных слов даты сообщения
	size_t words = 0;
	// Длина даты сообщения в октетах
	size_t length = 0;
	// Указатель перебора знаков даты сообщения
	size_t i = offset;
	/**
	 * Признак того, что дата сообщения знак времени несёт
	 *
	 * @details Всякий вид даты, описаниями и живыми устройствами писанный, время несёт:
	 *          и вид BSD, и asctime, и RFC 3339, и вид с пробелом вместо знака «T». Оттого слово
	 *          со знаком времени и служит признаком конца даты.
	 *
	 */
	bool timing = false;
	/**
	 * Выполняем перебор слов, дату сообщения составляющих
	 */
	while((i < record.size()) && (words < LEGACY_DATE_WORDS)){
		/**
		 * Пропускаем разделители, слову предшествующие
		 */
		while((i < record.size()) && (record[i] == ' '))
			// Сдвигаем указатель перебора знаков
			i++;
		// Признак того, что слово знак времени несёт
		bool timed = false;
		// Запоминаем смещение начала очередного слова
		const size_t word = i;
		/**
		 * Выполняем перебор знаков очередного слова
		 */
		while((i < record.size()) && (record[i] != ' ')){
			// Если знак слова является разделителем времени
			if(record[i] == ':')
				// Запоминаем признак того, что слово знак времени несёт
				timed = true;
			// Сдвигаем указатель перебора знаков
			i++;
		}
		// Если слово пусто, прекращаем перебор
		if(i == word)
			// Выходим из цикла перебора слов
			break;
		// Наращиваем количество разобранных слов
		words++;
		// Запоминаем длину даты сообщения по конец разобранного слова
		length = (i - offset);
		/**
		 * Если слово знак времени несёт, дата им и оканчивается
		 */
		if(timed){
			// Запоминаем, что дата сообщения знак времени несёт
			timing = true;
			// Смещение перебора слова, за временем следующего
			size_t next = i;
			/**
			 * Пропускаем разделители, слову года предшествующие
			 */
			while((next < record.size()) && (record[next] == ' '))
				// Сдвигаем смещение перебора
				next++;
			// Смещение начала слова, за временем следующего
			const size_t year = next;
			/**
			 * Выполняем перебор цифр года, за временем стоящего
			 */
			while((next < record.size()) && (record[next] >= '0') && (record[next] <= '9'))
				// Сдвигаем смещение перебора
				next++;
			/**
			 * Если за временем следует слово ровно из четырёх цифр
			 *
			 * @details Слово это двусмысленно: описание RFC 3164 года не назначает вовсе,
			 *          но живые устройства его пишут, а имя узла из четырёх цифр от года
			 *          неотличимо. Двусмысленность разрешается ГРАММАТИКОЙ описания, а не
			 *          правдоподобием года: описание ставит между датой и меткой приложения имя
			 *          узла, оттого слово это годом считается лишь тогда, когда за ним следует
			 *          НЕ метка приложения. Проверять же год на правдоподобие («больше 1970»)
			 *          значило бы гадать: журналы несут и даты испытательных стендов, и даты,
			 *          сбитые часами устройства.
			 *
			 */
			if(((next - year) == 4) && ((next >= record.size()) || (record[next] == ' '))){
				// Смещение перебора слова, за годом следующего
				size_t after = next;
				/**
				 * Пропускаем разделители, слову за годом предшествующие
				 */
				while((after < record.size()) && (record[after] == ' '))
					// Сдвигаем смещение перебора
					after++;
				// Признак того, что за годом следует метка приложения
				bool tagged = false;
				/**
				 * Выполняем перебор знаков слова, за годом следующего
				 */
				while((after < record.size()) && (record[after] != ' ')){
					// Если знак слова метку приложения обозначает
					if((record[after] == ':') || (record[after] == '[')){
						// Запоминаем признак того, что за годом следует метка приложения
						tagged = true;
						// Выходим из цикла перебора знаков
						break;
					}
					// Сдвигаем смещение перебора
					after++;
				}
				/**
				 * Если за словом из четырёх цифр метка приложения НЕ следует
				 *
				 * @note Обратный случай означает, что слово это есть имя узла: между
				 *       датой и меткой описание ставит узел, и годом занять его место
				 *       нечему
				 *
				 */
				if(!tagged)
					// Запоминаем длину даты сообщения вместе с годом
					length = (next - offset);
			}
			// Выходим из цикла перебора слов
			break;
		}
	}
	/**
	 * Если дата сообщения записью не объявлена
	 *
	 * @details Необъявленной дата считается и тогда, когда знака времени не несёт ни
	 *          одно из просмотренных слов: без него концу даты взяться неоткуда, и счёт слов
	 *          забрал бы под дату весь заголовок. Записанная обратно, такая «дата» вобрала бы в
	 *          себя и следующее поле - оборот записи разрушался бы молча.
	 *
	 * @note Найдено ворошителем 07.09.2026: запись «<170>Sat Ja», порчей усечённая,
	 *       возвращалась из оборота с датой «Sat Ja -»
	 *
	 */
	if((length == 0) || !timing){
		// Выполняем определение положения места ошибки в исходном тексте
		this->place(this->_record + begin, this->_errorLocation);
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("SysLog parsing failed: %s at line %llu column %llu", __PRETTY_FUNCTION__, {record, offset}, log::flag_t::WARNING, codec::syslog::message(error_t::INCOMPLETE_HEADER), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("SysLog parsing failed: %s at line %llu column %llu", log::flag_t::WARNING, codec::syslog::message(error_t::INCOMPLETE_HEADER), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
		#endif
		// Объявляем отказ разбора
		return this->fail(error_t::INCOMPLETE_HEADER, this->_record + begin);
	}
	// Получаем дату сообщения записи
	const string_view timestamp(record.data() + offset, length);
	/**
	 * Если сличение ведётся, проверяем пригодность даты сообщения
	 *
	 * @note Оба вида даты каркасу известны: устаревший - RFC3164, нынешний - RFC3339.
	 *       Пробуем оба, ибо в этом месте живые устройства пишут и тот, и другой
	 *
	 */
	if(this->_settings.mode != mode_t::NONE){
		// Признак пригодности записи даты
		bool valid = false;
		/**
		 * Выполняем разбор даты сообщения видом устаревшего описания
		 *
		 * @note Виды пробуются по убыванию частоты, а не по порядку описаний: разбор
		 *       ведётся до первого удавшегося, и вид, чаще встречаемый, экономит
		 *       попытки на всякой записи
		 *
		 */
		this->_chrono.parse(timestamp, chrono_t::standard_t::RFC3164, valid, chrono_t::storage_t::LOCAL);
		// Если запись даты устаревшему описанию не отвечает
		if(!valid)
			// Выполняем разбор даты сообщения видом нынешнего описания
			this->_chrono.parse(timestamp, chrono_t::standard_t::RFC3339, valid, chrono_t::storage_t::LOCAL);
		/**
		 * Если запись даты и нынешнему описанию не отвечает
		 *
		 * @note Два вида ниже описаниями системного журнала НЕ назначены вовсе, но
		 *       живыми устройствами пишутся: запись asctime языка C и запись с
		 *       пробелом вместо знака «T». Отвергать их значило бы терять события
		 *
		 */
		if(!valid)
			// Выполняем разбор даты сообщения записью asctime языка C
			this->_chrono.parse(timestamp, chrono_t::standard_t::ASCTIME, valid, chrono_t::storage_t::LOCAL);
		// Если запись даты и записи asctime не отвечает
		if(!valid)
			// Выполняем разбор даты сообщения записью с пробелом вместо знака «T»
			this->_chrono.parse(timestamp, SPACED_DATE_FORMAT, valid, chrono_t::storage_t::LOCAL);
		// Если запись даты разбору не поддалась
		if(!valid){
			// Выполняем определение положения места ошибки в исходном тексте
			this->place(this->_record + begin, this->_errorLocation);
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("SysLog parsing failed: %s at line %llu column %llu", __PRETTY_FUNCTION__, {record, offset}, log::flag_t::WARNING, codec::syslog::message(error_t::INVALID_TIMESTAMP), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("SysLog parsing failed: %s at line %llu column %llu", log::flag_t::WARNING, codec::syslog::message(error_t::INVALID_TIMESTAMP), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
			#endif
			// Объявляем отказ разбора
			return this->fail(error_t::INVALID_TIMESTAMP, this->_record + begin);
		}
	}
	// Выполняем укладку даты сообщения
	this->lay(field_t::TIMESTAMP, timestamp);
	// Сдвигаем смещение разбора за дату сообщения
	offset += length;
	// Если за датой сообщения следует разделитель
	if((offset < record.size()) && (record[offset] == ' '))
		// Сдвигаем смещение разбора за разделитель
		offset++;
	// Запоминаем смещение начала имени узла
	const size_t host = offset;
	/**
	 * Выполняем перебор знаков имени узла
	 */
	while((offset < record.size()) && (record[offset] != ' '))
		// Сдвигаем смещение разбора
		offset++;
	// Выполняем укладку имени узла
	this->lay(field_t::HOSTNAME, string_view(record.data() + host, offset - host));
	// Если за именем узла следует разделитель
	if((offset < record.size()) && (record[offset] == ' '))
		// Сдвигаем смещение разбора за разделитель
		offset++;
	// Запоминаем смещение начала метки приложения
	const size_t tag = offset;
	/**
	 * Выполняем перебор знаков метки приложения
	 *
	 * @details Метка оканчивается двоеточием либо открывающей скобкой опознавателя
	 *          работы. Набор знаков её ОГРАНИЧЕН: описание зовёт метку алфавитно-цифровой,
	 *          живые же устройства пишут в ней и путь к программе («/usr/sbin/cron»), и имя с чертой.
	 *          Знак, набору чуждый, означает, что метки нет вовсе, а есть уже текст сообщения.
	 *
	 * @note Ограничение это не украшение, а условие ОБРАТИМОСТИ: без него текст
	 *       сообщения, двоеточие несущий, становился меткой при повторном разборе -
	 *       запись, кодеком собранная, читалась им же иначе. Найдено ворошителем
	 *       07.09.2026 расхождением деревьев после оборота
	 *
	 */
	while((offset < record.size()) && (record[offset] != ':') && (record[offset] != '[') &&
	      (((record[offset] >= 'a') && (record[offset] <= 'z')) ||
	       ((record[offset] >= 'A') && (record[offset] <= 'Z')) ||
	       ((record[offset] >= '0') && (record[offset] <= '9')) ||
	       (record[offset] == '-') || (record[offset] == '_') ||
	       (record[offset] == '.') || (record[offset] == '/')))
		// Сдвигаем смещение разбора
		offset++;
	/**
	 * Если метка приложения записью объявлена
	 *
	 * @note Пустая метка меткою НЕ считается: описание метку требует непустой, а знак
	 *       двоеточия, сразу за именем узла стоящий, принадлежит уже тексту сообщения.
	 *       Считай её меткой - и повторный разбор съедал бы первый знак сообщения, а
	 *       оборот записи укорачивал бы его при всяком круге. Найдено ворошителем
	 *       07.09.2026
	 *
	 */
	if((offset > tag) && (offset < record.size()) && ((record[offset] == ':') || (record[offset] == '['))){
		// Выполняем укладку названия приложения
		this->lay(field_t::APPLICATION, string_view(record.data() + tag, offset - tag));
		// Если за меткой приложения следует опознаватель работы
		if(record[offset] == '['){
			// Сдвигаем смещение разбора за открывающую скобку опознавателя
			offset++;
			// Запоминаем смещение начала опознавателя работы
			const size_t process = offset;
			/**
			 * Выполняем перебор знаков опознавателя работы
			 */
			while((offset < record.size()) && (record[offset] != ']'))
				// Сдвигаем смещение разбора
				offset++;
			// Если скобка опознавателя работы не закрыта
			if(offset >= record.size()){
				// Выполняем определение положения места ошибки в исходном тексте
				this->place(this->_record + process, this->_errorLocation);
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем отказ в журнал работы
					log::debug("SysLog parsing failed: %s at line %llu column %llu", __PRETTY_FUNCTION__, {record, offset}, log::flag_t::WARNING, codec::syslog::message(error_t::INVALID_PROCESS), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем отказ в журнал работы
					log::print("SysLog parsing failed: %s at line %llu column %llu", log::flag_t::WARNING, codec::syslog::message(error_t::INVALID_PROCESS), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
				#endif
				// Объявляем отказ разбора
				return this->fail(error_t::INVALID_PROCESS, this->_record + process);
			}
			// Выполняем укладку опознавателя работы
			this->lay(field_t::PROCESS, string_view(record.data() + process, offset - process));
			// Сдвигаем смещение разбора за закрывающую скобку опознавателя
			offset++;
		}
		// Если за меткой приложения следует двоеточие
		if((offset < record.size()) && (record[offset] == ':'))
			// Сдвигаем смещение разбора за двоеточие
			offset++;
		/**
		 * Если за меткой приложения следует разделитель
		 *
		 * @note Разделитель съедается ЛИШЬ при объявленной метке: без неё смещение
		 *       стоит там же, где встало после имени узла, и пробел, за узлом съеденный,
		 *       был бы съеден вторично - текст сообщения терял бы первый свой знак, а
		 *       оборот записи укорачивал бы его при всяком круге. Найдено ворошителем
		 *       07.09.2026
		 *
		 */
		if((offset < record.size()) && (record[offset] == ' '))
			// Сдвигаем смещение разбора за разделитель
			offset++;
	// Если метки приложения запись не несёт, возвращаем смещение к её началу
	} else offset = tag;
	// Если текст сообщения записью объявлен
	if(offset < record.size()){
		// Запоминаем признак объявленности текста сообщения
		this->_messaged = true;
		// Запоминаем текст сообщения записи
		this->_message.assign(record.data() + offset, record.size() - offset);
	}
	// Выводим признак успешного разбора записи
	return true;
}
/**
 * @brief Метод разбора записи описания RFC 5424
 *
 * @param record разбираемая запись
 * @param offset смещение, за приставкой приоритета следующее
 * @return       признак успешного разбора записи
 *
 */
bool awh::codec::syslog::Reader::modern(const string_view record, size_t offset) noexcept {
	// Поля заголовка записи, разделителем отделённые
	string_view fields[MODERN_FIELDS];
	/**
	 * Выполняем отделение полей заголовка записи
	 *
	 * @note Разделителем полей описание назначает РОВНО ОДИН пробел, и полей этих
	 *       ровно шесть: пропуск пробелов подряд означал бы приём записи, описанию не
	 *       отвечающей, а пустое поле там записывается знаком отсутствия значения
	 *
	 */
	for(size_t i = 0; i < MODERN_FIELDS; i++){
		// Запоминаем смещение начала очередного поля заголовка
		const size_t begin = offset;
		/**
		 * Выполняем перебор знаков очередного поля заголовка
		 */
		while((offset < record.size()) && (record[offset] != ' '))
			// Сдвигаем смещение разбора
			offset++;
		// Если поле заголовка оборвалось вместе с записью
		if(offset >= record.size()){
			// Выполняем определение положения места ошибки в исходном тексте
			this->place(this->_record + begin, this->_errorLocation);
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("SysLog parsing failed: %s at line %llu column %llu", __PRETTY_FUNCTION__, {record, offset}, log::flag_t::WARNING, codec::syslog::message(error_t::INCOMPLETE_HEADER), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("SysLog parsing failed: %s at line %llu column %llu", log::flag_t::WARNING, codec::syslog::message(error_t::INCOMPLETE_HEADER), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
			#endif
			// Объявляем отказ разбора
			return this->fail(error_t::INCOMPLETE_HEADER, this->_record + begin);
		}
		// Запоминаем очередное поле заголовка записи
		fields[i] = string_view(record.data() + begin, offset - begin);
		/**
		 * Если сличение ведётся строго и поле заголовка пусто
		 *
		 * @details Правило это объявлено запискою выше - «разделителем описание назначает
		 *          РОВНО ОДИН пробел, а пустое поле там записывается знаком отсутствия значения»,
		 *          - и поверки под ним не стояло: два пробела подряд давали поле пустое, и запись
		 *          такая принималась строгим сличением наравне с записью законной. Описание же
		 *          задаёт каждому полю заголовка длину не менее одного знака либо знак «-».
		 *
		 * @note Найдено картою кодов отказа 16.09.2026: код `EMPTY_HEADER_FIELD` объявлен
		 *       с описанием и не наводился НИ ОДНИМ местом кодека. Сличение кодов,
		 *       рождаемых кодом, с кодами, утверждаемыми набором, взято у кодеков JSON, XML и CSV
		 *
		 * @note Отказ ведётся при СТРОГОМ сличении, а не при всяком: слабое отвечает
		 *       отказом лишь неразбираемому, а поле пустое разбирается. У кодека CEF
		 *       пустое поле заголовка отвергается и слабым сличением - там условие это
		 *       сложилось иным, и равнять кодеки друг по другу значило бы ломать
		 *       согласие каждого с самим собою
		 *
		 */
		if((this->_settings.mode == mode_t::STRONG) && fields[i].empty()){
			// Выполняем определение положения места ошибки в исходном тексте
			this->place(this->_record + begin, this->_errorLocation);
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("SysLog parsing failed: %s at line %llu column %llu", __PRETTY_FUNCTION__, {record, offset}, log::flag_t::WARNING, codec::syslog::message(error_t::EMPTY_HEADER_FIELD), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("SysLog parsing failed: %s at line %llu column %llu", log::flag_t::WARNING, codec::syslog::message(error_t::EMPTY_HEADER_FIELD), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
			#endif
			// Объявляем отказ разбора
			return this->fail(error_t::EMPTY_HEADER_FIELD, this->_record + begin);
		}
		// Сдвигаем смещение разбора за разделитель полей
		offset++;
	}
	/**
	 * Выполняем разбор номера описания записи
	 */
	for(size_t i = 0; i < fields[0].size(); i++){
		// Если знак номера описания цифрой не является
		if((fields[0][i] < '0') || (fields[0][i] > '9')){
			// Выполняем определение положения места ошибки в исходном тексте
			this->place(this->_record, this->_errorLocation);
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("SysLog parsing failed: %s at line %llu column %llu", __PRETTY_FUNCTION__, {record, offset}, log::flag_t::WARNING, codec::syslog::message(error_t::INVALID_VERSION), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("SysLog parsing failed: %s at line %llu column %llu", log::flag_t::WARNING, codec::syslog::message(error_t::INVALID_VERSION), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
			#endif
			// Объявляем отказ разбора
			return this->fail(error_t::INVALID_VERSION, this->_record);
		}
		// Наращиваем номер описания очередной цифрой
		this->_version = ((this->_version * 10) + static_cast <uint32_t> (fields[0][i] - '0'));
		/**
		 * Если номер описания предел превзошёл, набор прекращаем
		 *
		 * @details Набор без сторожа обращался по кругу: «4294967297» есть 2^32 + 1, и в
		 *          uint32_t он ложился единицей - негодный номер описания проходил
		 *          поверку ниже как годный. Приставка приоритета сторожа этого имеет
		 *          изначально, а номер описания был без него.
		 *
		 * @note Прекращение набора, а не отказ прямо здесь: место отказа остаётся тем же,
		 *       что и прежде, - поверкою ниже, - и поведение при негодном номере не
		 *       меняется ни кодом ошибки, ни местом его наведения
		 *
		 */
		if(this->_version > MAX_VERSION)
			// Выходим из цикла набора: номер описания негоден и опознается поверкой ниже
			break;
	}
	// Если номер описания записи пуст
	if(fields[0].empty()){
		// Выполняем определение положения места ошибки в исходном тексте
		this->place(this->_record, this->_errorLocation);
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("SysLog parsing failed: %s at line %llu column %llu", __PRETTY_FUNCTION__, {record, offset}, log::flag_t::WARNING, codec::syslog::message(error_t::INVALID_VERSION), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("SysLog parsing failed: %s at line %llu column %llu", log::flag_t::WARNING, codec::syslog::message(error_t::INVALID_VERSION), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
		#endif
		// Объявляем отказ разбора
		return this->fail(error_t::INVALID_VERSION, this->_record);
	}
	// Если номер описания записи не поддерживается
	if(this->_version > MAX_VERSION){
		// Выполняем определение положения места ошибки в исходном тексте
		this->place(this->_record, this->_errorLocation);
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("SysLog parsing failed: %s at line %llu column %llu", __PRETTY_FUNCTION__, {record, offset}, log::flag_t::WARNING, codec::syslog::message(error_t::UNSUPPORTED_VERSION), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("SysLog parsing failed: %s at line %llu column %llu", log::flag_t::WARNING, codec::syslog::message(error_t::UNSUPPORTED_VERSION), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
		#endif
		// Объявляем отказ разбора
		return this->fail(error_t::UNSUPPORTED_VERSION, this->_record);
	}
	/**
	 * Если сличение ведётся строго, поверяем ЗАПИСЬ номера описания, а не одно значение
	 *
	 * @details RFC 5424, раздел 6.2.2, задаёт номеру описания вид `VERSION =
	 *          NONZERO-DIGIT 0*2DIGIT`: первая цифра не нуль, и всего цифр не более трёх. Отсюда
	 *          два запрета, значением номера не выразимые: нуль номером не бывает вовсе, и
	 *          ведущий нуль запрещён.
	 *
	 * @note Найдено щупом 16.09.2026: записи «<165>0 ...», «<165>01 ...» и «<165>001 ...»
	 *       разбирались строгим сличением как RFC 5424 редакции ПЕРВОЙ - ибо предел
	 *       номера равен единице, и нуль в него укладывался, а ведущие нули набором
	 *       молча отбрасывались. При этом редакция вторая, видом законная, отвергалась
	 *       как неподдерживаемая: строгость спрашивала с годных записей и не спрашивала
	 *       с негодных
	 *
	 * @note Разряд тот же, каким страдала приставка приоритета, и поверка та же: судить
	 *       надлежит ЗАПИСЬ поля, а не число, из неё набранное, - число ведущих нулей
	 *       не помнит
	 *
	 */
	if(this->_settings.mode == mode_t::STRONG){
		// Если номер описания записи нулём объявлен
		if(this->_version == 0){
			// Выполняем определение положения места ошибки в исходном тексте
			this->place(this->_record, this->_errorLocation);
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("SysLog parsing failed: %s at line %llu column %llu", __PRETTY_FUNCTION__, {record, offset}, log::flag_t::WARNING, codec::syslog::message(error_t::INVALID_VERSION), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("SysLog parsing failed: %s at line %llu column %llu", log::flag_t::WARNING, codec::syslog::message(error_t::INVALID_VERSION), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
			#endif
			// Объявляем отказ разбора
			return this->fail(error_t::INVALID_VERSION, this->_record);
		}
		// Если номер описания записи ведущий нуль несёт
		if((fields[0].size() > 1) && (fields[0][0] == '0')){
			// Выполняем определение положения места ошибки в исходном тексте
			this->place(this->_record, this->_errorLocation);
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("SysLog parsing failed: %s at line %llu column %llu", __PRETTY_FUNCTION__, {record, offset}, log::flag_t::WARNING, codec::syslog::message(error_t::INVALID_VERSION), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("SysLog parsing failed: %s at line %llu column %llu", log::flag_t::WARNING, codec::syslog::message(error_t::INVALID_VERSION), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
			#endif
			// Объявляем отказ разбора
			return this->fail(error_t::INVALID_VERSION, this->_record);
		}
	}
	/**
	 * Если сличение ведётся, проверяем пригодность даты сообщения
	 *
	 * @note Дата разбирается ходом фреймворка, а не своим разбором: описание её -
	 *       RFC 3339, и каркас знает его уже. Заводить рядом второй разбор значило бы
	 *       держать один договор в двух местах
	 *
	 */
	if((this->_settings.mode != mode_t::NONE) && (fields[1] != NIL)){
		// Признак пригодности записи даты
		bool valid = false;
		// Выполняем разбор даты сообщения ходом фреймворка
		this->_chrono.parse(fields[1], chrono_t::standard_t::RFC3339, valid, chrono_t::storage_t::LOCAL);
		// Если запись даты разбору не поддалась
		if(!valid){
			// Выполняем определение положения места ошибки в исходном тексте
			this->place(this->_record, this->_errorLocation);
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("SysLog parsing failed: %s at line %llu column %llu", __PRETTY_FUNCTION__, {record, offset}, log::flag_t::WARNING, codec::syslog::message(error_t::INVALID_TIMESTAMP), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("SysLog parsing failed: %s at line %llu column %llu", log::flag_t::WARNING, codec::syslog::message(error_t::INVALID_TIMESTAMP), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
			#endif
			// Объявляем отказ разбора
			return this->fail(error_t::INVALID_TIMESTAMP, this->_record);
		}
	}
	/**
	 * Если сличение ведётся строго, проверяем длины полей заголовка
	 *
	 * @note Пределы длин назначены самим описанием, разделы 6.2.4-6.2.7, и потому
	 *       проверяются лишь при строгом сличении: живые устройства их превышают, а
	 *       отвергать такие записи значило бы терять события
	 *
	 */
	if(this->_settings.mode == mode_t::STRONG){
		/**
		 * Если запись даты требованиям описания не отвечает
		 *
		 * @note Поверка стоит ЗДЕСЬ, а не рядом с разбором даты выше: запреты эти
		 *       принадлежат строгому сличению, тогда как разбор ведётся при всяком
		 *       сличении, кроме отключённого вовсе
		 *
		 */
		if((fields[1] != NIL) && !::strictTimestamp(fields[1])){
			// Выполняем определение положения места ошибки в исходном тексте
			this->place(this->_record, this->_errorLocation);
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("SysLog parsing failed: %s at line %llu column %llu", __PRETTY_FUNCTION__, {record, offset}, log::flag_t::WARNING, codec::syslog::message(error_t::INVALID_TIMESTAMP), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("SysLog parsing failed: %s at line %llu column %llu", log::flag_t::WARNING, codec::syslog::message(error_t::INVALID_TIMESTAMP), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
			#endif
			// Объявляем отказ разбора
			return this->fail(error_t::INVALID_TIMESTAMP, this->_record);
		}
		/**
		 * Выполняем перебор полей заголовка, набору знаков подлежащих
		 *
		 * @note Дата и номер описания сюда не входят: у них свой вид, и стерегут его
		 *       поверки выше. Перебор идёт с имени узла по опознаватель сообщения
		 *
		 */
		for(size_t i = 2; i < MODERN_FIELDS; i++){
			// Если поле заголовка набору знаков описания отвечает, переходим к следующему
			if(::printable(fields[i]))
				// Выполняем переход к следующему полю заголовка
				continue;
			/**
			 * Выводим отказ разбора полем заголовка, описанию противным
			 *
			 * @note Код отказа берётся по полю: имени узла и опознавателю работы описание
			 *       отвело свои коды, прочим полям - общий. Код имени узла до 15.09.2026
			 *       не наводился НИ ОДНИМ путём, будучи объявленным: поверка набора знаков
			 *       задумывалась и сделана не была
			 *
			 */
			switch(i){
				// Если мы получили ошибку неверного хоста
				case 2: {
					// Выполняем определение положения места ошибки в исходном тексте
					this->place(this->_record, this->_errorLocation);
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем отказ в журнал работы
						log::debug("SysLog parsing failed: %s at line %llu column %llu", __PRETTY_FUNCTION__, {record, offset}, log::flag_t::WARNING, codec::syslog::message(error_t::INVALID_HOSTNAME), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем отказ в журнал работы
						log::print("SysLog parsing failed: %s at line %llu column %llu", log::flag_t::WARNING, codec::syslog::message(error_t::INVALID_HOSTNAME), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
					#endif
					// Объявляем отказ разбора
					return this->fail(error_t::INVALID_HOSTNAME, this->_record);
				}
				// Если мы получили ошибку неверного процесса
				case 4: {
					// Выполняем определение положения места ошибки в исходном тексте
					this->place(this->_record, this->_errorLocation);
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем отказ в журнал работы
						log::debug("SysLog parsing failed: %s at line %llu column %llu", __PRETTY_FUNCTION__, {record, offset}, log::flag_t::WARNING, codec::syslog::message(error_t::INVALID_PROCESS), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем отказ в журнал работы
						log::print("SysLog parsing failed: %s at line %llu column %llu", log::flag_t::WARNING, codec::syslog::message(error_t::INVALID_PROCESS), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
					#endif
					// Объявляем отказ разбора
					return this->fail(error_t::INVALID_PROCESS, this->_record);
				}
				// Если мы получили ошибку неверного поля заголовка
				default: {
					// Выполняем определение положения места ошибки в исходном тексте
					this->place(this->_record, this->_errorLocation);
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем отказ в журнал работы
						log::debug("SysLog parsing failed: %s at line %llu column %llu", __PRETTY_FUNCTION__, {record, offset}, log::flag_t::WARNING, codec::syslog::message(error_t::INVALID_HEADER_FIELD), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем отказ в журнал работы
						log::print("SysLog parsing failed: %s at line %llu column %llu", log::flag_t::WARNING, codec::syslog::message(error_t::INVALID_HEADER_FIELD), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
					#endif
					// Объявляем отказ разбора
					return this->fail(error_t::INVALID_HEADER_FIELD, this->_record);
				}
			}
		}
		// Если длина имени узла допустимую превышает
		if(fields[2].size() > static_cast <size_t> (MAX_HOSTNAME)){
			// Выполняем определение положения места ошибки в исходном тексте
			this->place(this->_record, this->_errorLocation);
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("SysLog parsing failed: %s at line %llu column %llu", __PRETTY_FUNCTION__, {record, offset}, log::flag_t::WARNING, codec::syslog::message(error_t::FIELD_TOO_LONG), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("SysLog parsing failed: %s at line %llu column %llu", log::flag_t::WARNING, codec::syslog::message(error_t::FIELD_TOO_LONG), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
			#endif
			// Объявляем отказ разбора
			return this->fail(error_t::FIELD_TOO_LONG, this->_record);
		}
		// Если длина названия приложения допустимую превышает
		if(fields[3].size() > static_cast <size_t> (MAX_APPLICATION)){
			// Выполняем определение положения места ошибки в исходном тексте
			this->place(this->_record, this->_errorLocation);
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("SysLog parsing failed: %s at line %llu column %llu", __PRETTY_FUNCTION__, {record, offset}, log::flag_t::WARNING, codec::syslog::message(error_t::FIELD_TOO_LONG), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("SysLog parsing failed: %s at line %llu column %llu", log::flag_t::WARNING, codec::syslog::message(error_t::FIELD_TOO_LONG), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
			#endif
			// Объявляем отказ разбора
			return this->fail(error_t::FIELD_TOO_LONG, this->_record);
		}
		// Если длина опознавателя работы допустимую превышает
		if(fields[4].size() > static_cast <size_t> (MAX_PROCESS)){
			// Выполняем определение положения места ошибки в исходном тексте
			this->place(this->_record, this->_errorLocation);
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("SysLog parsing failed: %s at line %llu column %llu", __PRETTY_FUNCTION__, {record, offset}, log::flag_t::WARNING, codec::syslog::message(error_t::FIELD_TOO_LONG), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("SysLog parsing failed: %s at line %llu column %llu", log::flag_t::WARNING, codec::syslog::message(error_t::FIELD_TOO_LONG), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
			#endif
			// Объявляем отказ разбора
			return this->fail(error_t::FIELD_TOO_LONG, this->_record);
		}
		// Если длина опознавателя сообщения допустимую превышает
		if(fields[5].size() > static_cast <size_t> (MAX_MESSAGE_ID)){
			// Выполняем определение положения места ошибки в исходном тексте
			this->place(this->_record, this->_errorLocation);
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("SysLog parsing failed: %s at line %llu column %llu", __PRETTY_FUNCTION__, {record, offset}, log::flag_t::WARNING, codec::syslog::message(error_t::FIELD_TOO_LONG), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("SysLog parsing failed: %s at line %llu column %llu", log::flag_t::WARNING, codec::syslog::message(error_t::FIELD_TOO_LONG), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
			#endif
			// Объявляем отказ разбора
			return this->fail(error_t::FIELD_TOO_LONG, this->_record);
		}
	}
	// Выполняем укладку номера описания записи
	this->lay(field_t::VERSION, fields[0]);
	// Выполняем укладку даты сообщения
	this->lay(field_t::TIMESTAMP, fields[1]);
	// Выполняем укладку имени узла
	this->lay(field_t::HOSTNAME, fields[2]);
	// Выполняем укладку названия приложения
	this->lay(field_t::APPLICATION, fields[3]);
	// Выполняем укладку опознавателя работы
	this->lay(field_t::PROCESS, fields[4]);
	// Выполняем укладку опознавателя сообщения
	this->lay(field_t::MESSAGE_ID, fields[5]);
	// Если разбор блоков структурированных данных отказом завершился
	if(!this->structured(record, offset))
		// Выводим признак неудачного разбора записи
		return false;
	/**
	 * Если за структурированными данными следует текст сообщения
	 *
	 * @note Разделитель здесь обязателен описанием, но живые устройства его опускают,
	 *       и запись такая читается однозначно: текст сообщения начинается сразу за
	 *       закрывающей скобкой
	 *
	 */
	if(offset < record.size()){
		// Если за структурированными данными следует разделитель
		if(record[offset] == ' ')
			// Сдвигаем смещение разбора за разделитель
			offset++;
		// Получаем текст сообщения записи
		string_view text(record.data() + offset, record.size() - offset);
		/**
		 * Если снятие метки порядка байтов включено и текст ею открывается
		 *
		 * @note Метка есть признак кодировки, а не часть сообщения: оставить её в
		 *       тексте значило бы отдать потребителю три октета, каких он не писал
		 *
		 */
		if(this->_settings.bom && (text.size() >= BOM.size()) && (text.compare(0, BOM.size(), BOM) == 0)){
			// Сдвигаем текст сообщения за метку порядка байтов
			text = string_view(text.data() + BOM.size(), text.size() - BOM.size());
			/**
			 * Если сличение ведётся строго, поверяем годность текста кодировке
			 *
			 * @details RFC 5424, раздел 6.4, требует прямо: текст, меткою порядка байтов
			 *          открытый, ОБЯЗАН быть годным UTF-8. Метка есть заявление о кодировке, и
			 *          заявление это поверяемо - чего кодек не делал вовсе, метку снимая.
			 *
			 * @note Поверка ведётся ходом рамки `awh::utf8::valid`, а не своим разбором:
			 *       рамка знает и сверхдлинные записи, и суррогатные пары, и предел
			 *       0x10FFFF, а второй разбор того же договора расходился бы с первым
			 *
			 * @note Текст БЕЗ метки не поверяется вовсе, и это существенно: заявления о
			 *       кодировке там нет, описание дозволяет ему быть любым набором октетов,
			 *       и спрашивать с него годности UTF-8 не с чего. Записи живых устройств
			 *       сплошь такие
			 *
			 * @note Найдено щупом 16.09.2026: пять текстов, меткою объявленных UTF-8 и
			 *       годным UTF-8 НЕ бывших - обрывок пары, одинокий хвост, октет 0xFE,
			 *       сверхдлинный нуль и суррогат D800, - приняты строгим сличением все
			 *       пять, тогда как своим же ходом рамка звала их негодными
			 *
			 */
			if((this->_settings.mode == mode_t::STRONG) && !awh::utf8::valid(text)){
				// Выполняем определение положения места ошибки в исходном тексте
				this->place(this->_record + offset, this->_errorLocation);
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем отказ в журнал работы
					log::debug("SysLog parsing failed: %s at line %llu column %llu", __PRETTY_FUNCTION__, {record, offset}, log::flag_t::WARNING, codec::syslog::message(error_t::INVALID_MESSAGE_UTF8), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем отказ в журнал работы
					log::print("SysLog parsing failed: %s at line %llu column %llu", log::flag_t::WARNING, codec::syslog::message(error_t::INVALID_MESSAGE_UTF8), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
				#endif
				// Объявляем отказ разбора
				return this->fail(error_t::INVALID_MESSAGE_UTF8, this->_record + offset);
			}
		}
		// Запоминаем признак объявленности текста сообщения
		this->_messaged = true;
		// Запоминаем текст сообщения записи
		this->_message.assign(text.data(), text.size());
	}
	// Выводим признак успешного разбора записи
	return true;
}
/**
 * @brief Метод разбора блоков структурированных данных
 *
 * @param record разбираемая запись
 * @param offset смещение начала первого блока
 * @return       признак успешного разбора блоков
 *
 */
bool awh::codec::syslog::Reader::structured(const string_view record, size_t & offset) noexcept {
	/**
	 * Если структурированных данных запись не несёт
	 */
	if((offset < record.size()) && (record[offset] == '-')){
		// Сдвигаем смещение разбора за знак отсутствия данных
		offset++;
		// Выводим признак успешного разбора блоков
		return true;
	}
	/**
	 * Выполняем разбор блоков структурированных данных, пока они отыскиваются
	 */
	while((offset < record.size()) && (record[offset] == '[')){
		// Сдвигаем смещение разбора за открывающую скобку блока
		offset++;
		// Запоминаем смещение начала опознавателя блока
		const size_t begin = offset;
		/**
		 * Выполняем перебор знаков опознавателя блока
		 *
		 * @note Опознаватель оканчивается пробелом либо закрывающей скобкой: блок без
		 *       единого поля описанием дозволен
		 *
		 */
		while((offset < record.size()) && (record[offset] != ' ') && (record[offset] != ']'))
			// Сдвигаем смещение разбора
			offset++;
		// Если опознаватель блока оборвался вместе с записью
		if(offset >= record.size()){
			// Выполняем определение положения места ошибки в исходном тексте
			this->place(this->_record + begin, this->_errorLocation);
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("SysLog parsing failed: %s at line %llu column %llu", __PRETTY_FUNCTION__, {record, offset}, log::flag_t::WARNING, codec::syslog::message(error_t::UNCLOSED_STRUCTURE), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("SysLog parsing failed: %s at line %llu column %llu", log::flag_t::WARNING, codec::syslog::message(error_t::UNCLOSED_STRUCTURE), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
			#endif
			// Объявляем отказ разбора
			return this->fail(error_t::UNCLOSED_STRUCTURE, this->_record + begin);
		}
		// Получаем опознаватель блока структурированных данных
		const string_view name(record.data() + begin, offset - begin);
		// Если опознаватель блока пуст
		if(name.empty()){
			// Выполняем определение положения места ошибки в исходном тексте
			this->place(this->_record + begin, this->_errorLocation);
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("SysLog parsing failed: %s at line %llu column %llu", __PRETTY_FUNCTION__, {record, offset}, log::flag_t::WARNING, codec::syslog::message(error_t::INVALID_STRUCTURE_ID), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("SysLog parsing failed: %s at line %llu column %llu", log::flag_t::WARNING, codec::syslog::message(error_t::INVALID_STRUCTURE_ID), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
			#endif
			// Объявляем отказ разбора
			return this->fail(error_t::INVALID_STRUCTURE_ID, this->_record + begin);
		}
		// Если сличение ведётся и длина опознавателя допустимую превышает
		if((this->_settings.mode == mode_t::STRONG) && (name.size() > static_cast <size_t> (MAX_NAME))){
			// Выполняем определение положения места ошибки в исходном тексте
			this->place(this->_record + begin, this->_errorLocation);
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("SysLog parsing failed: %s at line %llu column %llu", __PRETTY_FUNCTION__, {record, offset}, log::flag_t::WARNING, codec::syslog::message(error_t::NAME_TOO_LONG), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("SysLog parsing failed: %s at line %llu column %llu", log::flag_t::WARNING, codec::syslog::message(error_t::NAME_TOO_LONG), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
			#endif
			// Объявляем отказ разбора
			return this->fail(error_t::NAME_TOO_LONG, this->_record + begin);
		}
		/**
		 * Если сличение ведётся и опознаватель блока набору знаков описания не отвечает
		 *
		 * @note Найдено щупом 16.09.2026: поверялась ДЛИНА опознавателя, а набор знаков
		 *       не поверялся ничем, и строгое сличение принимало `[exa"mple@1 ...]`
		 *       наравне с законным именем. Длина и набор суть два требования одного
		 *       правила описания, и выполнялось из них одно
		 *
		 */
		if((this->_settings.mode == mode_t::STRONG) && !::named(name)){
			// Выполняем определение положения места ошибки в исходном тексте
			this->place(this->_record + begin, this->_errorLocation);
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("SysLog parsing failed: %s at line %llu column %llu", __PRETTY_FUNCTION__, {record, offset}, log::flag_t::WARNING, codec::syslog::message(error_t::INVALID_STRUCTURE_ID), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("SysLog parsing failed: %s at line %llu column %llu", log::flag_t::WARNING, codec::syslog::message(error_t::INVALID_STRUCTURE_ID), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
			#endif
			// Объявляем отказ разбора
			return this->fail(error_t::INVALID_STRUCTURE_ID, this->_record + begin);
		}
		// Если количество блоков допустимое превышает
		if(this->_structures.size() >= static_cast <size_t> (this->_settings.maxStructures)){
			// Выполняем определение положения места ошибки в исходном тексте
			this->place(this->_record + begin, this->_errorLocation);
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("SysLog parsing failed: %s at line %llu column %llu", __PRETTY_FUNCTION__, {record, offset}, log::flag_t::WARNING, codec::syslog::message(error_t::OVERFLOW_LIMIT), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("SysLog parsing failed: %s at line %llu column %llu", log::flag_t::WARNING, codec::syslog::message(error_t::OVERFLOW_LIMIT), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
			#endif
			// Объявляем отказ разбора
			return this->fail(error_t::OVERFLOW_LIMIT, this->_record + begin);
		}
		/**
		 * Если сличение ведётся строго, проверяем неповторимость опознавателя блока
		 *
		 * @note Описание требует неповторимости опознавателей внутри записи. Проверка
		 *       эта перебором, а не указателем: блоков в живых записях единицы, и
		 *       заведение указателя стоило бы дороже самого перебора
		 *
		 */
		if(this->_settings.mode == mode_t::STRONG){
			/**
			 * Выполняем перебор объявленных блоков структурированных данных
			 */
			for(auto & structure : this->_structures){
				// Если опознаватель блока уже объявлен
				if(structure.first.compare(0, structure.first.size(), name.data(), name.size()) == 0){
					// Выполняем определение положения места ошибки в исходном тексте
					this->place(this->_record + begin, this->_errorLocation);
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем отказ в журнал работы
						log::debug("SysLog parsing failed: %s at line %llu column %llu", __PRETTY_FUNCTION__, {record, offset}, log::flag_t::WARNING, codec::syslog::message(error_t::DUPLICATE_STRUCTURE), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем отказ в журнал работы
						log::print("SysLog parsing failed: %s at line %llu column %llu", log::flag_t::WARNING, codec::syslog::message(error_t::DUPLICATE_STRUCTURE), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
					#endif
					// Объявляем отказ разбора
					return this->fail(error_t::DUPLICATE_STRUCTURE, this->_record + begin);
				}
			}
		}
		// Заводим блок структурированных данных записи
		this->_structures.emplace_back(string(name), vector <pair <string, string>> ());
		/**
		 * Выполняем разбор полей блока структурированных данных
		 */
		while((offset < record.size()) && (record[offset] == ' ')){
			// Сдвигаем смещение разбора за разделитель полей блока
			offset++;
			// Запоминаем смещение начала имени поля
			const size_t start = offset;
			/**
			 * Выполняем перебор знаков имени поля блока
			 */
			while((offset < record.size()) && (record[offset] != '=') && (record[offset] != ']') && (record[offset] != ' '))
				// Сдвигаем смещение разбора
				offset++;
			// Если имя поля оборвалось вместе с записью
			if(offset >= record.size()){
				// Выполняем определение положения места ошибки в исходном тексте
				this->place(this->_record + start, this->_errorLocation);
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем отказ в журнал работы
					log::debug("SysLog parsing failed: %s at line %llu column %llu", __PRETTY_FUNCTION__, {record, offset}, log::flag_t::WARNING, codec::syslog::message(error_t::UNCLOSED_STRUCTURE), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем отказ в журнал работы
					log::print("SysLog parsing failed: %s at line %llu column %llu", log::flag_t::WARNING, codec::syslog::message(error_t::UNCLOSED_STRUCTURE), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
				#endif
				// Объявляем отказ разбора
				return this->fail(error_t::UNCLOSED_STRUCTURE, this->_record + start);
			}
			// Если за именем поля не следует знак равенства
			if(record[offset] != '='){
				// Выполняем определение положения места ошибки в исходном тексте
				this->place(this->_record + start, this->_errorLocation);
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем отказ в журнал работы
					log::debug("SysLog parsing failed: %s at line %llu column %llu", __PRETTY_FUNCTION__, {record, offset}, log::flag_t::WARNING, codec::syslog::message(error_t::INVALID_PARAM_NAME), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем отказ в журнал работы
					log::print("SysLog parsing failed: %s at line %llu column %llu", log::flag_t::WARNING, codec::syslog::message(error_t::INVALID_PARAM_NAME), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
				#endif
				// Объявляем отказ разбора
				return this->fail(error_t::INVALID_PARAM_NAME, this->_record + start);
			}
			// Получаем имя поля блока структурированных данных
			const string_view key(record.data() + start, offset - start);
			// Если имя поля блока пусто
			if(key.empty()){
				// Выполняем определение положения места ошибки в исходном тексте
				this->place(this->_record + start, this->_errorLocation);
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем отказ в журнал работы
					log::debug("SysLog parsing failed: %s at line %llu column %llu", __PRETTY_FUNCTION__, {record, offset}, log::flag_t::WARNING, codec::syslog::message(error_t::INVALID_PARAM_NAME), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем отказ в журнал работы
					log::print("SysLog parsing failed: %s at line %llu column %llu", log::flag_t::WARNING, codec::syslog::message(error_t::INVALID_PARAM_NAME), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
				#endif
				// Объявляем отказ разбора
				return this->fail(error_t::INVALID_PARAM_NAME, this->_record + start);
			}
			// Если сличение ведётся и длина имени поля допустимую превышает
			if((this->_settings.mode == mode_t::STRONG) && (key.size() > static_cast <size_t> (MAX_NAME))){
				// Выполняем определение положения места ошибки в исходном тексте
				this->place(this->_record + start, this->_errorLocation);
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем отказ в журнал работы
					log::debug("SysLog parsing failed: %s at line %llu column %llu", __PRETTY_FUNCTION__, {record, offset}, log::flag_t::WARNING, codec::syslog::message(error_t::NAME_TOO_LONG), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем отказ в журнал работы
					log::print("SysLog parsing failed: %s at line %llu column %llu", log::flag_t::WARNING, codec::syslog::message(error_t::NAME_TOO_LONG), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
				#endif
				// Объявляем отказ разбора
				return this->fail(error_t::NAME_TOO_LONG, this->_record + start);
			}
			// Если сличение ведётся и имя поля набору знаков описания не отвечает
			if((this->_settings.mode == mode_t::STRONG) && !::named(key)){
				// Выполняем определение положения места ошибки в исходном тексте
				this->place(this->_record + start, this->_errorLocation);
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем отказ в журнал работы
					log::debug("SysLog parsing failed: %s at line %llu column %llu", __PRETTY_FUNCTION__, {record, offset}, log::flag_t::WARNING, codec::syslog::message(error_t::INVALID_PARAM_NAME), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем отказ в журнал работы
					log::print("SysLog parsing failed: %s at line %llu column %llu", log::flag_t::WARNING, codec::syslog::message(error_t::INVALID_PARAM_NAME), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
				#endif
				// Объявляем отказ разбора
				return this->fail(error_t::INVALID_PARAM_NAME, this->_record + start);
			}
			// Сдвигаем смещение разбора за знак равенства
			offset++;
			// Если значение поля не взято в кавычки
			if((offset >= record.size()) || (record[offset] != '"')){
				// Выполняем определение положения места ошибки в исходном тексте
				this->place(this->_record + offset, this->_errorLocation);
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем отказ в журнал работы
					log::debug("SysLog parsing failed: %s at line %llu column %llu", __PRETTY_FUNCTION__, {record, offset}, log::flag_t::WARNING, codec::syslog::message(error_t::UNQUOTED_PARAM_VALUE), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем отказ в журнал работы
					log::print("SysLog parsing failed: %s at line %llu column %llu", log::flag_t::WARNING, codec::syslog::message(error_t::UNQUOTED_PARAM_VALUE), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
				#endif
				// Объявляем отказ разбора
				return this->fail(error_t::UNQUOTED_PARAM_VALUE, this->_record + offset);
			}
			// Сдвигаем смещение разбора за открывающую кавычку значения
			offset++;
			// Запоминаем смещение начала значения поля
			const size_t value = offset;
			/**
			 * Выполняем перебор знаков значения поля блока
			 *
			 * @note Кавычка, обратной косой отменённая, значения не закрывает: отмена
			 *       знаков внутри значения своя, и разбирать её позже, вторым проходом,
			 *       значило бы разбирать дважды
			 *
			 */
			while(offset < record.size()){
				// Если знак является обратной косой, знак за нею отменяющей
				if((record[offset] == '\\') && ((offset + 1) < record.size())){
					// Сдвигаем смещение разбора за отменённый знак
					offset += 2;
					// Продолжаем перебор знаков значения
					continue;
				}
				// Если знак закрывает значение поля
				if(record[offset] == '"')
					// Выходим из цикла перебора знаков значения
					break;
				// Сдвигаем смещение разбора
				offset++;
			}
			// Если кавычка значения не закрыта
			if(offset >= record.size()){
				// Выполняем определение положения места ошибки в исходном тексте
				this->place(this->_record + value, this->_errorLocation);
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем отказ в журнал работы
					log::debug("SysLog parsing failed: %s at line %llu column %llu", __PRETTY_FUNCTION__, {record, offset}, log::flag_t::WARNING, codec::syslog::message(error_t::UNCLOSED_PARAM_VALUE), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем отказ в журнал работы
					log::print("SysLog parsing failed: %s at line %llu column %llu", log::flag_t::WARNING, codec::syslog::message(error_t::UNCLOSED_PARAM_VALUE), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
				#endif
				// Объявляем отказ разбора
				return this->fail(error_t::UNCLOSED_PARAM_VALUE, this->_record + value);
			}
			// Если количество полей блока допустимое превышает
			if(this->_structures.back().second.size() >= static_cast <size_t> (this->_settings.maxParams)){
				// Выполняем определение положения места ошибки в исходном тексте
				this->place(this->_record + start, this->_errorLocation);
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем отказ в журнал работы
					log::debug("SysLog parsing failed: %s at line %llu column %llu", __PRETTY_FUNCTION__, {record, offset}, log::flag_t::WARNING, codec::syslog::message(error_t::OVERFLOW_LIMIT), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем отказ в журнал работы
					log::print("SysLog parsing failed: %s at line %llu column %llu", log::flag_t::WARNING, codec::syslog::message(error_t::OVERFLOW_LIMIT), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
				#endif
				// Объявляем отказ разбора
				return this->fail(error_t::OVERFLOW_LIMIT, this->_record + start);
			}
			// Заводим поле блока структурированных данных
			this->_structures.back().second.emplace_back();
			// Устанавливаем имя поля блока структурированных данных
			this->_structures.back().second.back().first.assign(key.data(), key.size());
			// Получаем значение поля блока структурированных данных
			const string_view text(record.data() + value, offset - value);
			// Если снятие отмены знаков со значений включено
			if(this->_settings.unescape)
				// Выполняем снятие отмены знаков со значения поля
				this->unescape(text, this->_structures.back().second.back().second);
			// Устанавливаем значение поля блока, отмену знаков сохраняя
			else this->_structures.back().second.back().second.assign(text.data(), text.size());
			// Сдвигаем смещение разбора за закрывающую кавычку значения
			offset++;
		}
		// Если блок структурированных данных не закрыт
		if((offset >= record.size()) || (record[offset] != ']')){
			// Выполняем определение положения места ошибки в исходном тексте
			this->place(this->_record + begin, this->_errorLocation);
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("SysLog parsing failed: %s at line %llu column %llu", __PRETTY_FUNCTION__, {record, offset}, log::flag_t::WARNING, codec::syslog::message(error_t::UNCLOSED_STRUCTURE), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("SysLog parsing failed: %s at line %llu column %llu", log::flag_t::WARNING, codec::syslog::message(error_t::UNCLOSED_STRUCTURE), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
			#endif
			// Объявляем отказ разбора
			return this->fail(error_t::UNCLOSED_STRUCTURE, this->_record + begin);
		}
		// Сдвигаем смещение разбора за закрывающую скобку блока
		offset++;
	}
	// Выводим признак успешного разбора блоков
	return true;
}
/**
 * @brief Метод укладки поля заголовка
 *
 * @param field поле заголовка, укладываемое в запись
 * @param text  значение поля, записью объявленное
 * @return      признак успешной укладки поля
 *
 */
bool awh::codec::syslog::Reader::lay(const field_t field, const string_view text) noexcept {
	/**
	 * Если запись читается устаревшим описанием
	 *
	 * @details Знак «-» назначен отсутствующим значением ЛИШЬ описанием RFC 5424;
	 *          описание RFC 3164 его не знает вовсе, и метка приложения «-» есть законное имя,
	 *          а не отсутствие. Толкуй его отсутствием - и запись, собранная обратно, метки не
	 *          несла бы, а повторный разбор взял бы меткой первое слово текста.
	 *
	 * @note Найдено ворошителем 07.09.2026 расхождением деревьев после оборота записи
	 *       «<129>Oct 9 22:14:15 icZF -: текст»
	 *
	 */
	if(this->_standard != standard_t::RFC5424){
		// Заводим поле заголовка записи
		this->_fields.emplace_back(field, string(text));
		// Выводим признак успешной укладки поля
		return true;
	}
	/**
	 * Если поле несёт знак отсутствия значения
	 *
	 * @note Различие «значения нет» и «значение пусто» здесь и решается: описание
	 *       назначает знак «-» отсутствию значения, и толковать его строкою из одного
	 *       знака значило бы отдать потребителю утверждение, какого в записи не было
	 *
	 * @details Пустое поле правится ТЕМ ЖЕ правилом, что и знак отсутствия: описание
	 *          пустых полей не знает вовсе - место поля занимает либо значение, либо знак «-», -
	 *          и поле, пустым оказавшееся, есть след записи, описанию не отвечающей (двух
	 *          пробелов подряд, к примеру). Различать их нечем: записанное обратно, пустое поле
	 *          выйдет знаком «-», и оборот записи расходился бы молча.
	 *
	 * @note Найдено ворошителем 07.09.2026 расхождением деревьев после оборота записи
	 *       с датой вида BSD, поданной в поле нынешнего описания
	 *
	 */
	if((text == NIL) || text.empty()){
		/**
		 * Определяем правило обращения с отсутствующим значением
		 */
		switch(static_cast <uint8_t> (this->_settings.nil)){
			// Если поле в дерево не кладётся вовсе
			case static_cast <uint8_t> (nil_t::OMIT):
				// Выводим признак успешной укладки поля
				return true;
			// Если поле кладётся пустой последовательностью знаков
			case static_cast <uint8_t> (nil_t::EMPTY): {
				// Заводим поле заголовка записи
				this->_fields.emplace_back(field, string());
				// Выводим признак успешной укладки поля
				return true;
			}
			/**
			 * Если поле кладётся знаками «-», как в записи и стоит
			 *
			 * @note Знак этот ставится и полю, пустым оказавшемуся: правило у пустоты и
			 *       у отсутствия одно, и вид представления назначает настройка. Клади
			 *       здесь пустую строку - и запись, собранная обратно, несла бы «-», а
			 *       повторный разбор дал бы «-» вместо пустоты
			 *
			 */
			case static_cast <uint8_t> (nil_t::LITERAL): {
				// Заводим поле заголовка записи
				this->_fields.emplace_back(field, string(NIL));
				// Выводим признак успешной укладки поля
				return true;
			}
		}
	}
	// Заводим поле заголовка записи
	this->_fields.emplace_back(field, string(text));
	// Выводим признак успешной укладки поля
	return true;
}
/**
 * @brief Метод снятия отмены знаков со значения структурированных данных
 *
 * @param text   значение с отменёнными знаками
 * @param result значение со снятой отменой знаков
 *
 */
void awh::codec::syslog::Reader::unescape(const string_view text, string & result) const noexcept {
	// Выполняем очистку результата снятия отмены знаков
	result.clear();
	// Резервируем память под значение со снятой отменой знаков
	result.reserve(text.size());
	/**
	 * Выполняем перебор знаков значения
	 */
	for(size_t i = 0; i < text.size(); i++){
		/**
		 * Выполняем поиск слитного отрезка знаков без обратной косой
		 *
		 * @details Пока знака отмены не встречается, значение остаётся тем же текстом,
		 *          поэтому весь отрез таких знаков дописывается разом. Замер 06.10.2026:
		 *          перенос знака за знаком стоил разбору системного журнала 7.1 % вершины
		 *          стека потока (дописывание по одному знаку «append(size_t, char)»), и то
		 *          же снятие подняло разбор CEF в 1.385 раза.
		 *
		 */
		if(text[i] != '\\'){
			// Длина отрезка знаков без обратной косой
			size_t run = 0;
			/**
			 * Выполняем перебор знаков до первой встреченной обратной косой
			 */
			while(((i + run) < text.size()) && (text[i + run] != '\\'))
				// Увеличиваем длину отрезка
				run++;
			// Выполняем перенос отрезка как он есть
			result.append(text.data() + i, run);
			// Выполняем переход к знаку обратной косой
			i += run - 1;
			// Продолжаем перебор знаков значения
			continue;
		}
		/**
		 * Если знак является обратной косой и за ним следует знак отменяемый
		 *
		 * @note Описание RFC 5424, раздел 6.3.3, называет отменяемыми РОВНО ТРИ знака:
		 *       кавычку, закрывающую квадратную скобку и саму обратную косую. Косая
		 *       перед всяким иным знаком отмены не образует и остаётся в значении как
		 *       есть - иначе разбор терял бы косые, каких потребитель не отменял
		 *
		 */
		if(((i + 1) < text.size()) && ((text[i + 1] == '"') || (text[i + 1] == ']') || (text[i + 1] == '\\'))){
			// Добавляем отменённый знак в результат
			result.append(1, text[i + 1]);
			// Сдвигаем указатель перебора на отменённый знак
			i++;
			// Продолжаем перебор знаков значения
			continue;
		}
		// Добавляем очередной знак в результат
		result.append(1, text[i]);
	}
}
/**
 * @brief Метод получения настроек разбора записей
 *
 * @return настройки разбора записей
 *
 */
const awh::codec::syslog::Reader::settings_t & awh::codec::syslog::Reader::settings() const noexcept {
	// Выводим настройки разбора записей
	return this->_settings;
}
/**
 * @brief Метод установки настроек разбора записей
 *
 * @param settings настройки разбора записей
 * @return         признак успешной установки настроек
 *
 */
bool awh::codec::syslog::Reader::settings(const settings_t & settings) noexcept {
	/**
	 * Если разбор уже начат
	 *
	 * @note Смена правил посреди потока дала бы записи, прочтённые по разным правилам,
	 *       и потребитель не имел бы способа узнать, какая чем прочтена
	 *
	 */
	if(!this->_buffer.empty()){
		// Выводим в лог сообщение о смене настроек посреди разбора
		log::print("SysLog settings are changed in the middle of the parsing", log::flag_t::WARNING);
		// Выводим отрицательный результат выполнения операции
		return false;
	}
	// Устанавливаем настройки разбора записей
	this->_settings = settings;
	// Выводим положительный результат выполнения операции
	return true;
}
/**
 * @brief Метод сброса состояния чтения
 *
 */
void awh::codec::syslog::Reader::reset() noexcept {
	// Сбрасываем указатель выдачи полей
	this->_index = 0;
	// Сбрасываем указатель выдачи блоков структурированных данных
	this->_block = 0;
	// Сбрасываем смещение разбора в хранилище
	this->_offset = 0;
	// Сбрасываем смещение начала неразобранного остатка записи
	this->_record = 0;
	// Сбрасываем номер описания записи
	this->_version = 0;
	// Сбрасываем приоритет записи
	this->_priority = 0;
	// Сбрасываем признак подачи последнего куска текста
	this->_end = false;
	// Сбрасываем признак объявленности текста сообщения
	this->_messaged = false;
	// Сбрасываем признак объявленности приоритета
	this->_prioritized = false;
	// Сбрасываем номер поля заголовка текущего события
	this->_field = field_t::NONE;
	// Сбрасываем вид текущего события разбора
	this->_event = event_t::NONE;
	// Сбрасываем код ошибки последней операции разбора
	this->_error = error_t::NONE;
	// Устанавливаем этап отыскания очередной записи
	this->_stage = stage_t::RECORD;
	// Устанавливаем состояние готовности разбора
	this->_state = state_t::HUNGRY;
	// Сбрасываем описание, каким прочтена запись
	this->_standard = standard_t::AUTO;
	// Сбрасываем положение начала хранилища
	this->_origin = pos_t();
	// Выполняем очистку положения начала текущего события
	this->_position = pos_t();
	// Выполняем очистку положения обнаруженной ошибки
	this->_errorLocation = pos_t();
	// Выполняем очистку имени ключа текущего события
	this->_key.clear();
	// Выполняем очистку значения текущего события
	this->_value.clear();
	// Выполняем очистку полей заголовка записи
	this->_fields.clear();
	// Выполняем очистку хранилища подаваемого текста
	this->_buffer.clear();
	// Выполняем очистку текста сообщения записи
	this->_message.clear();
	// Выполняем очистку блоков структурированных данных
	this->_structures.clear();
}
/**
 * @brief Метод подачи очередного куска разбираемого текста
 *
 * @param buffer буфер подаваемого текста
 * @param size   размер подаваемого текста в байтах
 * @param end    признак того, что подан последний кусок текста
 * @return       признак успешной подачи текста
 *
 */
bool awh::codec::syslog::Reader::feed(const void * buffer, const size_t size, const bool end) noexcept {
	/**
	 * Если объявленные байты не обеспечены входным буфером
	 */
	if((buffer == nullptr) && (size > 0)){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("SysLog input buffer is null with a nonzero size", __PRETTY_FUNCTION__, {buffer, size, end}, log::flag_t::WARNING);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("SysLog input buffer is null with a nonzero size", log::flag_t::WARNING);
		#endif
		// Выводим отказ без изменения состояния подачи
		return false;
	}
	// Если разбор уже прекращён ошибкой
	if(this->_state == state_t::FAILED)
		// Выводим отрицательный результат выполнения операции
		return false;
	// Если текст уже подан последним куском
	if(this->_end){
		// Выводим в лог сообщение о подаче текста после последнего куска
		log::print("SysLog text is fed after the last chunk", log::flag_t::WARNING);
		// Выводим отрицательный результат выполнения операции
		return false;
	}
	// Если буфер куска передан
	if((buffer != nullptr) && (size > 0)){
		// Если хранилище разбора уплотнить возможно
		if(this->_offset >= COMPACT_THRESHOLD){
			// Определяем положение нового начала хранилища до удаления текста
			pos_t origin;
			// Снимаем координаты нового начала хранилища
			this->place(this->_offset, origin);
			// Сохраняем координаты удалённого начала для последующих событий
			this->_origin = origin;
			// Выполняем удаление разобранного начала хранилища
			this->_buffer.erase(0, this->_offset);
			// Сбрасываем смещение разбора в хранилище
			this->_offset = 0;
		}
		// Добавляем поданный кусок текста в хранилище разбора
		this->_buffer.append(reinterpret_cast <const char *> (buffer), size);
	}
	// Запоминаем признак подачи последнего куска текста
	this->_end = end;
	// Устанавливаем состояние готовности разбора
	this->_state = state_t::HUNGRY;
	// Выводим положительный результат выполнения операции
	return true;
}
/**
 * @brief Метод подачи разбираемого текста целиком
 *
 * @param text подаваемый текст целиком
 * @return     признак успешной подачи текста
 *
 */
bool awh::codec::syslog::Reader::feed(const string_view text) noexcept {
	// Выводим итог подачи разбираемого текста целиком
	return this->feed(text.data(), text.size(), true);
}
/**
 * @brief Метод перехода к очередному событию разбора
 *
 * @return признак наличия очередного события разбора
 *
 */
bool awh::codec::syslog::Reader::next() noexcept {
	// Если разбор прекращён ошибкой либо доведён до конца
	if((this->_state == state_t::FAILED) || (this->_state == state_t::FINISHED))
		// Выводим отсутствие очередного события разбора
		return false;
	// Длина текущей записи без знака конца строки
	size_t length = 0;
	// Смещение начала следующей записи
	size_t next = 0;
	/**
	 * Выполняем разбор записей, пока они в хранилище отыскиваются
	 */
	for(;;){
		/**
		 * Определяем этап разбора текущей записи
		 */
		switch(static_cast <uint8_t> (this->_stage)){
			// Если ведётся выдача полей заголовка
			case static_cast <uint8_t> (stage_t::HEADER): {
				// Если все поля заголовка уже выданы
				if(this->_index >= this->_fields.size()){
					// Сбрасываем указатель выдачи блоков структурированных данных
					this->_block = 0;
					// Сбрасываем указатель выдачи полей блока
					this->_index = 0;
					// Устанавливаем этап выдачи структурированных данных
					this->_stage = stage_t::STRUCTURE;
					// Продолжаем разбор следующим этапом
					continue;
				}
				// Устанавливаем поле заголовка текущего события
				this->_field = this->_fields.at(this->_index).first;
				// Запоминаем значение поля заголовка
				this->_value = this->_fields.at(this->_index).second;
				// Выполняем очистку имени ключа текущего события
				this->_key.clear();
				// Сдвигаем указатель выдачи полей заголовка
				this->_index++;
				// Устанавливаем состояние готовности события
				this->_state = state_t::READY;
				// Устанавливаем вид текущего события полем заголовка
				this->_event = event_t::HEADER;
				// Выводим наличие очередного события разбора
				return true;
			}
			// Если ведётся выдача структурированных данных
			case static_cast <uint8_t> (stage_t::STRUCTURE): {
				// Если все блоки структурированных данных уже выданы
				if(this->_block >= this->_structures.size()){
					// Устанавливаем этап выдачи текста сообщения
					this->_stage = stage_t::MESSAGE;
					// Продолжаем разбор следующим этапом
					continue;
				}
				// Получаем очередной блок структурированных данных
				auto & structure = this->_structures.at(this->_block);
				/**
				 * Если опознаватель блока ещё не выдан
				 *
				 * @note Опознаватель выдаётся СВОИМ событием, а не приписывается всякому
				 *       полю: блок без полей описанием дозволен, и приписывание оставило
				 *       бы такой блок невидимым вовсе
				 *
				 */
				if(this->_index == 0){
					// Запоминаем опознаватель блока структурированных данных
					this->_key = structure.first;
					// Выполняем очистку значения текущего события
					this->_value.clear();
					// Сдвигаем указатель выдачи полей блока
					this->_index++;
					// Сбрасываем номер поля заголовка текущего события
					this->_field = field_t::NONE;
					// Устанавливаем состояние готовности события
					this->_state = state_t::READY;
					// Устанавливаем вид текущего события опознавателем блока
					this->_event = event_t::STRUCTURE;
					// Выводим наличие очередного события разбора
					return true;
				}
				// Если все поля блока уже выданы
				if((this->_index - 1) >= structure.second.size()){
					// Сдвигаем указатель выдачи блоков структурированных данных
					this->_block++;
					// Сбрасываем указатель выдачи полей блока
					this->_index = 0;
					// Продолжаем разбор следующим блоком
					continue;
				}
				// Запоминаем имя поля блока структурированных данных
				this->_key = structure.second.at(this->_index - 1).first;
				// Запоминаем значение поля блока структурированных данных
				this->_value = structure.second.at(this->_index - 1).second;
				// Сдвигаем указатель выдачи полей блока
				this->_index++;
				// Устанавливаем состояние готовности события
				this->_state = state_t::READY;
				// Устанавливаем вид текущего события полем блока
				this->_event = event_t::PARAM;
				// Выводим наличие очередного события разбора
				return true;
			}
			// Если ведётся выдача текста сообщения
			case static_cast <uint8_t> (stage_t::MESSAGE): {
				// Устанавливаем этап выдачи знака окончания записи
				this->_stage = stage_t::FINISH;
				// Если текста сообщения запись не несёт
				if(!this->_messaged)
					// Продолжаем разбор следующим этапом
					continue;
				// Выполняем очистку имени ключа текущего события
				this->_key.clear();
				// Запоминаем текст сообщения записи
				this->_value = this->_message;
				// Сбрасываем номер поля заголовка текущего события
				this->_field = field_t::NONE;
				// Устанавливаем состояние готовности события
				this->_state = state_t::READY;
				// Устанавливаем вид текущего события текстом сообщения
				this->_event = event_t::MESSAGE;
				// Выводим наличие очередного события разбора
				return true;
			}
			// Если ведётся выдача знака окончания записи
			case static_cast <uint8_t> (stage_t::FINISH): {
				// Выполняем очистку имени ключа текущего события
				this->_key.clear();
				// Выполняем очистку значения текущего события
				this->_value.clear();
				// Сбрасываем номер поля заголовка текущего события
				this->_field = field_t::NONE;
				// Устанавливаем состояние готовности события
				this->_state = state_t::READY;
				// Устанавливаем вид текущего события окончанием записи
				this->_event = event_t::RECORD;
				// Устанавливаем этап отыскания очередной записи
				this->_stage = stage_t::RECORD;
				// Выводим наличие очередного события разбора
				return true;
			}
			// Если ведётся отыскание очередной записи
			default: {
				// Если очередная запись в хранилище не найдена
				if(!this->measure(length, next)){
					/**
					 * Если подан последний кусок текста
					 */
					if(this->_end){
						// Выполняем очистку имени ключа текущего события
						this->_key.clear();
						// Выполняем очистку значения текущего события
						this->_value.clear();
						// Устанавливаем вид текущего события окончанием текста
						this->_event = event_t::FINISH;
						// Устанавливаем состояние окончания разбора
						this->_state = state_t::FINISHED;
						/**
						 * @note Окончание текста выдаётся событием наравне с прочими, а
						 *       следующий спрос отвечает отказом заставою окончания
						 *       разбора, оттого событие это выдаётся ровно однажды
						 *
						 */
						return true;
					// Устанавливаем состояние ожидания следующего куска текста
					} else {
						/**
						 * Если неразобранный остаток предел длины записи превзошёл
						 *
						 * @details Поверка длины стояла ЛИШЬ за найденной границей записи,
						 *          и текст без перевода строки её не встречал вовсе:
						 *          хранилище росло, пока подаёт подающий. Щуп 14.09.2026
						 *          скормил 64 МБ при пределе записи в 1 МБ - ни отказа,
						 *          ни жалобы; отправитель же, границы не ставящий,
						 *          исчерпывал бы память принимающего.
						 *
						 * @note Сличение строгое: запись длиною РОВНО в предел годна, и
						 *       отвергать её нельзя. Отвергается остаток, предел
						 *       превзошедший, границы в себе не имея
						 *
						 */
						if((this->_buffer.size() - this->_offset) > static_cast <size_t> (this->_settings.maxRecord)){
							// Выполняем определение положения места ошибки в исходном тексте
							this->place(this->_offset, this->_errorLocation);
							/**
							 * Если включён режим отладки
							 */
							#if defined(DEBUG_MODE)
								// Записываем отказ в журнал работы
								log::debug("SysLog parsing failed: %s at line %llu column %llu", __PRETTY_FUNCTION__, {}, log::flag_t::WARNING, codec::syslog::message(error_t::RECORD_TOO_LONG), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
							/**
							 * Если режим отладки не включён
							 */
							#else
								// Записываем отказ в журнал работы
								log::print("SysLog parsing failed: %s at line %llu column %llu", log::flag_t::WARNING, codec::syslog::message(error_t::RECORD_TOO_LONG), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
							#endif
							// Объявляем отказ разбора
							return this->fail(error_t::RECORD_TOO_LONG, this->_offset);
						}
						// Устанавливаем состояние ожидания следующего куска текста
						this->_state = state_t::HUNGRY;
					}
					// Выводим отсутствие очередного события разбора
					return false;
				}
				/**
				 * Запоминаем смещение начала текущей записи
				 *
				 * @warning Место отказа отсчитывается ОТ НЕГО, а не от `_offset`: тот
				 *          сдвигается к началу СЛЕДУЮЩЕЙ записи прямо здесь, до разбора
				 *          текущей, и все места отказов оттого указывали за конец
				 *          записи. Замерено 08.09.2026: запись «<>1 ...» длиною 47
				 *          октетов давала местом отказа 48, а «<999>1 ...» длиною 50 -
				 *          53. Прежняя проверка места сличала лишь НОМЕР СТРОКИ, и он
				 *          был верен - оттого дефект и жил незамеченным
				 *
				 */
				this->_record = this->_offset;
				// Выполняем определение положения начала текущей записи
				this->place(this->_offset, this->_position);
				// Получаем текст очередной записи
				const string_view record(this->_buffer.data() + this->_offset, length);
				// Сдвигаем смещение разбора к началу следующей записи
				this->_offset = next;
				/**
				 * Если запись пуста, переходим к следующей
				 *
				 * @note Пустая строка записью не является и отказом не считается: потоки
				 *       журналов сплошь и рядом несут их между записями
				 *
				 */
				if(record.empty())
					// Продолжаем отыскание очередной записи
					continue;
				// Если разбор очередной записи отказом завершился
				if(!this->prepare(record))
					// Выводим отсутствие очередного события разбора
					return false;
				// Сбрасываем указатель выдачи полей заголовка
				this->_index = 0;
				// Устанавливаем этап выдачи полей заголовка
				this->_stage = stage_t::HEADER;
			} break;
		}
	}
}
/**
 * @brief Метод получения текущего состояния чтения
 *
 * @return текущее состояние чтения
 *
 */
awh::codec::syslog::state_t awh::codec::syslog::Reader::state() const noexcept {
	// Выводим текущее состояние чтения
	return this->_state;
}
/**
 * @brief Метод получения вида текущего события разбора
 *
 * @return вид текущего события разбора
 *
 */
awh::codec::syslog::event_t awh::codec::syslog::Reader::event() const noexcept {
	// Выводим вид текущего события разбора
	return this->_event;
}
/**
 * @brief Метод получения кода ошибки последней операции разбора
 *
 * @return код ошибки последней операции разбора
 *
 */
awh::codec::syslog::error_t awh::codec::syslog::Reader::error() const noexcept {
	// Выводим код ошибки последней операции разбора
	return this->_error;
}
/**
 * @brief Метод получения положения обнаруженной ошибки
 *
 * @return положение обнаруженной ошибки в исходном тексте
 *
 */
const awh::codec::syslog::pos_t & awh::codec::syslog::Reader::errorLocation() const noexcept {
	// Выводим положение обнаруженной ошибки в исходном тексте
	return this->_errorLocation;
}
/**
 * @brief Метод получения положения начала текущей ЗАПИСИ
 *
 * @return положение начала текущей записи в исходном тексте
 *
 */
const awh::codec::syslog::pos_t & awh::codec::syslog::Reader::position() const noexcept {
	// Выводим положение начала текущего события в исходном тексте
	return this->_position;
}
/**
 * @brief Метод получения положения начала текущего события
 *
 * @return положение начала текущего события в исходном тексте
 *
 */
const awh::codec::syslog::location_t & awh::codec::syslog::Reader::location() const noexcept {
	// Выводим положение начала текущего события в исходном тексте
	return this->position();
}
/**
 * @brief Метод получения поля заголовка, текущим событием выданного
 *
 * @return поле заголовка, текущим событием выданное
 *
 */
awh::codec::syslog::field_t awh::codec::syslog::Reader::field() const noexcept {
	// Выводим поле заголовка, текущим событием выданное
	return this->_field;
}
/**
 * @brief Метод получения имени ключа текущего события
 *
 * @return имя ключа текущего события
 *
 */
const string & awh::codec::syslog::Reader::key() const noexcept {
	// Выводим имя ключа текущего события
	return this->_key;
}
/**
 * @brief Метод получения значения текущего события
 *
 * @return значение текущего события
 *
 */
const string & awh::codec::syslog::Reader::value() const noexcept {
	// Выводим значение текущего события
	return this->_value;
}
/**
 * @brief Метод получения описания, каким прочтена текущая запись
 *
 * @return описание, каким прочтена текущая запись
 *
 */
awh::codec::syslog::standard_t awh::codec::syslog::Reader::standard() const noexcept {
	// Выводим описание, каким прочтена текущая запись
	return this->_standard;
}
/**
 * @brief Метод получения признака объявленности приоритета
 *
 * @return признак того, что приоритет записью объявлен
 *
 */
bool awh::codec::syslog::Reader::prioritized() const noexcept {
	// Выводим признак того, что приоритет записью объявлен
	return this->_prioritized;
}
/**
 * @brief Метод получения источника сообщения
 *
 * @return источник сообщения
 *
 */
awh::codec::syslog::facility_t awh::codec::syslog::Reader::facility() const noexcept {
	// Выводим источник сообщения частным от деления приоритета на восемь
	return static_cast <facility_t> (this->_priority / 8);
}
/**
 * @brief Метод получения степени важности сообщения
 *
 * @return степень важности сообщения
 *
 */
awh::codec::syslog::severity_t awh::codec::syslog::Reader::severity() const noexcept {
	// Выводим важность сообщения остатком от деления приоритета на восемь
	return static_cast <severity_t> (this->_priority % 8);
}
/**
 * @brief Метод получения номера описания записи
 *
 * @return номер описания записи
 *
 */
uint32_t awh::codec::syslog::Reader::version() const noexcept {
	// Выводим номер описания записи
	return this->_version;
}
/**
 * @brief Конструктор по умолчанию класса поточного чтения бинарной записи
 *
 */
awh::codec::syslog::Reader::Reader() noexcept :
 _end(false), _messaged(false), _prioritized(false),
 _state(state_t::HUNGRY), _event(event_t::NONE),
 _error(error_t::NONE), _stage(stage_t::RECORD),
 _field(field_t::NONE), _standard(standard_t::AUTO),
 _index(0), _block(0), _offset(0),
 _record(0), _version(0), _priority(0) {}
/**
 * @brief Конструктор класса поточного чтения бинарной записи с заданными параметрами
 *
 * @param settings настройки разбора текста
 *
 */
awh::codec::syslog::Reader::Reader(const settings_t & settings) noexcept : Reader() {
	// Выполняем установку настроек разбора текста
	this->settings(settings);
}

/**
 * @brief Конструктор структуры согласованных параметров SETTINGS (RFC 9113 §6.5.2)
 *
 */
awh::codec::syslog::Reader::Settings::Settings() noexcept :
 bom(true), unescape(true), nil(nil_t::OMIT),
 mode(mode_t::NONE), standard(standard_t::AUTO),
 maxParams(MAX_PARAMS), maxRecord(MAX_RECORD),
 maxStructures(MAX_STRUCTURES) {}

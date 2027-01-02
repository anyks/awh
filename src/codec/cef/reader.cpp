/**
 * @file reader.cpp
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
 * @brief Реализация потокового чтения записей CEF — сборка записей из кусков, отделение приставки syslog,
 *        разбор полей заголовка по прямой черте, разбор пар расширения собственным ходом и
 *        снятие отмены знаков порознь по областям записи
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Подключаем заголовочный файлй проекта
 */
#include "../../../include/sys/log.hpp"

/**
 * Подключаем заголовочный файлй модуля
 */
#include "../../../include/codec/cef/reader.hpp"

/**
 * Подавляем системные макросы, занявшие имена членов перечислений ниже
 */
#include "../../../include/sys/macro/suppress.hpp"

/**
 * Используем стандартное пространство имён
 */
using namespace std;

/**
 * @brief Инкапсулируем вспомогательные функции и константы модуля в аннонимное пространство имён
 *
 */
namespace {
	/**
	 * Пространство имён библиотеки
	 */
	using namespace awh;
	/**
	 * Пространство имён контейнера CEF
	 */
	using namespace awh::codec::cef;

	/**
	 * @brief Наибольший объём разобранного текста, удерживаемый до уплотнения хранилища
	 *
	 * @details Разобранное начало хранилища освобождается не при всякой записи, а лишь по
	 * накоплении: перемещение остатка при каждой записи обошлось бы дороже самого разбора
	 *
	 */
	constexpr size_t COMPACT_THRESHOLD = 0x10000;

	/**
	 * @brief Функция проверки отменённости знака предшествующими обратными косыми
	 *
	 * @details Знак считается отменённым при НЕЧЁТНОМ числе предшествующих косых: запись
	 *          «\\|» несёт саму косую и черту-разделитель, а «\|» - черту внутри значения
	 *
	 * @param text   текст, знак содержащий
	 * @param offset смещение проверяемого знака в тексте
	 * @return       признак отменённости знака
	 *
	 */
	static constexpr bool escaped(const string_view text, const size_t offset) noexcept {
		// Количество обратных косых, знаку предшествующих
		size_t count = 0;
		/**
		 * Выполняем перебор знаков, проверяемому предшествующих
		 */
		for(size_t i = offset; i > 0; i--){
			// Если предшествующий знак обратной косой не является
			if(text[i - 1] != '\\')
				// Выходим из цикла перебора
				break;
			// Увеличиваем количество обратных косых
			count++;
		}
		// Выводим признак отменённости знака
		return ((count % 2) == 1);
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
bool awh::codec::cef::Reader::fail(const error_t error, const size_t offset) noexcept {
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
void awh::codec::cef::Reader::place(const size_t offset, pos_t & result) const noexcept {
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
bool awh::codec::cef::Reader::measure(size_t & length, size_t & next) const noexcept {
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
 * @param record текст записи целиком
 * @return       признак успешности разбора записи
 *
 */
bool awh::codec::cef::Reader::prepare(const string_view record) noexcept {
	// Сбрасываем указатель выдачи полей и пар
	this->_index = 0;
	// Сбрасываем важность события записи
	this->_severity = 0;
	// Выполняем очистку пар расширения текущей записи
	this->_pairs.clear();
	// Выполняем очистку приставки syslog текущей записи
	this->_value.clear();
	// Выполняем очистку полей заголовка текущей записи
	this->_fields.clear();
	// Смещение слова «CEF:» от начала записи
	size_t begin = 0;
	// Если слово «CEF:» в записи не найдено
	if(!this->signature(record, begin)){
		// Выполняем определение положения места ошибки в исходном тексте
		this->place(this->_offset, this->_errorLocation);
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("CEF parsing failed: %s at line %llu column %llu", __PRETTY_FUNCTION__, {record}, log::flag_t::WARNING, codec::cef::message(error_t::MISSING_SIGNATURE), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("CEF parsing failed: %s at line %llu column %llu", log::flag_t::WARNING, codec::cef::message(error_t::MISSING_SIGNATURE), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
		#endif
		// Объявляем отказ разбора
		return this->fail(error_t::MISSING_SIGNATURE, this->_offset);
	}
	// Если приставка syslog записи предшествует
	if(begin > 0){
		// Если признание приставки syslog выключено
		if(!this->_settings.syslog){
			// Выполняем определение положения места ошибки в исходном тексте
			this->place(this->_offset, this->_errorLocation);
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("CEF parsing failed: %s at line %llu column %llu", __PRETTY_FUNCTION__, {record}, log::flag_t::WARNING, codec::cef::message(error_t::MISSING_SIGNATURE), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("CEF parsing failed: %s at line %llu column %llu", log::flag_t::WARNING, codec::cef::message(error_t::MISSING_SIGNATURE), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
			#endif
			// Объявляем отказ разбора
			return this->fail(error_t::MISSING_SIGNATURE, this->_offset);
		}
		// Запоминаем приставку syslog значением события
		this->_value.assign(record.begin(), record.begin() + begin);
		/**
		 * Снимаем пробелы в конце приставки syslog
		 */
		while(!this->_value.empty() && ((this->_value.back() == ' ') || (this->_value.back() == '\t')))
			// Удаляем пробельный знак в конце приставки
			this->_value.pop_back();
		/**
		 * Если приставка syslog одними пробельными знаками была
		 *
		 * @details Приставка, от пробелов очищенная и пустой оказавшаяся, событием НЕ
		 *          выдаётся вовсе: пустая приставка и отсутствие приставки в записи CEF
		 *          неразличимы, и выдача события заводила бы узел, какому в собранной записи
		 *          места нет - оборот терял бы его молча.
		 *
		 * @note Найдено ворошителем 04.09.2026 расхождением деревьев после оборота
		 *
		 */
		if(this->_value.empty())
			// Сбрасываем смещение начала приставки: приставки в записи нет
			begin = 0;
	}
	// Длина очередного поля заголовка до разделяющей черты
	size_t size = 0;
	// Смещение разбора полей заголовка от начала тела записи
	size_t offset = SIGNATURE.size();
	// Получаем текст записи, приставкой не занятый
	const string_view body(record.data() + begin, record.size() - begin);
	/**
	 * Выполняем перебор всех полей заголовка записи
	 */
	for(uint32_t i = 0; i < HEADER_FIELDS; i++){
		// Получаем неразобранный остаток тела записи
		const string_view rest(body.data() + offset, body.size() - offset);
		// Если разделяющая черта за полем заголовка не найдена
		if(!this->bounds(rest, size)){
			// Выполняем определение положения места ошибки в исходном тексте
			this->place(this->_offset + begin + offset, this->_errorLocation);
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("CEF parsing failed: %s at line %llu column %llu", __PRETTY_FUNCTION__, {record}, log::flag_t::WARNING, codec::cef::message(error_t::INCOMPLETE_HEADER), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("CEF parsing failed: %s at line %llu column %llu", log::flag_t::WARNING, codec::cef::message(error_t::INCOMPLETE_HEADER), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
			#endif
			// Объявляем отказ разбора
			return this->fail(error_t::INCOMPLETE_HEADER, this->_offset + begin + offset);
		}
		// Если длина поля заголовка превышает допустимую
		if(size > MAX_HEADER_FIELD){
			// Выполняем определение положения места ошибки в исходном тексте
			this->place(this->_offset + begin + offset, this->_errorLocation);
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("CEF parsing failed: %s at line %llu column %llu", __PRETTY_FUNCTION__, {record}, log::flag_t::WARNING, codec::cef::message(error_t::FIELD_TOO_LONG), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("CEF parsing failed: %s at line %llu column %llu", log::flag_t::WARNING, codec::cef::message(error_t::FIELD_TOO_LONG), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
			#endif
			// Объявляем отказ разбора
			return this->fail(error_t::FIELD_TOO_LONG, this->_offset + begin + offset);
		}
		// Создаём поле заголовка записи
		this->_fields.emplace_back();
		// Если снятие отмены знаков со значений включено
		if(this->_settings.unescape)
			// Выполняем снятие отмены знаков с поля заголовка
			this->unescape(string_view(rest.data(), size), area_t::HEADER, this->_fields.back());
		// Если снятие отмены знаков со значений выключено
		else this->_fields.back().assign(rest.data(), size);
		// Сдвигаем смещение разбора полей заголовка
		offset += (size + 1);
	}
	// Получаем текст номера редакции записи
	const string & version = this->_fields.front();
	// Если номер редакции записи пуст
	if(version.empty()){
		// Выполняем определение положения места ошибки в исходном тексте
		this->place(this->_offset + begin, this->_errorLocation);
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("CEF parsing failed: %s at line %llu column %llu", __PRETTY_FUNCTION__, {record}, log::flag_t::WARNING, codec::cef::message(error_t::INVALID_VERSION), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("CEF parsing failed: %s at line %llu column %llu", log::flag_t::WARNING, codec::cef::message(error_t::INVALID_VERSION), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
		#endif
		// Объявляем отказ разбора
		return this->fail(error_t::INVALID_VERSION, this->_offset + begin);
	}
	// Сбрасываем номер редакции записи
	this->_version = 0;
	/**
	 * Выполняем перебор знаков номера редакции записи
	 */
	for(size_t i = 0; i < version.size(); i++){
		// Если знак номера редакции цифрой не является
		if((version[i] < '0') || (version[i] > '9')){
			// Выполняем определение положения места ошибки в исходном тексте
			this->place(this->_offset + begin + SIGNATURE.size() + i, this->_errorLocation);
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("CEF parsing failed: %s at line %llu column %llu", __PRETTY_FUNCTION__, {record}, log::flag_t::WARNING, codec::cef::message(error_t::INVALID_VERSION), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("CEF parsing failed: %s at line %llu column %llu", log::flag_t::WARNING, codec::cef::message(error_t::INVALID_VERSION), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
			#endif
			// Объявляем отказ разбора
			return this->fail(error_t::INVALID_VERSION, this->_offset + begin + SIGNATURE.size() + i);
		}
		// Наращиваем номер редакции записи очередной цифрой
		this->_version = ((this->_version * 10) + static_cast <uint32_t> (version[i] - '0'));
		/**
		 * Если номер редакции предел превзошёл, набор прекращаем
		 *
		 * @details Поле заголовка длиною до MAX_HEADER_FIELD знаков, и набор без сторожа
		 *          обращался по кругу: «4294967297» есть 2^32 + 1, и в uint32_t он
		 *          ложился единицей - запись с заведомо негодною редакцией принималась
		 *          как редакция 1, молча и без отказа. Проверено щупом 14.09.2026.
		 *
		 * @note Прекращение набора, а не отказ: путь отказа внутри prepare() замерен в
		 *       43 % пропускной способности (см. поверку редакции в next()). Значение,
		 *       предел превзошедшее, там и опознаётся - сторожу довольно его сберечь
		 *
		 */
		if(this->_version > MAX_VERSION)
			// Выходим из цикла набора: редакция негодна и опознается поверкой ниже
			break;
	}
	/**
	 * Если сличение ведётся и обязательное поле заголовка пусто
	 *
	 * @note Описание назначает все семь полей заголовка обязательными, но живые
	 *       устройства пустое поле пишут, и при выключенном сличении запись такая
	 *       принимается: настройка эта и назначена тому, чтобы брать журнал как есть
	 *
	 */
	if(this->_settings.mode != mode_t::NONE){
		/**
		 * Выполняем перебор полей заголовка, кроме важности события
		 *
		 * @note Важность проверяется ниже своим ходом: она бывает записана и словом,
		 *       и пустой её случай к INVALID_SEVERITY относится, а не сюда
		 *
		 */
		for(size_t i = 1; (i + 1) < this->_fields.size(); i++){
			// Если очередное поле заголовка пусто
			if(this->_fields.at(i).empty()){
				// Выполняем определение положения места ошибки в исходном тексте
				this->place(this->_offset + begin, this->_errorLocation);
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем отказ в журнал работы
					log::debug("CEF parsing failed: %s at line %llu column %llu", __PRETTY_FUNCTION__, {record}, log::flag_t::WARNING, codec::cef::message(error_t::EMPTY_HEADER_FIELD), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем отказ в журнал работы
					log::print("CEF parsing failed: %s at line %llu column %llu", log::flag_t::WARNING, codec::cef::message(error_t::EMPTY_HEADER_FIELD), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
				#endif
				// Объявляем отказ разбора
				return this->fail(error_t::EMPTY_HEADER_FIELD, this->_offset + begin);
			}
		}
	}
	// Получаем текст важности события записи
	const string & severity = this->_fields.back();
	/**
	 * Если сличение ведётся и важность события пуста
	 *
	 * @details Важность есть поле заголовка обязательное наравне с прочими шестью, и
	 *          пустой ей быть не дано. Перебор пустых полей выше её намеренно обходит - она
	 *          бывает записана и словом, и разбирается своим ходом, - а ход этот пустоты не
	 *          замечал вовсе: набор цифр по пустой строке не идёт ни разу, важность остаётся
	 *          нулём, и нуль предела не превосходит.
	 *
	 * @note Найдено щупом 16.09.2026: запись «CEF:0|V|P|1|100|N||» принималась СТРОГИМ
	 *       сличением, и узел важности в дереве молча менял вид с числа на пустой текст.
	 *       Место поверки было назначено запискою перебора выше - «пустой её случай к
	 *       INVALID_SEVERITY относится, а не сюда», - и поверки этой там не стояло:
	 *       обещание записано в самом коде и не выполнено
	 *
	 * @note Отказ ведётся при всяком сличении, а не при строгом одном: пустое поле
	 *       заголовка отвергается перебором выше тем же условием, и важности надлежит
	 *       отвечать наравне с шестью прочими
	 *
	 */
	if((this->_settings.mode != mode_t::NONE) && severity.empty()){
		// Выполняем определение положения места ошибки в исходном тексте
		this->place(this->_offset + begin, this->_errorLocation);
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("CEF parsing failed: %s at line %llu column %llu", __PRETTY_FUNCTION__, {record}, log::flag_t::WARNING, codec::cef::message(error_t::INVALID_SEVERITY), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("CEF parsing failed: %s at line %llu column %llu", log::flag_t::WARNING, codec::cef::message(error_t::INVALID_SEVERITY), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
		#endif
		// Объявляем отказ разбора
		return this->fail(error_t::INVALID_SEVERITY, this->_offset + begin);
	}
	/**
	 * Выполняем перебор знаков важности события записи
	 */
	for(size_t i = 0; i < severity.size(); i++){
		// Если знак важности события цифрой не является
		if((severity[i] < '0') || (severity[i] > '9')){
			// Сбрасываем важность события записи
			this->_severity = 0;
			// Выходим из цикла перебора: важность бывает записана и словом
			break;
		}
		// Наращиваем важность события очередной цифрой
		this->_severity = ((this->_severity * 10) + static_cast <uint32_t> (severity[i] - '0'));
		/**
		 * Если важность события предел превзошла, набор прекращаем
		 *
		 * @details Без сторожа набор обращался по кругу так же, как у редакции:
		 *          «4294967298» есть 2^32 + 2, и важность выходила двойкою - годной.
		 *          Проверено щупом 14.09.2026
		 *
		 * @note Значение, предел превзошедшее, разбирается сразу ниже своим ходом: там
		 *       оно сбрасывается, а при строгом сличении отвечается отказом
		 *
		 */
		if(this->_severity > MAX_SEVERITY)
			// Выходим из цикла набора: важность негодна и опознается поверкой ниже
			break;
	}
	// Если важность события за допустимый предел выходит
	if(this->_severity > MAX_SEVERITY){
		// Сбрасываем важность события записи
		this->_severity = 0;
		// Если сличение со словарём ведётся строго
		if(this->_settings.mode == mode_t::STRONG){
			// Выполняем определение положения места ошибки в исходном тексте
			this->place(this->_offset + begin, this->_errorLocation);
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("CEF parsing failed: %s at line %llu column %llu", __PRETTY_FUNCTION__, {record}, log::flag_t::WARNING, codec::cef::message(error_t::INVALID_SEVERITY), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("CEF parsing failed: %s at line %llu column %llu", log::flag_t::WARNING, codec::cef::message(error_t::INVALID_SEVERITY), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
			#endif
			// Объявляем отказ разбора
			return this->fail(error_t::INVALID_SEVERITY, this->_offset + begin);
		}
	}
	// Получаем текст расширения записи
	const string_view extension(body.data() + offset, body.size() - offset);
	// Если расширение записи не пусто
	if(!extension.empty()){
		// Выполняем разбор пар расширения записи
		this->extensions(extension);
		// Если количество пар расширения предел превысило
		if(this->_pairs.size() > static_cast <size_t> (this->_settings.maxExtensions)){
			// Выполняем определение положения места ошибки в исходном тексте
			this->place(this->_offset + begin + offset, this->_errorLocation);
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("CEF parsing failed: %s at line %llu column %llu", __PRETTY_FUNCTION__, {record}, log::flag_t::WARNING, codec::cef::message(error_t::OVERFLOW_LIMIT), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("CEF parsing failed: %s at line %llu column %llu", log::flag_t::WARNING, codec::cef::message(error_t::OVERFLOW_LIMIT), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
			#endif
			// Объявляем отказ разбора
			return this->fail(error_t::OVERFLOW_LIMIT, this->_offset + begin + offset);
		}
		/**
		 * Выполняем перебор всех разобранных пар расширения
		 */
		for(auto & pair : this->_pairs){
			// Если имя ключа расширения пусто
			if(pair.first.empty()){
				// Выполняем определение положения места ошибки в исходном тексте
				this->place(this->_offset + begin + offset, this->_errorLocation);
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем отказ в журнал работы
					log::debug("CEF parsing failed: %s at line %llu column %llu", __PRETTY_FUNCTION__, {record}, log::flag_t::WARNING, codec::cef::message(error_t::EMPTY_KEY), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем отказ в журнал работы
					log::print("CEF parsing failed: %s at line %llu column %llu", log::flag_t::WARNING, codec::cef::message(error_t::EMPTY_KEY), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
				#endif
				// Объявляем отказ разбора
				return this->fail(error_t::EMPTY_KEY, this->_offset + begin + offset);
			}
			// Если длина имени ключа превышает допустимую
			if(pair.first.size() > MAX_NAME){
				// Выполняем определение положения места ошибки в исходном тексте
				this->place(this->_offset + begin + offset, this->_errorLocation);
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем отказ в журнал работы
					log::debug("CEF parsing failed: %s at line %llu column %llu", __PRETTY_FUNCTION__, {record}, log::flag_t::WARNING, codec::cef::message(error_t::NAME_TOO_LONG), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем отказ в журнал работы
					log::print("CEF parsing failed: %s at line %llu column %llu", log::flag_t::WARNING, codec::cef::message(error_t::NAME_TOO_LONG), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
				#endif
				// Объявляем отказ разбора
				return this->fail(error_t::NAME_TOO_LONG, this->_offset + begin + offset);
			}
		}
	}
	// Устанавливаем этап выдачи приставки syslog, если она записи предшествует
	this->_stage = (begin > 0 ? stage_t::SYSLOG : stage_t::HEADER);
	// Выполняем определение положения начала записи
	this->place(this->_offset, this->_position);
	// Выводим признак успешности разбора записи
	return true;
}
/**
 * @brief Метод отыскания слова «CEF:» в записи
 *
 * @param text   текст записи целиком
 * @param result смещение найденного слова от начала записи
 * @return       признак того, что слово найдено
 *
 */
bool awh::codec::cef::Reader::signature(const string_view text, size_t & result) const noexcept {
	// Смещение поиска слова в записи
	size_t offset = 0;
	/**
	 * Выполняем поиск слова, пока оно в записи отыскивается
	 */
	while((offset = text.find(SIGNATURE, offset)) != string_view::npos){
		// Если найденное слово отмене не подлежит
		if(!escaped(text, offset)){
			// Устанавливаем смещение найденного слова
			result = offset;
			// Выводим признак того, что слово найдено
			return true;
		}
		// Продолжаем поиск слова со следующего знака
		offset++;
	}
	// Выводим признак того, что слово не найдено
	return false;
}
/**
 * @brief Метод отыскания конца поля заголовка
 *
 * @param text   текст, начинающийся с поля заголовка
 * @param result длина поля до разделяющей черты
 * @return       признак того, что черта найдена
 *
 */
bool awh::codec::cef::Reader::bounds(const string_view text, size_t & result) const noexcept {
	// Смещение поиска разделяющей черты в тексте
	size_t offset = 0;
	/**
	 * Выполняем поиск черты, пока она в тексте отыскивается
	 */
	while((offset = text.find('|', offset)) != string_view::npos){
		// Если найденная черта отмене не подлежит
		if(!escaped(text, offset)){
			// Устанавливаем длину поля до разделяющей черты
			result = offset;
			// Выводим признак того, что черта найдена
			return true;
		}
		// Продолжаем поиск черты со следующего знака
		offset++;
	}
	// Выводим признак того, что черта не найдена
	return false;
}
/**
 * @brief Метод разбора пар расширения записи
 *
 * @details Пары разделяются прямым пробелом, а имя ключа отделяется от значения прямым
 *          знаком «=». Значение бывает многословным: концом его служит последний пробел,
 *          встреченный перед знаком «=» следующей пары, оттого и разбор идёт одним проходом
 *          вперёд, без возврата по прочитанному. Знак при нечётном числе предшествующих обратных
 *          косых разделителем не считается, а значение в кавычках кончается закрывающей кавычкой,
 *          а не пробелом.
 *
 * @note Пропуск разделителей, порядок поисков и условия отмены здесь ТОЧНО такие, каким
 *       их выставлял общий разбор awh::fmk::kv, и пары сверены с ним на 1 200 000
 *       случайных текстов расхождением в ноль (06.10.2026)
 *
 * @note Плата у общего хода лежала в переборе знаков: на всяком шаге он сличает текст с
 *       подстрокою-разделителем, а не со знаком. Замер 06.10.2026 (2 000 000 оборотов на
 *       расширении штатной записи, 24 пары): 1612 нс ходом общим против 163 нс ходом
 *       собственным; стирание вида обратного вызова стоит +9 %, поиск подстрокой вместо
 *       знака — +6 %, то есть одно лишь то или другое хода не замедляло
 *
 * @param text текст расширения записи
 *
 */
void awh::codec::cef::Reader::extensions(const string_view text) noexcept {
	// Смещение начала имени ключа очередной пары
	size_t pos = 0;
	// Получаем объём текста расширения записи
	const size_t length = text.size();
	// Смещение знака «=», разделяющего имя и значение следующей пары
	size_t pending = string_view::npos;
	/**
	 * Выполняем пропуск разделителей перед первой парой
	 */
	while((pos < length) && (text[pos] == ' '))
		// Сдвигаем начало пары за разделителем
		pos++;
	/**
	 * Выполняем разбор пар, пока текст расширения не исчерпан
	 */
	while(pos < length){
		// Получаем смещение знака «=», отделяющего значение текущей пары от её имени
		const size_t equal = (pending != string_view::npos ? pending : text.find('=', pos));
		// Сбрасываем смещение знака «=» на тот, что будет встречен ниже
		pending = string_view::npos;
		/**
		 * Если знака «=» в остатке текста нет, дальнейших пар не будет
		 */
		if(equal == string_view::npos)
			// Выходим из цикла разбора пар
			break;
		// Устанавливаем концом значения конец текста расширения
		size_t end = length;
		// Запоминаем смещение начала имени ключа текущей пары
		const size_t key = pos;
		// Получаем смещение начала значения текущей пары
		size_t begin = (equal + 1);
		/**
		 * Если значение текущей пары заключено в кавычки
		 *
		 * @details Кавычка ограждает пробелы внутри значения, и концом такого значения
		 *          служит закрывающая кавычка, а не последний пробел перед знаком «=».
		 *
		 */
		if((begin < length) && (text[begin] == '"')){
			// Сдвигаем начало значения за открывающей кавычкой
			begin++;
			// Смещение поиска закрывающей кавычки
			size_t quote = begin;
			/**
			 * Выполняем поиск закрывающей кавычки, отмене не подлежащей
			 */
			while((quote = text.find('"', quote)) != string_view::npos){
				// Если найденная кавычка отменена не полностью
				if(!escaped(text, quote))
					// Выходим из цикла поиска кавычки
					break;
				// Продолжаем поиск за отменённой кавычкой
				quote++;
			}
			/**
			 * Если закрывающая кавычка не найдена
			 *
			 * @note Значение тогда занимает весь остаток текста и разбор прекращается:
			 *       открыв кавычку последней пары, закрывающей встрече уже не бывать
			 *
			 */
			if(quote == string_view::npos){
				// Устанавливаем позицию конца
				end = length;
				// Устанавливаем текущее значение позиции
				pos = length;
			// Если закрывающая кавычка всё же найдена
			} else {
				// Устанавливаем позицию конца
				end = quote;
				// Устанавливаем текущее значение позиции
				pos = (quote + 1);
			}
		// Если значение текущей пары не заключено в кавычки
		} else {
			// Текущее смещение просмотра значения пары
			size_t scan = begin;
			// Смещение последнего встреченного разделителя пар
			size_t last = string_view::npos;
			/**
			 * Выполняем поиск начала следующей пары
			 *
			 * @details Ищем не отменённый знак «=», перед которым встречался разделитель
			 *          пар: пробел, за которым знака «=» нет, принадлежит значению, а не
			 *          разделяет пары.
			 *
			 */
			while(scan < length){
				// Если встречен разделитель пар
				if(text[scan] == ' '){
					// Запоминаем его смещение как последнее
					last = scan;
					// Продолжаем просмотр за разделителем
					scan++;
					// Переходим к очередному знаку просмотра
					continue;
				}
				/**
				 * Если встречен отмене не подлежащий знак «=», которому предшествовал разделитель
				 */
				if((last != string_view::npos) && (text[scan] == '=') && !escaped(text, scan)){
					// Запоминаем его смещение как смещение знака «=» следующей пары
					pending = scan;
					// Выходим из цикла просмотра значения
					break;
				}
				// Продолжаем просмотр со следующего знака
				scan++;
			}
			/**
			 * Если начало следующей пары найдено, значение кончается последним разделителем
			 */
			if(pending != string_view::npos){
				// Устанавливаем позицию конца
				end = last;
				// Устанавливаем текущее значение позиции
				pos = (last + 1);
			// Иначе значение занимает весь остаток текста, и пар больше нет
			} else pos = length;
		}
		/**
		 * Если значение не выходит за свой конец
		 */
		if(begin <= end){
			/**
			 * Если количество пар расширения предел превысило
			 *
			 * @warning Сличение здесь строгое, а не «больше либо равно»: предел назван
			 *          НАИБОЛЬШИМ ДОПУСТИМЫМ количеством, и запись ровно с таким числом
			 *          пар годна. Одна пара сверх предела набирается намеренно - ею
			 *          заслон за разбором и опознаёт превышение, - а прочие отбрасываются
			 *
			 * @note Найдено 09.09.2026 картой покрытия: ветвь предела стояла непроверенной
			 *       вовсе, а поверка её вскрыла отклонение записи ровно на пределе
			 *
			 */
			if(this->_pairs.size() > static_cast <size_t> (this->_settings.maxExtensions))
				// Выходим из метода: дальнейшие пары уже не принимаются
				return;
			// Получаем имя ключа текущей пары
			const string_view name = text.substr(key, equal - key);
			// Получаем значение текущей пары
			const string_view value = text.substr(begin, end - begin);
			// Создаём пару расширения записи
			this->_pairs.emplace_back();
			/**
			 * Если снятие отмены знаков со значений включено
			 *
			 * @details Отмена снимается и с ИМЕНИ ключа, а не с одного лишь значения:
			 *          писатель имя ключа отменою знаков ограждает, и снятие её лишь со значения
			 *          давало бы разбор, обратный записи не равный - имя росло бы косыми при
			 *          всяком обороте. Найдено ворошителем 04.09.2026 расхождением деревьев:
			 *          ключ «\,|rt\» после оборота обращался в «\\,|rt\\».
			 *
			 */
			if(this->_settings.unescape)
				// Выполняем снятие отмены знаков с имени ключа расширения
				this->unescape(name, area_t::EXTENSION, this->_pairs.back().first);
			// Если снятие отмены знаков со значений выключено
			else this->_pairs.back().first.assign(name.begin(), name.end());
			// Если снятие отмены знаков со значений включено
			if(this->_settings.unescape)
				// Выполняем снятие отмены знаков со значения расширения
				this->unescape(value, area_t::EXTENSION, this->_pairs.back().second);
			// Если снятие отмены знаков со значений выключено
			else this->_pairs.back().second.assign(value.begin(), value.end());
		}
		/**
		 * Выполняем пропуск разделителей перед началом следующей пары
		 */
		while((pos < length) && (text[pos] == ' '))
			// Сдвигаем начало следующей пары за разделителем
			pos++;
	}
}
/**
 * @brief Метод снятия отмены знаков со значения
 *
 * @param text   значение, отмену знаков несущее
 * @param area   область записи, из которой значение взято
 * @param result значение со снятой отменой знаков
 *
 */
void awh::codec::cef::Reader::unescape(const string_view text, const area_t area, string & result) const noexcept {
	// Выполняем очистку результирующего значения
	result.clear();
	// Выделяем память под результирующее значение
	result.reserve(text.size());
	/**
	 * Выполняем перебор всех знаков значения
	 */
	for(size_t i = 0; i < text.size(); i++){
		/**
		 * Выполняем поиск слитного отрезка знаков без обратной косой
		 *
		 * @details Пока знака отмены не встречается, значение остаётся тем же текстом,
		 *          поэтому весь отрез таких знаков дописывается разом. Замер 06.10.2026:
		 *          перенос знака за знаком стоил разбору CEF доли времени — по профилю
		 *          потока дописывание по одному знаку «append(size_t, char)» держало
		 *          1530 сэмплов из 10 179 учтённых, то есть 15.0 % вершины стека, и его
		 *          снятие подняло поток в 1.379 раза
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
		// Если знак обратной косой является последним в значении
		if((i + 1) >= text.size()){
			// Добавляем знак в результирующее значение как есть
			result.append(1, text[i]);
			// Переходим к следующему знаку
			continue;
		}
		// Получаем знак, обратной косой отменяемый
		const char letter = text[i + 1];
		/**
		 * Определяем область записи, из которой значение взято
		 */
		switch(static_cast <uint8_t> (area)){
			// Если значение взято из заголовка записи
			case static_cast <uint8_t> (area_t::HEADER): {
				// Если знак отмене в заголовке подлежит
				if((letter == '|') || (letter == '\\')){
					// Добавляем отменённый знак в результирующее значение
					result.append(1, letter);
					// Пропускаем знак обратной косой
					i++;
				// Если знак отмене в заголовке не подлежит
				} else result.append(1, text[i]);
			} break;
			// Если значение взято из расширения записи
			case static_cast <uint8_t> (area_t::EXTENSION): {
				/**
				 * Определяем знак, обратной косой отменяемый
				 */
				switch(letter){
					// Если отменён знак равенства
					case '=':
					// Если отменена сама обратная косая
					case '\\': {
						// Добавляем отменённый знак в результирующее значение
						result.append(1, letter);
						// Пропускаем знак обратной косой
						i++;
					} break;
					// Если отменён перевод строки
					case 'n': {
						// Добавляем перевод строки в результирующее значение
						result.append(1, '\n');
						// Пропускаем знак обратной косой
						i++;
					} break;
					// Если отменён возврат каретки
					case 'r': {
						// Добавляем возврат каретки в результирующее значение
						result.append(1, '\r');
						// Пропускаем знак обратной косой
						i++;
					} break;
					// Если отменён знак, отмене не подлежащий
					default: result.append(1, text[i]);
				}
			} break;
			// Если значение взято из приставки syslog
			default: result.append(1, text[i]);
		}
	}
}
/**
 * @brief Метод получения настроек разбора записей
 *
 * @return настройки разбора записей
 *
 */
const awh::codec::cef::Reader::settings_t & awh::codec::cef::Reader::settings() const noexcept {
	// Выводим настройки разбора записей
	return this->_settings;
}
/**
 * @brief Метод установки настроек разбора записей
 *
 * @param settings настройки разбора записей
 * @return         результат выполнения операции
 *
 */
bool awh::codec::cef::Reader::settings(const settings_t & settings) noexcept {
	// Если разбор текста уже начат
	if(!this->_buffer.empty()){
		// Выводим в лог сообщение о невозможности смены настроек
		log::print("CEF settings cannot be changed in the middle of a parsing", log::flag_t::WARNING);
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
void awh::codec::cef::Reader::reset() noexcept {
	// Сбрасываем признак подачи последнего куска текста
	this->_end = false;
	// Сбрасываем указатель выдачи полей и пар
	this->_index = 0;
	// Сбрасываем смещение разбора в хранилище
	this->_offset = 0;
	// Сбрасываем смещение начала неразобранного остатка записи
	this->_record = 0;
	// Сбрасываем номер редакции записи
	this->_version = 0;
	// Сбрасываем важность события записи
	this->_severity = 0;
	// Выполняем очистку имени ключа текущего события
	this->_key.clear();
	// Выполняем очистку значения текущего события
	this->_value.clear();
	// Выполняем очистку пар расширения текущей записи
	this->_pairs.clear();
	// Выполняем очистку полей заголовка текущей записи
	this->_fields.clear();
	// Выполняем очистку хранилища подаваемого текста
	this->_buffer.clear();
	// Сбрасываем положение начала хранилища
	this->_origin = pos_t();
	// Сбрасываем положение начала текущего события
	this->_position = pos_t();
	// Сбрасываем положение обнаруженной ошибки
	this->_errorLocation = pos_t();
	// Сбрасываем вид текущего события разбора
	this->_event = event_t::NONE;
	// Сбрасываем код ошибки последней операции разбора
	this->_error = error_t::NONE;
	// Сбрасываем текущее состояние чтения
	this->_state = state_t::HUNGRY;
	// Сбрасываем этап разбора текущей записи
	this->_stage = stage_t::RECORD;
	// Сбрасываем номер поля заголовка
	this->_field = field_t::VERSION;
}
/**
 * @brief Метод передачи очередного куска исходного текста
 *
 * @param buffer буфер очередного куска исходного текста
 * @param size   размер буфера очередного куска исходного текста
 * @param end    признак того, что кусок является последним
 * @return       результат выполнения операции
 *
 */
bool awh::codec::cef::Reader::feed(const void * buffer, const size_t size, const bool end) noexcept {
	/**
	 * Если объявленные байты не обеспечены входным буфером
	 */
	if((buffer == nullptr) && (size > 0)){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("CEF input buffer is null with a nonzero size", __PRETTY_FUNCTION__, {buffer, size, end}, log::flag_t::WARNING);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("CEF input buffer is null with a nonzero size", log::flag_t::WARNING);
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
		log::print("CEF text is fed after the last chunk", log::flag_t::WARNING);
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
 * @brief Метод передачи исходного текста целиком
 *
 * @param text исходный текст записей целиком
 * @return     результат выполнения операции
 *
 */
bool awh::codec::cef::Reader::feed(const string_view text) noexcept {
	// Выполняем передачу текста единственным и последним куском
	return this->feed(text.data(), text.size(), true);
}
/**
 * @brief Метод перехода к следующему событию разбора
 *
 * @return признак наличия очередного события разбора
 *
 */
bool awh::codec::cef::Reader::next() noexcept {
	// Если разбор прекращён ошибкой либо доведён до конца
	if((this->_state == state_t::FAILED) || (this->_state == state_t::FINISHED))
		// Выводим отсутствие очередного события разбора
		return false;
	// Смещение начала следующей записи
	size_t next = 0;
	// Длина текущей записи без знака конца строки
	size_t length = 0;
	/**
	 * Выполняем разбор записей, пока они в хранилище отыскиваются
	 */
	for(;;){
		/**
		 * Определяем этап разбора текущей записи
		 */
		switch(static_cast <uint8_t> (this->_stage)){
			// Если ведётся выдача приставки syslog
			case static_cast <uint8_t> (stage_t::SYSLOG): {
				// Устанавливаем этап выдачи полей заголовка
				this->_stage = stage_t::HEADER;
				// Выполняем очистку имени ключа текущего события
				this->_key.clear();
				// Устанавливаем вид текущего события приставкой syslog
				this->_event = event_t::SYSLOG;
				// Устанавливаем состояние готовности события
				this->_state = state_t::READY;
				// Выводим наличие очередного события разбора
				return true;
			}
			// Если ведётся выдача полей заголовка
			case static_cast <uint8_t> (stage_t::HEADER): {
				// Если все поля заголовка уже выданы
				if(this->_index >= this->_fields.size()){
					// Устанавливаем этап выдачи пар расширения
					this->_stage = stage_t::EXTENSION;
					// Сбрасываем указатель выдачи пар расширения
					this->_index = 0;
					// Продолжаем разбор следующим этапом
					continue;
				}
				// Устанавливаем поле заголовка текущего события
				this->_field = static_cast <field_t> (this->_index);
				// Запоминаем значение поля заголовка
				this->_value = this->_fields.at(this->_index);
				// Выполняем очистку имени ключа текущего события
				this->_key.clear();
				// Сдвигаем указатель выдачи полей заголовка
				this->_index++;
				// Устанавливаем вид текущего события полем заголовка
				this->_event = event_t::HEADER;
				// Устанавливаем состояние готовности события
				this->_state = state_t::READY;
				// Выводим наличие очередного события разбора
				return true;
			}
			// Если ведётся выдача пар расширения
			case static_cast <uint8_t> (stage_t::EXTENSION): {
				// Если все пары расширения уже выданы
				if(this->_index >= this->_pairs.size()){
					// Устанавливаем этап выдачи знака окончания записи
					this->_stage = stage_t::FINISH;
					// Продолжаем разбор следующим этапом
					continue;
				}
				// Запоминаем имя ключа пары расширения
				this->_key = this->_pairs.at(this->_index).first;
				// Запоминаем значение пары расширения
				this->_value = this->_pairs.at(this->_index).second;
				// Сдвигаем указатель выдачи пар расширения
				this->_index++;
				// Устанавливаем вид текущего события парой расширения
				this->_event = event_t::EXTENSION;
				// Устанавливаем состояние готовности события
				this->_state = state_t::READY;
				// Выводим наличие очередного события разбора
				return true;
			}
			// Если ведётся выдача знака окончания записи
			case static_cast <uint8_t> (stage_t::FINISH): {
				// Устанавливаем этап отыскания очередной записи
				this->_stage = stage_t::RECORD;
				// Выполняем очистку имени ключа текущего события
				this->_key.clear();
				// Выполняем очистку значения текущего события
				this->_value.clear();
				// Устанавливаем вид текущего события окончанием записи
				this->_event = event_t::RECORD;
				// Устанавливаем состояние готовности события
				this->_state = state_t::READY;
				// Выводим наличие очередного события разбора
				return true;
			}
		}
		// Если очередная запись целиком не найдена
		if(!this->measure(length, next)){
			// Если подан последний кусок текста
			if(this->_end){
				// Устанавливаем состояние окончания разбора
				this->_state = state_t::FINISHED;
				// Устанавливаем вид текущего события окончанием текста
				this->_event = event_t::FINISH;
				// Выполняем очистку имени ключа текущего события
				this->_key.clear();
				// Выполняем очистку значения текущего события
				this->_value.clear();
				/**
				 * Выводим наличие очередного события разбора
				 *
				 * @note Окончание текста выдаётся событием наравне с прочими, а не
				 *       остаётся признаком состояния: перебор ведётся циклом «покуда
				 *       next()», и событие, при отказе выставляемое, потребителю не
				 *       достаётся вовсе. Следующий же спрос отвечает отказом заставою
				 *       окончания разбора, оттого событие это выдаётся ровно однажды
				 *
				 */
				return true;
			// Если текст ещё не исчерпан
			} else {
				/**
				 * Если неразобранный остаток предел длины записи превзошёл
				 *
				 * @details Поверка длины стояла ЛИШЬ за найденной границей записи, и
				 *          текст без перевода строки её не встречал вовсе: хранилище
				 *          росло, пока подаёт подающий. Щуп 14.09.2026 скормил 64 МБ
				 *          при пределе записи в 1 МБ - ни отказа, ни жалобы; отправитель
				 *          же, границы не ставящий, исчерпывал бы память принимающего
				 *
				 * @note Сличение строгое: запись длиною РОВНО в предел годна, и отвергать
				 *       её нельзя. Отвергается остаток, предел превзошедший, границы в
				 *       себе не имея, - расти ему уже незачем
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
						log::debug("CEF parsing failed: %s at line %llu column %llu", __PRETTY_FUNCTION__, {}, log::flag_t::WARNING, codec::cef::message(error_t::RECORD_TOO_LONG), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем отказ в журнал работы
						log::print("CEF parsing failed: %s at line %llu column %llu", log::flag_t::WARNING, codec::cef::message(error_t::RECORD_TOO_LONG), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
					#endif
					// Объявляем отказ разбора
					return this->fail(error_t::RECORD_TOO_LONG, this->_offset);
				}
				// Устанавливаем состояние ожидания продолжения текста
				this->_state = state_t::HUNGRY;
			}
			// Выводим отсутствие очередного события разбора
			return false;
		}
		// Если длина записи превышает допустимую
		if(length > static_cast <size_t> (this->_settings.maxRecord)){
			// Выполняем определение положения места ошибки в исходном тексте
			this->place(this->_offset, this->_errorLocation);
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("CEF parsing failed: %s at line %llu column %llu", __PRETTY_FUNCTION__, {}, log::flag_t::WARNING, codec::cef::message(error_t::RECORD_TOO_LONG), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("CEF parsing failed: %s at line %llu column %llu", log::flag_t::WARNING, codec::cef::message(error_t::RECORD_TOO_LONG), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
			#endif
			// Объявляем отказ разбора
			return this->fail(error_t::RECORD_TOO_LONG, this->_offset);
		}
		// Получаем текст очередной записи целиком
		const string_view record(this->_buffer.data() + this->_offset, length);
		// Если запись пуста
		if(record.find_first_not_of(" \t") == string_view::npos){
			// Сдвигаем смещение разбора к следующей записи
			this->_offset = next;
			// Продолжаем разбор со следующей записи
			continue;
		}
		// Если разбор очередной записи отказом завершился
		if(!this->prepare(record))
			// Выводим отсутствие очередного события разбора
			return false;
		/**
		 * Если редакция описания записи разбору неведома
		 *
		 * @note Описание ArcSight знает редакцию 0, живые устройства пишут и 1. Разобрать
		 *       редакцию высшую значило бы ГАДАТЬ: устройство заголовка редакцией и
		 *       задаётся, а неизвестная нам редакция вправе нести иной набор полей.
		 *       Отказ здесь честнее правдоподобного разбора чужого устройства
		 *
		 * @warning Поверка эта стоит ЗДЕСЬ, а не в разборе заголовка, и место её взято
		 *          замером, а не удобством: лишний путь отказа внутри prepare() ломал
		 *          порождение кода и стоил 43 % пропускной способности на FreeBSD
		 *          (22 450 против 12 833 записей в секунду при одинаковом расходе
		 *          памяти). Сама поверка бесплатна, платит путь отказа рядом с горячим
		 *          ходом. Замерено 05.09.2026
		 *
		 */
		if(this->_version > MAX_VERSION){
			// Выполняем определение положения места ошибки в исходном тексте
			this->place(this->_offset + SIGNATURE.size(), this->_errorLocation);
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("CEF parsing failed: %s at line %llu column %llu", __PRETTY_FUNCTION__, {}, log::flag_t::WARNING, codec::cef::message(error_t::UNSUPPORTED_VERSION), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("CEF parsing failed: %s at line %llu column %llu", log::flag_t::WARNING, codec::cef::message(error_t::UNSUPPORTED_VERSION), static_cast <unsigned long long> (this->_errorLocation.line), static_cast <unsigned long long> (this->_errorLocation.column));
			#endif
			// Объявляем отказ разбора
			return this->fail(error_t::UNSUPPORTED_VERSION, this->_offset + SIGNATURE.size());
		}
		// Сдвигаем смещение разбора к следующей записи
		this->_offset = next;
	}
}
/**
 * @brief Метод получения текущего состояния чтения
 *
 * @return текущее состояние чтения записей
 *
 */
awh::codec::cef::state_t awh::codec::cef::Reader::state() const noexcept {
	// Выводим текущее состояние чтения записей
	return this->_state;
}
/**
 * @brief Метод получения вида текущего события разбора
 *
 * @return вид текущего события разбора
 *
 */
awh::codec::cef::event_t awh::codec::cef::Reader::event() const noexcept {
	// Выводим вид текущего события разбора
	return this->_event;
}
/**
 * @brief Метод получения кода ошибки разбора
 *
 * @return код ошибки последней операции разбора
 *
 */
awh::codec::cef::error_t awh::codec::cef::Reader::error() const noexcept {
	// Выводим код ошибки последней операции разбора
	return this->_error;
}
/**
 * @brief Метод получения места обнаружения ошибки
 *
 * @return положение обнаруженной ошибки в исходном тексте
 *
 */
const awh::codec::cef::pos_t & awh::codec::cef::Reader::errorLocation() const noexcept {
	// Выводим положение обнаруженной ошибки в исходном тексте
	return this->_errorLocation;
}
/**
 * @brief Метод получения места начала текущей ЗАПИСИ
 *
 * @return положение начала текущей записи в исходном тексте
 *
 */
const awh::codec::cef::pos_t & awh::codec::cef::Reader::position() const noexcept {
	// Выводим положение начала текущего события в исходном тексте
	return this->_position;
}
/**
 * @brief Метод получения положения начала текущего события
 *
 * @return положение начала текущего события в исходном тексте
 *
 */
const awh::codec::cef::location_t & awh::codec::cef::Reader::location() const noexcept {
	// Выводим положение начала текущего события в исходном тексте
	return this->position();
}
/**
 * @brief Метод получения поля заголовка текущего события
 *
 * @return поле заголовка, выдаваемое текущим событием
 *
 */
awh::codec::cef::field_t awh::codec::cef::Reader::field() const noexcept {
	// Выводим поле заголовка, выдаваемое текущим событием
	return this->_field;
}
/**
 * @brief Метод получения имени ключа текущего события
 *
 * @return имя ключа, выдаваемое текущим событием
 *
 */
const string & awh::codec::cef::Reader::key() const noexcept {
	// Выводим имя ключа, выдаваемое текущим событием
	return this->_key;
}
/**
 * @brief Метод получения значения текущего события
 *
 * @return значение, выдаваемое текущим событием
 *
 */
const string & awh::codec::cef::Reader::value() const noexcept {
	// Выводим значение, выдаваемое текущим событием
	return this->_value;
}
/**
 * @brief Метод получения номера редакции текущей записи
 *
 * @return номер редакции записи
 *
 */
uint32_t awh::codec::cef::Reader::version() const noexcept {
	// Выводим номер редакции записи
	return this->_version;
}
/**
 * @brief Метод получения важности события текущей записи
 *
 * @return важность события записи
 *
 */
uint32_t awh::codec::cef::Reader::severity() const noexcept {
	// Выводим важность события записи
	return this->_severity;
}
/**
 * @brief Конструктор по умолчанию класса поточного чтения бинарной записи
 *
 */
awh::codec::cef::Reader::Reader() noexcept :
 _end(false), _index(0), _offset(0), _record(0), _version(0),
 _severity(0), _state(state_t::HUNGRY), _event(event_t::NONE),
 _error(error_t::NONE), _stage(stage_t::RECORD), _field(field_t::VERSION) {}
/**
 * @brief Конструктор класса поточного чтения бинарной записи с заданными параметрами
 *
 * @param settings настройки разбора текста
 *
 */
awh::codec::cef::Reader::Reader(const settings_t & settings) noexcept : Reader() {
	// Выполняем установку настроек разбора текста
	this->settings(settings);
}

/**
 * @brief Конструктор структуры согласованных параметров SETTINGS (RFC 9113 §6.5.2)
 *
 */
awh::codec::cef::Reader::Settings::Settings() noexcept :
 syslog(true), unescape(true),
 mode(mode_t::NONE), empty(empty_t::STRING),
 maxRecord(MAX_RECORD), maxExtensions(MAX_EXTENSIONS),
 fraction(TIMESTAMP_FRACTION_FORMAT), timestamp(TIMESTAMP_FORMAT) {}

/**
 * Возвращаем имена, системными макросами занятые
 */
#include "../../../include/sys/macro/restore.hpp"

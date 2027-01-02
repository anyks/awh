/**
 * @file writer.cpp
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
 * @brief Файл реализации сборки записи бинарного контейнера ABC
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартные заголовочные файлы
 *
 * @note Предел ширины вида берётся ЗДЕСЬ, в теле, а не в объявлениях писаря, оттого и
 *       заголовок его нужен прямо: договор заголовка `numeric_limits` не поминает, и
 *       ждать его оттуда неоткуда. На libc++ он приходил попутно через иные заголовки,
 *       и на рабочей машине дефекта видно не было вовсе - сборка падала лишь там, где
 *       стоит libstdc++: Debian (g++ 12.2), Alpine (g++ 15.2) и DragonFly. Опознано
 *       раскладкой стендов кодеков по восьми машинам 13.09.2026
 *
 */
#include <limits>
#include <cstring>

/**
 * Подключаем заголовочный файл проекта
 */
#include "../../../include/sys/log.hpp"

/**
 * Подключаем заголовочный файл модуля
 */
#include "../../../include/codec/abc/writer.hpp"

/**
 * Используем стандартное пространство имён
 */
using namespace std;

/**
 * @brief Пространство имён работ, доступных лишь этому файлу
 *
 */
namespace {
	/**
	 * @brief Порог числа имён поля, за каким заводится указатель имён
	 *
	 * @note Величина взята у разбора (`Reader`) знак в знак: поверка повторов там и
	 *       здесь решает один и тот же вопрос, и порог у них обязан совпадать
	 *
	 */
	constexpr size_t HASHING_NAMES = 32;

	/**
	 * @brief Функция выработки свёртки записи имени поля отображения
	 *
	 * @details Свёртка эта СВОЯ, а не взятая у модуля шифрования, и наружу не выходит ни
	 *          единым октетом. Взята FNV-1a: сличение имён ею не решается, а лишь
	 *          ускоряется, и ложное совпадение стоит одного лишнего сличения октетов, а
	 *          не ложного отказа.
	 *
	 * @note Тело её повторяет тело такой же работы у разбора знак в знак. Расходиться им
	 *       нельзя лишь в одном - в скорости; итог же у них никуда не выходит и ни с чем
	 *       не сличается, оттого и согласовывать их незачем
	 *
	 * @param buffer буфер записи имени поля
	 * @param size   размер записи имени поля в октетах
	 * @return       выработанная свёртка записи имени поля
	 *
	 */
	static constexpr uint64_t digest(const uint8_t * buffer, const size_t size) noexcept {
		// Собираемая свёртка записи имени поля
		uint64_t result = 0xCBF29CE484222325ull;
		/**
		 * Выполняем перебор всех октетов записи имени поля
		 */
		for(size_t i = 0; i < size; i++){
			// Выполняем внесение очередного октета в свёртку
			result ^= static_cast <uint64_t> (buffer[i]);
			// Выполняем перемешивание свёртки множителем
			result *= 0x100000001B3ull;
		}
		// Выводим выработанную свёртку записи имени поля
		return result;
	}
	/**
	 * @brief Функция распознавания входа внутри собранной записи
	 *
	 * @param buffer буфер поданного содержимого
	 * @param size   размер поданного содержимого
	 * @param record собранная запись
	 * @return       признак входа содержимого в собранную запись
	 *
	 */
	static bool overlaps(const void * buffer, const size_t size, const vector <uint8_t> & record) noexcept {
		// Если сравнивать адреса не требуется
		if((buffer == nullptr) || (size == 0) || record.empty())
			// Выводим отсутствие совпадения
			return false;
		// Выполняем получение адреса поданного содержимого
		const uintptr_t address = reinterpret_cast <uintptr_t> (buffer);
		// Выполняем получение адреса начала собранной записи
		const uintptr_t begin = reinterpret_cast <uintptr_t> (record.data());
		// Выводим признак входа адреса содержимого в собранную запись
		return ((address >= begin) && (address < (begin + record.size())));
	}
};

/**
 * @brief Конструктор настроек сборки записи
 *
 */
awh::codec::abc::Writer::Settings::Settings() noexcept :
 canonical(false), validate(true), duplicates(true),
 reference(0), maxDepth(0), spanned(0) {}

/**
 * @brief Метод объявления отказа сборки
 *
 * @param error код отказа сборки
 * @return      признак успешности сборки, всегда ложь
 *
 */
bool awh::codec::abc::Writer::fail(const error_t error) noexcept {
	// Выполняем установку кода отказа сборки
	this->_error = error;
	// Выполняем установку признака отказа сборки
	this->_failed = true;
	// Сообщаем, что сборка отвечена отказом
	return false;
}
/**
 * @brief Метод проверки места, куда укладывается значение
 *
 * @param container признак того, что укладывается вместимое
 * @return          признак успешности сборки
 *
 */
bool awh::codec::abc::Writer::prepare(const bool container) noexcept {
	/**
	 * Если сборка уже отвечена отказом
	 *
	 * @note Заслон `!prepare(false)` стоит у КАЖДОЙ работы укладки порознь - одиннадцать
	 *       мест по счёту щупа нужности 08.09.2026, - и все одиннадцать МОЛЧАЛИ. Причина
	 *       видна из набора: отказ у нас наводили, но следом за ним сборщика бросали, а
	 *       не пользовались им далее. Меж тем запись, собранная поверх отказа, вышла бы
	 *       наполовину годной - начало правильно, хвост лёг мимо объявленного, - и
	 *       негодность эта не читалась бы ничем до самого разбора. Закреплено
	 *       `CodecAbcWriter.TheFailedBuildingAcceptsNothingFurther`, перебирающей работы
	 *       ВСЕ до единой: заслоны эти друг друга не стерегут
	 *
	 */
	if(this->_failed)
		// Сообщаем, что сборка отвечена отказом
		return false;
	// Если стек вместимых пуст
	if(this->_stack.empty())
		// Сообщаем, что место укладки годно
		return true;
	// Выполняем получение верхнего звена стека вместимых
	const frame_t & frame = this->_stack.back();
	/**
	 * Если значение собирается кусками, всякое иное значение внутри него негодно:
	 * куски ложатся своим путём и сюда не приходят
	 */
	if(frame.segment != type_t::UNDEFINED){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("ABC: %s", __PRETTY_FUNCTION__, {container}, log::flag_t::WARNING, codec::abc::message(error_t::INVALID_SEGMENT));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::INVALID_SEGMENT));
		#endif
		// Объявляем отказ
		return this->fail(error_t::INVALID_SEGMENT);
	}
	// Если ожидается имя поля отображения
	if(frame.mapping && frame.expectKey){
		// Если именем поля стоит вместимое
		if(container){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("ABC: %s", __PRETTY_FUNCTION__, {container}, log::flag_t::WARNING, codec::abc::message(error_t::INVALID_KEY));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::INVALID_KEY));
			#endif
			// Объявляем отказ
			return this->fail(error_t::INVALID_KEY);
		}
	}
	// Если значений вместимого уложено больше объявленного
	if(!frame.indefinite && (frame.remain == 0)){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("ABC: %s", __PRETTY_FUNCTION__, {container}, log::flag_t::WARNING, codec::abc::message(error_t::CONTAINER_OVERFLOW));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::CONTAINER_OVERFLOW));
		#endif
		// Объявляем отказ
		return this->fail(error_t::CONTAINER_OVERFLOW);
	}
	// Сообщаем, что место укладки годно
	return true;
}
/**
 * @brief Метод перестроения указателя имён полей вместимого
 *
 * @param depth  глубина звена, чей указатель перестраивается
 * @param frame  звено стека вместимых
 * @param needed число имён, какое указателю надлежит вместить
 *
 */
void awh::codec::abc::Writer::rehash(const size_t depth, frame_t & frame, const size_t needed) noexcept {
	// Если запаса указателей на глубину звена ещё не хватает, расширяем его
	if(this->_tables.size() <= depth)
		// Выполняем расширение запаса указателей до глубины звена
		this->_tables.resize(depth + 1);
	// Выполняем получение указателя имён полей, отвечающего глубине звена
	vector <uint32_t> & table = this->_tables.at(depth);
	// Заводимая вместимость указателя имён полей вместимого
	size_t capacity = 64;
	/**
	 * Выполняем подбор вместимости указателя, вдвое превышающей число имён
	 *
	 * @details Загрузка держится ниже половины намеренно: открытая засылка вырождается
	 * в тот же обход по мере заполнения, и запас этот есть плата за постоянство поиска
	 *
	 */
	while(capacity < (needed * 2))
		// Выполняем удвоение вместимости указателя имён полей
		capacity <<= 1;
	/**
	 * Выполняем заведение указателя имён полей вместимого заново
	 *
	 * @details Обнуление идёт по всей вместимости, а не по прежней величине: гнёзда
	 *          сверх неё могли остаться занятыми от прежнего вместимого той же глубины.
	 *
	 */
	table.assign(capacity, 0);
	// Выполняем запоминание величины заведённого указателя имён полей
	frame.hashed = capacity;
	// Выполняем получение маски места гнезда указателя
	const size_t mask = (capacity - 1);
	/**
	 * Выполняем перебор всех имён полей, принадлежащих вместимому
	 */
	for(size_t i = frame.base; i < this->_keys.size(); i++){
		// Выполняем получение места гнезда указателя младшими разрядами свёртки
		size_t slot = (static_cast <size_t> (this->_keys.at(i).digest) & mask);
		/**
		 * Выполняем поиск свободного гнезда указателя имён полей
		 */
		while(table.at(slot) != 0)
			// Выполняем переход к следующему гнезду указателя
			slot = ((slot + 1) & mask);
		// Выполняем занятие гнезда указателя местом имени поля в перечне
		table.at(slot) = static_cast <uint32_t> (i + 1);
	}
}
/**
 * @brief Метод поверки имени поля отображения на повтор
 *
 * @param frame  звено стека вместимых, чьё имя поля поверяется
 * @param offset смещение записи имени поля от начала собираемой записи
 * @param length длина записи имени поля отображения
 * @param digest свёртка записи имени поля отображения
 * @return       признак того, что имя поля в этом вместимом уже было
 *
 */
bool awh::codec::abc::Writer::duplicated(frame_t & frame, const size_t offset, const size_t length, const uint64_t digest) noexcept {
	// Выполняем получение числа имён полей, уложенных вместимым
	const size_t count = (this->_keys.size() - frame.base);
	/**
	 * Если указателя имён полей вместимое ещё не завело
	 */
	if(frame.hashed == 0){
		/**
		 * Если порога числа имён вместимое ещё не достигло, сличаем обходом перечня
		 *
		 * @details Обход растёт квадратом числа имён, но множитель его - одно сличение
		 *          свёрток, - и на десятке имён он дешевле самого заведения указателя.
		 *
		 */
		if(count < HASHING_NAMES){
			/**
			 * Выполняем перебор отрезков записей прежних имён полей вместимого
			 */
			for(size_t i = frame.base; i < this->_keys.size(); i++){
				// Выполняем получение отрезка записи прежнего имени поля
				const naming_t & key = this->_keys.at(i);
				// Если свёртки либо длины записей имён не совпадают, имена различны заведомо
				if((key.digest != digest) || (static_cast <size_t> (key.length) != length))
					// Переходим к следующему отрезку записи имени поля
					continue;
				// Если записи имён совпали октет в октет
				if((length == 0) || (::memcmp(this->_record.data() + static_cast <size_t> (key.offset), this->_record.data() + offset, length) == 0))
					// Сообщаем, что имя поля в этом вместимом уже было
					return true;
			}
			// Сообщаем, что имя поля в этом вместимом ещё не встречалось
			return false;
		}
		/**
		 * Если мест перечня указателю уже не выразить, сличаем обходом перечня
		 *
		 * @details Гнездо держит место имени числом в четыре октета, и перечень шире
		 *          того указателю неподвластен.
		 *
		 */
		if(this->_keys.size() >= static_cast <size_t> (numeric_limits <uint32_t>::max())){
			/**
			 * Выполняем перебор отрезков записей прежних имён полей вместимого
			 */
			for(size_t i = frame.base; i < this->_keys.size(); i++){
				// Выполняем получение отрезка записи прежнего имени поля
				const naming_t & key = this->_keys.at(i);
				// Если свёртки либо длины записей имён не совпадают, имена различны заведомо
				if((key.digest != digest) || (static_cast <size_t> (key.length) != length))
					// Переходим к следующему отрезку записи имени поля
					continue;
				// Если записи имён совпали октет в октет
				if((length == 0) || (::memcmp(this->_record.data() + static_cast <size_t> (key.offset), this->_record.data() + offset, length) == 0))
					// Сообщаем, что имя поля в этом вместимом уже было
					return true;
			}
			// Сообщаем, что имя поля в этом вместимом ещё не встречалось
			return false;
		}
		// Выполняем заведение указателя имён полей вместимого
		this->rehash(this->_stack.size() - 1, frame, count + 1);
	/**
	 * Если загрузка указателя перевалила за половину, перестраиваем его вдвое шире
	 */
	} else if(((count + 1) * 2) > frame.hashed)
		// Выполняем перестроение указателя имён полей вместимого
		this->rehash(this->_stack.size() - 1, frame, count + 1);
	// Выполняем получение указателя имён полей, отвечающего глубине звена
	vector <uint32_t> & table = this->_tables.at(this->_stack.size() - 1);
	// Выполняем получение маски места гнезда указателя
	const size_t mask = (frame.hashed - 1);
	// Выполняем получение места гнезда указателя младшими разрядами свёртки
	size_t slot = (static_cast <size_t> (digest) & mask);
	/**
	 * Выполняем обход занятых гнёзд указателя имён полей вместимого
	 */
	while(table.at(slot) != 0){
		// Выполняем получение отрезка записи прежнего имени поля
		const naming_t & key = this->_keys.at(static_cast <size_t> (table.at(slot)) - 1);
		/**
		 * Если свёртки и длины записей имён совпали, сличаем их октет в октет
		 */
		if((key.digest == digest) && (static_cast <size_t> (key.length) == length) &&
		   ((length == 0) || (::memcmp(this->_record.data() + static_cast <size_t> (key.offset),
		    this->_record.data() + offset, length) == 0)))
			// Сообщаем, что имя поля в этом вместимом уже было
			return true;
		// Выполняем переход к следующему гнезду указателя
		slot = ((slot + 1) & mask);
	}
	/**
	 * Выполняем занятие свободного гнезда местом имени поля, укладываемого зовущим
	 *
	 * @details Место берётся концом перечня: зовущий укладывает туда запись имени сразу
	 *          по возврату отсюда.
	 *
	 */
	table.at(slot) = static_cast <uint32_t> (this->_keys.size() + 1);
	// Сообщаем, что имя поля в этом вместимом ещё не встречалось
	return false;
}
/**
 * @brief Метод учёта уложенного значения
 *
 * @param start смещение начала записи уложенного значения
 * @return      признак успешности сборки
 *
 */
bool awh::codec::abc::Writer::account(const size_t start) noexcept {
	// Если стек вместимых пуст, уложен целый документ
	if(this->_stack.empty()){
		// Выполняем учёт собранного документа
		this->_documents++;
		// Сообщаем, что сборка успешна
		return true;
	}
	// Выполняем получение верхнего звена стека вместимых
	frame_t & frame = this->_stack.back();
	// Если уложенное значение является именем поля отображения
	if(frame.mapping && frame.expectKey){
		// Выполняем получение длины записи уложенного имени поля
		const size_t length = (this->_record.size() - start);
		/**
		 * Если имя поля в этом вместимом уже было и строгий вид записи требует порядка имён
		 *
		 * @note Вне строгого вида это сличение с предыдущим именем ничего не решает:
		 *       повтор вне порядка отыскивается ниже сверкою со ВСЕМИ прежними именами
		 *       (ветвь `duplicates && !canonical`), а отказ по неупорядоченности возможен
		 *       лишь при строгом виде. Прежний вид звал сличение октетов и тогда, когда
		 *       ни один из двух отказов объявлен быть не мог
		 *
		 */
		if(frame.marked && this->_settings.canonical){
			// Выполняем получение длины записи имени поля, уложенного прежде
			const size_t previous = static_cast <size_t> (frame.key.length);
			// Выполняем получение длины сличаемой части записей имён
			const size_t shared = ((previous < length) ? previous : length);
			// Выполняем сличение записей имён по общей их части
			int32_t compare = ((shared > 0) ? ::memcmp(this->_record.data() + frame.key.offset, this->_record.data() + start, shared) : 0);
			/**
			 * Если общая часть записей имён совпала, сличаем их по длине.
			 *
			 * Доводка эта есть сторож, а не случай: всякая запись самоограничена, ибо длина
			 * её стоит в самой метке, - оттого запись одного имени началом другого оказаться
			 * не может, и общая часть у разных имён расходится всегда. Оставлена она затем,
			 * что сличение обязано задавать полный порядок само по себе, не опираясь на
			 * устройство записи
			 */
			if(compare == 0)
				// Выполняем сличение записей имён по их длине
				compare = ((previous < length) ? -1 : ((previous > length) ? 1 : 0));
			// Если имена полей отображения совпали
			if((compare == 0) && this->_settings.duplicates){
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем отказ в журнал работы
					log::debug("ABC: %s", __PRETTY_FUNCTION__, {start}, log::flag_t::WARNING, codec::abc::message(error_t::DUPLICATE_KEY));
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем отказ в журнал работы
					log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::DUPLICATE_KEY));
				#endif
				// Объявляем отказ
				return this->fail(error_t::DUPLICATE_KEY);
			}
			// Если имена полей идут не по возрастанию при строгом виде записи
			if((compare >= 0) && this->_settings.canonical){
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем отказ в журнал работы
					log::debug("ABC: %s", __PRETTY_FUNCTION__, {start}, log::flag_t::WARNING, codec::abc::message(error_t::UNORDERED_KEY));
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем отказ в журнал работы
					log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::UNORDERED_KEY));
				#endif
				// Объявляем отказ
				return this->fail(error_t::UNORDERED_KEY);
			}
		}
		/**
		 * Если запись выросла шире отрезка, каким запоминается имя поля
		 *
		 * @details Отрезок имени несёт смещение и длину ТРИДЦАТЬЮ ДВУМЯ разрядами, а запись
		 *          растёт без предела. Сличение имени НЫНЕШНЕГО шло неусечённым смещением и
		 *          оттого было верно, а вот ЗАПОМИНАЛОСЬ имя усечённым - и всякое следующее
		 *          сличалось с завёрнутым местом.
		 *
		 * @note Замерено щупом 30.08.2026, а не выведено рассуждением: отображение, где имя
		 *       «имя» уложено на месте 4.25 ГиБ, принимало ТО ЖЕ имя вторично - «повтор имени
		 *       за пределом 4 ГиБ ПРИНЯТ, код: no error». Сборщик тем самым нарушал
		 *       СОБСТВЕННОЕ умолчание, выдавая запись, какую свой же разбор отвергает
		 *
		 * @note Мерою взята `length()`, а не размер буфера: содержимое, уложенное ссылкой,
		 *       вклеивается позже и сдвигает отрезки имён, стоящих ЗА врезкой. Врезки,
		 *       стоящие перед именем, к мигу его укладки уже учтены длиною, а стоящие после
		 *       имени его не двигают вовсе - оттого мера эта точна, а не с запасом
		 *
		 * @note Сторож равняется на три таких же, стоящих в кодеке: обёртка записи кадром,
		 *       хранилище дерева документа и отрезок события у разбора. Здесь четвёртый
		 *       случай одного вида
		 *
		 * @note Место это НЕДОСТИЖИМО проверкою: оно требует настоящих четырёх гигабайт
		 *       уложенных октетов, тогда как заслоны той же величины у разбора достижимы
		 *       вполне - там сличается ОБЪЯВЛЕННАЯ длина, а не отведённая, и закреплены
		 *       они проверкою WideNumbersAndExtensionsNameTheirCauses. Установлено щупом
		 *       по местам отказа 04.09.2026
		 *
		 */
		if(this->length() > static_cast <size_t> (numeric_limits <uint32_t>::max())){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("ABC: %s", __PRETTY_FUNCTION__, {start}, log::flag_t::WARNING, codec::abc::message(error_t::INVALID_LENGTH));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::INVALID_LENGTH));
			#endif
			// Объявляем отказ
			return this->fail(error_t::INVALID_LENGTH);
		}
		/**
		 * Если повторы отвергаются вне строгого вида, сличаем имя со ВСЕМИ прежними
		 *
		 * @note У строгого вида перечень не нужен: имена там идут по возрастанию, и сличения
		 *       с предыдущим довольно - повтор встал бы рядом. Вне его повтор бывает через
		 *       любое число полей, и предыдущего мало
		 *
		 */
		if(this->_settings.duplicates && !this->_settings.canonical){
			/**
			 * Выполняем выработку свёртки записи имени поля отображения
			 *
			 * @details Сличение идёт со ВСЕМИ прежними именами вместимого, то есть
			 *          квадратом их количества, и полное сличение октетов на всякой паре обходится
			 *          дорого. Свёртка обращает перебор в числовое сличение, а указатель имён -
			 *          в постоянный поиск.
			 *
			 * @note Устройство взято у разбора (`Reader::duplicated`) знак в знак, и
			 *       заведено оно по ЗАМЕРУ, а не по подобию. Замер 03.09.2026, сборка
			 *       отображения на 16 000 имён: поверка повторов стоила 590 мс против 5.3 мс при
			 *       снятой поверке - 112 крат, - и росла КВАДРАТОМ (1000 имён 3.1 мс, 2000 - 10.3,
			 *       4000 - 43.2, 8000 - 187.5). Разбор той же записи, у какого указатель уже был,
			 *       шёл линейно и укладывался в 13.6 мс, то есть сборка была вчетверо с лишним
			 *       медленнее разбора на тех же данных
			 *
			 * @note Свёртка отказа НЕ решает: совпадение её ведёт к полному сличению
			 *       октетов, и повтор объявляется лишь им
			 *
			 */
			const uint64_t digest = ::digest(this->_record.data() + start, length);
			// Если имя поля отображения в этом вместимом уже было
			if(this->duplicated(frame, start, length, digest)){
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем отказ в журнал работы
					log::debug("ABC: %s", __PRETTY_FUNCTION__, {start}, log::flag_t::WARNING, codec::abc::message(error_t::DUPLICATE_KEY));
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем отказ в журнал работы
					log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::DUPLICATE_KEY));
				#endif
				// Объявляем отказ
				return this->fail(error_t::DUPLICATE_KEY);
			}
			// Выполняем запоминание отрезка записи уложенного имени поля
			this->_keys.emplace_back(static_cast <uint32_t> (start), static_cast <uint32_t> (length), digest);
		}
		// Выполняем запоминание отрезка записи уложенного имени поля
		frame.key = span_t(static_cast <uint32_t> (start), static_cast <uint32_t> (length));
		// Выполняем установку признака того, что имя поля уже было
		frame.marked = true;
		// Выполняем снятие признака ожидания имени поля
		frame.expectKey = false;
		// Сообщаем, что сборка успешна: пара ещё не завершена
		return true;
	}
	// Если вместимое является отображением, следующим ожидается имя поля
	if(frame.mapping)
		// Выполняем установку признака ожидания имени поля
		frame.expectKey = true;
	// Если длина вместимого объявлена
	if(!frame.indefinite)
		// Выполняем учёт значения вместимого
		frame.remain--;
	// Сообщаем, что сборка успешна
	return true;
}
/**
 * @brief Метод укладки начала вместимого
 *
 * @param mapping    признак того, что вместимое является отображением
 * @param count      количество значений вместимого
 * @param indefinite признак неопределённой длины вместимого
 * @return           признак успешности сборки
 *
 */
bool awh::codec::abc::Writer::open(const bool mapping, const uint64_t count, const bool indefinite) noexcept {
	// Если место укладки значения негодно
	if(!this->prepare(true))
		// Сообщаем, что сборка отвечена отказом
		return false;
	// Если неопределённая длина уложена при строгом виде записи
	if(indefinite && this->_settings.canonical){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("ABC: %s", __PRETTY_FUNCTION__, {mapping, count, indefinite}, log::flag_t::WARNING, codec::abc::message(error_t::INDEFINITE_REFUSED));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::INDEFINITE_REFUSED));
		#endif
		// Объявляем отказ
		return this->fail(error_t::INDEFINITE_REFUSED);
	}
	// Выполняем получение предела глубины вложенности
	const uint32_t limit = ((this->_settings.maxDepth > 0) ? ((this->_settings.maxDepth < MAX_DEPTH) ? this->_settings.maxDepth : MAX_DEPTH) : MAX_DEPTH);
	// Если глубина вложенности превышает допустимую
	if(static_cast <uint32_t> (this->_stack.size() + 1) > limit){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("ABC: %s", __PRETTY_FUNCTION__, {mapping, count, indefinite}, log::flag_t::WARNING, codec::abc::message(error_t::DEPTH_EXCEEDED));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::DEPTH_EXCEEDED));
		#endif
		// Объявляем отказ
		return this->fail(error_t::DEPTH_EXCEEDED);
	}
	// Выполняем получение крупного вида укладываемого вместимого
	const group_t group = (mapping ? group_t::MAP : group_t::ARRAY);
	// Смещение отведённого места записи размаха вместимого
	size_t spanned = 0;
	/**
	 * Если размах вместимого объявляется настройкою
	 *
	 * @note Место под размах отводится ЗДЕСЬ и заполняется при закрытии: размах в
	 *       октетах при открытии ещё не известен, а сдвигать уложенное следом нельзя
	 *
	 */
	if(!indefinite && (this->_settings.spanned > 0) && (count >= this->_settings.spanned)){
		// Выполняем укладку метки вместимого с объявленным размахом
		abc::mark(this->_record, group_t::EXTEND, static_cast <uint8_t> (extend_t::SPANNED));
		// Запоминаем смещение отведённого места записи размаха
		spanned = this->_record.size();
		// Выполняем отведение места под запись размаха вместимого
		this->_record.resize(this->_record.size() + SPAN_LENGTH, 0);
	}
	// Если длина вместимого неопределённая
	if(indefinite)
		// Выполняем укладку метки неопределённой длины
		abc::mark(this->_record, group, static_cast <uint8_t> (single_t::BREAK));
	// Выполняем укладку метки вместе с объявленной длиной
	else abc::put(this->_record, group, count);
	// Заводимое звено стека вместимых
	frame_t frame;
	// Выполняем установку смещения отведённого места записи размаха
	frame.spanned = spanned;
	// Выполняем установку начала части перечня отрезков имён полей вместимого
	frame.base = this->_keys.size();
	// Выполняем установку признака отображения
	frame.mapping = mapping;
	// Выполняем установку признака неопределённой длины
	frame.indefinite = indefinite;
	// Выполняем установку признака ожидания имени поля
	frame.expectKey = mapping;
	// Выполняем установку количества значений вместимого
	frame.remain = (indefinite ? 0 : count);
	// Выполняем добавление звена в стек вместимых
	this->_stack.push_back(frame);
	// Сообщаем, что сборка успешна
	return true;
}
/**
 * @brief Метод укладки конца вместимого
 *
 * @param mapping признак того, что вместимое является отображением
 * @return        признак успешности сборки
 *
 */
bool awh::codec::abc::Writer::close(const bool mapping) noexcept {
	// Если сборка уже отвечена отказом
	if(this->_failed)
		// Сообщаем, что сборка отвечена отказом
		return false;
	// Если закрывать нечего
	if(this->_stack.empty()){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("ABC: %s", __PRETTY_FUNCTION__, {mapping}, log::flag_t::WARNING, codec::abc::message(error_t::UNBALANCED_CONTAINER));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::UNBALANCED_CONTAINER));
		#endif
		// Объявляем отказ
		return this->fail(error_t::UNBALANCED_CONTAINER);
	}
	// Выполняем получение верхнего звена стека вместимых
	const frame_t & frame = this->_stack.back();
	// Если закрывается вместимое иного вида, нежели открытое
	if(frame.mapping != mapping){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("ABC: %s", __PRETTY_FUNCTION__, {mapping}, log::flag_t::WARNING, codec::abc::message(error_t::UNBALANCED_CONTAINER));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::UNBALANCED_CONTAINER));
		#endif
		// Объявляем отказ
		return this->fail(error_t::UNBALANCED_CONTAINER);
	}
	// Если отображение закрывается на имени поля
	if(frame.mapping && !frame.expectKey){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("ABC: %s", __PRETTY_FUNCTION__, {mapping}, log::flag_t::WARNING, codec::abc::message(error_t::MISSING_VALUE));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::MISSING_VALUE));
		#endif
		// Объявляем отказ
		return this->fail(error_t::MISSING_VALUE);
	}
	// Если значений вместимого уложено меньше объявленного
	if(!frame.indefinite && (frame.remain > 0)){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("ABC: %s", __PRETTY_FUNCTION__, {mapping}, log::flag_t::WARNING, codec::abc::message(error_t::UNBALANCED_CONTAINER));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::UNBALANCED_CONTAINER));
		#endif
		// Объявляем отказ
		return this->fail(error_t::UNBALANCED_CONTAINER);
	}
	// Смещение отведённого места записи размаха закрываемого вместимого
	const size_t spanned = frame.spanned;
	// Признак неопределённой длины закрываемого вместимого
	const bool indefinite = frame.indefinite;
	/**
	 * Выполняем усечение перечня отрезков имён полей до начала части снимаемого звена
	 *
	 * @note Усечение вместимости не отнимает: перечень держит её до самой очистки сборки
	 *
	 */
	this->_keys.resize(this->_stack.back().base);
	// Выполняем снятие звена со стека вместимых
	this->_stack.pop_back();
	// Выполняем получение смещения начала записи закрытого вместимого
	const size_t start = this->_record.size();
	// Если длина вместимого неопределённая
	if(indefinite)
		// Выполняем укладку конца вместимого
		abc::mark(this->_record, group_t::SINGLE, static_cast <uint8_t> (single_t::BREAK));
	/**
	 * Если размах вместимого объявлен, заполняем отведённое под него место
	 *
	 * @note Размах считается от конца записи размаха до конца вместимого: чтение,
	 *       сняв размах, прибавляет его к своему месту и оказывается за вместимым
	 *
	 */
	if(spanned > 0){
		// Размер содержимого, уложенного ссылкой внутри закрытого вместимого
		size_t referenced = 0;
		/**
		 * Выполняем перебор врезок чужого содержимого
		 *
		 * @note Содержимое, уложенное ссылкой, во вместилище сборки не лежит и вклеивается
		 *       лишь выдачей записи - а размах объявлен в октетах ГОТОВОЙ записи. Не считая
		 *       врезок, размах выходил короче истинного, и своё же чтение отвечало отказом
		 *
		 */
		for(auto & cut : this->_cuts){
			// Если врезка стоит внутри закрытого вместимого
			if(cut.offset >= (spanned + SPAN_LENGTH))
				// Выполняем учёт размера вклеиваемого содержимого
				referenced += cut.size;
		}
		// Выполняем вычисление размаха закрытого вместимого
		const uint64_t width = static_cast <uint64_t> ((this->_record.size() + referenced) - (spanned + SPAN_LENGTH));
		/**
		 * Выполняем перебор всех октетов записи размаха
		 */
		for(size_t i = 0; i < SPAN_LENGTH; i++)
			// Выполняем укладку очередного октета размаха
			this->_record.at(spanned + i) = static_cast <uint8_t> ((width >> (i * 8)) & 0xFF);
	}
	// Выполняем учёт закрытого вместимого значением вместившего
	return this->account(start);
}
/**
 * @brief Метод начала значения, собираемого кусками
 *
 * @param string признак того, что собирается строка, а не двоичные данные
 * @return       признак успешности укладки
 *
 */
bool awh::codec::abc::Writer::segment(const bool string) noexcept {
	// Если место укладки значения негодно
	if(!this->prepare(false))
		// Сообщаем, что сборка отвечена отказом
		return false;
	/**
	 * Если вид записи строгий, неопределённая длина отвергается: длина обязана быть
	 * объявлена, иначе запись одного и того же значения выйдет разной
	 */
	if(this->_settings.canonical){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("ABC: %s", __PRETTY_FUNCTION__, {string}, log::flag_t::WARNING, codec::abc::message(error_t::INDEFINITE_REFUSED));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::INDEFINITE_REFUSED));
		#endif
		// Объявляем отказ
		return this->fail(error_t::INDEFINITE_REFUSED);
	}
	/**
	 * Если значение стоит именем поля отображения: имя обязано быть цельным, иначе
	 * сличение имён по записи станет невозможным
	 */
	if(!this->_stack.empty()){
		// Выполняем получение верхнего звена стека вместимых
		const frame_t & frame = this->_stack.back();
		// Если ожидается имя поля отображения
		if(frame.mapping && frame.expectKey){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("ABC: %s", __PRETTY_FUNCTION__, {string}, log::flag_t::WARNING, codec::abc::message(error_t::INVALID_KEY));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::INVALID_KEY));
			#endif
			// Объявляем отказ
			return this->fail(error_t::INVALID_KEY);
		}
	}
	// Выполняем получение предела глубины вложенности
	const uint32_t limit = ((this->_settings.maxDepth > 0) ? ((this->_settings.maxDepth < MAX_DEPTH) ? this->_settings.maxDepth : MAX_DEPTH) : MAX_DEPTH);
	// Если глубина вложенности превышает допустимую
	if(static_cast <uint32_t> (this->_stack.size() + 1) > limit){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("ABC: %s", __PRETTY_FUNCTION__, {string}, log::flag_t::WARNING, codec::abc::message(error_t::DEPTH_EXCEEDED));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::DEPTH_EXCEEDED));
		#endif
		// Объявляем отказ
		return this->fail(error_t::DEPTH_EXCEEDED);
	}
	// Выполняем укладку метки значения неопределённой длины
	abc::mark(this->_record, (string ? group_t::STRING : group_t::BLOB), static_cast <uint8_t> (single_t::BREAK));
	// Заводимое звено стека вместимых
	frame_t frame;
	// Выполняем установку вида значения, собираемого кусками
	frame.segment = (string ? type_t::STRING : type_t::BLOB);
	// Выполняем установку начала части перечня отрезков имён полей вместимого
	frame.base = this->_keys.size();
	// Выполняем установку признака неопределённой длины
	frame.indefinite = true;
	// Выполняем добавление звена в стек вместимых
	this->_stack.push_back(frame);
	// Сообщаем, что укладка успешна
	return true;
}
/**
 * @brief Метод конца значения, собираемого кусками
 *
 * @param string признак того, что собирается строка, а не двоичные данные
 * @return       признак успешности укладки
 *
 */
bool awh::codec::abc::Writer::segmentEnd(const bool string) noexcept {
	/**
	 * Если сборка уже отвечена отказом
	 *
	 * @note Закреплено `CodecAbcWriter.TheFailedBuildingDoesNotCloseASegment` ОТДЕЛЬНОЮ
	 *       проверкою, и отделена она не порядка ради: у общей проверки отказа стек звена
	 *       куска НЕ несёт, и конец куска отвергается СОСЕДНИМ заслоном - о несведённом
	 *       вместимом, - оттого этого заслона она не стерегла бы вовсе. Щуп 08.09.2026
	 *       это и показал: чтобы стеречь, отказ надобно навести ПОСРЕДИ сборки кусками
	 *
	 */
	if(this->_failed)
		// Сообщаем, что сборка отвечена отказом
		return false;
	/**
	 * Если стек вместимых пуст либо закрывается не значение, собираемое кусками
	 */
	if(this->_stack.empty() || (this->_stack.back().segment != (string ? type_t::STRING : type_t::BLOB))){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("ABC: %s", __PRETTY_FUNCTION__, {string}, log::flag_t::WARNING, codec::abc::message(error_t::UNBALANCED_CONTAINER));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::UNBALANCED_CONTAINER));
		#endif
		// Объявляем отказ
		return this->fail(error_t::UNBALANCED_CONTAINER);
	}
	/**
	 * Выполняем усечение перечня отрезков имён полей до начала части снимаемого звена
	 *
	 * @note Усечение вместимости не отнимает: перечень держит её до самой очистки сборки
	 *
	 */
	this->_keys.resize(this->_stack.back().base);
	// Выполняем снятие звена со стека вместимых
	this->_stack.pop_back();
	// Выполняем получение смещения начала записи конца значения
	const size_t start = this->_record.size();
	// Выполняем укладку конца значения, собираемого кусками
	abc::mark(this->_record, group_t::SINGLE, static_cast <uint8_t> (single_t::BREAK));
	/**
	 * Выполняем учёт уложенного значения: значение, собранное кусками, есть одно
	 * значение вместившего, а не череда их
	 */
	return this->account(start);
}
/**
 * @brief Метод вклейки содержимого, уложенного ссылкой
 *
 */
void awh::codec::abc::Writer::flatten() const noexcept {
	// Если врезок чужого содержимого нет
	if(this->_cuts.empty())
		// Выходим из метода
		return;
	// Буфер цельной записи
	vector <uint8_t> result;
	// Выполняем резервирование памяти под цельную запись
	result.reserve(this->length());
	// Смещение вклеенной части буфера собираемой записи
	size_t offset = 0;
	/**
	 * Выполняем перебор врезок чужого содержимого
	 */
	for(auto & cut : this->_cuts){
		// Выполняем вклейку части буфера, стоящей перед врезкой
		result.insert(result.end(), this->_record.begin() + static_cast <ptrdiff_t> (offset), this->_record.begin() + static_cast <ptrdiff_t> (cut.offset));
		// Выполняем получение указателя на октеты врезки
		const uint8_t * octets = reinterpret_cast <const uint8_t *> (cut.buffer);
		// Выполняем вклейку октетов врезки
		result.insert(result.end(), octets, octets + cut.size);
		// Выполняем сдвиг смещения вклеенной части буфера
		offset = cut.offset;
	}
	// Выполняем вклейку остатка буфера собираемой записи
	result.insert(result.end(), this->_record.begin() + static_cast <ptrdiff_t> (offset), this->_record.end());
	/**
	 * Выполняем сдвиг отрезков имён полей, уложенных прежде. Смещения их отсчитаны от
	 * начала буфера, и вклейка сдвинула бы их молча, обратив сличение имён в ложь
	 */
	for(auto & frame : this->_stack){
		/**
		 * Если у звена отведено место записи размаха, сдвигаем и его
		 *
		 * @details Место размаха стоит в буфере собираемой записи, и врезка, вставшая
		 *          прежде него, сдвигает его вместе со всем последующим. Без сдвига
		 *          закрытие вписывало бы размах по устаревшему месту, перезаписывая
		 *          октеты содержимого. Замерено 04.10.2026 сличением двух сборок одной
		 *          записи: размах ложился ровно на размер врезки прежде, а сама запись
		 *          собственным разбором отвергалась «объявленная длина недопустима».
		 *
		 */
		if(frame.spanned > 0){
			// Размер содержимого, вклеенного перед местом записи размаха
			size_t moved = 0;
			/**
			 * Выполняем перебор врезок чужого содержимого
			 */
			for(auto & cut : this->_cuts){
				// Если врезка стоит после места записи размаха
				if(cut.offset > frame.spanned)
					// Выполняем прекращение перебора врезок
					break;
				// Выполняем учёт размера вклеенного содержимого
				moved += cut.size;
			}
			// Выполняем сдвиг места записи размаха
			frame.spanned += moved;
		}
		/**
		 * Если имени поля в этом вместимом ещё не было
		 *
		 * @note Щуп нужности 09.09.2026 нашёл заслон МОЛЧАЩИМ и при проверке
		 *       `CodecAbcWriter.TheKeySegmentsSurviveTheSpliceOfTheReferencedContent`,
		 *       двух собратьев его закрывшей, и молчание это ЗАКОННО: у звена, имени ещё
		 *       не имевшего, отрезок имени бессмыслен и переписывается ЦЕЛИКОМ при первой
		 *       же укладке имени, - сдвиг его оттого безвреден. Заслон бережёт работу, а
		 *       не правильность
		 *
		 */
		if(!frame.marked)
			// Переходим к следующему звену стека
			continue;
		// Размер содержимого, вклеенного перед отрезком имени поля
		size_t shift = 0;
		/**
		 * Выполняем перебор врезок чужого содержимого
		 */
		for(auto & cut : this->_cuts){
			/**
			 * Если врезка стоит после отрезка имени поля
			 *
			 * @note Закреплено `CodecAbcWriter.TheKeySegmentsSurviveTheSpliceOfTheReferencedContent`,
			 *       половиною её о СТРОГОМ виде записи: имена там сличаются с ПРЕДЫДУЩИМ,
			 *       отрезок какого хранится звеном стека, а не перечнем. Щуп нужности
			 *       09.09.2026 нашёл место молчащим и при первой половине проверки -
			 *       та ходила лишь путём перечня
			 *
			 */
			if(cut.offset > static_cast <size_t> (frame.key.offset))
				// Выполняем прекращение перебора врезок
				break;
			// Выполняем учёт размера вклеенного содержимого
			shift += cut.size;
		}
		// Выполняем сдвиг отрезка записи имени поля
		frame.key.offset += static_cast <uint32_t> (shift);
	}
	/**
	 * Выполняем сдвиг отрезков записей прежних имён полей всех вместимых стека
	 *
	 * @note Сдвиг у всякого имени свой: врезка, вставшая после имени, его не двигает
	 *
	 */
	for(auto & key : this->_keys){
		// Размер содержимого, вклеенного перед отрезком имени поля
		size_t own = 0;
		/**
		 * Выполняем перебор врезок чужого содержимого
		 */
		for(auto & cut : this->_cuts){
			/**
			 * Если врезка стоит после отрезка имени поля
			 *
			 * @note Закреплено `CodecAbcWriter.TheKeySegmentsSurviveTheSpliceOfTheReferencedContent`:
			 *       щуп нужности 09.09.2026 нашёл место МОЛЧАЩИМ. Содержимое ссылкой клали
			 *       в наборе лишь в ПЕРЕЧЕНЬ, где имён полей нет вовсе, а извлечения записи
			 *       посреди сборки - работы неразрушающей и потому законной - не делал никто
			 *
			 */
			if(cut.offset > static_cast <size_t> (key.offset))
				// Выполняем прекращение перебора врезок
				break;
			// Выполняем учёт размера вклеенного содержимого
			own += cut.size;
		}
		// Выполняем сдвиг отрезка записи имени поля
		key.offset += static_cast <uint32_t> (own);
	}
	// Выполняем замену буфера собираемой записи цельным
	this->_record.swap(result);
	// Выполняем очистку врезок чужого содержимого
	this->_cuts.clear();
}
/**
 * @brief Метод укладки октетов содержимого значения
 *
 * @details Содержимое, чей размер порог укладки ссылкой превысил, ложится врезкой,
 *          а прочее копируется в буфер собираемой записи.
 *
 * @param buffer буфер укладываемых октетов
 * @param size   размер укладываемых октетов
 * @param copy   признак того, что копировать содержимое обязательно
 *
 */
void awh::codec::abc::Writer::content(const void * buffer, const size_t size, const bool copy) noexcept {
	/**
	 * Если укладываемое содержимое пусто
	 *
	 * @note Щуп нужности 09.09.2026 нашёл заслон МОЛЧАЩИМ, и проверкою он НЕ берётся:
	 *       обесточенный, он ведёт к вставке пустого промежутка от нулевого указателя -
	 *       к неопределённому поведению, какое на деле неотличимо от бездействия.
	 *       Заслон стоит против самого неопределённого поведения, а не против видимого
	 *       следствия его, и предмета проверки у него нет вовсе. Место его - у
	 *       санитайзера, а не у набора
	 *
	 */
	if((buffer == nullptr) || (size == 0))
		// Выходим из метода
		return;
	// Выполняем получение указателя на октеты содержимого
	const uint8_t * octets = reinterpret_cast <const uint8_t *> (buffer);
	/**
	 * Если содержимое следует уложить ссылкой. Порог, равный нулю, укладку ссылкой
	 * снимает вовсе: настройка эта по умолчанию не впряжена
	 */
	if(!copy && (this->_settings.reference > 0) && (size >= this->_settings.reference)){
		// Выполняем укладку врезки чужого содержимого
		this->_cuts.push_back(cut_t(this->_record.size(), buffer, size));
		// Выходим из метода
		return;
	}
	// Выполняем укладку октетов содержимого в буфер собираемой записи
	this->_record.insert(this->_record.end(), octets, octets + size);
}
/**
 * @brief Метод укладки пустого значения
 *
 * @return признак успешности сборки
 *
 */
bool awh::codec::abc::Writer::nil() noexcept {
	// Если место укладки значения негодно
	if(!this->prepare(false))
		// Сообщаем, что сборка отвечена отказом
		return false;
	// Выполняем получение смещения начала записи значения
	const size_t start = this->_record.size();
	// Выполняем укладку пустого значения
	abc::mark(this->_record, group_t::SINGLE, static_cast <uint8_t> (single_t::NIL));
	// Выполняем учёт уложенного значения
	return this->account(start);
}
/**
 * @brief Метод укладки логического значения
 *
 * @param value укладываемое значение
 * @return      признак успешности сборки
 *
 */
bool awh::codec::abc::Writer::boolean(const bool value) noexcept {
	// Если место укладки значения негодно
	if(!this->prepare(false))
		// Сообщаем, что сборка отвечена отказом
		return false;
	// Выполняем получение смещения начала записи значения
	const size_t start = this->_record.size();
	// Выполняем укладку логического значения
	abc::mark(this->_record, group_t::SINGLE, static_cast <uint8_t> (value ? single_t::YES : single_t::NO));
	// Выполняем учёт уложенного значения
	return this->account(start);
}
/**
 * @brief Метод укладки целого числа со знаком
 *
 * @param value укладываемое значение
 * @return      признак успешности сборки
 *
 */
bool awh::codec::abc::Writer::number(const int64_t value) noexcept {
	// Если место укладки значения негодно
	if(!this->prepare(false))
		// Сообщаем, что сборка отвечена отказом
		return false;
	// Выполняем получение смещения начала записи значения
	const size_t start = this->_record.size();
	// Выполняем укладку целого числа со знаком
	abc::integer(this->_record, value);
	// Выполняем учёт уложенного значения
	return this->account(start);
}
/**
 * @brief Метод укладки целого числа без знака
 *
 * @param value укладываемое значение
 * @return      признак успешности сборки
 *
 */
bool awh::codec::abc::Writer::number(const uint64_t value) noexcept {
	// Если место укладки значения негодно
	if(!this->prepare(false))
		// Сообщаем, что сборка отвечена отказом
		return false;
	// Выполняем получение смещения начала записи значения
	const size_t start = this->_record.size();
	// Выполняем укладку целого числа без знака
	abc::put(this->_record, group_t::UNSIGNED, value);
	// Выполняем учёт уложенного значения
	return this->account(start);
}
/**
 * @brief Метод укладки дробного числа двойной точности
 *
 * @param value укладываемое значение
 * @return      признак успешности сборки
 *
 */
bool awh::codec::abc::Writer::number(const double value) noexcept {
	// Если место укладки значения негодно
	if(!this->prepare(false))
		// Сообщаем, что сборка отвечена отказом
		return false;
	// Выполняем получение смещения начала записи значения
	const size_t start = this->_record.size();
	// Выполняем укладку дробного числа двойной точности
	abc::real(this->_record, value);
	// Выполняем учёт уложенного значения
	return this->account(start);
}
/**
 * @brief Метод укладки дробного числа одинарной точности
 *
 * @param value укладываемое значение
 * @return      признак успешности сборки
 *
 */
bool awh::codec::abc::Writer::number(const float value) noexcept {
	// Если место укладки значения негодно
	if(!this->prepare(false))
		// Сообщаем, что сборка отвечена отказом
		return false;
	// Выполняем получение смещения начала записи значения
	const size_t start = this->_record.size();
	// Выполняем укладку дробного числа одинарной точности
	abc::real(this->_record, value);
	// Выполняем учёт уложенного значения
	return this->account(start);
}
/**
 * @brief Метод укладки строки
 *
 * @param value укладываемое значение
 * @return      признак успешности сборки
 *
 */
bool awh::codec::abc::Writer::text(const string_view value) noexcept {
	/**
	 * Выполняем получение признака куска собираемого значения: внутри строки,
	 * собираемой кусками, всякая строка есть кусок её, а не отдельное значение
	 */
	const bool chunk = (!this->_stack.empty() && (this->_stack.back().segment != type_t::UNDEFINED));
	/**
	 * Если кусок ложится внутрь двоичных данных, собираемых кусками
	 */
	if(chunk && (this->_stack.back().segment != type_t::STRING)){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("ABC: %s", __PRETTY_FUNCTION__, {value}, log::flag_t::WARNING, codec::abc::message(error_t::INVALID_SEGMENT));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::INVALID_SEGMENT));
		#endif
		// Объявляем отказ
		return this->fail(error_t::INVALID_SEGMENT);
	}
	// Если место укладки значения негодно
	if(!chunk && !this->prepare(false))
		// Сообщаем, что сборка отвечена отказом
		return false;
	// Если строку следует проверить на соответствие кодировке
	if(this->_settings.validate){
		// Смещение первой негодной последовательности
		size_t position = 0;
		// Если строка кодировке UTF-8 не отвечает
		if(!abc::utf8(reinterpret_cast <const uint8_t *> (value.data()), value.size(), position)){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("ABC: %s", __PRETTY_FUNCTION__, {value}, log::flag_t::WARNING, codec::abc::message(error_t::INVALID_ENCODING));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::INVALID_ENCODING));
			#endif
			// Объявляем отказ
			return this->fail(error_t::INVALID_ENCODING);
		}
	}
	// Адрес содержимого, укладываемого после заголовка
	const char * text = value.data();
	// Независимая копия содержимого, поданного из собственной записи
	vector <uint8_t> copied;
	// Если содержимое подано из собственной записи
	if(::overlaps(value.data(), value.size(), this->_record)){
		// Выполняем копирование содержимого до добавления заголовка
		copied.assign(reinterpret_cast <const uint8_t *> (value.data()), (reinterpret_cast <const uint8_t *> (value.data()) + value.size()));
		// Перенаправляем чтение содержимого в независимую копию
		text = reinterpret_cast <const char *> (copied.data());
	}
	/**
	 * Выполняем получение признака имени поля отображения: имя копируется всегда,
	 * ибо сличается оно отрезком в буфере собираемой записи, а содержимое, уложенное
	 * ссылкой, отрезка в нём не имеет вовсе
	 */
	const bool key = (!this->_stack.empty() && this->_stack.back().mapping && this->_stack.back().expectKey);
	// Получаем признак обязательной копии: независимая копия недолговечна для врезки
	const bool copy = (key || !copied.empty());
	// Выполняем получение смещения начала записи значения
	const size_t start = this->_record.size();
	// Выполняем укладку метки строки вместе с её длиной
	abc::put(this->_record, group_t::STRING, static_cast <uint64_t> (value.size()));
	// Выполняем укладку октетов строки
	this->content(text, value.size(), copy);
	/**
	 * Если уложен кусок собираемого значения, учитывать его вместившим нельзя:
	 * кусок есть часть значения, а не значение
	 *
	 * @note Щуп нужности 09.09.2026 нашёл заслон МОЛЧАЩИМ, и молчание его ЗАКОННО:
	 *       звено собираемого кусками заводится с признаком неопределённой длины, а
	 *       `account` уменьшает счёт значений лишь у вместимого ОПРЕДЕЛЁННОЙ длины -
	 *       учёт куска оттого ничего не меняет. Выход этот держится скорым путём и
	 *       ясностью намерения, а не действием своим
	 *
	 * @note Договор же - «собранное кусками есть ОДНО значение вместившего» - закреплён
	 *       проверками `SegmentedBlobInsideContainer` и `SegmentedStringInsideContainer`;
	 *       держится он `account`, а не этим выходом
	 *
	 */
	if(chunk)
		// Сообщаем, что укладка куска успешна
		return true;
	// Выполняем учёт уложенного значения
	return this->account(start);
}
/**
 * @brief Метод укладки двоичных данных
 *
 * @param buffer буфер укладываемых данных
 * @param size   размер укладываемых данных в октетах
 * @return       признак успешности сборки
 *
 */
bool awh::codec::abc::Writer::blob(const void * buffer, const size_t size) noexcept {
	// Выполняем получение признака куска собираемого значения
	const bool chunk = (!this->_stack.empty() && (this->_stack.back().segment != type_t::UNDEFINED));
	/**
	 * Если кусок ложится внутрь строки, собираемой кусками
	 */
	if(chunk && (this->_stack.back().segment != type_t::BLOB)){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("ABC: %s", __PRETTY_FUNCTION__, {buffer, size}, log::flag_t::WARNING, codec::abc::message(error_t::INVALID_SEGMENT));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::INVALID_SEGMENT));
		#endif
		// Объявляем отказ
		return this->fail(error_t::INVALID_SEGMENT);
	}
	// Если место укладки значения негодно
	if(!chunk && !this->prepare(false))
		// Сообщаем, что сборка отвечена отказом
		return false;
	// Если буфер укладываемых данных не существует, а октеты объявлены
	if((buffer == nullptr) && (size > 0)){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("ABC: %s", __PRETTY_FUNCTION__, {buffer, size}, log::flag_t::WARNING, codec::abc::message(error_t::INTERNAL));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::INTERNAL));
		#endif
		// Объявляем отказ
		return this->fail(error_t::INTERNAL);
	}
	// Независимая копия содержимого, поданного из собственной записи
	vector <uint8_t> copied;
	// Если содержимое подано из собственной записи
	if(::overlaps(buffer, size, this->_record)){
		// Выполняем копирование содержимого до добавления заголовка
		copied.assign(reinterpret_cast <const uint8_t *> (buffer), (reinterpret_cast <const uint8_t *> (buffer) + size));
		// Перенаправляем чтение содержимого в независимую копию
		buffer = copied.data();
	}
	// Выполняем получение признака имени поля отображения
	const bool key = (!this->_stack.empty() && this->_stack.back().mapping && this->_stack.back().expectKey);
	// Получаем признак обязательной копии: независимая копия недолговечна для врезки
	const bool copy = (key || !copied.empty());
	// Выполняем получение смещения начала записи значения
	const size_t start = this->_record.size();
	// Выполняем укладку метки двоичных данных вместе с их длиной
	abc::put(this->_record, group_t::BLOB, static_cast <uint64_t> (size));
	// Выполняем укладку октетов данных
	this->content(buffer, size, copy);
	/**
	 * Если уложен кусок собираемого значения, учитывать его вместившим нельзя
	 *
	 * @note Заслон молчащий и законно молчащий - см. пояснение у такого же выхода при
	 *       укладке строки выше
	 *
	 */
	if(chunk)
		// Сообщаем, что укладка куска успешна
		return true;
	// Выполняем учёт уложенного значения
	return this->account(start);
}
/**
 * @brief Метод укладки отметки времени
 *
 * @param value укладываемое значение
 * @return      признак успешности сборки
 *
 */
bool awh::codec::abc::Writer::timestamp(const int64_t value) noexcept {
	// Если место укладки значения негодно
	if(!this->prepare(false))
		// Сообщаем, что сборка отвечена отказом
		return false;
	// Выполняем получение смещения начала записи значения
	const size_t start = this->_record.size();
	// Выполняем укладку метки отметки времени
	abc::mark(this->_record, group_t::SINGLE, static_cast <uint8_t> (single_t::TIME));
	// Выполняем укладку значения отметки времени
	abc::fixed(this->_record, static_cast <uint64_t> (value), static_cast <uint8_t> (TIME_WIDTH));
	// Выполняем учёт уложенного значения
	return this->account(start);
}
/**
 * @brief Метод укладки опознавателя
 *
 * @param buffer буфер укладываемого опознавателя
 * @param size   размер укладываемого опознавателя в октетах
 * @return       признак успешности сборки
 *
 */
bool awh::codec::abc::Writer::uuid(const void * buffer, const size_t size) noexcept {
	// Если место укладки значения негодно
	if(!this->prepare(false))
		// Сообщаем, что сборка отвечена отказом
		return false;
	// Если буфер укладываемого опознавателя не существует
	if(buffer == nullptr){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("ABC: %s", __PRETTY_FUNCTION__, {buffer, size}, log::flag_t::WARNING, codec::abc::message(error_t::INTERNAL));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::INTERNAL));
		#endif
		// Объявляем отказ
		return this->fail(error_t::INTERNAL);
	}
	// Если размер укладываемого опознавателя недопустим
	if(size != UUID_WIDTH){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("ABC: %s", __PRETTY_FUNCTION__, {buffer, size}, log::flag_t::WARNING, codec::abc::message(error_t::INVALID_LENGTH));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::INVALID_LENGTH));
		#endif
		// Объявляем отказ
		return this->fail(error_t::INVALID_LENGTH);
	}
	// Независимая копия содержимого, поданного из собственной записи
	vector <uint8_t> copied;
	// Если содержимое подано из собственной записи
	if(::overlaps(buffer, size, this->_record)){
		// Выполняем копирование содержимого до добавления заголовка
		copied.assign(reinterpret_cast <const uint8_t *> (buffer), (reinterpret_cast <const uint8_t *> (buffer) + size));
		// Перенаправляем чтение содержимого в независимую копию
		buffer = copied.data();
	}
	// Выполняем получение смещения начала записи значения
	const size_t start = this->_record.size();
	// Выполняем укладку метки опознавателя
	abc::mark(this->_record, group_t::SINGLE, static_cast <uint8_t> (single_t::UUID));
	// Выполняем получение указателя на октеты опознавателя
	const uint8_t * octets = reinterpret_cast <const uint8_t *> (buffer);
	// Выполняем укладку октетов опознавателя
	this->_record.insert(this->_record.end(), octets, octets + size);
	// Выполняем учёт уложенного значения
	return this->account(start);
}
/**
 * @brief Метод укладки целого числа неограниченной ширины
 *
 * @param buffer   буфер октетов величины
 * @param size     размер октетов величины
 * @param negative признак того, что число меньше нуля
 * @return         признак успешности сборки
 *
 */
bool awh::codec::abc::Writer::bignum(const void * buffer, const size_t size, const bool negative) noexcept {
	// Выполняем укладку числа неограниченной ширины без десятичного порядка
	return this->decimal(buffer, size, negative, 0);
}
/**
 * @brief Метод укладки десятичного числа
 *
 * @param buffer   буфер октетов величины
 * @param size     размер октетов величины
 * @param negative признак того, что число меньше нуля
 * @param exponent десятичный порядок величины
 * @return         признак успешности сборки
 *
 */
bool awh::codec::abc::Writer::decimal(const void * buffer, const size_t size, const bool negative, const int64_t exponent) noexcept {
	// Если место укладки значения негодно
	if(!this->prepare(false))
		// Сообщаем, что сборка отвечена отказом
		return false;
	// Если буфер октетов величины не существует, а октеты объявлены
	if((buffer == nullptr) && (size > 0)){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("ABC: %s", __PRETTY_FUNCTION__, {buffer, size, negative, exponent}, log::flag_t::WARNING, codec::abc::message(error_t::INTERNAL));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::INTERNAL));
		#endif
		// Объявляем отказ
		return this->fail(error_t::INTERNAL);
	}
	// Независимая копия содержимого, поданного из собственной записи
	vector <uint8_t> copied;
	// Если содержимое подано из собственной записи
	if(::overlaps(buffer, size, this->_record)){
		// Выполняем копирование содержимого до добавления заголовка
		copied.assign(reinterpret_cast <const uint8_t *> (buffer), (reinterpret_cast <const uint8_t *> (buffer) + size));
		// Перенаправляем чтение содержимого в независимую копию
		buffer = copied.data();
	}
	// Выполняем получение указателя на октеты величины
	const uint8_t * octets = reinterpret_cast <const uint8_t *> (buffer);
	// Если старший октет величины нулевой
	if((size > 0) && (octets[size - 1] == 0)){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("ABC: %s", __PRETTY_FUNCTION__, {buffer, size, negative, exponent}, log::flag_t::WARNING, codec::abc::message(error_t::INVALID_BIGNUM));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::INVALID_BIGNUM));
		#endif
		// Объявляем отказ
		return this->fail(error_t::INVALID_BIGNUM);
	}
	// Если величина объявлена отрицательным нулём
	if(negative && (size == 0)){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("ABC: %s", __PRETTY_FUNCTION__, {buffer, size, negative, exponent}, log::flag_t::WARNING, codec::abc::message(error_t::INVALID_BIGNUM));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::INVALID_BIGNUM));
		#endif
		// Объявляем отказ
		return this->fail(error_t::INVALID_BIGNUM);
	}
	// Признак того, что число является десятичным
	const bool fraction = (exponent != 0);
	// Выполняем получение смещения начала записи значения
	const size_t start = this->_record.size();
	// Выполняем укладку метки расширения
	abc::mark(this->_record, group_t::EXTEND, static_cast <uint8_t> (fraction ? extend_t::DECIMAL : extend_t::BIGNUM));
	// Если число является десятичным
	if(fraction)
		// Выполняем укладку десятичного порядка величины
		abc::integer(this->_record, exponent);
	// Выполняем укладку длины октетов величины
	abc::put(this->_record, group_t::UNSIGNED, static_cast <uint64_t> (size));
	// Выполняем укладку знака величины
	this->_record.push_back(static_cast <uint8_t> (negative ? 1 : 0));
	// Если октеты величины не пусты
	if(size > 0)
		// Выполняем укладку октетов величины
		this->_record.insert(this->_record.end(), octets, octets + size);
	// Выполняем учёт уложенного значения
	return this->account(start);
}
/**
 * @brief Метод укладки открытого расширения
 *
 * @param subtype номер подвида расширения, заведённый потребителем
 * @param buffer  буфер октетов расширения
 * @param size    размер октетов расширения
 * @return        признак успешности сборки
 *
 */
bool awh::codec::abc::Writer::custom(const uint64_t subtype, const void * buffer, const size_t size) noexcept {
	// Если место укладки значения негодно
	if(!this->prepare(false))
		// Сообщаем, что сборка отвечена отказом
		return false;
	// Если буфер октетов расширения не существует, а октеты объявлены
	if((buffer == nullptr) && (size > 0)){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("ABC: %s", __PRETTY_FUNCTION__, {subtype, buffer, size}, log::flag_t::WARNING, codec::abc::message(error_t::INTERNAL));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::INTERNAL));
		#endif
		// Объявляем отказ
		return this->fail(error_t::INTERNAL);
	}
	// Независимая копия содержимого, поданного из собственной записи
	vector <uint8_t> copied;
	// Если содержимое подано из собственной записи
	if(::overlaps(buffer, size, this->_record)){
		// Выполняем копирование содержимого до добавления заголовка
		copied.assign(reinterpret_cast <const uint8_t *> (buffer), (reinterpret_cast <const uint8_t *> (buffer) + size));
		// Перенаправляем чтение содержимого в независимую копию
		buffer = copied.data();
	}
	// Выполняем получение признака имени поля отображения
	const bool key = (!this->_stack.empty() && this->_stack.back().mapping && this->_stack.back().expectKey);
	// Получаем признак обязательной копии: независимая копия недолговечна для врезки
	const bool copy = (key || !copied.empty());
	// Выполняем получение смещения начала записи значения
	const size_t start = this->_record.size();
	// Выполняем укладку метки открытого расширения
	abc::mark(this->_record, group_t::EXTEND, static_cast <uint8_t> (extend_t::CUSTOM));
	// Выполняем укладку номера подвида расширения
	abc::put(this->_record, group_t::UNSIGNED, subtype);
	// Выполняем укладку длины октетов расширения
	abc::put(this->_record, group_t::UNSIGNED, static_cast <uint64_t> (size));
	// Выполняем укладку октетов расширения
	this->content(buffer, size, copy);
	// Выполняем учёт уложенного значения
	return this->account(start);
}
/**
 * @brief Метод начала строки, собираемой кусками
 *
 * @return признак успешности укладки
 *
 */
bool awh::codec::abc::Writer::textBegin() noexcept {
	// Выводим результат начала строки, собираемой кусками
	return this->segment(true);
}
/**
 * @brief Метод конца строки, собираемой кусками
 *
 * @return признак успешности укладки
 *
 */
bool awh::codec::abc::Writer::textEnd() noexcept {
	// Выводим результат конца строки, собираемой кусками
	return this->segmentEnd(true);
}
/**
 * @brief Метод начала двоичных данных, собираемых кусками
 *
 * @return признак успешности укладки
 *
 */
bool awh::codec::abc::Writer::blobBegin() noexcept {
	// Выводим результат начала двоичных данных, собираемых кусками
	return this->segment(false);
}
/**
 * @brief Метод конца двоичных данных, собираемых кусками
 *
 * @return признак успешности укладки
 *
 */
bool awh::codec::abc::Writer::blobEnd() noexcept {
	// Выводим результат конца двоичных данных, собираемых кусками
	return this->segmentEnd(false);
}
/**
 * @brief Метод укладки начала массива объявленной длины
 *
 * @param count количество значений массива
 * @return      признак успешности сборки
 *
 */
bool awh::codec::abc::Writer::arrayBegin(const uint64_t count) noexcept {
	// Выполняем укладку начала массива объявленной длины
	return this->open(false, count, false);
}
/**
 * @brief Метод укладки начала массива неопределённой длины
 *
 * @return признак успешности сборки
 *
 */
bool awh::codec::abc::Writer::arrayBegin() noexcept {
	// Выполняем укладку начала массива неопределённой длины
	return this->open(false, 0, true);
}
/**
 * @brief Метод укладки конца массива
 *
 * @return признак успешности сборки
 *
 */
bool awh::codec::abc::Writer::arrayEnd() noexcept {
	// Выполняем укладку конца массива
	return this->close(false);
}
/**
 * @brief Метод укладки начала отображения объявленной длины
 *
 * @param count количество пар отображения
 * @return      признак успешности сборки
 *
 */
bool awh::codec::abc::Writer::mapBegin(const uint64_t count) noexcept {
	// Выполняем укладку начала отображения объявленной длины
	return this->open(true, count, false);
}
/**
 * @brief Метод укладки начала отображения неопределённой длины
 *
 * @return признак успешности сборки
 *
 */
bool awh::codec::abc::Writer::mapBegin() noexcept {
	// Выполняем укладку начала отображения неопределённой длины
	return this->open(true, 0, true);
}
/**
 * @brief Метод укладки конца отображения
 *
 * @return признак успешности сборки
 *
 */
bool awh::codec::abc::Writer::mapEnd() noexcept {
	// Выполняем укладку конца отображения
	return this->close(true);
}
/**
 * @brief Метод сброса состояния сборки
 *
 */
void awh::codec::abc::Writer::reset() noexcept {
	// Выполняем очистку врезок чужого содержимого
	this->_cuts.clear();
	// Выполняем очистку отрезков записей имён полей вместимых
	this->_keys.clear();
	// Выполняем очистку стека вместимых
	this->_stack.clear();
	/**
	 * Выполняем очистку указателей имён полей
	 *
	 * @note Сносятся они ЦЕЛИКОМ, а не обнуляются: сброс сборки означает новую запись, и
	 *       запас указателей от прежней ей ни к чему
	 *
	 */
	this->_tables.clear();
	// Выполняем очистку буфера собираемой записи
	this->_record.clear();
	// Выполняем сброс количества собранных документов
	this->_documents = 0;
	// Выполняем сброс признака отказа сборки
	this->_failed = false;
	// Выполняем сброс кода отказа сборки
	this->_error = error_t::NONE;
}
/**
 * @brief Метод проверки завершённости собранной записи
 *
 * @return признак завершённости собранной записи
 *
 */
bool awh::codec::abc::Writer::complete() const noexcept {
	// Выводим признак завершённости собранной записи
	return (!this->_failed && this->_stack.empty() && (this->_documents > 0));
}
/**
 * @brief Метод извлечения собранной записи
 *
 * @return собранная запись
 *
 */
const vector <uint8_t> & awh::codec::abc::Writer::record() const noexcept {
	// Выполняем вклейку содержимого, уложенного ссылкой
	this->flatten();
	// Выводим собранную запись
	return this->_record;
}
/**
 * @brief Метод извлечения собранной записи кусками
 *
 * @return куски собранной записи по порядку
 *
 */
vector <awh::codec::abc::piece_t> awh::codec::abc::Writer::pieces() const noexcept {
	// Результат работы метода
	vector <piece_t> result;
	// Смещение выданной части буфера собираемой записи
	size_t offset = 0;
	// Выполняем резервирование памяти под куски выдачи
	result.reserve((this->_cuts.size() * 2) + 1);
	/**
	 * Выполняем перебор врезок чужого содержимого
	 */
	for(auto & cut : this->_cuts){
		// Если перед врезкой стоит часть буфера собираемой записи
		if(cut.offset > offset)
			// Выполняем выдачу части буфера, стоящей перед врезкой
			result.push_back(piece_t(this->_record.data() + offset, cut.offset - offset));
		// Выполняем выдачу октетов врезки
		result.push_back(piece_t(cut.buffer, cut.size));
		// Выполняем сдвиг смещения выданной части буфера
		offset = cut.offset;
	}
	// Если остаток буфера собираемой записи не пуст
	if(this->_record.size() > offset)
		// Выполняем выдачу остатка буфера собираемой записи
		result.push_back(piece_t(this->_record.data() + offset, this->_record.size() - offset));
	// Выводим куски собранной записи
	return result;
}
/**
 * @brief Метод извлечения длины собранной записи
 *
 * @return длина собранной записи в октетах
 *
 */
size_t awh::codec::abc::Writer::length() const noexcept {
	// Результат работы метода
	size_t result = this->_record.size();
	/**
	 * Выполняем перебор врезок чужого содержимого
	 */
	for(auto & cut : this->_cuts)
		// Выполняем учёт размера октетов врезки
		result += cut.size;
	// Выводим длину собранной записи
	return result;
}
/**
 * @brief Метод извлечения кода отказа сборки
 *
 * @return код отказа сборки
 *
 */
awh::codec::abc::error_t awh::codec::abc::Writer::error() const noexcept {
	// Выводим код отказа сборки
	return this->_error;
}
/**
 * @brief Метод извлечения глубины вложенности сборки
 *
 * @return глубина вложенности сборки
 *
 */
uint32_t awh::codec::abc::Writer::depth() const noexcept {
	// Выводим глубину вложенности сборки
	return static_cast <uint32_t> (this->_stack.size());
}
/**
 * @brief Метод извлечения настроек сборки записи
 *
 * @return настройки сборки записи
 *
 */
const awh::codec::abc::Writer::settings_t & awh::codec::abc::Writer::settings() const noexcept {
	// Выводим настройки сборки записи
	return this->_settings;
}
/**
 * @brief Метод установки настроек сборки записи
 *
 * @param settings устанавливаемые настройки сборки записи
 * @return         признак принятия настроек записи
 *
 */
bool awh::codec::abc::Writer::settings(const settings_t & settings) noexcept {
	// Выполняем установку настроек сборки записи
	this->_settings = settings;
	// Выводим признак принятия настроек
	return true;
}
/**
 * @brief Конструктор по умолчанию класса сборки бинарной записи
 *
 */
awh::codec::abc::Writer::Writer() noexcept :
 _failed(false), _documents(0), _error(error_t::NONE) {}
/**
 * @brief Конструктор класса сборки бинарной записи с заданными параметрами
 *
 * @param settings настройки записи текста
 *
 */
awh::codec::abc::Writer::Writer(const settings_t & settings) noexcept : Writer() {
	// Выполняем установку настроек записи текста
	this->settings(settings);
}

/**
 * @brief Конструктор по умолчанию структуры Отрезок записи имени поля отображения вместе со свёрткой его
 *
 * @param offset смещение записи имени поля
 * @param length длина записи имени поля
 * @param digest свёртка записи имени поля
 *
 */
awh::codec::abc::Writer::Naming::Naming() noexcept :
 offset(0), length(0), digest(0) {}
/**
 * @brief Конструктор структуры Отрезок записи имени поля отображения вместе со свёрткой его с заданными параметрами
 *
 * @param offset смещение записи имени поля
 * @param length длина записи имени поля
 * @param digest свёртка записи имени поля
 *
 */
awh::codec::abc::Writer::Naming::Naming(const uint32_t offset, const uint32_t length, const uint64_t digest) noexcept :
 offset(offset), length(length), digest(digest) {}

/**
 * @brief Конструктор структуры кадра WebSocket
 *
 */
awh::codec::abc::Writer::Frame::Frame() noexcept :
 segment(type_t::UNDEFINED), marked(false),
 mapping(false), indefinite(false), expectKey(false),
 base(0), hashed(0), spanned(0), remain(0) {}

/**
 * @brief Конструктор структуры Врезка чужого содержимого в собираемую запись
 *
 * @param offset смещение врезки в буфере собираемой записи
 * @param buffer буфер октетов врезки
 * @param size   размер октетов врезки
 *
 */
awh::codec::abc::Writer::Cut::Cut(const size_t offset, const void * buffer, const size_t size) noexcept :
 size(size), offset(offset), buffer(buffer) {}

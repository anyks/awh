/**
 * @file schema.cpp
 * @date 2026-09-03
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
 * @brief Исходный файл описания ожидаемых параметров запуска
 *
 * \~english
 * @brief Source file of the description of the expected parameters of the launch
 *
 * \~
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Подключаем заголовочные файлы проекта
 */
#include "../../include/sys/fmk.hpp"
#include "../../include/sys/log.hpp"

/**
 * Подключаем заголовочный файл счёта знаков кодировки UTF-8
 */
#include "../../include/encoding/unicode/utf8.hpp"

/**
 * Подключаем заголовочный файл модуля
 */
#include "../../include/args/schema.hpp"

/**
 * Используем стандартное пространство имён
 */
using namespace std;

/**
 * Используем пространство имён параметров запуска приложения
 */
using namespace awh::args;

/**
 * @brief Внутренние помощники сборки справки
 *
 */
namespace {
	/**
	 * @brief Функция счёта знаков записи в кодировке UTF-8
	 *
	 * @note Ширина справки считается ЗНАКАМИ, а не октетами: знак кириллицы
	 *       занимает два октета, и побайтовый счёт переносил бы русское описание
	 *       вдвое раньше латинского той же длины, а колонки выравнивал бы врозь
	 *
	 * @note Запись, разбору не поддавшаяся, считается по октетам: счёт знаков
	 *       отвечает на неё нулём, и нулевая ширина остановила бы перенос вовсе
	 *
	 * @param text запись для счёта
	 * @return     число знаков записи
	 *
	 */
	static __AWH_INLINE__ size_t __awh_span__(const string & text) noexcept {
		// Число знаков записи, посчитанное кодировщиком
		const size_t count = awh::utf8::length(text);
		// Выводим число знаков, а при отказе счёта - число октетов
		return ((count > 0) ? count : text.length());
	}
	/**
	 * @brief Метод разреза текста на строки не шире заданной
	 *
	 * @note Перенос идёт ПО СЛОВАМ: слово целиком уходит на следующую строку,
	 *       коли на нынешней ему места нет. Слово же длиннее самой строки
	 *       режется по ширине, иначе одна длинная запись (адрес, путь) выступала
	 *       бы за предел и ломала выравнивание всего перечня
	 *
	 * @note Нулевая ширина переноса не задаёт вовсе: текст выдаётся одной строкой
	 *
	 * @param text  текст для разреза
	 * @param width предельная ширина строки в знаках
	 * @return      строки текста, ни одна не шире предела
	 *
	 */
	static __AWH_INLINE__ vector <string> __awh_lines__(const string & text, const size_t width) noexcept {
		// Собранные строки текста
		vector <string> result;
		// Если ширина переноса не задана, текст остаётся одной строкой
		if(width == 0){
			// Добавляем текст целиком единственной строкой
			result.push_back(text);
			// Выводим собранные строки
			return result;
		}
		// Собираемая строка текста
		string line = "";
		// Число знаков, уже занятых собираемой строкой
		size_t taken = 0;
		// Смещение разреза текста
		size_t start = 0;
		/**
		 * Перебор слов поданного текста
		 */
		while(start < text.length()){
			// Место конца очередного слова
			size_t stop = text.find(' ', start);
			// Если разделителя за словом нет, словом становится остаток текста
			if(stop == string::npos)
				// Запоминаем концом слова конец текста
				stop = text.length();
			// Очередное слово текста
			string word = text.substr(start, stop - start);
			// Смещаем разбор за разделитель слова
			start = ((stop < text.length()) ? (stop + 1) : stop);
			// Если слово пусто, разделителей было несколько подряд
			if(word.empty())
				// Продолжаем перебор слов текста
				continue;
			// Число знаков очередного слова
			size_t count = ::__awh_span__(word);
			/**
			 * Режем слово, длиннее самой строки, по границам знаков
			 */
			while(count > width){
				// Если строка уже начата, она уходит в собранные
				if(!line.empty()){
					// Добавляем начатую строку в собранные
					result.push_back(::move(line));
					// Очистка собираемой строки
					line.clear();
					// Снимаем счёт знаков очищенной строки
					taken = 0;
				}
				// Число октетов, отрезаемых от слова
				size_t cut = 0;
				// Число знаков, уже отрезанных от слова
				size_t signs = 0;
				/**
				 * Отмеряем от слова ровно столько знаков, сколько вмещает строка
				 */
				while((cut < word.length()) && (signs < width)){
					// Длина записи знака по ведущему октету
					const size_t step = awh::utf8::sequence(static_cast <uint8_t> (word.at(cut)));
					// Смещаем отрез за запись знака, а при отказе - за один октет
					cut += ((step > 0) ? step : 1);
					// Учитываем отрезанный знак
					signs++;
				}
				// Добавляем отрезок слова в собранные строки
				result.push_back(word.substr(0, cut));
				// Снимаем со слова выданный отрезок
				word.erase(0, cut);
				// Пересчитываем число знаков остатка слова
				count = ::__awh_span__(word);
			}
			// Если строка не начата, слово становится ею
			if(line.empty()){
				// Запоминаем слово собираемой строкой
				line = ::move(word);
				// Запоминаем число знаков начатой строки
				taken = count;
			// Если слову на нынешней строке место есть
			} else if((taken + 1 + count) <= width) {
				// Добавляем слово к строке через пробел
				line.append(1, ' ').append(word);
				// Учитываем знаки слова и пробела перед ним
				taken += (1 + count);
			// Если места слову нет
			} else {
				// Добавляем начатую строку в собранные
				result.push_back(::move(line));
				// Запоминаем слово новой собираемой строкой
				line = ::move(word);
				// Запоминаем число знаков новой строки
				taken = count;
			}
		}
		// Если строка осталась начатой, она тоже уходит в собранные
		if(!line.empty())
			// Добавляем последнюю строку в собранные
			result.push_back(::move(line));
		// Выводим собранные строки текста
		return result;
	}
};

/**
 * @brief Конструктор структуры Описание одного ожидаемого параметра
 *
 */
awh::args::Schema::Param::Param() noexcept :
 preset(false), letter(0),
 required(false), multiple(false),
 value(value_t::REQUIRED), 
 name{""}, fallback{""},
 description{""} {}

/**
 * @brief Метод очистки описания ожидаемых параметров
 *
 */
void awh::args::Schema::clear() noexcept {
	// Выполняем очистку описаний ожидаемых параметров
	this->_params.clear();
	// Выполняем очистку розыска по длинному имени
	this->_names.clear();
	// Выполняем очистку розыска по короткому имени
	this->_letters.clear();
}
/**
 * @brief Метод заведения описания ожидаемого параметра
 *
 * @param param описание ожидаемого параметра
 * @return      результат заведения
 *
 */
bool awh::args::Schema::add(const param_t & param) noexcept {
	// Если длинное имя параметра не подано вовсе
	if(param.name.empty()){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Выводим в лог сообщение об отсутствии имени параметра
			log::debug("Schema: parameter name is empty", __PRETTY_FUNCTION__, {}, log::flag_t::WARNING);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Выводим в лог сообщение об отсутствии имени параметра
			log::print("Schema: parameter name is empty", log::flag_t::WARNING);
		#endif
		// Выходим из метода, заводить нечего
		return false;
	}
	/**
	 * @brief Если короткое имя подано, а знаком буквенно-цифровым не является
	 *
	 * @warning Указание 3 договора POSIX о наречии программ зовёт коротким именем
	 *          один знак буквенно-цифровой, и спрос этот стоит тому порукой: знак
	 *          «=» разбор наречия отрезает значением и до имени не доносит, «-»
	 *          сливается с двойным тире и одиночным доводом, пробел и перевод
	 *          строки оболочка до программы не доводит вовсе. Прежде описание такие
	 *          имена принимало и выводило их справкой, обещая наречие, подать
	 *          которое нельзя. Замерено 15.09.2026 аудитом
	 *
	 */
	if((param.letter != 0) && !(
		((param.letter >= '0') && (param.letter <= '9')) ||
		((param.letter >= 'A') && (param.letter <= 'Z')) ||
		((param.letter >= 'a') && (param.letter <= 'z'))
	)){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Выводим в лог сообщение о негодном коротком имени
			log::debug("Schema: short name is not alphanumeric", __PRETTY_FUNCTION__, {}, log::flag_t::WARNING);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Выводим в лог сообщение о негодном коротком имени
			log::print("Schema: short name is not alphanumeric", log::flag_t::WARNING);
		#endif
		// Выходим из метода, заведение отвечено отказом
		return false;
	}
	// Выполняем поиск описания с тем же длинным именем
	auto i = this->_names.find(param.name);
	// Если описание с таким именем уже заведено
	if(i != this->_names.end()){
		/**
		 * @brief Если короткое имя поданного описания занято ИНЫМ описанием
		 *
		 * @warning Спрос этот стоит ДО всякой правки и обязателен: без него замена
		 *          описания с занятым коротким именем принималась успехом, розыск
		 *          по знаку вёл к ЧУЖОМУ параметру, а прежнее короткое имя
		 *          заменяемого пропадало вовсе - описание при этом уверяло, что
		 *          знак у него есть. Замерено 08.09.2026 аудитом: `-h` вело к
		 *          `host`, тогда как `port` объявлял тот же знак своим
		 *
		 */
		auto letter = this->_letters.find(param.letter);
		// Если короткое имя занято описанием под ИНЫМ длинным именем
		if((param.letter != 0) && (letter != this->_letters.end()) && (letter->second != i->second)){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Выводим в лог сообщение о занятости короткого имени
				log::debug("Schema: short name '%c' is already taken", __PRETTY_FUNCTION__, {}, log::flag_t::WARNING, param.letter);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Выводим в лог сообщение о занятости короткого имени
				log::print("Schema: short name '%c' is already taken", log::flag_t::WARNING, param.letter);
			#endif
			// Выходим из метода, заведение отвечено отказом
			return false;
		}
		// Получаем описание, заведённое прежде
		param_t & current = this->_params.at(i->second);
		// Если прежнее описание несло короткое имя
		if(current.letter != 0)
			// Выполняем снятие розыска по прежнему короткому имени
			this->_letters.erase(current.letter);
		// Выполняем замену прежнего описания поданным
		current = param;
		// Если поданное описание несёт короткое имя
		if(param.letter != 0)
			// Выполняем заведение розыска по короткому имени
			this->_letters.emplace(param.letter, i->second);
		// Сообщаем, что заведение описания выполнено
		return true;
	}
	// Если короткое имя параметра уже занято иным описанием
	if((param.letter != 0) && (this->_letters.count(param.letter) > 0)){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Выводим в лог сообщение о занятости короткого имени
			log::debug("Schema: short name '%c' is already taken", __PRETTY_FUNCTION__, {}, log::flag_t::WARNING, param.letter);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Выводим в лог сообщение о занятости короткого имени
			log::print("Schema: short name '%c' is already taken", log::flag_t::WARNING, param.letter);
		#endif
		// Выходим из метода, заведение отвечено отказом
		return false;
	}
	// Выполняем заведение розыска по длинному имени
	this->_names.emplace(param.name, this->_params.size());
	// Если описание несёт короткое имя
	if(param.letter != 0)
		// Выполняем заведение розыска по короткому имени
		this->_letters.emplace(param.letter, this->_params.size());
	// Добавляем описание в контейнер описаний
	this->_params.push_back(param);
	// Сообщаем, что заведение описания выполнено
	return true;
}
/**
 * @brief Метод заведения описания ожидаемого параметра
 *
 * @param name        длинное имя параметра с разделителем звеньев
 * @param letter      короткое имя параметра одним знаком, нуль при отсутствии
 * @param value       потребность параметра в значении
 * @param description описание назначения параметра для справки
 * @return            результат заведения
 *
 */
bool awh::args::Schema::add(const string_view name, const char letter, const value_t value, const string_view description) noexcept {
	// Создаём описание ожидаемого параметра
	param_t param;
	// Устанавливаем длинное имя параметра
	param.name.assign(name);
	// Устанавливаем потребность параметра в значении
	param.value = value;
	// Устанавливаем короткое имя параметра
	param.letter = letter;
	// Устанавливаем описание назначения параметра
	param.description.assign(description);
	// Выполняем заведение собранного описания
	return this->add(param);
}
/**
 * @brief Метод извлечения описания параметра по длинному имени
 *
 * @param name длинное имя параметра
 * @return     описание параметра либо nullptr при его отсутствии
 *
 */
auto awh::args::Schema::get(const string_view name) const noexcept -> const param_t * {
	// Выполняем поиск описания по длинному имени параметра
	auto i = this->_names.find(string(name));
	// Если описание по длинному имени найдено
	if(i != this->_names.end())
		// Выводим найденное описание параметра
		return &(this->_params.at(i->second));
	// Выводим отсутствие описания параметра
	return nullptr;
}
/**
 * @brief Метод извлечения описания параметра по короткому имени
 *
 * @param letter короткое имя параметра одним знаком
 * @return       описание параметра либо nullptr при его отсутствии
 *
 */
auto awh::args::Schema::get(const char letter) const noexcept -> const param_t * {
	// Выполняем поиск описания по короткому имени параметра
	auto i = this->_letters.find(letter);
	// Если описание по короткому имени найдено
	if(i != this->_letters.end())
		// Выводим найденное описание параметра
		return &(this->_params.at(i->second));
	// Выводим отсутствие описания параметра
	return nullptr;
}
/**
 * @brief Метод разбора склейки коротких имён
 *
 * @param cluster склейка коротких имён без ведущего тире
 * @param result  контейнер разобранных длинных имён
 * @return        результат разбора
 *
 */
bool awh::args::Schema::cluster(const string_view cluster, vector <string> & result) const noexcept {
	// Выполняем очистку контейнера разобранных длинных имён
	result.clear();
	// Если склейка коротких имён пуста вовсе
	if(cluster.empty())
		// Выходим из метода, разбирать нечего
		return false;
	// Выполняем резервирование памяти под разбираемые имена
	result.reserve(cluster.length());
	// Выполняем перебор всех знаков склейки коротких имён
	for(size_t i = 0; i < cluster.length(); i++){
		// Выполняем поиск описания по короткому имени
		const param_t * param = this->get(cluster.at(i));
		/**
		 * Если знак склейки описанию неизвестен, разбор ОТКАЗЫВАЕТ ЦЕЛИКОМ: запись
		 * эта неотличима от длинного имени под одним тире, каковое запись
		 * «-name VALUE» дозволяет, и разбирать её наполовину значило бы гадать
		 */
		if(param == nullptr){
			// Выполняем очистку контейнера разобранных длинных имён
			result.clear();
			// Выходим из метода, разбор отвечен отказом
			return false;
		}
		/**
		 * Если знак склейки значения требует, разбор ОТКАЗЫВАЕТ ЦЕЛИКОМ: значение
		 * досталось бы лишь последнему знаку склейки, а прочие остались бы без него,
		 * и запись эта означала бы разное для разных знаков одной записи
		 */
		if(param->value == value_t::REQUIRED){
			// Выполняем очистку контейнера разобранных длинных имён
			result.clear();
			// Выходим из метода, разбор отвечен отказом
			return false;
		}
		// Добавляем длинное имя разобранного параметра
		result.push_back(param->name);
	}
	// Сообщаем, что разбор склейки выполнен
	return true;
}
/**
 * @brief Метод извлечения описаний всех ожидаемых параметров
 *
 * @return описания в порядке их заведения
 *
 */
auto awh::args::Schema::params() const noexcept -> const vector <param_t> & {
	// Выводим описания ожидаемых параметров
	return this->_params;
}
/**
 * @brief Метод проверки пустоты описания
 *
 * @return результат проверки
 *
 */
bool awh::args::Schema::empty() const noexcept {
	// Выводим признак пустоты описания ожидаемых параметров
	return this->_params.empty();
}
/**
 * @brief Метод сборки справки о применении
 *
 * @param multiple признак дозволенности повтора настройками сбора
 * @return         собранный текст справки
 *
 */
string awh::args::Schema::usage(const bool multiple, const size_t width) const noexcept {
	// Собираемый текст справки о применении
	string result = "";
	// Если название приложения установлено
	if(!this->_application.empty()){
		// Добавляем в справку строку применения приложения
		result.append(fmk::format("Usage: %s [OPTIONS]", this->_application.c_str()));
		// Добавляем в справку перевод строки
		result.append(1, '\n');
		// Если описание назначения приложения установлено
		if(!this->_description.empty()){
			// Добавляем в справку перевод строки
			result.append(1, '\n');
			/**
			 * Добавляем описание назначения приложения строками не шире предела
			 */
			for(const string & line : ::__awh_lines__(this->_description, width)){
				// Добавляем в справку очередную строку описания
				result.append(line);
				// Добавляем в справку перевод строки
				result.append(1, '\n');
			}
		}
	}
	// Если описаний ожидаемых параметров нет вовсе
	if(this->_params.empty())
		// Выводим собранный текст справки
		return result;
	// Собранные строки имён параметров
	vector <string> names;
	// Выполняем резервирование памяти под строки имён
	names.reserve(this->_params.size());
	// Наибольшая длина строки имени параметра
	size_t longest = 0;
	// Выполняем перебор всех описаний ожидаемых параметров
	for(auto & param : this->_params){
		// Собираемая строка имени параметра
		string name = "";
		// Если описание несёт короткое имя параметра
		if(param.letter != 0)
			// Добавляем в строку короткое имя параметра
			name.append(fmk::format("-%c, ", param.letter));
		// Добавляем в строку длинное имя параметра
		name.append("--").append(param.name);
		// Определяем потребность параметра в значении
		switch(static_cast <uint8_t> (param.value)){
			// Если значение параметру потребно непременно
			case static_cast <uint8_t> (value_t::REQUIRED):
				// Добавляем в строку обозначение потребного значения
				name.append("=VALUE");
			break;
			// Если значение параметру необязательно
			case static_cast <uint8_t> (value_t::OPTIONAL):
				// Добавляем в строку обозначение необязательного значения
				name.append("[=VALUE]");
			break;
		}
		// Число знаков собранной строки имени
		const size_t signs = ::__awh_span__(name);
		// Если длина строки имени превысила наибольшую
		if(signs > longest)
			// Запоминаем длину строки имени наибольшей
			longest = signs;
		// Добавляем собранную строку имени в контейнер
		names.push_back(::move(name));
	}
	// Добавляем в справку перевод строки
	result.append(1, '\n');
	// Добавляем в справку заголовок перечня параметров
	result.append("Options:").append(1, '\n');
	/**
	 * @brief Колонка описаний: два знака отступа, имя и два знака промежутка
	 *
	 * @note Имя длиннее трети строки колонку НЕ расширяет: такое имя выносится
	 *       на свою строку, а описание начинается со следующей. Иначе одно
	 *       длинное имя отъедало бы всю ширину, и описаниям места не оставалось
	 *
	 */
	const size_t cap = ((width > 0) ? (width / 3) : longest);
	// Ширина, отведённая имени параметра
	const size_t nameColumn = ((longest < cap) ? longest : cap);
	// Колонка, с которой начинается описание параметра
	const size_t column = 2 + nameColumn + 2;
	// Ширина, остающаяся описанию на строке
	const size_t room = ((width > column) ? (width - column) : width);
	/**
	 * Выполняем перебор всех описаний ожидаемых параметров
	 */
	for(size_t i = 0; i < this->_params.size(); i++){
		// Получаем описание ожидаемого параметра
		const param_t & param = this->_params.at(i);
		// Собираемое описание назначения параметра с признаками его подачи
		string text = param.description;
		// Если параметр обязателен к подаче
		if(param.required)
			// Добавляем в описание признак обязательности параметра
			text.append(" (required)");
		// Если параметр несёт значение по умолчанию
		if(param.preset)
			// Добавляем в описание значение параметра по умолчанию
			text.append(fmk::format(" (default: %s)", param.fallback.c_str()));
		// Если параметр дозволено подавать повторно и описанием, и настройками сбора
		if(param.multiple && multiple)
			// Добавляем в описание признак дозволенности повтора
			text.append(" (repeatable)");
		// Строки описания, перенесённые по ширине, остающейся описанию
		const vector <string> body = ::__awh_lines__(text, room);
		// Число знаков строки имени параметра
		const size_t signs = ::__awh_span__(names.at(i));
		// Если имя параметра вмещается в отведённую ему колонку
		if(signs <= nameColumn){
			// Добавляем в справку отступ и имя параметра
			result.append("  ").append(names.at(i));
			// Добавляем в справку выравнивание до колонки описаний
			result.append(column - 2 - signs, ' ');
			// Если описание параметра собрано непустым
			if(!body.empty())
				// Добавляем в справку первую строку описания
				result.append(body.front());
			// Добавляем в справку перевод строки
			result.append(1, '\n');
			/**
			 * Добавляем остальные строки описания с висячим отступом
			 */
			for(size_t j = 1; j < body.size(); j++){
				// Добавляем в справку отступ до колонки описаний
				result.append(column, ' ');
				// Добавляем в справку очередную строку описания
				result.append(body.at(j));
				// Добавляем в справку перевод строки
				result.append(1, '\n');
			}
		// Если имя параметра отведённую колонку превосходит
		} else {
			// Добавляем в справку отступ и имя параметра на своей строке
			result.append("  ").append(names.at(i)).append(1, '\n');
			/**
			 * Добавляем все строки описания с висячим отступом
			 */
			for(const string & line : body){
				// Добавляем в справку отступ до колонки описаний
				result.append(column, ' ');
				// Добавляем в справку очередную строку описания
				result.append(line);
				// Добавляем в справку перевод строки
				result.append(1, '\n');
			}
		}
	}
	// Выводим собранный текст справки
	return result;
}
/**
 * @brief Метод установки названия приложения для справки
 *
 * @param application название приложения
 * @param description описание назначения приложения
 *
 */
void awh::args::Schema::application(const string_view application, const string_view description) noexcept {
	// Устанавливаем название приложения для справки
	this->_application.assign(application);
	// Устанавливаем описание назначения приложения
	this->_description.assign(description);
}
/**
 * \~russian
 * @brief Конструктор класса Описание ожидаемых параметров запуска
 *
 * \~english
 * @brief Constructor of the class describing expected launch parameters
 *
 * \~
 */
awh::args::Schema::Schema() noexcept : _application{""}, _description{""} {}
/**
 * @brief Деструктор класса Описание ожидаемых параметров запуска
 *
 */
awh::args::Schema::~Schema() noexcept = default;

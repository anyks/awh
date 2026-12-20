/**
 * @file archive.cpp
 * @date 2026-12-07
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
 * @brief Реализация индекса архива — сериализация записей, разбор индекса и сбор корпуса имён
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартные заголовочные файлы
 */
#include <set>
#include <string>
#include <vector>
#include <utility>
#include <cstdint>
#include <cstddef>
#include <exception>
#include <algorithm>
#include <string_view>

/**
 * Подключаем заголовочные файлы проекта
 */
#include "../../../include/sys/fs.hpp"
#include "../../../include/sys/log.hpp"

/**
 * Подключаем заголовочный файл модуля
 */
#include "../../../include/cryptography/hash.hpp"

/**
 * Подключаем внутренний заголовочный файл модуля
 */
#include "internal/honey.hpp"

/**
 * Используем стандартное пространство имён
 */
using namespace std;

/**
 * @brief Основное пространство имён
 *
 */
namespace awh {
	/**
	 * @brief Пространство имён модуля honey-контейнера
	 *
	 */
	namespace honey {
		/**
		 * @brief Предельный размер корпуса имён
		 *
		 */
		static constexpr size_t NAMES_GENERATED = 0x40000;
		/**
		 * @brief Издание индекса архива
		 *
		 */
		static constexpr string_view INDEX_VERSION = "1";
		/**
		 * @brief Признак начала индекса архива
		 *
		 */
		static constexpr string_view INDEX_MARK = "A-HONEY-INDEX";
		/**
		 * @brief Шестнадцатеричные знаки записи
		 *
		 */
		static constexpr string_view HEX = "0123456789ABCDEF";
		/**
		 * @brief Признак привязки модели к корпусу имён
		 *
		 */
		static constexpr string_view NAMES_MARKER = "awh::honey::names:v1";
		/**
		 * @brief Слова генератора имён
		 *
		 */
		static constexpr string_view WORDS[16] = {
			"report", "backup", "invoice", "contract",
			"photo", "notes", "budget", "draft",
			"archive", "export", "import", "ledger",
			"manual", "order", "plan", "scan"
		};
		/**
		 * @brief Расширения генератора имён
		 *
		 */
		static constexpr string_view EXTENSIONS[8] = {
			"txt", "dat", "log", "pdf",
			"png", "jpg", "csv", "bin"
		};

		/**
		 * @brief Функция получения очередного числа генератора псевдослучайных чисел
		 *
		 * @param state состояние генератора псевдослучайных чисел
		 * @return      очередное число генератора
		 *
		 */
		static constexpr uint64_t next(uint64_t & state) noexcept {
			// Сдвигаем состояние генератора влево
			state ^= (state << 13);
			// Сдвигаем состояние генератора вправо
			state ^= (state >> 7);
			// Сдвигаем состояние генератора влево ещё раз
			state ^= (state << 17);
			// Выводим очередное число генератора
			return state;
		}
		/**
		 * @brief Функция экранирования строки индекса
		 *
		 * @details Экранируются октеты вне печатного диапазона и служебные знаки разбора,
		 *          поэтому сериализованный индекс остаётся валидным UTF-8 при любом имени.
		 *
		 * @param source исходная строка
		 * @param result экранированная строка
		 *
		 */
		static __AWH_INLINE__ void escape(const string & source, string & result) noexcept {
			// Очищаем экранированную строку
			result.clear();
			// Резервируем место под экранированную строку
			result.reserve(source.size());
			/**
			 * Перебираем октеты исходной строки
			 */
			for(const uint8_t octet : source){
				// Если октет печатный и служебным знаком не является
				if((octet >= 0x20) && (octet <= 0x7E) && (octet != '%') && (octet != '\t') && (octet != '\n') && (octet != '\r'))
					// Дописываем октет как есть
					result.push_back(static_cast <char> (octet));
				// Иначе октет экранируется
				else {
					// Дописываем знак процента
					result.push_back('%');
					// Дописываем старший разряд октета
					result.push_back(HEX[(octet >> 4) & 0x0F]);
					// Дописываем младший разряд октета
					result.push_back(HEX[octet & 0x0F]);
				}
			}
		}
		/**
		 * @brief Функция снятия экранирования строки индекса
		 *
		 * @param source экранированная строка
		 * @param result исходная строка
		 * @return       признак того, что экранирование снято
		 *
		 */
		static __AWH_INLINE__  bool unescape(const string & source, string & result) noexcept {
			// Очищаем исходную строку
			result.clear();
			// Резервируем место под исходную строку
			result.reserve(source.size());
			// Позиция очередного октета
			size_t position = 0;
			/**
			 * Перебираем октеты экранированной строки
			 */
			while(position < source.size()){
				// Очередной знак экранированной строки
				const uint8_t octet = static_cast <uint8_t> (source[position]);
				// Если знак не является началом экранированного октета
				if(octet != '%')
					// Дописываем октет как есть
					result.push_back(static_cast <char> (octet));
				// Иначе октет записан экранированно
				else {
					// Если за знаком процента нет двух разрядов
					if((position + 2) >= source.size())
						// Снять экранирование нельзя
						return false;
					// Старший разряд октета
					const size_t high = HEX.find(source[position + 1]);
					// Младший разряд октета
					const size_t low = HEX.find(source[position + 2]);
					// Если разряды октета не шестнадцатеричные
					if((high == string_view::npos) || (low == string_view::npos))
						// Снять экранирование нельзя
						return false;
					// Дописываем октет
					result.push_back(static_cast <char> ((high << 4) | low));
					// Смещаемся на длину записи октета
					position += 2;
				}
				// Переходим к следующему знаку
				position++;
			}
			// Экранирование снято
			return true;
		}
		/**
		 * @brief Функция перевода строки в шестнадцатеричную запись
		 *
		 * @param source исходная строка
		 * @param result шестнадцатеричная запись строки
		 *
		 */
		static __AWH_INLINE__ void hex(const string & source, string & result) noexcept {
			// Очищаем шестнадцатеричную запись
			result.clear();
			// Резервируем место под шестнадцатеричную запись
			result.reserve(source.size() * 2);
			/**
			 * Перебираем октеты исходной строки
			 */
			for(const uint8_t octet : source){
				// Дописываем старший разряд октета
				result.push_back(HEX[(octet >> 4) & 0x0F]);
				// Дописываем младший разряд октета
				result.push_back(HEX[octet & 0x0F]);
			}
		}
		/**
		 * @brief Функция разбора шестнадцатеричной записи строки
		 *
		 * @param source шестнадцатеричная запись строки
		 * @param result исходная строка
		 * @return       признак того, что запись разобрана
		 *
		 */
		static __AWH_INLINE__ bool unhex(const string & source, string & result) noexcept {
			// Очищаем исходную строку
			result.clear();
			// Если длина записи нечётная
			if((source.size() % 2) != 0)
				// Разобрать запись нельзя
				return false;
			// Резервируем место под исходную строку
			result.reserve(source.size() / 2);
			/**
			 * Перебираем пары разрядов записи
			 */
			for(size_t position = 0; position < source.size(); position += 2){
				// Старший разряд октета
				const size_t high = HEX.find(source[position]);
				// Младший разряд октета
				const size_t low = HEX.find(source[position + 1]);
				// Если разряды октета не шестнадцатеричные
				if((high == string_view::npos) || (low == string_view::npos))
					// Разобрать запись нельзя
					return false;
				// Дописываем октет
				result.push_back(static_cast <char> ((high << 4) | low));
			}
			// Запись разобрана
			return true;
		}
		/**
		 * @brief Функция записи числа в восьмеричной записи
		 *
		 * @param value  число
		 * @param result восьмеричная запись числа
		 *
		 */
		static __AWH_INLINE__ void octal(uint32_t value, string & result) noexcept {
			// Очищаем восьмеричную запись
			result.clear();
			// Разряды восьмеричной записи
			char digits[16];
			// Число записанных разрядов
			size_t count = 0;
			/**
			 * Перебираем разряды числа, пока оно не исчерпано
			 */
			do {
				// Записываем младший разряд
				digits[count++] = static_cast <char> ('0' + (value & 0x07));
				// Отбрасываем младший разряд
				value >>= 3;
			/**
			 * Продолжаем перебор дальше
			 */
			} while(value != 0);
			/**
			 * Перебираем разряды от старшего к младшему
			 */
			while(count > 0)
				// Дописываем очередной разряд
				result.push_back(digits[--count]);
		}
		/**
		 * @brief Функция разбора числа в десятичной записи
		 *
		 * @param source десятичная запись числа
		 * @param value  число
		 * @return       признак того, что число разобрано
		 *
		 */
		static __AWH_INLINE__ bool decimal(const string & source, uint64_t & value) noexcept {
			// Если разбирать нечего
			if(source.empty())
				// Разобрать число нельзя
				return false;
			// Значение числа
			uint64_t result = 0;
			/**
			 * Перебираем знаки записи числа
			 */
			for(const char sign : source){
				// Если знак цифрой не является
				if((sign < '0') || (sign > '9'))
					// Разобрать число нельзя
					return false;
				// Очередной разряд числа
				const uint64_t digit = static_cast <uint64_t> (sign - '0');
				// Если число переполняется
				if(result > ((static_cast <uint64_t> (-1) - digit) / 10))
					// Разобрать число нельзя
					return false;
				// Дописываем разряд
				result = ((result * 10) + digit);
			}
			// Записываем значение числа
			value = result;
			// Число разобрано
			return true;
		}
		/**
		 * @brief Функция разбора числа в восьмеричной записи
		 *
		 * @param source восьмеричная запись числа
		 * @param value  число
		 * @return       признак того, что число разобрано
		 *
		 */
		static __AWH_INLINE__ bool octal(const string & source, uint32_t & value) noexcept {
			// Если разбирать нечего
			if(source.empty())
				// Разобрать число нельзя
				return false;
			// Значение числа
			uint32_t result = 0;
			/**
			 * Перебираем знаки записи числа
			 */
			for(const char sign : source){
				// Если знак восьмеричной цифрой не является
				if((sign < '0') || (sign > '7'))
					// Разобрать число нельзя
					return false;
				// Очередной разряд числа
				const uint32_t digit = static_cast <uint32_t> (sign - '0');
				// Если число переполняется
				if(result > ((static_cast <uint32_t> (-1) - digit) / 8))
					// Разобрать число нельзя
					return false;
				// Дописываем разряд
				result = ((result * 8) + digit);
			}
			// Записываем значение числа
			value = result;
			// Число разобрано
			return true;
		}
		/**
		 * @brief Функция получения имени записи из пути
		 *
		 * @param path путь записи
		 * @return     имя записи
		 *
		 */
		static __AWH_INLINE__ string_view base(string_view path) noexcept {
			// Позиция последнего разделителя пути
			const size_t place = path.rfind('/');
			// Если разделителя в пути нет
			if(place == string_view::npos)
				// Выводим путь целиком
				return path;
			// Выводим имя за последним разделителем
			return path.substr(place + 1);
		}
		/**
		 * @brief Функция разбиения строки по разделителю
		 *
		 * @param source     исходная строка
		 * @param delimiter  знак разделителя
		 * @param parts      части строки
		 *
		 */
		static __AWH_INLINE__ void split(const string & source, const char delimiter, vector <string> & parts) noexcept {
			// Очищаем части строки
			parts.clear();
			// Начало очередной части
			size_t begin = 0;
			/**
			 * Перебираем знаки исходной строки
			 */
			for(size_t position = 0; position < source.size(); position++){
				// Если знак является разделителем
				if(source[position] == delimiter){
					// Добавляем очередную часть
					parts.emplace_back(source.substr(begin, position - begin));
					// Смещаем начало очередной части
					begin = (position + 1);
				}
			}
			// Добавляем последнюю часть
			parts.emplace_back(source.substr(begin));
		}

		/**
		 * @brief Функция получения числа чанков содержимого файла
		 *
		 * @param size размер содержимого файла в октетах
		 * @return     число чанков содержимого файла
		 *
		 */
		uint64_t chunks(const uint64_t size) noexcept {
			// Если содержимого нет
			if(size == 0)
				// Чанков нет
				return 0;
			// Выводим число чанков содержимого
			return (((size - 1) / CHUNK) + 1);
		}
		/**
		 * @brief Функция сериализации индекса архива
		 *
		 * @details Индекс пишется текстом в кодировке UTF-8, чтобы его можно было кодировать
		 *          текстовым профилем модели. Октеты вне печатного диапазона и служебные
		 *          символы экранируются, поэтому индекс валидным UTF-8 остаётся при любом имени.
		 *
		 * @param entries записи индекса архива
		 * @param data    буфер сериализованного индекса
		 * @return        признак того, что индекс сериализован
		 *
		 */
		bool index(const vector <entry_t> & entries, vector <uint8_t> & data) noexcept {
			// Результат сериализации индекса
			bool result = false;
			// Очищаем буфер индекса
			data.clear();
			/**
			 * Выполняем перехват ошибок
			 */
			try {
				// Текст индекса
				string text = "";
				// Признак начала индекса
				text.append(INDEX_MARK);
				// Разделитель признака и издания
				text.push_back(' ');
				// Издание индекса
				text.append(INDEX_VERSION);
				// Конец строки
				text.push_back('\n');
				// Число записей индекса
				text.append(::to_string(entries.size()));
				// Конец строки
				text.push_back('\n');
				/**
				 * Перебираем записи индекса
				 */
				for(const entry_t & entry : entries){
					// Экранированное имя записи
					string name = "";
					// Восьмеричная запись прав доступа
					string mode = "";
					// Экранированное имя владельца
					string user = "";
					// Экранированное имя группы
					string group = "";
					// Запись расширенных атрибутов
					string attrs = "";
					// Экранируем имена
					escape(entry.user, user);
					escape(entry.name, name);
					escape(entry.group, group);
					// Записываем права доступа
					octal(entry.mode, mode);
					/**
					 * Перебираем расширенные атрибуты записи
					 */
					for(size_t i = 0; i < entry.xattrs.size(); i++){
						// Экранированный ключ атрибута
						string key = "";
						// Шестнадцатеричная запись значения атрибута
						string value = "";
						// Экранируем ключ атрибута
						escape(entry.xattrs[i].first, key);
						// Переводим значение атрибута в шестнадцатеричную запись
						hex(entry.xattrs[i].second, value);
						// Если атрибут не первый
						if(i > 0)
							// Дописываем разделитель атрибутов
							attrs.push_back(',');
						// Дописываем ключ атрибута
						attrs.append(key);
						// Дописываем знак равенства
						attrs.push_back('=');
						// Дописываем значение атрибута
						attrs.append(value);
					}
					// Дописываем порядковый номер записи
					text.append(::to_string(entry.ordinal));
					// Дописываем разделитель полей
					text.push_back('\t');
					// Дописываем тип записи
					text.push_back((entry.directory ? 'd' : 'f'));
					// Дописываем разделитель полей
					text.push_back('\t');
					// Дописываем права доступа
					text.append(mode);
					// Дописываем разделитель полей
					text.push_back('\t');
					// Дописываем время изменения
					text.append(::to_string(entry.mtime));
					// Дописываем разделитель полей
					text.push_back('\t');
					// Дописываем размер содержимого
					text.append(::to_string(entry.size));
					// Дописываем разделитель полей
					text.push_back('\t');
					// Дописываем число чанков содержимого
					text.append(::to_string(entry.chunks));
					// Дописываем разделитель полей
					text.push_back('\t');
					// Дописываем имя владельца
					text.append(user);
					// Дописываем разделитель полей
					text.push_back('\t');
					// Дописываем имя группы
					text.append(group);
					// Дописываем разделитель полей
					text.push_back('\t');
					// Дописываем расширенные атрибуты
					text.append(attrs);
					// Дописываем разделитель полей
					text.push_back('\t');
					// Дописываем имя записи
					text.append(name);
					// Конец строки
					text.push_back('\n');
				}
				// Записываем сериализованный индекс
				data.assign(text.begin(), text.end());
				// Сериализация индекса удалась
				result = true;
			/**
			 * Если возникает ошибка
			 */
			} catch(const exception & error) {
				// Очищаем буфер индекса
				data.clear();
				// Снимаем признак сериализованного индекса
				result = false;
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в журнал
					log::debug("%s", __PRETTY_FUNCTION__, {entries.size()}, log::flag_t::CRITICAL, error.what());
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в журнал
					log::print("%s", log::flag_t::CRITICAL, error.what());
				#endif
			}
			// Выводим результат
			return result;
		}
		/**
		 * @brief Функция разбора индекса архива
		 *
		 * @param data    буфер сериализованного индекса
		 * @param entries записи индекса архива
		 * @return        признак того, что индекс разобран
		 *
		 */
		bool parse(const vector <uint8_t> & data, vector <entry_t> & entries) noexcept {
			// Результат разбора индекса
			bool result = false;
			// Очищаем записи индекса
			entries.clear();
			/**
			 * Выполняем перехват ошибок
			 */
			try {
				// Строки индекса
				vector <string> lines;
				// Текст индекса
				const string text(data.begin(), data.end());
				// Разбиваем индекс на строки
				split(text, '\n', lines);
				// Если индекс не заканчивается пустой строкой либо строк слишком мало
				if((lines.size() < 3) || !lines.back().empty())
					// Разобрать индекс нельзя
					return false;
				// Признак начала индекса
				string mark(INDEX_MARK);
				// Издание индекса
				string version(INDEX_VERSION);
				// Ожидаемая первая строка индекса
				const string head = (mark + " " + version);
				// Если первая строка индекса не совпала
				if(lines[0] != head)
					// Разобрать индекс нельзя
					return false;
				// Число записей индекса
				uint64_t count = 0;
				// Если число записей не разобрано
				if(!decimal(lines[1], count))
					// Разобрать индекс нельзя
					return false;
				// Если число строк индекса числу записей не соответствует
				if((lines.size() - 3) != count)
					// Разобрать индекс нельзя
					return false;
				/**
				 * Перебираем строки записей индекса
				 */
				for(size_t i = 2; i < (lines.size() - 1); i++){
					// Поля очередной записи
					vector <string> fields;
					// Разбиваем запись на поля
					split(lines[i], '\t', fields);
					// Если полей в записи не десять
					if(fields.size() != 10)
						// Разобрать индекс нельзя
						return false;
					// Очередная запись индекса
					entry_t entry;
					// Разбираем порядковый номер записи
					if(!decimal(fields[0], entry.ordinal))
						// Разобрать индекс нельзя
						return false;
					// Если тип записи не каталог и не файл
					if((fields[1] != "d") && (fields[1] != "f"))
						// Разобрать индекс нельзя
						return false;
					// Признак каталога
					entry.directory = (fields[1] == "d");
					// Разбираем права доступа
					if(!octal(fields[2], entry.mode))
						// Разобрать индекс нельзя
						return false;
					// Разбираем время изменения
					if(!decimal(fields[3], entry.mtime))
						// Разобрать индекс нельзя
						return false;
					// Разбираем размер содержимого
					if(!decimal(fields[4], entry.size))
						// Разобрать индекс нельзя
						return false;
					// Разбираем число чанков содержимого
					if(!decimal(fields[5], entry.chunks))
						// Разобрать индекс нельзя
						return false;
					// Снимаем экранирование имени владельца
					if(!unescape(fields[6], entry.user))
						// Разобрать индекс нельзя
						return false;
					// Снимаем экранирование имени группы
					if(!unescape(fields[7], entry.group))
						// Разобрать индекс нельзя
						return false;
					// Снимаем экранирование имени записи
					if(!unescape(fields[9], entry.name))
						// Разобрать индекс нельзя
						return false;
					// Если расширенные атрибуты записи есть
					if(!fields[8].empty()){
						// Записи расширенных атрибутов
						vector <string> attrs;
						// Разбиваем атрибуты по разделителю
						split(fields[8], ',', attrs);
						/**
						 * Перебираем записи расширенных атрибутов
						 */
						for(const string & record : attrs){
							// Позиция знака равенства
							const size_t place = record.find('=');
							// Если знака равенства в записи нет
							if(place == string::npos)
								// Разобрать индекс нельзя
								return false;
							// Ключ атрибута
							string key = "";
							// Значение атрибута
							string value = "";
							// Снимаем экранирование ключа атрибута
							if(!unescape(record.substr(0, place), key))
								// Разобрать индекс нельзя
								return false;
							// Разбираем шестнадцатеричную запись значения атрибута
							if(!unhex(record.substr(place + 1), value))
								// Разобрать индекс нельзя
								return false;
							// Добавляем расширенный атрибут записи
							entry.xattrs.emplace_back(key, value);
						}
					}
					// Добавляем разобранную запись индекса
					entries.push_back(entry);
				}
				// Разбор индекса удался
				result = true;
			/**
			 * Если возникает ошибка
			 */
			} catch(const exception & error) {
				// Очищаем записи индекса
				entries.clear();
				// Снимаем признак разобранного индекса
				result = false;
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в журнал
					log::debug("%s", __PRETTY_FUNCTION__, {data.size()}, log::flag_t::CRITICAL, error.what());
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в журнал
					log::print("%s", log::flag_t::CRITICAL, error.what());
				#endif
			}
			// Выводим результат
			return result;
		}
		/**
		 * @brief Функция сбора корпуса имён
		 *
		 * @details Корпус имён собирается обходом файловой системы, а при отсутствии пути
		 *          генерируется детерминированно. Имена сортируются, поэтому привязка модели
		 *          к корпусу воспроизводима.
		 *
		 * @param path    путь каталога либо файла, из которого берутся имена
		 * @param data    буфер корпуса имён
		 * @param binding хэш привязки модели к корпусу
		 * @return        признак того, что корпус имён собран
		 *
		 */
		bool names(string_view path, vector <uint8_t> & data, uint64_t & binding) noexcept {
			// Результат сбора корпуса имён
			bool result = false;
			// Сбрасываем привязку модели к корпусу
			binding = 0;
			// Очищаем корпус имён
			data.clear();
			/**
			 * Выполняем перехват ошибок
			 */
			try {
				// Множество собранных имён: порядок обхода не воспроизводим
				std::set <string> unique;
				// Если путь сбора имён указан пользователем
				if(!path.empty()){
					// Тип объекта файловой системы по указанному пути
					const fs::type_t kind = fs::type(path);
					// Если по указанному пути лежит каталог
					if(kind == fs::type_t::DIR){
						// Обходим каталог вместе со всеми подкаталогами
						fs::walkdir(path, "", true, [&unique](const fs::type_t, string_view address) noexcept -> bool {
							// Имя найденной записи
							const string_view name = base(address);
							// Если имя записи не пусто
							if(!name.empty())
								// Добавляем имя записи в множество
								unique.emplace(name);
							// Продолжаем обход дерева
							return true;
						});
					// Если по указанному пути лежит физический файл
					} else if(kind == fs::type_t::FILE) {
						// Имя указанного файла
						const string_view name = base(path);
						// Если имя файла не пусто
						if(!name.empty())
							// Добавляем имя файла в множество
							unique.emplace(name);
					}
				}
				// Текст корпуса имён
				string text = "";
				/**
				 * Перебираем собранные имена
				 */
				for(const string & name : unique){
					// Экранированное имя записи
					string escaped;
					// Экранируем имя записи
					escape(name, escaped);
					// Дописываем имя записи
					text.append(escaped);
					// Конец строки
					text.push_back('\n');
				}
				// Если корпус имён не наполнен и путь не указан
				if(text.empty() && path.empty()){
					// Состояние генератора имён
					uint64_t state = 0x243F6A8885A308D3;
					/**
					 * Наполняем корпус имён, пока предел не достигнут
					 */
					while(text.size() < NAMES_GENERATED){
						// Получаем очередное число генератора имён
						const uint64_t value = next(state);
						// Число имени
						const uint64_t number = ((value >> 16) % 100000);
						// Слово имени
						const string_view word = WORDS[static_cast <size_t> (value & 0x0F)];
						// Расширение имени
						const string_view extension = EXTENSIONS[static_cast <size_t> ((value >> 8) & 0x07)];
						// Очередное имя
						const string name = (string(word) + to_string(number) + "." + string(extension));
						// Экранированное имя записи
						string escaped;
						// Экранируем имя записи
						escape(name, escaped);
						// Дописываем имя записи
						text.append(escaped);
						// Конец строки
						text.push_back('\n');
					}
				}
				// Если корпус имён пуст
				if(text.empty())
					// Собрать корпус имён нельзя
					return false;
				// Записываем корпус имён
				data.assign(text.begin(), text.end());
				// Хэш привязки модели к корпусу имён
				hash_t hash;
				// Добавляем признак привязки в хэш
				hash.update(NAMES_MARKER.data(), NAMES_MARKER.size());
				// Добавляем корпус имён в хэш
				hash.update(data.data(), data.size());
				// Формируем привязку модели к корпусу имён
				binding = hash.digest();
				// Сбор корпуса имён удался
				result = true;
			/**
			 * Если возникает ошибка
			 */
			} catch(const exception & error) {
				// Очищаем корпус имён
				data.clear();
				// Сбрасываем привязку модели к корпусу
				binding = 0;
				// Снимаем признак собранного корпуса имён
				result = false;
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в журнал
					log::debug("%s", __PRETTY_FUNCTION__, {path, data.size(), binding}, log::flag_t::CRITICAL, error.what());
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в журнал
					log::print("%s", log::flag_t::CRITICAL, error.what());
				#endif
			}
			// Выводим результат
			return result;
		}
	};
};

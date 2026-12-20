/**
 * @file corpus.cpp
 * @date 2026-12-04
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
 * @brief Реализация сбора корпуса обманки — обход файловой системы, отсев жёстких ссылок,
 *        наполнение до предела и воспроизводимая привязка модели к корпусу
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
		 * @brief Размер блока чтения файла корпуса
		 *
		 */
		static constexpr size_t BLOCK = 0x10000;
		/**
		 * @brief Начальное состояние генератора автоматически создаваемого корпуса
		 *
		 */
		static constexpr uint64_t SEED = 0x9E3779B97F4A7C15;
		/**
		 * @brief Метка привязки модели к корпусу
		 *
		 * @details Метка входит в хэш привязки затем, чтобы привязка чужого корпуса не совпала
		 *          с привязкой нашего: два разных по смыслу набора данных не должны давать
		 *          одно и то же значение
		 *
		 */
		static constexpr string_view MARKER = "awh::honey::corpus:v1";

		/**
		 * @brief Функция получения очередного числа генератора псевдослучайных чисел
		 *
		 * @param state состояние генератора псевдослучайных чисел
		 * @return      очередное число генератора
		 *
		 */
		static constexpr uint64_t next(uint64_t & state) noexcept {
			// Сдвигаем состояние генератора
			state ^= (state << 13);
			// Сдвигаем состояние генератора
			state ^= (state >> 7);
			// Сдвигаем состояние генератора
			state ^= (state << 17);
			// Выводим очередное число генератора
			return state;
		}
		/**
		 * @brief Функция кодирования кодовой точки в октеты UTF-8
		 *
		 * @param point  кодовая точка символа
		 * @param buffer буфер октетов символа, не менее четырёх октетов
		 * @return       число октетов символа
		 *
		 */
		static __AWH_INLINE__ size_t utf8(const uint32_t point, uint8_t * buffer) noexcept {
			// Если кодовая точка помещается в один октет
			if(point < 0x80){
				// Записываем октет символа
				buffer[0] = static_cast <uint8_t> (point);
				// Выводим размер символа
				return 1;
			}
			// Если кодовая точка помещается в два октета
			if(point < 0x800){
				// Записываем старший октет символа
				buffer[0] = static_cast <uint8_t> (0xC0 | (point >> 6));
				// Записываем младший октет символа
				buffer[1] = static_cast <uint8_t> (0x80 | (point & 0x3F));
				// Выводим размер символа
				return 2;
			}
			// Если кодовая точка помещается в три октета
			if(point < 0x10000){
				// Записываем старший октет символа
				buffer[0] = static_cast <uint8_t> (0xE0 | (point >> 12));
				// Записываем средний октет символа
				buffer[1] = static_cast <uint8_t> (0x80 | ((point >> 6) & 0x3F));
				// Записываем младший октет символа
				buffer[2] = static_cast <uint8_t> (0x80 | (point & 0x3F));
				// Выводим размер символа
				return 3;
			}
			// Записываем старший октет символа
			buffer[0] = static_cast <uint8_t> (0xF0 | (point >> 18));
			// Записываем второй октет символа
			buffer[1] = static_cast <uint8_t> (0x80 | ((point >> 12) & 0x3F));
			// Записываем третий октет символа
			buffer[2] = static_cast <uint8_t> (0x80 | ((point >> 6) & 0x3F));
			// Записываем младший октет символа
			buffer[3] = static_cast <uint8_t> (0x80 | (point & 0x3F));
			// Выводим размер символа
			return 4;
		}
		/**
		 * @brief Функция создания двоичного корпуса обманки
		 *
		 * @details Корпус создаётся тогда, когда пользователь не указал ни файла, ни каталога.
		 *          Наполнение воспроизводимо: привязка модели к корпусу обязана совпадать на любой
		 *          машине, поэтому генератор берёт фиксированное начальное состояние.
		 *
		 * @param data буфер данных корпуса
		 *
		 */
		static __AWH_INLINE__ void generateBinary(vector <uint8_t> & data) noexcept {
			// Состояние генератора псевдослучайных октетов
			uint64_t state = SEED;
			// Резервируем место под автоматически создаваемый корпус
			data.reserve(GENERATED);
			/**
			 * Перебираем все октеты автоматически создаваемого корпуса
			 */
			for(size_t i = 0; i < GENERATED; i++){
				// Получаем очередное число генератора псевдослучайных октетов
				const uint64_t value = next(state);
				// Добавляем октет в корпус
				data.emplace_back(static_cast <uint8_t> (value >> 24));
			}
		}
		/**
		 * @brief Функция создания текстового корпуса обманки
		 *
		 * @details Текстовый корпус обязан сам быть валидным UTF-8: иначе модель, обученная на нём,
		 *          давала бы вывод, который различитель отделяет от настоящих текстов сразу.
		 *          Поэтому корпус набирается из кодовых точек, а не из октетов: латиница с пробелами
		 *          и знаками препинания, кириллица, иероглифы и символы за пределами основной
		 *          плоскости. Символ, который в остаток корпуса не помещается, заменяется пробелами
		 *          до конца: обрезанного символа в корпусе не остаётся.
		 *
		 * @param data буфер данных корпуса
		 *
		 */
		static __AWH_INLINE__ void generateText(vector <uint8_t> & data) noexcept {
			// Состояние генератора кодовых точек
			uint64_t state = SEED;
			// Резервируем место под автоматически создаваемый корпус
			data.reserve(GENERATED);
			/**
			 * Наполняем корпус, пока он не достигнет размера автоматически создаваемого корпуса
			 */
			while(data.size() < GENERATED){
				// Класс очередного символа
				const uint32_t kind = static_cast <uint32_t> ((next(state) >> 60) & 0x0F);
				// Кодовая точка очередного символа
				uint32_t point = 0;
				// Если символ есть октет ASCII
				if(kind < 0x0A){
					// Очередное число генератора для выбора октета
					const uint64_t value = next(state);
					// Если символ есть пробел
					if((value & 0x07) == 0)
						// Кодовая точка пробела
						point = 0x20;
					// Если символ есть цифра
					else if(((value >> 3) & 0x0F) == 0)
						// Кодовая точка цифры
						point = (0x30 + static_cast <uint32_t> ((value >> 8) % 0x0A));
					// Если символ есть заглавная латинская буква
					else if(((value >> 3) & 0x0F) == 1)
						// Кодовая точка заглавной латинской буквы
						point = (0x41 + static_cast <uint32_t> ((value >> 8) % 0x1A));
					// Кодовая точка строчной латинской буквы
					else point = (0x61 + static_cast <uint32_t> ((value >> 8) % 0x1A));
				// Если символ есть буква кириллицы
				} else if(kind < 0x0E)
					// Кодовая точка буквы кириллицы
					point = (0x0410 + static_cast <uint32_t> (next(state) % 0x40));
				// Если символ есть иероглиф
				else if(kind == 0x0E)
					// Кодовая точка иероглифа
					point = (0x4E00 + static_cast <uint32_t> (next(state) % 0x80));
				// Кодовая точка символа за пределами основной плоскости
				else point = (0x1F300 + static_cast <uint32_t> (next(state) % 0x300));
				// Буфер октетов очередного символа
				uint8_t buffer[4];
				// Число октетов очередного символа
				const size_t size = utf8(point, buffer);
				// Если символ помещается в остаток корпуса
				if((data.size() + size) <= GENERATED)
					// Добавляем октеты символа в корпус
					data.insert(data.end(), buffer, buffer + size);
				// Дополняем корпус пробелами до размера автоматически создаваемого корпуса
				else data.insert(data.end(), (GENERATED - data.size()), 0x20);
			}
		}
		/**
		 * @brief Функция сбора корпуса обманки
		 *
		 * @details Корпус набирается только из файлов обманки: модель обучается на нём и никогда
		 *          не видит груз. Пути файлов сортируются, чтобы порядок обхода файловой системы
		 *          не влиял на состав корпуса, а жёсткие ссылки на одну и ту же запись отсеиваются
		 *          по номеру записи. Наполнение идёт до предела, дальше файлы не читаются.
		 *          Если путь не указан, корпус создаётся автоматически и воспроизводимо, причём
		 *          наполнение его зависит от профиля модели.
		 *
		 * @param profile профиль модели
		 * @param path    путь к каталогу или файлу корпуса, пустая строка - автогенерация
		 * @param data    буфер данных корпуса
		 * @param binding хэш привязки модели к корпусу
		 * @return        признак того, что корпус собран
		 *
		 */
		bool corpus(const profile_t profile, string_view path, vector <uint8_t> & data, uint64_t & binding) noexcept {
			// Результат сбора корпуса обманки
			bool result = false;
			// Сбрасываем привязку модели к корпусу
			binding = 0;
			// Очищаем корпус
			data.clear();
			/**
			 * Выполняем перехват ошибок
			 */
			try {
				// Список путей файлов корпуса
				vector <string> paths;
				// Список размеров файлов корпуса
				vector <uint64_t> lengths;
				// Если путь корпуса указан пользователем
				if(!path.empty()){
					// Список найденных путей файлов корпуса
					vector <string> found;
					// Тип объекта файловой системы по указанному пути
					const fs::type_t kind = fs::type(path);
					// Если по указанному пути лежит каталог
					if(kind == fs::type_t::DIR){
						// Обходим каталог вместе со всеми подкаталогами
						fs::walkdir(path, "", true, [&found](const fs::type_t type, string_view address) noexcept -> bool {
							// Если найден физический файл
							if(type == fs::type_t::FILE)
								// Добавляем путь файла в список найденных
								found.emplace_back(address);
							// Продолжаем обход дерева
							return true;
						});
					// Если по указанному пути лежит физический файл
					} else if(kind == fs::type_t::FILE)
						// Добавляем путь файла в список найденных
						found.emplace_back(path);
					// Сортируем найденные пути: порядок обхода не воспроизводим
					::sort(found.begin(), found.end());
					// Множество уже принятых записей файловой системы
					set <pair <uint64_t, uint64_t>> records;
					/**
					 * Перебираем все найденные пути файлов корпуса
					 */
					for(size_t i = 0; i < found.size(); i++){
						// Получаем сведения о записи файловой системы
						const fs::inode_t record = fs::inode(found[i]);
						// Если запись уже принята под другим именем
						if((record.ino != 0) && !records.emplace(record.dev, record.ino).second)
							// Пропускаем жёсткую ссылку на уже принятый файл
							continue;
						// Добавляем путь файла в список корпуса
						paths.emplace_back(found[i]);
					}
					/**
					 * Перебираем все файлы корпуса
					 */
					for(size_t i = 0; i < paths.size(); i++){
						// Размер очередного файла корпуса
						uint64_t length = 0;
						// Читаем файл блоками
						fs::readfile(paths[i], BLOCK, [&data, &length](const void * buffer, const size_t size) noexcept -> void {
							// Число октетов, которые корпус ещё может принять
							const size_t rest = ((data.size() < CORPUS_LIMIT) ? (CORPUS_LIMIT - data.size()) : 0);
							// Число октетов, принимаемых из блока
							const size_t accept = ((size < rest) ? size : rest);
							// Если блок принимается в корпус
							if(accept > 0)
								// Добавляем принятые октеты в корпус
								data.insert(data.end(), static_cast <const uint8_t *> (buffer), static_cast <const uint8_t *> (buffer) + accept);
							// Увеличиваем размер файла на размер блока
							length += size;
						});
						// Запоминаем размер файла корпуса
						lengths.emplace_back(length);
						// Если корпус наполнен до предела
						if(data.size() >= CORPUS_LIMIT)
							// Дальше файлы не читаем
							break;
					}
				// Если путь корпуса не указан
				} else {
					// Если профиль модели текстовый
					if(profile == profile_t::TEXT)
						// Создаём текстовый корпус обманки
						generateText(data);
					// Создаём двоичный корпус обманки
					else generateBinary(data);
				}
				// Если корпус наполнен
				if((result = !data.empty())){
					// Объект хэширования привязки модели к корпусу
					hash_t hash;
					// Добавляем метку привязки в хэш
					hash.update(MARKER.data(), MARKER.size());
					// Добавляем профиль модели в хэш
					hash.update(&profile, sizeof(profile));
					/**
					 * Перебираем все прочитанные файлы корпуса
					 */
					for(size_t i = 0; i < lengths.size(); i++){
						// Добавляем путь файла в хэш
						hash.update(paths[i].data(), paths[i].size());
						// Добавляем размер файла в хэш
						hash.update(&lengths[i], sizeof(lengths[i]));
					}
					// Добавляем данные корпуса в хэш
					hash.update(data.data(), data.size());
					// Формируем привязку модели к корпусу
					binding = hash.digest();
				}
			/**
			 * Если возникает ошибка
			 */
			} catch(const exception & error) {
				// Очищаем корпус
				data.clear();
				// Сбрасываем привязку модели к корпусу
				binding = 0;
				// Снимаем признак собранного корпуса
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

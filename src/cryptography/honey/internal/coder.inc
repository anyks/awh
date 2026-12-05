/**
 * @file coder.inc
 * @date 2026-12-05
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
 * @brief Внутренние помощники range-кодера honey-контейнера — состояние кодера и декодера, шаг
 *        разбиения интервала по вероятности узла и нормализация интервала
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
#include <cstdint>
#include <cstddef>

/**
 * Подключаем заголовочные файлы проекта
 */
#include "honey.hpp"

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
		 * @brief Нижняя граница размера интервала, при которой выполняется нормализация
		 *
		 * @details Интервал держится не уже этой границы затем, чтобы обе ветви разбиения
		 *          всегда оставались непустыми: при границе в 24 разряда младшая из ветвей
		 *          никогда не вырождается в нуль.
		 *
		 */
		static constexpr uint32_t TOP = 0x01000000;
		/**
		 * @brief Маска младших разрядов накопленного значения
		 *
		 */
		static constexpr uint64_t MASK = 0x00FFFFFF;
		/**
		 * @brief Начальный размер интервала
		 *
		 */
		static constexpr uint32_t WINDOW = 0xFFFFFFFF;
		/**
		 * @brief Нижняя граница размера интервала, при которой хватает одной нормализации
		 *
		 * @details Вероятность узла хранится шестнадцатью разрядами, поэтому после решения
		 *          интервал может сузиться до 2^8. Тогда одной нормализации мало, и вторая
		 *          выполняется по этому признаку.
		 *
		 */
		static constexpr uint32_t NARROW = 0x00010000;
		
		/**
		 * @brief Состояние кодера
		 *
		 */
		typedef struct Encoder {
			// Октет, ожидающий переноса
			uint8_t cache;
			// Размер текущего интервала
			uint32_t range;
			// Накопленное значение с переносом
			uint64_t low;
			// Число октетов, ожидающих переноса
			uint64_t pending;
			// Семя, в которое идёт запись
			vector <uint8_t> * seed;
		} encoder_t;
		/**
		 * @brief Состояние декодера
		 *
		 */
		typedef struct Decoder {
			// Смещение последнего октета семени
			size_t last;
			// Предельный размер читаемой части семени
			size_t limit;
			// Позиция чтения очередного октета семени
			size_t position;
			// Значение, с которым сравнивается граница интервала
			uint32_t code;
			// Размер текущего интервала
			uint32_t range;
			// Указатель на данные семени
			const uint8_t * data;
		} decoder_t;

		/**
		 * @brief Функция подготовки кодера
		 *
		 * @param coder состояние кодера
		 * @param seed  семя, в которое идёт запись
		 *
		 */
		static __AWH_INLINE__ void resetEncoder(encoder_t & coder, vector <uint8_t> & seed) noexcept {
			// Сбрасываем накопленное значение
			coder.low = 0;
			// Сбрасываем октет, ожидающий переноса
			coder.cache = 0;
			// Сбрасываем число октетов, ожидающих переноса
			coder.pending = 0;
			// Запоминаем семя, в которое идёт запись
			coder.seed = &seed;
			// Устанавливаем начальный размер интервала
			coder.range = WINDOW;
		}
		/**
		 * @brief Функция шага кодера по вероятности узла
		 *
		 * @details Интервал сужается по наблюдаемому биту, а накопленное значение сдвигается на
		 *          границу единичной ветви. Нормализация выносит октеты в семя вместе с цепочкой
		 *          переноса: октет, который может принять перенос, откладывается до тех пор, пока
		 *          перенос не станет известен.
		 *
		 * @param coder       состояние кодера
		 * @param probability вероятность нулевого бита в узле
		 * @param bit         наблюдаемый бит
		 *
		 */
		static __AWH_INLINE__ void encodeBit(encoder_t & coder, const uint32_t probability, const bool bit) noexcept {
			// Вычисляем границу разбиения интервала
			const uint32_t bound = static_cast <uint32_t> (((static_cast <uint64_t> (coder.range) >> 8) * probability) >> 8);
			// Маска единичной ветви
			const uint32_t mask = (0u - static_cast <uint32_t> (bit));
			// Сдвигаем накопленное значение на границу единичной ветви
			coder.low += (bound & mask);
			// Сужаем интервал по наблюдаемому биту
			coder.range = ((bound & ~mask) | ((coder.range - bound) & mask));
			/**
			 * Нормализуем интервал, пока он не вернётся в рабочие границы
			 */
			while(coder.range < TOP){
				/**
				 * Если старший октет накопленного значения допускает перенос
				 */
				if(((coder.low >> 24) & 0xFF) != 0xFF || (coder.low >> 32) != 0){
					// Перенос в старшие разряды
					const uint8_t carry = static_cast <uint8_t> (coder.low >> 32);
					// Если есть октеты, ожидавшие переноса
					if(coder.pending > 0){
						// Октет, который уходит в семя
						uint8_t octet = coder.cache;
						/**
						 * Перебираем все октеты, ожидавшие переноса
						 */
						do {
							// Добавляем октет с переносом в семя
							coder.seed->push_back(static_cast <uint8_t> (octet + carry));
							// Дальше идут октеты заполнения
							octet = 0xFF;
						/**
						 * Продолжаем дальше работу
						 */
						} while(--coder.pending != 0);
					}
					// Число отложенных октетов теперь равно единице
					coder.pending = 1;
					// Откладываем старший октет накопленного значения
					coder.cache = static_cast <uint8_t> (coder.low >> 24);
				/**
				 * Если старший октет равен заполнению и переноса нет
				 */
				} else {
					/**
					 * Если отложенных октетов ещё нет
					 */
					if(coder.pending == 0)
						// Откладываем октет заполнения
						coder.cache = 0xFF;
					// Увеличиваем число октетов, ожидающих переноса
					coder.pending++;
				}
				// Сдвигаем накопленное значение на октет
				coder.low = ((coder.low & MASK) << 8);
				// Расширяем интервал на октет
				coder.range <<= 8;
			}
		}
		/**
		 * @brief Функция подготовки декодера
		 *
		 * @details Декодер тотален: любое семя любого размера даёт начальное значение. За концом
		 *          семени повторяется последний октет, а пустое семя читается нулевым октетом.
		 *
		 * @param coder  состояние декодера
		 * @param seed   буфер данных семени
		 * @param size   размер семени в октетах
		 * @param offset смещение начала чтения в семени
		 *
		 */
		static __AWH_INLINE__ void resetDecoder(decoder_t & coder, const void * seed, const size_t size, const size_t offset) noexcept {
			// Октет пустого семени
			static const uint8_t EMPTY = 0;
			// Предельный размер читаемой части семени
			coder.limit = (((seed != nullptr) && (size > 0)) ? size : 0);
			// Смещение последнего октета семени
			coder.last = ((coder.limit > 0) ? (coder.limit - 1) : 0);
			// Указатель на данные семени
			coder.data = (((seed != nullptr) && (size > 0)) ? static_cast <const uint8_t *> (seed) : &EMPTY);
			// Сбрасываем значение, с которым сравнивается граница интервала
			coder.code = 0;
			// Устанавливаем начальный размер интервала
			coder.range = WINDOW;
			// Позиция чтения очередного октета семени
			coder.position = offset;
			/**
			 * Читаем четыре октета, образующие начальное значение
			 */
			for(uint8_t i = 0; i < 4; i++){
				// Позиция чтения, не выходящая за пределы семени
				const size_t source = ((coder.position < coder.limit) ? coder.position : coder.last);
				// Сдвигаем значение на октет и добавляем прочитанный октет
				coder.code = ((coder.code << 8) | static_cast <uint32_t> (coder.data[source]));
				// Переходим к следующему октету семени
				coder.position++;
			}
		}
		/**
		 * @brief Функция шага декодера по вероятности узла
		 *
		 * @details Выбор ветви идёт сравнением, а нормализация — сдвигом по признаку, без ветвлений:
		 *          время работы не должно зависеть от содержимого семени. Чтение октетов выполняется
		 *          всегда, а октет за концом семени не маскируется нулем: маскировка даёт компилятору
		 *          право выродить выбор в ветвление по границе семени, которое зависит от содержимого.
		 *          Нормализация выполняется не более чем на два октета за бит: после решения интервал
		 *          не меньше 2^8, а сдвиг на два октета возвращает его выше границы 2^24.
		 *
		 * @param coder       состояние декодера
		 * @param probability вероятность нулевого бита в узле
		 * @return            выбранный бит
		 *
		 */
		static __AWH_INLINE__ uint32_t decodeBit(decoder_t & coder, const uint32_t probability) noexcept {
			// Вычисляем границу разбиения интервала
			const uint32_t bound = static_cast <uint32_t> (((static_cast <uint64_t> (coder.range) >> 8) * probability) >> 8);
			// Определяем бит по положению значения относительно границы
			const uint32_t one = static_cast <uint32_t> (coder.code >= bound);
			// Маска единичной ветви
			const uint32_t mask = (0u - one);
			// Сужаем интервал по выбранной ветви
			coder.range = ((bound & ~mask) | ((coder.range - bound) & mask));
			// Сдвигаем значение на границу единичной ветви
			coder.code -= (bound & mask);
			// Признак необходимости нормализации на первый октет
			const uint32_t first = static_cast <uint32_t> (coder.range < TOP);
			// Признак необходимости нормализации на второй октет
			const uint32_t second = static_cast <uint32_t> (coder.range < NARROW);
			// Сдвиг нормализации интервала
			const uint32_t bits = ((first + second) << 3);
			// Расширяем интервал на октеты при необходимости
			coder.range <<= bits;
			// Позиция чтения первого октета, не выходящая за пределы семени
			const size_t source1 = ((coder.position < coder.limit) ? coder.position : coder.last);
			// Позиция чтения второго октета, не выходящая за пределы семени
			const size_t source2 = (((coder.position + 1) < coder.limit) ? (coder.position + 1) : coder.last);
			// Сдвигаем значение на октеты при необходимости
			coder.code = ((coder.code << bits) | ((static_cast <uint32_t> (coder.data[source1]) & (0u - first)) << (second << 3)) | (static_cast <uint32_t> (coder.data[source2]) & (0u - second)));
			// Переходим к следующим октетам семени при необходимости
			coder.position += (first + second);
			// Выводим выбранный бит
			return one;
		}
	};
};

/**
 * @file field.inc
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
 * @brief Внутренние помощники полей и чисел: запись и чтение чисел, наполнение поля семени и
 *        чтение таблицы модели
 *
 * @copyright Copyright © 2026
 *
 */

#pragma once

/**
 * Подключаем внутренний заголовочный файл модуля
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
		 * @brief Функция записи беззнакового числа в октеты
		 *
		 * @param data  буфер записи
		 * @param value записываемое число
		 * @param size  размер записи в октетах
		 *
		 */
		static __AWH_INLINE__ void putNumber(uint8_t * data, const uint64_t value, const size_t size) noexcept {
			/**
			 * Перебираем октеты записи от младшего к старшему
			 */
			for(size_t i = 0; i < size; i++)
				// Записываем очередной октет числа
				data[i] = static_cast <uint8_t> ((value >> (i * 8)) & 0xFF);
		}
		/**
		 * @brief Функция чтения беззнакового числа из октетов
		 *
		 * @param data буфер чтения
		 * @param size размер чтения в октетах
		 * @return     прочитанное число
		 *
		 */
		static __AWH_INLINE__ uint64_t getNumber(const uint8_t * data, const size_t size) noexcept {
			// Прочитанное число
			uint64_t result = 0;
			/**
			 * Перебираем октеты чтения от младшего к старшему
			 */
			for(size_t i = 0; i < size; i++)
				// Дописываем очередной октет в число
				result |= (static_cast <uint64_t> (data[i]) << (i * 8));
			// Выводим прочитанное число
			return result;
		}
		/**
		 * @brief Функция наполнения поля семени
		 *
		 * @details Код груза переносится в начало поля, а хвост дополняется случайностью: размер поля
		 *          зависит только от длины груза, поэтому хвост не должен выдавать длину кода.
		 *
		 * @param data буфер поля семени
		 * @param size размер поля семени в октетах
		 * @param seed семя, в которое кодируется груз
		 * @return     признак того, что поле семени наполнено
		 *
		 */
		static __AWH_INLINE__ bool fillField(uint8_t * data, const size_t size, const vector <uint8_t> & seed) noexcept {
			// Результат наполнения поля семени
			bool result = false;
			// Если семя в поле помещается
			if(seed.size() <= size){
				// Переносим семя в начало поля
				::memcpy(data, seed.data(), seed.size());
				// Если хвост поля есть
				if(seed.size() < size)
					// Дополняем хвост поля случайностью
					result = entropy((data + seed.size()), (size - seed.size()));
				// Если хвоста поля нет
				else
					// Поле семени наполнено
					result = true;
			}
			// Выводим результат
			return result;
		}
		/**
		 * @brief Функция чтения таблицы модели
		 *
		 * @param data  буфер чтения
		 * @param size  размер чтения в октетах
		 * @param model таблица модели
		 * @return      признак того, что таблица модели прочитана
		 *
		 */
		static __AWH_INLINE__ bool getModel(const uint8_t * data, const size_t size, vector <uint16_t> & model) noexcept {
			// Результат чтения таблицы модели
			bool result = false;
			// Число узлов таблицы модели
			const size_t nodes = (size / sizeof(uint16_t));
			// Если размер таблицы модели кратен размеру узла
			if((size % sizeof(uint16_t)) == 0){
				// Готовим место под таблицу модели
				model.assign(nodes, 0);
				/**
				 * Перебираем узлы таблицы модели
				 */
				for(size_t i = 0; i < nodes; i++)
					// Читаем очередной узел таблицы модели
					model[i] = static_cast <uint16_t> (getNumber((data + (i * sizeof(uint16_t))), sizeof(uint16_t)));
				// Таблица модели прочитана
				result = true;
			}
			// Выводим результат
			return result;
		}
	};
};

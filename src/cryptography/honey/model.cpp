/**
 * @file model.cpp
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
 * @brief Реализация обучения модели honey-контейнера — проход по корпусу обманки, наполняющий
 *        счётчики нулевого бита по узлам битового дерева, квантование их в таблицу вероятностей
 *        и проверка пригодности статистики, пришедшей из открытого заголовка контейнера
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартные заголовочные файлы
 */
#include <vector>
#include <cstdint>
#include <exception>

/**
 * Подключаем заголовочный файл проекта
 */
#include "../../../include/sys/log.hpp"

/**
 * Подключаем внутренние заголовочные файлы модуля
 */
#include "internal/text.inc"
#include "internal/honey.hpp"
#include "internal/model.inc"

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
		 * @brief Функция учёта наблюдаемого бита в узле битового дерева
		 *
		 * @param zero  счётчики нулевых битов узлов
		 * @param total счётчики посещений узлов
		 * @param cell  смещение узла в таблице счётчиков
		 * @param bit   наблюдаемый бит
		 *
		 */
		static __AWH_INLINE__ void countBit(vector <uint32_t> & zero, vector <uint32_t> & total, const size_t cell, const bool bit) noexcept {
			// Увеличиваем счётчик посещений узла
			total[cell]++;
			// Если наблюдаемый бит нулевой
			if(!bit)
				// Увеличиваем счётчик нулевых битов узла
				zero[cell]++;
		}
		/**
		 * @brief Функция учёта кода символа в узлах битового дерева
		 *
		 * @param zero  счётчики нулевых битов узлов
		 * @param total счётчики посещений узлов
		 * @param mode  режим модели
		 * @param place корзина истории режима
		 * @param code  код символа в битовом дереве
		 *
		 */
		static __AWH_INLINE__ void countCode(vector <uint32_t> & zero, vector <uint32_t> & total, const size_t mode, const size_t place, const uint32_t code) noexcept {
			// Положение узла битового дерева, корень - единица
			size_t position = 1;
			/**
			 * Перебираем все биты кода от старшего к младшему
			 */
			for(uint8_t shift = 0; shift < 8; shift++){
				// Получаем очередной бит кода
				const bool bit = (((code >> (7 - shift)) & 0x01) != 0);
				// Считаем очередной бит кода в узле
				countBit(zero, total, nodeOf(mode, place, position), bit);
				// Переходим к следующему узлу битового дерева
				position = ((position << 1) | static_cast <size_t> (bit));
			}
		}
		/**
		 * @brief Функция квантования доли нулевых битов узла в вероятность
		 *
		 * @details Доля округляется до шестнадцати разрядов, а затем ограничивается пределами, при
		 *          которых обе ветви узла остаются достижимыми: иначе кодер зациклился бы на
		 *          вырожденном интервале, а декодер потерял бы часть символов. Узел, который корпус
		 *          не посещал, остаётся равномерным.
		 *
		 * @param zero  число нулевых битов узла
		 * @param total число посещений узла
		 * @return      вероятность нулевого бита узла
		 *
		 */
		static __AWH_INLINE__ uint16_t quantize(const uint32_t zero, const uint32_t total) noexcept {
			// Вероятность нулевого бита узла
			uint16_t result = INITIAL;
			// Если узел посещался
			if(total > 0){
				// Доля нулевых битов узла в шкале вероятности
				uint64_t value = (((static_cast <uint64_t> (zero) << 16) + (total >> 1)) / total);
				// Если доля выше верхнего предела
				if(value > static_cast <uint64_t> (MAXIMUM))
					// Ограничиваем вероятность сверху, чтобы единичная ветвь оставалась достижимой
					value = static_cast <uint64_t> (MAXIMUM);
				// Если доля ниже нижнего предела
				if(value < static_cast <uint64_t> (MINIMUM))
					// Ограничиваем вероятность снизу, чтобы нулевая ветвь оставалась достижимой
					value = static_cast <uint64_t> (MINIMUM);
				// Записываем квантованную вероятность узла
				result = static_cast <uint16_t> (value);
			}
			// Выводим вероятность нулевого бита узла
			return result;
		}
		/**
		 * @brief Функция обучения модели профиля BINARY
		 *
		 * @details Обучение считает биты каждого символа от старшего к младшему, а контекст
		 *          следующего символа есть последние три символа. Доля нулевых битов каждого узла
		 *          квантуется в вероятность один раз после прохода: короткая память адаптивного
		 *          шага накапливала бы шум, который различитель видит как отличие вывода от корпуса.
		 *
		 * @param data  буфер данных корпуса
		 * @param model квантованная статистика модели
		 *
		 */
		static __AWH_INLINE__ void trainBinary(const vector <uint8_t> & data, vector <uint16_t> & model) noexcept {
			// История последних трёх символов
			uint32_t history = 0;
			// Счётчики нулевых битов узлов таблицы
			vector <uint32_t> zero(TABLE, 0);
			// Счётчики посещений узлов таблицы
			vector <uint32_t> total(TABLE, 0);
			/**
			 * Перебираем все символы корпуса обманки
			 */
			for(size_t i = 0; i < data.size(); i++){
				// Получаем очередной символ корпуса обманки
				const uint8_t symbol = data[i];
				// Вычисляем индекс контекста по последним трём символам
				const size_t context = index(history);
				// Положение узла битового дерева, корень - единица
				size_t position = 1;
				/**
				 * Перебираем все биты символа от старшего к младшему
				 */
				for(uint8_t shift = 0; shift < 8; shift++){
					// Получаем очередной бит символа
					const bool bit = (((symbol >> (7 - shift)) & 0x01) != 0);
					// Считаем наблюдаемый бит в узле
					countBit(zero, total, node(context, position), bit);
					// Переходим к следующему узлу битового дерева
					position = ((position << 1) | static_cast <size_t> (bit));
				}
				// Дополняем историю последних трёх символов очередным символом
				history = (((history << 8) | symbol) & 0x00FFFFFF);
			}
			// Заполняем таблицу вероятностей начальными значениями
			model.assign(TABLE, INITIAL);
			/**
			 * Перебираем все узлы таблицы вероятностей
			 */
			for(size_t i = 0; i < TABLE; i++)
				// Квантуем долю нулевых битов узла в вероятность
				model[i] = quantize(zero[i], total[i]);
		}
		/**
		 * @brief Функция обучения модели профиля TEXT
		 *
		 * @details Обучение ведётся по состояниям автомата UTF-8: режим модели выбирается по
		 *          состоянию автомата и остатку длины корпуса, а октет, которого в режиме быть не
		 *          может, возвращает автомат в состояние лида. Хвостовые режимы лида набирают
		 *          статистику дополнительно на каждом октете лида, который они допускают: иначе
		 *          на коротких грузах эти режимы остались бы равномерными. После прохода доли
		 *          нулевых битов квантуются в вероятности, а запрещённые ветви битового дерева
		 *          обнуляются, и декодер в недопустимый октет не попадает.
		 *
		 * @param data  буфер данных корпуса
		 * @param model квантованная статистика модели
		 *
		 */
		static __AWH_INLINE__ void trainText(const vector <uint8_t> & data, vector <uint16_t> & model) noexcept {
			// Состояние автомата UTF-8
			size_t state = 0;
			// История последних трёх октетов
			uint32_t history = 0;
			// Счётчики нулевых битов узлов таблицы
			vector <uint32_t> zero(TABLE_TEXT, 0);
			// Счётчики посещений узлов таблицы
			vector <uint32_t> total(TABLE_TEXT, 0);
			/**
			 * Перебираем все октеты корпуса обманки
			 */
			for(size_t i = 0; i < data.size(); i++){
				// Получаем очередной октет корпуса обманки
				const uint8_t symbol = data[i];
				// Вычисляем режим модели по состоянию автомата и остатку длины корпуса
				const size_t mode = modeOf(state, data.size() - i);
				// Вычисляем корзину истории режима
				const size_t place = bucketOf(history);
				// Если октет допустим в режиме
				if(allowed(mode, symbol)){
					// Считаем код октета в узлах режима
					countCode(zero, total, mode, place, codeOf(mode, symbol));
					// Если автомат ждёт лид символа
					if(state == 0){
						/**
						 * Перебираем все хвостовые режимы лида
						 */
						for(size_t tail = 1; tail < TAILS; tail++){
							// Если октет допустим в хвостовом режиме
							if(allowed(tail, symbol))
								// Считаем код октета в узлах хвостового режима
								countCode(zero, total, tail, place, codeOf(tail, symbol));
						}
					}
					// Переходим в следующее состояние автомата UTF-8
					state = static_cast <size_t> (NEXT[state][CLASS.value[symbol]]);
				// Если октет в режиме недопустим
				} else
					// Возвращаем автомат в состояние ожидания лида
					state = 0;
				// Дополняем историю последних трёх октетов очередным октетом
				history = (((history << 8) | symbol) & 0x00FFFFFF);
			}
			// Заполняем таблицу вероятностей начальными значениями
			model.assign(TABLE_TEXT, INITIAL);
			/**
			 * Перебираем все режимы модели
			 */
			for(size_t mode = 0; mode < MODES; mode++){
				/**
				 * Перебираем все корзины истории режима
				 */
				for(size_t place = 0; place < BUCKETS; place++){
					/**
					 * Перебираем все узлы битового дерева
					 */
					for(size_t position = 1; position <= NODES; position++){
						// Смещение узла в таблице вероятностей
						const size_t cell = nodeOf(mode, place, position);
						// Если ветвь узла запрещена
						if(forced(mode, position))
							// Обнуляем вероятность запрещённой ветви
							model[cell] = 0;
						// Квантуем долю нулевых битов узла в вероятность
						else model[cell] = quantize(zero[cell], total[cell]);
					}
				}
			}
		}
		/**
		 * @brief Функция проверки пригодности статистики профиля BINARY
		 *
		 * @param model квантованная статистика модели
		 * @return      признак того, что статистика пригодна
		 *
		 */
		static __AWH_INLINE__ bool validBinary(const vector <uint16_t> & model) noexcept {
			// Признак пригодности статистики
			bool result = (model.size() == TABLE);
			/**
			 * Перебираем все узлы таблицы, пока статистика пригодна
			 */
			for(size_t i = 0; (i < TABLE) && result; i++)
				// Вероятность нулевого бита обязана быть не ниже единицы
				result = (model[i] > 0);
			// Выводим признак пригодности статистики
			return result;
		}
		/**
		 * @brief Функция проверки пригодности статистики профиля TEXT
		 *
		 * @details Запрещённые ветви обязаны иметь вероятность нуль, иначе декодер смог бы выдать
		 *          октет, которого в режиме быть не может, и вывод перестал бы быть валидным UTF-8.
		 *          Свободные ветви обязаны иметь вероятность не ниже единицы, иначе кодер зациклится
		 *          на вырожденном интервале.
		 *
		 * @param model квантованная статистика модели
		 * @return      признак того, что статистика пригодна
		 *
		 */
		static __AWH_INLINE__ bool validText(const vector <uint16_t> & model) noexcept {
			// Признак пригодности статистики
			bool result = (model.size() == TABLE_TEXT);
			/**
			 * Перебираем все режимы модели, пока статистика пригодна
			 */
			for(size_t mode = 0; (mode < MODES) && result; mode++){
				/**
				 * Перебираем все корзины истории режима, пока статистика пригодна
				 */
				for(size_t place = 0; (place < BUCKETS) && result; place++){
					/**
					 * Перебираем все узлы битового дерева, пока статистика пригодна
					 */
					for(size_t position = 1; (position <= NODES) && result; position++){
						// Вероятность нулевого бита в узле
						const uint16_t probability = model[nodeOf(mode, place, position)];
						// Если ветвь узла запрещена
						if(forced(mode, position))
							// Запрещённая ветвь обязана иметь вероятность нуль
							result = (probability == 0);
						// Свободная ветвь обязана иметь вероятность не ниже единицы
						else result = (probability > 0);
					}
				}
			}
			// Выводим признак пригодности статистики
			return result;
		}
		/**
		 * @brief Функция обучения модели на корпусе обманки
		 *
		 * @details Профиль модели задаёт и набор допустимых октетов, и размер таблицы вероятностей,
		 *          поэтому обучение одного и того же корпуса в разных профилях даёт разные модели.
		 *
		 * @param profile профиль модели
		 * @param data    буфер данных корпуса
		 * @param model   квантованная статистика модели
		 * @return        признак того, что модель обучена
		 *
		 */
		bool train(const profile_t profile, const vector <uint8_t> & data, vector <uint16_t> & model) noexcept {
			// Результат обучения модели
			bool result = true;
			/**
			 * Выполняем перехват ошибок
			 */
			try {
				// Если профиль модели текстовый
				if(profile == profile_t::TEXT)
					// Обучаем модель профиля TEXT
					trainText(data, model);
				// Обучаем модель профиля BINARY
				else trainBinary(data, model);
			/**
			 * Если возникает ошибка
			 */
			} catch(const exception & error) {
				// Снимаем признак обученной модели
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
		 * @brief Функция проверки пригодности квантованной статистики модели
		 *
		 * @param profile профиль модели
		 * @param model   квантованная статистика модели
		 * @return        признак того, что статистика пригодна
		 *
		 */
		bool valid(const profile_t profile, const vector <uint16_t> & model) noexcept {
			// Результат проверки пригодности статистики
			bool result = false;
			/**
			 * Выполняем перехват ошибок
			 */
			try {
				// Если профиль модели текстовый
				if(profile == profile_t::TEXT)
					// Проверяем статистику профиля TEXT
					result = validText(model);
				// Проверяем статистику профиля BINARY
				else result = validBinary(model);
			/**
			 * Если возникает ошибка
			 */
			} catch(const exception & error) {
				// Снимаем признак пригодной статистики
				result = false;
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в журнал
					log::debug("%s", __PRETTY_FUNCTION__, {model.size()}, log::flag_t::CRITICAL, error.what());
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

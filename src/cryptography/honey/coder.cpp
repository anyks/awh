/**
 * @file coder.cpp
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
 * @brief Реализация кодера honey-контейнера — range-кодер по битовому дереву модели, семя как
 *        равномерная точка внутри интервала сообщения, случайный хвост за кодом и тотальный декодер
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
 * Подключаем заголовочный файл A-NTS
 */
#include <nts/entropy/entropy.hpp>

/**
 * Подключаем заголовочные файлы проекта
 */
#include "../../../include/sys/log.hpp"

/**
 * Подключаем внутренние заголовочные файлы модуля
 */
#include "internal/text.inc"
#include "internal/coder.inc"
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
		 * @brief Функция проверки груза на валидность UTF-8
		 *
		 * @details Проверка идёт тем же автоматом, каким идёт декодер: октет обязан быть допустим
		 *          в режиме, который автомат выбирает по своему состоянию и остатку длины груза.
		 *          Поэтому груз, который прошёл проверку, декодер воспроизведёт октет в октет,
		 *          а груз, который её не прошёл, кодировать нельзя: усечения груза не бывает.
		 *
		 * @param payload буфер данных груза
		 * @param length  размер груза в октетах
		 * @return        признак того, что груз есть валидный UTF-8
		 *
		 */
		static __AWH_INLINE__ bool utf8Payload(const void * payload, const size_t length) noexcept {
			// Состояние автомата UTF-8
			size_t state = 0;
			// Указатель на данные груза
			const uint8_t * data = static_cast <const uint8_t *> (payload);
			/**
			 * Перебираем все октеты груза
			 */
			for(size_t i = 0; i < length; i++){
				// Получаем очередной октет груза
				const uint8_t symbol = data[i];
				// Вычисляем режим модели по состоянию автомата и остатку длины груза
				const size_t mode = modeOf(state, length - i);
				/**
				 * Если октет в режиме недопустим
				 */
				if(!allowed(mode, symbol))
					// Груз не является валидным UTF-8
					return false;
				// Переходим в следующее состояние автомата UTF-8
				state = static_cast <size_t> (NEXT[state][CLASS.value[symbol]]);
			}
			// Груз является валидным UTF-8
			return true;
		}
		/**
		 * @brief Функция завершения записи семени
		 *
		 * @details Кодер не завершает запись канонически: вместо этого внутри интервала сообщения
		 *          отбирается равномерная точка, а её разряды и есть семя. Отбор идёт с отказом,
		 *          поэтому равномерность не нарушается. За кодом дописывается случайный хвост,
		 *          который декодер не читает. Если код вместе с хвостом в предел не помещается,
		 *          семя очищается: усечённого семени не бывает.
		 *
		 * @param coder состояние кодера
		 * @param seed  семя, в которое кодируется груз
		 * @param limit предельный размер семени в октетах
		 * @return      признак того, что семя сформировано
		 *
		 */
		static __AWH_INLINE__ bool finishSeed(encoder_t & coder, vector <uint8_t> & seed, const size_t limit) noexcept {
			// Результат завершения записи семени
			bool result = false;
			// Признак получения случайного числа
			bool random = true;
			// Смещение внутри интервала сообщения
			uint32_t offset = 0;
			/**
			 * Отбираем равномерную точку внутри интервала сообщения
			 */
			do {
				// Получаем очередное случайное число из источника энтропии
				random = nts::entropy::bytes(reinterpret_cast <uint8_t *> (&offset), sizeof(offset));
			/**
			 * Продолжаем дальше работу
			 */
			} while(random && (offset >= coder.range));
			// Если равномерную точку внутри интервала получить удалось
			if(random){
				// Значение, разряды которого дописываются в семя
				const uint64_t value = (coder.low + offset);
				// Перенос в старшие разряды
				const uint8_t carry = static_cast <uint8_t> (value >> 32);
				// Если есть октеты, ожидавшие переноса
				if(coder.pending > 0){
					// Октет, который уходит в семя
					uint8_t octet = coder.cache;
					/**
					 * Перебираем все октеты, ожидавшие переноса
					 */
					do {
						// Добавляем октет с переносом в семя
						seed.push_back(static_cast <uint8_t> (octet + carry));
						// Дальше идут октеты заполнения
						octet = 0xFF;
					/**
					 * Продолжаем дальше работу
					 */
					} while(--coder.pending != 0);
				}
				// Дописываем старший октет значения
				seed.push_back(static_cast <uint8_t> (value >> 24));
				// Дописываем второй октет значения
				seed.push_back(static_cast <uint8_t> (value >> 16));
				// Дописываем третий октет значения
				seed.push_back(static_cast <uint8_t> (value >> 8));
				// Дописываем младший октет значения
				seed.push_back(static_cast <uint8_t> (value));
				// Если код вместе с хвостом помещается в предел
				if((seed.size() + TAIL) <= limit){
					// Дополняем семя хвостом
					seed.resize(seed.size() + TAIL);
					// Заполняем хвост случайными октетами
					if(nts::entropy::bytes(seed.data() + (seed.size() - TAIL), TAIL))
						// Устанавливаем признак сформированного семени
						result = true;
					// Если случайность для хвоста получить не удалось
					else
						// Очищаем семя: отказ не оставляет следа
						seed.clear();
				// Если код в предел не помещается
				} else
					// Очищаем семя: усечения нет, отказ не оставляет следа
					seed.clear();
			}
			// Выводим результат
			return result;
		}
		/**
		 * @brief Функция кодирования груза в семя по модели профиля BINARY
		 *
		 * @details Модель в ходе кодирования не меняется: декодер обязан повторить те же
		 *          вероятности, а запись в таблицу вероятностей сделала бы время декодера
		 *          зависимым от содержимого семени.
		 *
		 * @param model   квантованная статистика модели
		 * @param payload буфер данных груза
		 * @param length  размер груза в октетах
		 * @param seed    семя, в которое кодируется груз
		 * @param limit   предельный размер семени в октетах
		 * @return        признак того, что семя сформировано
		 *
		 */
		static __AWH_INLINE__ bool encodeBinary(const vector <uint16_t> & model, const void * payload, const size_t length, vector <uint8_t> & seed, const size_t limit) noexcept {
			// Результат кодирования груза в семя
			bool result = false;
			// Если груз передан либо пуст, а модель пригодна
			if(((length == 0) || (payload != nullptr)) && (model.size() == TABLE)){
				// Состояние кодера
				encoder_t coder;
				// Подготавливаем кодер
				resetEncoder(coder, seed);
				// История последних трёх символов
				uint32_t history = 0;
				// Указатель на данные груза
				const uint8_t * data = static_cast <const uint8_t *> (payload);
				/**
				 * Перебираем все символы груза
				 */
				for(size_t i = 0; i < length; i++){
					// Получаем очередной символ груза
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
						// Получаем вероятность нулевого бита в узле
						const uint32_t probability = model[node(context, position)];
						// Сужаем интервал по наблюдаемому биту
						encodeBit(coder, probability, bit);
						// Переходим к следующему узлу битового дерева
						position = ((position << 1) | static_cast <size_t> (bit));
					}
					// Дополняем историю последних трёх символов очередным символом
					history = (((history << 8) | symbol) & 0x00FFFFFF);
				}
				// Завершаем запись семени
				result = finishSeed(coder, seed, limit);
			}
			// Выводим результат
			return result;
		}
		/**
		 * @brief Функция кодирования груза в семя по модели профиля TEXT
		 *
		 * @details Режим модели выбирается по состоянию автомата UTF-8 и остатку длины груза,
		 *          а октет переводится в код битового дерева. Груз, который не является валидным
		 *          UTF-8, отвергается целиком: усечения груза не бывает, иначе декодер на хвосте
		 *          груза выдал бы октеты, которых в его режимах быть не может.
		 *
		 * @param model   квантованная статистика модели
		 * @param payload буфер данных груза
		 * @param length  размер груза в октетах
		 * @param seed    семя, в которое кодируется груз
		 * @param limit   предельный размер семени в октетах
		 * @return        признак того, что семя сформировано
		 *
		 */
		static __AWH_INLINE__ bool encodeText(const vector <uint16_t> & model, const void * payload, const size_t length, vector <uint8_t> & seed, const size_t limit) noexcept {
			// Результат кодирования груза в семя
			bool result = false;
			// Если груз передан либо пуст, модель пригодна, а груз есть валидный UTF-8
			if(((length == 0) || (payload != nullptr)) && (model.size() == TABLE_TEXT) && utf8Payload(payload, length)){
				// Состояние кодера
				encoder_t coder;
				// Подготавливаем кодер
				resetEncoder(coder, seed);
				// Состояние автомата UTF-8
				size_t state = 0;
				// История последних трёх октетов
				uint32_t history = 0;
				// Указатель на данные груза
				const uint8_t * data = static_cast <const uint8_t *> (payload);
				/**
				 * Перебираем все октеты груза
				 */
				for(size_t i = 0; i < length; i++){
					// Положение узла битового дерева, корень - единица
					size_t position = 1;
					// Получаем очередной октет груза
					const uint8_t symbol = data[i];
					// Вычисляем режим модели по состоянию автомата и остатку длины груза
					const size_t mode = modeOf(state, length - i);
					// Вычисляем корзину истории режима
					const size_t place = bucketOf(history);
					// Переводим октет груза в код битового дерева
					const uint32_t code = codeOf(mode, symbol);
					/**
					 * Перебираем все биты кода от старшего к младшему
					 */
					for(uint8_t shift = 0; shift < 8; shift++){
						// Получаем очередной бит кода
						const bool bit = (((code >> (7 - shift)) & 0x01) != 0);
						// Получаем вероятность нулевого бита в узле
						const uint32_t probability = model[nodeOf(mode, place, position)];
						// Сужаем интервал по наблюдаемому биту
						encodeBit(coder, probability, bit);
						// Переходим к следующему узлу битового дерева
						position = ((position << 1) | static_cast <size_t> (bit));
					}
					// Переходим в следующее состояние автомата UTF-8
					state = static_cast <size_t> (NEXT[state][CLASS.value[symbol]]);
					// Дополняем историю последних трёх октетов очередным октетом
					history = (((history << 8) | symbol) & 0x00FFFFFF);
				}
				// Завершаем запись семени
				result = finishSeed(coder, seed, limit);
			}
			// Выводим результат
			return result;
		}
		/**
		 * @brief Функция декодирования семени в груз по модели профиля BINARY
		 *
		 * @details Декодер тотален: любое семя любого размера даёт груз ровно заданной длины.
		 *          Символа конца нет, ранних выходов нет, а на каждый бит приходится одно чтение
		 *          узла, одно чтение октета и одно решение.
		 *
		 * @param model   квантованная статистика модели
		 * @param seed    буфер данных семени
		 * @param size    размер семени в октетах
		 * @param length  размер груза в октетах
		 * @param offset  смещение начала чтения в семени
		 * @param payload груз, в который декодируется семя
		 * @return        признак того, что груз сформирован
		 *
		 */
		static __AWH_INLINE__ bool decodeBinary(const vector <uint16_t> & model, const void * seed, const size_t size, const size_t length, const size_t offset, vector <uint8_t> & payload) noexcept {
			// Результат декодирования семени в груз
			bool result = false;
			// Если модель пригодна
			if(model.size() == TABLE){
				// Устанавливаем размер груза
				payload.assign(length, 0);
				// Состояние декодера
				decoder_t coder;
				// Подготавливаем декодер
				resetDecoder(coder, seed, size, offset);
				// История последних трёх символов
				uint32_t history = 0;
				/**
				 * Перебираем все символы груза
				 */
				for(size_t i = 0; i < length; i++){
					// Очередной символ груза
					uint8_t symbol = 0;
					// Положение узла битового дерева, корень - единица
					size_t position = 1;
					// Вычисляем индекс контекста по последним трём символам
					const size_t context = index(history);
					/**
					 * Перебираем все биты символа от старшего к младшему
					 */
					for(uint8_t shift = 0; shift < 8; shift++){
						// Получаем вероятность нулевого бита в узле
						const uint32_t probability = model[node(context, position)];
						// Выбираем бит по вероятности узла
						const uint32_t one = decodeBit(coder, probability);
						// Переходим к следующему узлу битового дерева
						position = ((position << 1) | static_cast <size_t> (one));
						// Дописываем выбранный бит в символ
						symbol = static_cast <uint8_t> ((symbol << 1) | one);
					}
					// Записываем символ в груз
					payload[i] = symbol;
					// Дополняем историю последних трёх символов очередным символом
					history = (((history << 8) | symbol) & 0x00FFFFFF);
				}
				// Устанавливаем признак сформированного груза
				result = true;
			}
			// Выводим результат
			return result;
		}
		/**
		 * @brief Функция декодирования семени в груз по модели профиля TEXT
		 *
		 * @details Декодер ведёт автомат UTF-8 и на каждый октет груза делает те же восемь решений,
		 *          что и декодер профиля BINARY: работа постоянна и от содержимого семени не зависит.
		 *          Запрещённые ветви битового дерева имеют вероятность нуль, поэтому декодер в
		 *          недопустимый октет не попадает, и вывод всегда остаётся валидным UTF-8.
		 *
		 * @param model   квантованная статистика модели
		 * @param seed    буфер данных семени
		 * @param size    размер семени в октетах
		 * @param length  размер груза в октетах
		 * @param offset  смещение начала чтения в семени
		 * @param payload груз, в который декодируется семя
		 * @return        признак того, что груз сформирован
		 *
		 */
		static __AWH_INLINE__ bool decodeText(const vector <uint16_t> & model, const void * seed, const size_t size, const size_t length, const size_t offset, vector <uint8_t> & payload) noexcept {
			// Результат декодирования семени в груз
			bool result = false;
			// Если модель пригодна
			if(model.size() == TABLE_TEXT){
				// Устанавливаем размер груза
				payload.assign(length, 0);
				// Состояние декодера
				decoder_t coder;
				// Подготавливаем декодер
				resetDecoder(coder, seed, size, offset);
				// Состояние автомата UTF-8
				size_t state = 0;
				// История последних трёх октетов
				uint32_t history = 0;
				/**
				 * Перебираем все октеты груза
				 */
				for(size_t i = 0; i < length; i++){
					// Вычисляем режим модели по состоянию автомата и остатку длины груза
					const size_t mode = modeOf(state, length - i);
					// Вычисляем корзину истории режима
					const size_t place = bucketOf(history);
					// Код символа в битовом дереве
					uint32_t code = 0;
					// Положение узла битового дерева, корень - единица
					size_t position = 1;
					/**
					 * Перебираем все биты кода от старшего к младшему
					 */
					for(uint8_t shift = 0; shift < 8; shift++){
						// Получаем вероятность нулевого бита в узле
						const uint32_t probability = model[nodeOf(mode, place, position)];
						// Выбираем бит по вероятности узла
						const uint32_t one = decodeBit(coder, probability);
						// Переходим к следующему узлу битового дерева
						position = ((position << 1) | static_cast <size_t> (one));
						// Дописываем выбранный бит в код символа
						code = ((code << 1) | one);
					}
					// Переводим код битового дерева в октет символа
					const uint8_t symbol = symbolOf(mode, code);
					// Записываем октет в груз
					payload[i] = symbol;
					// Переходим в следующее состояние автомата UTF-8
					state = static_cast <size_t> (NEXT[state][CLASS.value[symbol]]);
					// Дополняем историю последних трёх октетов очередным октетом
					history = (((history << 8) | symbol) & 0x00FFFFFF);
				}
				// Устанавливаем признак сформированного груза
				result = true;
			}
			// Выводим результат
			return result;
		}
		/**
		 * @brief Функция кодирования груза в семя
		 *
		 * @param profile профиль модели
		 * @param model   квантованная статистика модели
		 * @param payload буфер данных груза
		 * @param length  размер груза в октетах
		 * @param seed    семя, в которое кодируется груз
		 * @param limit   предельный размер семени в октетах
		 * @return        признак того, что семя сформировано
		 *
		 */
		bool encode(const profile_t profile, const vector <uint16_t> & model, const void * payload, const size_t length, vector <uint8_t> & seed, const size_t limit) noexcept {
			// Результат кодирования груза в семя
			bool result = false;
			// Очищаем семя: отказ не оставляет следа
			seed.clear();
			/**
			 * Выполняем перехват ошибок
			 */
			try {
				// Если профиль модели текстовый
				if(profile == profile_t::TEXT)
					// Кодируем груз в семя по модели профиля TEXT
					result = encodeText(model, payload, length, seed, limit);
				// Кодируем груз в семя по модели профиля BINARY
				else result = encodeBinary(model, payload, length, seed, limit);
			/**
			 * Если возникает ошибка
			 */
			} catch(const exception & error) {
				// Очищаем семя: отказ не оставляет следа
				seed.clear();
				// Снимаем признак сформированного семени
				result = false;
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в журнал
					log::debug("%s", __PRETTY_FUNCTION__, {payload, length, limit}, log::flag_t::CRITICAL, error.what());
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
		 * @brief Функция декодирования семени в груз
		 *
		 * @param profile профиль модели
		 * @param model   квантованная статистика модели
		 * @param seed    буфер данных семени
		 * @param size    размер семени в октетах
		 * @param length  размер груза в октетах
		 * @param offset  смещение начала чтения в семени
		 * @param payload груз, в который декодируется семя
		 * @return        признак того, что груз сформирован
		 *
		 */
		bool decode(const profile_t profile, const vector <uint16_t> & model, const void * seed, const size_t size, const size_t length, const size_t offset, vector <uint8_t> & payload) noexcept {
			// Результат декодирования семени в груз
			bool result = false;
			/**
			 * Выполняем перехват ошибок
			 */
			try {
				/**
				 * Если профиль модели текстовый
				 */
				if(profile == profile_t::TEXT)
					// Декодируем семя в груз по модели профиля TEXT
					result = decodeText(model, seed, size, length, offset, payload);
				// Декодируем семя в груз по модели профиля BINARY
				else result = decodeBinary(model, seed, size, length, offset, payload);
			/**
			 * Если возникает ошибка
			 */
			} catch(const exception & error) {
				// Снимаем признак сформированного груза
				result = false;
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в журнал
					log::debug("%s", __PRETTY_FUNCTION__, {seed, size, length, offset}, log::flag_t::CRITICAL, error.what());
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

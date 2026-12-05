/**
 * @file crypto.cpp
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
 * @brief Реализация криптографии honey-контейнера — границы параметров вывода ключа, набор случайных
 *        октетов, вывод ключа Argon2id из пароля и гамма XChaCha20 по блокам поля с укладкой ключа
 *        на склад тайн и затиранием
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартные заголовочные файлы
 */
#include <string>
#include <vector>
#include <cstdint>
#include <cstring>
#include <cstddef>
#include <algorithm>
#include <exception>

/**
 * Подключаем заголовочные файлы проекта
 */
#include <sys/log.hpp>
#include <sys/wipe.hpp>
#include <cipher/chacha.hpp>
#include <digest/argon2.hpp>
#include <entropy/entropy.hpp>
#include <cryptography/vault.hpp>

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
		 * @brief Название тайны ключа на складе
		 *
		 */
		static constexpr char SECRET[] = "honey::key";
		/**
		 * @brief Метка гаммы модуля
		 *
		 * @details Первые октеты начального заполнения у модуля постоянны: по ним гамма
		 *          honey-контейнера отличается от всякой другой гаммы того же ключа
		 *
		 */
		static constexpr char LABEL[] = "awh::honey::v1";

		/**
		 * @brief Конструктор: 64 МиБ, три прохода, четыре дорожки (второй набор раздела 4 RFC 9106)
		 *
		 */
		Params::Params() noexcept : lanes(0x04), memory(0x10000), passes(0x03) {}
		/**
		 * @brief Конструктор
		 *
		 * @param memory память в кибибайтах
		 * @param passes число проходов
		 * @param lanes  число дорожек
		 *
		 */
		Params::Params(const uint32_t memory, const uint32_t passes, const uint32_t lanes) noexcept : lanes(lanes), memory(memory), passes(passes) {}

		/**
		 * @brief Функция наложения гаммы на поле
		 *
		 * @details Начальное заполнение гаммы складывается из метки модуля и индекса блока поля,
		 *          поэтому блоки независимы и поле читается с любого смещения. Смещение внутри блока
		 *          отрабатывается счётчиком шифра и пропуском октетов первого блока гаммы.
		 *
		 * @param key    ключ гаммы
		 * @param data   буфер поля
		 * @param size   размер покрываемой части поля в октетах
		 * @param offset смещение начала покрываемой части в поле
		 * @return       признак того, что поле покрыто
		 *
		 */
		static __AWH_INLINE__ bool cover(const nts::view_t & key, uint8_t * data, const size_t size, const size_t offset) noexcept {
			// Результат наложения гаммы на поле
			bool result = true;
			// Положение в покрываемой части поля
			size_t position = 0;
			// Число октетов гаммы, пропускаемых в начале очередного блока поля
			size_t skip = (offset % GAMMA_BLOCK);
			// Индекс очередного блока поля
			size_t index = (offset / GAMMA_BLOCK);
			/**
			 * Покрываем поле блоками гаммы
			 */
			while((position < size) && result){
				// Начальное заполнение гаммы
				uint8_t nonce[NONCE];
				// Блок гаммы
				uint8_t block[nts::cipher::CHACHA_BLOCK];
				// Шифр потока гаммы
				nts::cipher::chacha_t cipher;
				// Положение внутри очередного блока поля
				size_t inner = 0;
				// Октет блока гаммы, с которого начинается наложение
				size_t from = (skip % nts::cipher::CHACHA_BLOCK);
				// Счётчик блоков гаммы, с которого начинается поток
				const uint32_t counter = static_cast <uint32_t> (skip / nts::cipher::CHACHA_BLOCK);
				// Число октетов поля, покрываемых этим блоком гаммы
				const size_t count = min((GAMMA_BLOCK - skip), (size - position));
				// Заполняем начальное заполнение нулями
				::memset(nonce, 0, NONCE);
				// Переносим метку модуля в начальное заполнение
				::memcpy(nonce, LABEL, sizeof(LABEL));
				/**
				 * Записываем индекс блока поля в начальное заполнение
				 */
				for(size_t i = 0; i < 8; i++)
					// Записываем очередной октет индекса блока поля
					nonce[(sizeof(LABEL) + i)] = static_cast <uint8_t> ((index >> (i * 8)) & 0xFF);
				// Запускаем шифр потока гаммы
				result = cipher.start(key, nts::view_t(nonce, NONCE), counter);
				/**
				 * Накладываем гамму, пока блок поля не покрыт
				 */
				while((inner < count) && result){
					// Вырабатываем очередной блок гаммы
					result = cipher.block(block);
					// Если блок гаммы выработан
					if(result){
						// Число октетов, накладываемых из этого блока гаммы
						const size_t part = min((nts::cipher::CHACHA_BLOCK - from), (count - inner));
						/**
						 * Накладываем гамму на октеты поля
						 */
						for(size_t i = 0; i < part; i++)
							// Накладываем очередной октет гаммы
							data[(position + inner + i)] ^= block[(from + i)];
						// Сбрасываем смещение: оно относится только к первому блоку гаммы
						from = 0;
						// Продвигаем положение внутри блока поля
						inner += part;
					}
				}
				// Сбрасываем шифр с затиранием состояния
				cipher.clear();
				// Продвигаем положение в покрываемой части поля
				position += count;
				// Переходим к следующему блоку поля
				index++;
				// Сбрасываем пропуск: он относится только к первому блоку поля
				skip = 0;
			}
			// Выводим результат
			return result;
		}
		/**
		 * @brief Функция проверки допустимости параметров вывода ключа
		 *
		 * @details Проверка идёт до вывода ключа, поэтому отказ на параметрах одинаков при любом
		 *          пароле. Верхние границы модуля держат чтение контейнера от отказа в обслуживании:
		 *          заголовок приходит от постороннего.
		 *
		 * @param params параметры вывода ключа
		 * @return       признак того, что параметры допустимы
		 *
		 */
		bool allowed(const params_t & params) noexcept {
			// Результат проверки допустимости параметров вывода ключа
			bool result = true;
			// Если проходов либо дорожек нет
			if((params.passes < 1) || (params.lanes < 1))
				// Параметры вывода ключа недопустимы
				result = false;
			// Если параметры выходят за верхние границы модуля
			else if((params.memory > MEMORY_LIMIT) || (params.passes > PASSES_LIMIT) || (params.lanes > LANES_LIMIT)){
				// Параметры вывода ключа недопустимы
				result = false;
			// Если памяти на дорожки не хватает
			} else if(params.memory < (8 * params.lanes))
				// Параметры вывода ключа недопустимы
				result = false;
			// Выводим результат
			return result;
		}
		/**
		 * @brief Функция получения случайных октетов
		 *
		 * @param data буфер под случайные октеты
		 * @param size размер буфера в октетах
		 * @return     признак удавшегося набора
		 *
		 */
		bool entropy(uint8_t * data, const size_t size) noexcept {
			// Результат получения случайных октетов
			bool result = false;
			// Если буфер под случайные октеты есть
			if((data != nullptr) && (size > 0))
				// Набираем случайные октеты из источника энтропии
				result = nts::entropy::bytes(data, size);
			// Выводим результат
			return result;
		}
		/**
		 * @brief Функция покрытия поля гаммой XChaCha20 по ключу из пароля
		 *
		 * @details Ключ выводится Argon2id и сразу укладывается на склад тайн, а в обычной памяти
		 *          затирается; гамма накладывается внутри обращения к тайне, и тайна снимается со
		 *          склада на любом исходе. Покрытие обратимо: повторный вызов с тем же ключом и тем
		 *          же смещением гамму снимает.
		 *
		 * @param params   параметры вывода ключа
		 * @param password пароль вывода ключа
		 * @param salt     соль вывода ключа
		 * @param data     буфер поля
		 * @param size     размер покрываемой части поля в октетах
		 * @param offset   смещение начала покрываемой части в поле
		 * @return         признак того, что поле покрыто
		 *
		 */
		bool gamma(const params_t & params, const nts::view_t & password, const nts::view_t & salt, uint8_t * data, const size_t size, const size_t offset) noexcept {
			// Результат покрытия поля гаммой
			bool result = false;
			// Ключ вывода гаммы
			uint8_t key[KEY];
			// Признак выведенного ключа
			bool derived = false;
			// Склад тайн
			vault_t & vault = vault_t::local();
			// Если параметры допустимы, а поле и соль на месте
			if(allowed(params) && (data != nullptr) && (size > 0) && (salt.size >= 8)){
				// Выводим ключ из пароля
				derived = nts::digest::argon2(
					nts::digest::argon_params_t(nts::digest::argon_t::ARGON2ID, params.memory, params.passes, params.lanes),
					password, salt, nts::view_t(), nts::view_t(), key, KEY
				);
			}
			// Если ключ выведен
			if(derived){
				/**
				 * Выполняем перехват ошибок
				 */
				try {
					// Название тайны ключа на складе
					const string name = SECRET;
					// Если тайна ключа на склад уложена
					if(vault.store(name, key, KEY)){
						// Затираем ключ в обычной памяти
						nts::sys::wipe(key, KEY);
						// Берём тайну ключа со склада
						const Vault::Handle handle = vault.borrow(name);
						/**
						 * Накладываем гамму, пока ключ лежит на складе
						 */
						static_cast <void> (handle.apply([&](const uint8_t * secret, const size_t length) noexcept -> void {
							// Если ключ на складе цел
							if(length == KEY)
								// Накладываем гамму на поле
								result = cover(nts::view_t(secret, length), data, size, offset);
						}));
						// Снимаем тайну ключа со склада
						vault.erase(name);
					}
				/**
				 * Если возникает ошибка
				 */
				} catch(const exception & error) {
					// Снимаем признак покрытия поля гаммой
					result = false;
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в журнал
						log::debug("%s", __PRETTY_FUNCTION__, {data, size, offset}, log::flag_t::CRITICAL, error.what());
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в журнал
						log::print("%s", log::flag_t::CRITICAL, error.what());
					#endif
				}
			}
			// Затираем ключ в обычной памяти
			nts::sys::wipe(key, KEY);
			// Выводим результат
			return result;
		}
	};
};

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
 * Подключаем заголовочные файлы A-NTS
 */
#include <nts/sys/wipe.hpp>
#include <nts/digest/hkdf.hpp>
#include <nts/digest/argon2.hpp>
#include <nts/cipher/chacha.hpp>
#include <nts/entropy/entropy.hpp>

/**
 * Подключаем заголовочные файлы проекта
 */
#include "../../../include/sys/log.hpp"
#include "../../../include/cryptography/vault.hpp"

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
		 * @brief Метка вывода ключа файла
		 *
		 */
		static constexpr char FILE_LABEL[] = "awh::honey::file";
		/**
		 * @brief Название тайны ключа архива на складе
		 *
		 */
		static constexpr char SECRET_ARCHIVE[] = "honey::archive";

		/**
		 * @brief Конструктор структуры записи индекса архива
		 *
		 */
		Entry::Entry() noexcept :
		 directory(false), mode(0), size(0), mtime(0),
		 chunks(0), ordinal(0), name{""}, user{""}, group{""} {}

		/**
		 * @brief Конструктор: 64 МиБ, три прохода, четыре дорожки (второй набор раздела 4 RFC 9106)
		 *
		 */
		Params::Params() noexcept : lanes(0x04), memory(0x10000), passes(0x03) {}
		/**
		 * @brief Конструктор структуры Параметры вывода ключа из пароля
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
		 * @brief Функция закрытия сессии архива
		 *
		 * @details Ключ архива снимается со склада тайн: после закрытия сессии покрытие невозможно.
		 *
		 */
		void sessionClose() noexcept {
			// Склад тайн
			vault_t & vault = vault_t::local();
			/**
			 * Выполняем перехват ошибок
			 */
			try {
				// Название тайны ключа на складе
				const string name = SECRET_ARCHIVE;
				// Снимаем тайну ключа со склада
				vault.erase(name);
			/**
			 * Если возникает ошибка
			 */
			} catch(const exception & error) {
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в журнал
					log::debug("%s", __PRETTY_FUNCTION__, {}, log::flag_t::CRITICAL, error.what());
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в журнал
					log::print("%s", log::flag_t::CRITICAL, error.what());
				#endif
			}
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
			else if((params.memory > MEMORY_LIMIT) || (params.passes > PASSES_LIMIT) || (params.lanes > LANES_LIMIT))
				// Параметры вывода ключа недопустимы
				result = false;
			// Если памяти на дорожки не хватает
			else if(params.memory < (8 * params.lanes))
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
		 * @brief Функция покрытия поля гаммой ключа архива
		 *
		 * @param data   буфер поля
		 * @param size   размер покрываемой части поля в октетах
		 * @param offset смещение начала покрываемой части в поле
		 * @return       признак того, что поле покрыто
		 *
		 */
		bool sessionCover(uint8_t * data, const size_t size, const size_t offset) noexcept {
			// Результат наложения гаммы на поле
			bool result = false;
			// Склад тайн
			vault_t & vault = vault_t::local();
			// Если поле на месте
			if((data != nullptr) && (size > 0)){
				/**
				 * Выполняем перехват ошибок
				 */
				try {
					// Название тайны ключа на складе
					const string name = SECRET_ARCHIVE;
					// Если тайна ключа на складе лежит
					if(vault.has(name)){
						// Берём тайну ключа со склада
						const vault_t::handle_t handle = vault.borrow(name);
						/**
						 * Накладываем гамму, пока ключ лежит на складе
						 */
						handle.apply([&](const uint8_t * secret, const size_t length) noexcept -> void {
							// Если ключ на складе цел
							if(length == KEY)
								// Накладываем гамму на поле
								result = cover(nts::view_t(secret, length), data, size, offset);
						});
					}
				/**
				 * Если возникает ошибка
				 */
				} catch(const exception & error) {
					// Снимаем признак наложенной гаммы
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
			// Выводим результат
			return result;
		}
		/**
		 * @brief Функция покрытия поля гаммой ключа файла
		 *
		 * @details Ключ файла выводится из ключа архива по порядковому номеру файла, поэтому
		 *          чанки разных файлов покрыты разными ключами.
		 *
		 * @param ordinal порядковый номер файла в архиве
		 * @param data    буфер поля
		 * @param size    размер покрываемой части поля в октетах
		 * @param offset  смещение начала покрываемой части в поле
		 * @return        признак того, что поле покрыто
		 *
		 */
		bool sessionFile(const uint64_t ordinal, uint8_t * data, const size_t size, const size_t offset) noexcept {
			// Результат наложения гаммы на поле
			bool result = false;
			// Склад тайн
			vault_t & vault = vault_t::local();
			// Если поле на месте
			if((data != nullptr) && (size > 0)){
				/**
				 * Выполняем перехват ошибок
				 */
				try {
					// Название тайны ключа на складе
					const string name = SECRET_ARCHIVE;
					// Если тайна ключа на складе лежит
					if(vault.has(name)){
						// Берём тайну ключа со склада
						const vault_t::handle_t handle = vault.borrow(name);
						/**
						 * Выводим ключ файла и накладываем гамму, пока ключ архива лежит на складе
						 */
						handle.apply([&](const uint8_t * secret, const size_t length) noexcept -> void {
							// Если ключ на складе цел
							if(length == KEY){
								// Ключ файла
								uint8_t key[KEY];
								// Сведения вывода ключа файла
								uint8_t info[sizeof(FILE_LABEL) + sizeof(ordinal)];
								// Переносим метку вывода ключа файла
								::memcpy(info, FILE_LABEL, sizeof(FILE_LABEL));
								/**
								 * Записываем порядковый номер файла в сведения вывода
								 */
								for(size_t i = 0; i < sizeof(ordinal); i++)
									// Записываем очередной октет порядкового номера
									info[(sizeof(FILE_LABEL) + i)] = static_cast <uint8_t> ((ordinal >> (i * 8)) & 0xFF);
								// Выводим ключ файла из ключа архива
								if(nts::digest::hkdf(nts::digest::hash_t::SHA256, nts::view_t(), nts::view_t(secret, length), nts::view_t(info, sizeof(info)), key, KEY))
									// Накладываем гамму на поле
									result = cover(nts::view_t(key, KEY), data, size, offset);
								// Затираем ключ файла в обычной памяти
								nts::sys::wipe(key, KEY);
							}
						});
					}
				/**
				 * Если возникает ошибка
				 */
				} catch(const exception & error) {
					// Снимаем признак наложенной гаммы
					result = false;
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в журнал
						log::debug("%s", __PRETTY_FUNCTION__, {ordinal, data, size, offset}, log::flag_t::CRITICAL, error.what());
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в журнал
						log::print("%s", log::flag_t::CRITICAL, error.what());
					#endif
				}
			}
			// Выводим результат
			return result;
		}
		/**
		 * @brief Функция открытия сессии архива
		 *
		 * @details Ключ архива выводится Argon2id из пароля и укладывается на склад тайн на всё
		 *          время работы с архивом: ключ файла выводится из него без повторного вывода.
		 *
		 * @param params   параметры вывода ключа
		 * @param password пароль вывода ключа
		 * @param salt     соль вывода ключа
		 * @return         признак того, что сессия архива открыта
		 *
		 */
		bool sessionOpen(const params_t & params, const nts::view_t & password, const nts::view_t & salt) noexcept {
			// Ключ вывода гаммы
			uint8_t key[KEY];
			// Результат открытия сессии архива
			bool result = false;
			// Признак выведенного ключа
			bool derived = false;
			// Склад тайн
			vault_t & vault = vault_t::local();
			// Если параметры допустимы, а пароль и соль на месте
			if(allowed(params) && (password.size > 0) && (salt.size >= 8)){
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
					const string name = SECRET_ARCHIVE;
					// Если тайна ключа на склад уложена
					if(vault.store(name, key, KEY))
						// Сессия архива открыта
						result = true;
				/**
				 * Если возникает ошибка
				 */
				} catch(const exception & error) {
					// Снимаем признак открытой сессии архива
					result = false;
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в журнал
						log::debug("%s", __PRETTY_FUNCTION__, {}, log::flag_t::CRITICAL, error.what());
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
			// Ключ вывода гаммы
			uint8_t key[KEY];
			// Результат покрытия поля гаммой
			bool result = false;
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
						const vault_t::handle_t handle = vault.borrow(name);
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

/**
 * @file container.cpp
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
 * @brief Реализация формата honey-контейнера — открытый заголовок, таблица модели, поле семени
 *        фиксированного размера, предел без усечения, поля политики и подпись Ed25519, которая
 *        проверяется до вывода ключа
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
#include <exception>

/**
 * Подключаем заголовочные файлы проекта
 */
#include <sys/log.hpp>
#include <sys/wipe.hpp>
#include <sign/ed25519.hpp>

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
		 * @brief Смещение магии в заголовке
		 *
		 */
		static constexpr size_t OFFSET_MAGIC = 0x00;
		/**
		 * @brief Версия формата контейнера
		 *
		 */
		static constexpr uint8_t VERSION = 0x01;
		/**
		 * @brief Разновидность вывода ключа, которую ведёт модуль
		 *
		 * @details Значение совпадает с параметром y стандарта RFC 9106 у Argon2id
		 *
		 */
		static constexpr uint8_t KIND = 0x02;
		/**
		 * @brief Смещение версии формата в заголовке
		 *
		 */
		static constexpr size_t OFFSET_VERSION = 0x08;
		/**
		 * @brief Смещение профиля модели в заголовке
		 *
		 */
		static constexpr size_t OFFSET_PROFILE = 0x09;
		/**
		 * @brief Смещение разновидности вывода ключа в заголовке
		 *
		 */
		static constexpr size_t OFFSET_KIND = 0x0A;
		/**
		 * @brief Смещение признака подписи в заголовке
		 *
		 */
		static constexpr size_t OFFSET_SIGNED = 0x0B;
		/**
		 * @brief Смещение полей политики в заголовке
		 *
		 */
		static constexpr size_t OFFSET_POLICY = 0x0C;
		/**
		 * @brief Смещение длины груза в заголовке
		 *
		 */
		static constexpr size_t OFFSET_LENGTH = 0x10;
		/**
		 * @brief Смещение памяти вывода ключа в заголовке
		 *
		 */
		static constexpr size_t OFFSET_MEMORY = 0x18;
		/**
		 * @brief Смещение числа проходов вывода ключа в заголовке
		 *
		 */
		static constexpr size_t OFFSET_PASSES = 0x1C;
		/**
		 * @brief Смещение числа дорожек вывода ключа в заголовке
		 *
		 */
		static constexpr size_t OFFSET_LANES = 0x20;
		/**
		 * @brief Смещение соли вывода ключа в заголовке
		 *
		 */
		static constexpr size_t OFFSET_SALT = 0x24;
		/**
		 * @brief Смещение размера поля семени в заголовке
		 *
		 */
		static constexpr size_t OFFSET_FIELD = 0x34;
		/**
		 * @brief Смещение размера таблицы модели в заголовке
		 *
		 */
		static constexpr size_t OFFSET_MODEL = 0x3C;
		/**
		 * @brief Смещение подписи в заголовке
		 *
		 */
		static constexpr size_t OFFSET_SIGNATURE = 0x44;

		/**
		 * @brief Магия контейнера
		 *
		 * @details Восемь октетов, по которым контейнер отличается от всякого другого файла
		 *
		 */
		static constexpr uint8_t MAGIC[8] = {'A', 'W', 'H', 'H', 'O', 'N', 'E', 'Y'};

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
			// Выводим результат
			return result;
		}
		/**
		 * @brief Функция получения размера поля семени в октетах
		 *
		 * @details Размер поля зависит только от длины груза: иначе открытая длина семени выдавала бы,
		 *          насколько груз похож на корпус обманки. Длина кода у груза разная, поэтому хвост поля
		 *          заполняется случайностью, а груз, чей код в поле не помещается, отвергается.
		 *
		 * @param length длина груза в октетах
		 * @return       размер поля семени в октетах либо нуль, когда длина груза слишком велика
		 *
		 */
		size_t field(const size_t length) noexcept {
			// Размер поля семени в октетах
			size_t result = 0;
			// Если удвоенная длина груза с постоянной частью не переполняется
			if(length <= ((SIZE_MAX - FIELD) / 2))
				// Складываем удвоенную длину груза с постоянной частью
				result = ((length * 2) + FIELD);
			// Выводим результат
			return result;
		}
		/**
		 * @brief Функция записи заголовка контейнера
		 *
		 * @details Поле подписи остаётся нулевым: подписывается контейнер с нулевым полем подписи.
		 *
		 * @param data    буфер заголовка
		 * @param profile профиль модели
		 * @param policy  поля политики
		 * @param length  длина груза в октетах
		 * @param params  параметры вывода ключа
		 * @param salt    соль вывода ключа
		 * @param field   размер поля семени в октетах
		 * @param table   размер таблицы модели в октетах
		 * @param signing признак подписываемого контейнера
		 *
		 */
		static __AWH_INLINE__ void putHeader(uint8_t * data, const profile_t profile, const uint32_t policy, const size_t length, const params_t & params, const uint8_t * salt, const size_t field, const size_t table, const bool signing) noexcept {
			// Записываем магию контейнера
			::memcpy((data + OFFSET_MAGIC), MAGIC, sizeof(MAGIC));
			// Записываем версию формата
			data[OFFSET_VERSION] = VERSION;
			// Записываем профиль модели
			data[OFFSET_PROFILE] = static_cast <uint8_t> (profile);
			// Записываем разновидность вывода ключа
			data[OFFSET_KIND] = KIND;
			// Записываем признак подписи
			data[OFFSET_SIGNED] = (signing ? 0x01 : 0x00);
			// Записываем поля политики
			putNumber((data + OFFSET_POLICY), policy, 4);
			// Записываем длину груза
			putNumber((data + OFFSET_LENGTH), length, 8);
			// Записываем память вывода ключа
			putNumber((data + OFFSET_MEMORY), params.memory, 4);
			// Записываем число проходов вывода ключа
			putNumber((data + OFFSET_PASSES), params.passes, 4);
			// Записываем число дорожек вывода ключа
			putNumber((data + OFFSET_LANES), params.lanes, 4);
			// Записываем соль вывода ключа
			::memcpy((data + OFFSET_SALT), salt, SALT);
			// Записываем размер поля семени
			putNumber((data + OFFSET_FIELD), field, 8);
			// Записываем размер таблицы модели
			putNumber((data + OFFSET_MODEL), table, 8);
		}
		/**
		 * @brief Функция записи таблицы модели в контейнер
		 *
		 * @param data  буфер таблицы модели
		 * @param model квантованная статистика модели
		 *
		 */
		static __AWH_INLINE__ void putModel(uint8_t * data, const vector <uint16_t> & model) noexcept {
			/**
			 * Перебираем узлы таблицы модели
			 */
			for(size_t i = 0; i < model.size(); i++)
				// Записываем очередной узел таблицы модели
				putNumber((data + (i * sizeof(uint16_t))), model[i], sizeof(uint16_t));
		}
		/**
		 * @brief Функция чтения таблицы модели из контейнера
		 *
		 * @param data  буфер таблицы модели
		 * @param size  размер таблицы модели в октетах
		 * @param model квантованная статистика модели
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
		 * @brief Функция подписи контейнера
		 *
		 * @details Подпись покрывает весь контейнер, а поле подписи в подписываемом сообщении нулевое:
		 *          подпись пишется в контейнер после выработки.
		 *
		 * @param container буфер данных контейнера
		 * @param size      размер контейнера в октетах
		 * @param secret    зерно ключа подписи
		 * @return          признак того, что подпись выработана
		 *
		 */
		static __AWH_INLINE__ bool sign(uint8_t * container, const size_t size, const nts::view_t & secret) noexcept {
			// Результат выработки подписи контейнера
			bool result = false;
			// Модуль подписи
			nts::sign::ed25519_t signer;
			// Подпись контейнера
			uint8_t signature[SIGNATURE];
			/**
			 * Если ключ подписи установлен
			 */
			if(signer.secret(secret)){
				// Вырабатываем подпись контейнера
				result = signer.make(nts::view_t(container, size), signature);
				// Если подпись выработана
				if(result)
					// Переносим подпись в поле подписи контейнера
					::memcpy((container + OFFSET_SIGNATURE), signature, SIGNATURE);
			}
			// Затираем подпись в обычной памяти
			nts::sys::wipe(signature, SIGNATURE);
			// Сбрасываем модуль подписи с затиранием состояния
			signer.clear();
			// Выводим результат
			return result;
		}
		/**
		 * @brief Функция проверки подписи контейнера
		 *
		 * @details Проверка идёт по копии контейнера с нулевым полем подписи: подписывалось именно
		 *          такое сообщение, а контейнер постороннего менять нельзя.
		 *
		 * @param container буфер данных контейнера
		 * @param size      размер контейнера в октетах
		 * @param key       ключ проверки подписи
		 * @return          признак того, что подпись сошлась
		 *
		 */
		static __AWH_INLINE__ bool check(const void * container, const size_t size, const nts::view_t & key) noexcept {
			// Результат проверки подписи контейнера
			bool result = false;
			// Копия контейнера с нулевым полем подписи
			vector <uint8_t> message;
			// Модуль подписи
			nts::sign::ed25519_t signer;
			// Данные контейнера
			const uint8_t * data = static_cast <const uint8_t *> (container);
			// Копируем контейнер в сообщение
			message.assign(data, (data + size));
			// Обнуляем поле подписи в сообщении
			::memset((message.data() + OFFSET_SIGNATURE), 0, SIGNATURE);
			// Если ключ проверки подписи установлен
			if(signer.key(key))
				// Проверяем подпись контейнера
				result = signer.check(nts::view_t(message.data(), message.size()), nts::view_t((data + OFFSET_SIGNATURE), SIGNATURE));
			// Сбрасываем модуль подписи с затиранием состояния
			signer.clear();
			// Выводим результат
			return result;
		}
		/**
		 * @brief Функция чтения контейнера
		 *
		 * @details Разбор заголовка, проверка границ параметров и проверка подписи идут до вывода ключа,
		 *          поэтому отказ на них одинаков при любом пароле. Неверный пароль отказа не даёт:
		 *          поле семени покрывается гаммой по другому ключу, а декодер выдаёт ровно длину груза.
		 *
		 * @param container буфер данных контейнера
		 * @param size      размер контейнера в октетах
		 * @param password  пароль вывода ключа
		 * @param payload   груз, в который декодируется контейнер
		 * @param verify    открытый ключ проверки подписи либо пустой вид
		 * @return          признак того, что груз сформирован
		 *
		 */
		bool read(const void * container, const size_t size, const nts::view_t & password, vector <uint8_t> & payload, const nts::view_t & verify) noexcept {
			// Результат чтения контейнера
			bool result = false;
			// Параметры вывода ключа
			params_t params;
			// Поле семени
			vector <uint8_t> plain;
			// Квантованная статистика модели
			vector <uint16_t> model;
			// Профиль модели
			profile_t profile = profile_t::BINARY;
			// Данные контейнера
			const uint8_t * data = static_cast <const uint8_t *> (container);
			// Если заголовок контейнера на месте
			if((data != nullptr) && (size >= HEADER)){
				// Признак совпадения магии контейнера
				const bool magic = (::memcmp(data, MAGIC, sizeof(MAGIC)) == 0);
				// Разновидность вывода ключа в заголовке
				const uint8_t kind = data[OFFSET_KIND];
				// Профиль модели в заголовке
				const uint8_t raw = data[OFFSET_PROFILE];
				// Признак подписи контейнера
				const uint8_t signing = data[OFFSET_SIGNED];
				// Версия формата контейнера
				const uint8_t version = data[OFFSET_VERSION];
				// Получаем размер поля семени
				const uint64_t field = getNumber((data + OFFSET_FIELD), 8);
				// Получаем размер таблицы модели
				const uint64_t table = getNumber((data + OFFSET_MODEL), 8);
				// Получаем длину груза
				const uint64_t length = getNumber((data + OFFSET_LENGTH), 8);
				// Размер контейнера без заголовка
				const uint64_t rest = (size - HEADER);
				// Ожидаемый размер таблицы модели в октетах
				const uint64_t expected = ((raw == 0x01) ? (TABLE_TEXT * sizeof(uint16_t)) : (TABLE * sizeof(uint16_t)));
				// Память вывода ключа
				params.memory = static_cast <uint32_t> (getNumber((data + OFFSET_MEMORY), 4));
				// Число проходов вывода ключа
				params.passes = static_cast <uint32_t> (getNumber((data + OFFSET_PASSES), 4));
				// Число дорожек вывода ключа
				params.lanes = static_cast <uint32_t> (getNumber((data + OFFSET_LANES), 4));
				// Соль вывода ключа
				const nts::view_t salt((data + OFFSET_SALT), SALT);
				// Профиль модели
				profile = ((raw == 0x01) ? profile_t::TEXT : profile_t::BINARY);
				// Если заголовок цел, а размеры сходятся
				if(magic && (version == VERSION) && (raw <= 0x01) && (kind == KIND) && (signing <= 0x01) && (length <= static_cast <uint64_t> (SIZE_MAX)) && (table == expected) && (table <= rest) && (field == (rest - table)) && (field == honey::field(static_cast <size_t> (length))) && (field > 0) && allowed(params)){
					// Признак сошедшейся подписи
					bool verified = (signing == 0x00);
					// Если контейнер подписан
					if(signing == 0x01){
						// Если ключ проверки подписи подан
						if(verify.size == nts::sign::Ed25519::KEY_SIZE)
							// Проверяем подпись контейнера
							verified = check(data, size, verify);
					}
					// Если подпись контейнера сошлась
					if(verified){
						/**
						 * Выполняем перехват ошибок
						 */
						try {
							// Если таблица модели прочитана и пригодна
							if(getModel((data + HEADER), static_cast <size_t> (table), model) && valid(profile, model)){
								// Копируем поле семени из контейнера
								plain.assign((data + HEADER + table), (data + size));
								// Снимаем гамму с поля семени
								const bool covered = gamma(params, password, salt, plain.data(), plain.size(), 0);
								// Если гамма с поля семени снята
								if(covered)
									// Декодируем семя в груз
									result = decode(profile, model, plain.data(), plain.size(), static_cast <size_t> (length), 0, payload);
							}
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
								log::debug("%s", __PRETTY_FUNCTION__, {container, size, payload.size()}, log::flag_t::CRITICAL, error.what());
							/**
							 * Если режим отладки не включён
							 */
							#else
								// Записываем ошибку в журнал
								log::print("%s", log::flag_t::CRITICAL, error.what());
							#endif
						}
					}
				}
			}
			// Затираем поле семени в обычной памяти
			nts::sys::wipe(plain);
			// Выводим результат
			return result;
		}
		/**
		 * @brief Функция записи контейнера
		 *
		 * @details Соль берётся случайной внутри записи, поэтому две записи одного груза дают разные
		 *          контейнеры. Предел проверяется до записи, а контейнер, который в предел не
		 *          помещается либо чей код не помещается в поле семени, не пишется вовсе.
		 *
		 * @param profile   профиль модели
		 * @param model     квантованная статистика модели
		 * @param payload   буфер данных груза
		 * @param length    размер груза в октетах
		 * @param password  пароль вывода ключа
		 * @param container контейнер, в который пишется груз
		 * @param limit     предельный размер контейнера в октетах
		 * @param policy    поля политики
		 * @param params    параметры вывода ключа
		 * @param secret    закрытый ключ подписи либо пустой вид
		 * @return          признак того, что контейнер записан
		 *
		 */
		bool write(const profile_t profile, const vector <uint16_t> & model, const void * payload, const size_t length, const nts::view_t & password, vector <uint8_t> & container, const size_t limit, const uint32_t policy, const params_t & params, const nts::view_t & secret) noexcept {
			// Результат записи контейнера
			bool result = false;
			// Соль вывода ключа
			uint8_t salt[SALT];
			// Семя, в которое кодируется груз
			vector <uint8_t> seed;
			// Поле семени
			vector <uint8_t> plain;
			// Размер поля семени в октетах
			const size_t field = honey::field(length);
			// Размер таблицы модели в октетах
			const size_t table = (model.size() * sizeof(uint16_t));
			// Признак подписываемого контейнера
			const bool signing = (secret.size == nts::sign::Ed25519::KEY_SIZE);
			/**
			 * Выполняем перехват ошибок
			 */
			try {
				// Очищаем контейнер: усечённого контейнера не бывает
				container.clear();
				// Если статистика пригодна, груз на месте, параметры допустимы, а ключ подписи либо пуст, либо в тридцать два октета
				if(valid(profile, model) && ((payload != nullptr) || (length == 0)) && allowed(params) && ((secret.size == 0) || signing) && (field > 0)){
					// Размер контейнера в октетах
					const size_t size = (HEADER + table + field);
					// Если контейнер в предел помещается
					if(size <= limit){
						// Если семя сформировано
						if(encode(profile, model, payload, length, seed, field)){
							// Если соль записи набрана
							if(entropy(salt, SALT)){
								// Готовим поле семени
								plain.assign(field, 0);
								// Если поле семени наполнено
								if(fillField(plain.data(), field, seed)){
									// Покрываем поле семени гаммой по ключу из пароля
									const bool covered = gamma(params, password, nts::view_t(salt, SALT), plain.data(), field, 0);
									// Если поле семени покрыто
									if(covered){
										// Собираем контейнер
										container.assign(size, 0);
										// Записываем заголовок контейнера
										putHeader(container.data(), profile, policy, length, params, salt, field, table, signing);
										// Записываем таблицу модели в контейнер
										putModel((container.data() + HEADER), model);
										// Переносим поле семени в контейнер
										::memcpy((container.data() + HEADER + table), plain.data(), field);
										// Если контейнер подписывается
										if(signing){
											// Подписываем контейнер
											result = sign(container.data(), size, secret);
											// Если подпись выработать не удалось
											if(!result)
												// Очищаем контейнер: усечённого контейнера не бывает
												container.clear();
										// Если контейнер не подписывается
										} else
											// Контейнер записан
											result = true;
									}
								}
							}
						}
					}
				}
			/**
			 * Если возникает ошибка
			 */
			} catch(const exception & error) {
				// Снимаем признак записанного контейнера
				result = false;
				// Очищаем контейнер: усечённого контейнера не бывает
				container.clear();
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в журнал
					log::debug("%s", __PRETTY_FUNCTION__, {payload, length, limit, policy}, log::flag_t::CRITICAL, error.what());
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в журнал
					log::print("%s", log::flag_t::CRITICAL, error.what());
				#endif
			}
			// Затираем соль вывода ключа в обычной памяти
			nts::sys::wipe(salt, SALT);
			// Затираем семя в обычной памяти
			nts::sys::wipe(seed);
			// Затираем поле семени в обычной памяти
			nts::sys::wipe(plain);
			// Выводим результат
			return result;
		}
	};
};

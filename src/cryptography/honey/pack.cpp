/**
 * @file pack.cpp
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
 * @brief Реализация сборки и разборки архива: заголовок, таблицы моделей, поле индекса, поля
 *        чанков, покрытие ключами, подпись и обманка при неверном пароле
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
#include <algorithm>

/**
 * Подключаем заголовочные файлы A-NTS
 */
#include <nts/sys/wipe.hpp>
#include <nts/sign/ed25519.hpp>

/**
 * Подключаем заголовочные файлы проекта
 */
#include "../../../include/sys/log.hpp"

/**
 * Подключаем внутренний заголовочный файл модуля
 */
#include "internal/honey.hpp"

/**
 * Подключаем внутренних помощников полей и чисел
 */
#include "internal/field.inc"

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
		 * @brief Шестнадцатеричные знаки записи
		 *
		 */
		static constexpr string_view HEX = "0123456789ABCDEF";

		/**
		 * @brief Функция получения размера таблицы модели
		 *
		 * @param profile профиль модели
		 * @return        размер таблицы модели в октетах
		 *
		 */
		static constexpr size_t tableOf(const profile_t profile) noexcept {
			// Число узлов таблицы модели
			const size_t nodes = ((profile == profile_t::TEXT) ? TABLE_TEXT : TABLE);
			// Выводим размер таблицы модели
			return (nodes * sizeof(uint16_t));
		}
		/**
		 * @brief Функция приведения имени записи к безопасному виду
		 *
		 * @details Имя записи обязано лежать внутри корня архива: пустые части, точка и две точки
		 *          отбрасываются. Обратный разделитель тоже считается разделителем, но только когда
		 *          из-за него имя выходит за корень: так имя с обратным разделителем на системе, где
		 *          он разделителем не служит, остаётся прежним. Так архив не может записать файл за
		 *          пределами каталога, а обманка при неверном пароле остаётся того же вида.
		 *
		 * @param name имя записи архива
		 *
		 */
		static __AWH_INLINE__ void safeName(string & name) noexcept {
			// Очередная часть имени
			string part = "";
			// Части имени записи
			vector <string> parts;
			/**
			 * Перебираем знаки имени записи
			 */
			for(const char sign : name){
				// Если знак является разделителем
				if(sign == '/'){
					// Добавляем очередную часть имени
					parts.push_back(part);
					// Очищаем очередную часть имени
					part.clear();
				// Иначе знак относится к части имени
				} else
					// Дописываем знак в очередную часть имени
					part.push_back(sign);
			}
			// Добавляем последнюю часть имени
			parts.push_back(part);
			// Безопасное имя записи
			string result = "";
			/**
			 * Перебираем части имени записи
			 */
			for(const string & item : parts){
				// Если часть имени пуста либо является точкой или двумя точками
				if(item.empty() || (item == ".") || (item == ".."))
					// Часть имени отбрасывается
					continue;
				// Если безопасное имя не пусто
				if(!result.empty())
					// Дописываем разделитель
					result.push_back('/');
				// Дописываем часть имени
				result.append(item);
			}
			// Если в безопасном имени есть обратный разделитель
			if(result.find('\\') != string::npos){
				// Очередная часть имени
				string piece = "";
				// Признак выхода имени за корень архива
				bool escape = false;
				// Части имени по обратному разделителю
				vector <string> inner;
				/**
				 * Перебираем знаки безопасного имени
				 */
				for(const char sign : result){
					// Если знак является обратным разделителем
					if(sign == '\\'){
						// Добавляем очередную часть имени
						inner.push_back(piece);
						// Очищаем очередную часть имени
						piece.clear();
					// Иначе знак относится к части имени
					} else
						// Дописываем знак в очередную часть имени
						piece.push_back(sign);
				}
				// Добавляем последнюю часть имени
				inner.push_back(piece);
				/**
				 * Перебираем части имени по обратному разделителю
				 */
				for(const string & item : inner){
					// Если часть имени пуста либо является точкой или двумя точками
					if(item.empty() || (item == ".") || (item == "..")){
						// Имя выходит за корень архива
						escape = true;
						// Выходим из перебора
						break;
					}
				}
				// Если имя выходит за корень архива
				if(escape){
					// Безопасное имя без опасных частей
					string safe = "";
					/**
					 * Перебираем части имени по обратному разделителю
					 */
					for(const string & item : inner){
						// Если часть имени пуста либо является точкой или двумя точками
						if(item.empty() || (item == ".") || (item == ".."))
							// Часть имени отбрасывается
							continue;
						// Если безопасное имя не пусто
						if(!safe.empty())
							// Дописываем разделитель
							safe.push_back('/');
						// Дописываем часть имени
						safe.append(item);
					}
					// Заменяем безопасное имя
					result = safe;
				}
			}
			// Если безопасное имя опустело, ставим заглушку
			name = (result.empty() ? "unnamed" : result);
		}
		/**
		 * @brief Функция записи таблицы модели в октеты
		 *
		 * @param model таблица модели
		 * @param data  буфер записи
		 *
		 */
		static __AWH_INLINE__ void putModel(const vector <uint16_t> & model, uint8_t * data) noexcept {
			/**
			 * Перебираем узлы таблицы модели
			 */
			for(size_t i = 0; i < model.size(); i++)
				// Записываем очередной узел таблицы модели
				putNumber((data + (i * sizeof(uint16_t))), model[i], sizeof(uint16_t));
		}
		/**
		 * @brief Функция получения размера области полей чанков файла
		 *
		 * @param size размер содержимого файла в октетах
		 * @return     размер области полей чанков файла в октетах
		 *
		 */
		static __AWH_INLINE__ uint64_t regionOf(const uint64_t size) noexcept {
			// Размер области полей чанков файла
			uint64_t result = 0;
			// Число чанков содержимого файла
			const uint64_t count = chunks(size);
			/**
			 * Перебираем чанки содержимого файла
			 */
			for(uint64_t i = 0; i < count; i++){
				// Длина очередного чанка
				const uint64_t length = min(static_cast <uint64_t> (CHUNK), (size - (i * CHUNK)));
				// Дополняем область полем очередного чанка
				result += field(length);
			}
			// Выводим размер области полей чанков файла
			return result;
		}
		/**
		 * @brief Функция подписи архива
		 *
		 * @details Подпись считается по всему архиву с нулевым полем подписи, затем поле заполняется.
		 *
		 * @param archive буфер архива
		 * @param size    размер архива в октетах
		 * @param secret  закрытый ключ подписи
		 * @return        признак того, что архив подписан
		 *
		 */
		static __AWH_INLINE__ bool signArchive(uint8_t * archive, const size_t size, const nts::view_t & secret) noexcept {
			// Результат подписи архива
			bool result = false;
			// Подпись архива
			uint8_t signature[SIGNATURE];
			// Модуль подписи
			nts::sign::ed25519_t signer;
			// Обнуляем поле подписи архива
			::memset((archive + OFFSET_ARCHIVE_SIGNATURE), 0, SIGNATURE);
			// Если закрытый ключ подписи установлен
			if(signer.secret(secret)){
				// Подписываем архив
				result = signer.make(nts::view_t(archive, size), signature);
				// Если подпись получена
				if(result)
					// Записываем подпись в поле архива
					::memcpy((archive + OFFSET_ARCHIVE_SIGNATURE), signature, SIGNATURE);
			}
			// Затираем подпись в обычной памяти
			nts::sys::wipe(signature, SIGNATURE);
			// Сбрасываем модуль подписи с затиранием состояния
			signer.clear();
			// Выводим результат
			return result;
		}
		/**
		 * @brief Функция проверки подписи архива
		 *
		 * @param archive буфер архива
		 * @param size    размер архива в октетах
		 * @param key     ключ проверки подписи
		 * @return        признак того, что подпись сошлась
		 *
		 */
		static __AWH_INLINE__ bool checkArchive(const void * archive, const size_t size, const nts::view_t & key) noexcept {
			// Результат проверки подписи архива
			bool result = false;
			// Копия архива с нулевым полем подписи
			vector <uint8_t> message;
			// Модуль подписи
			nts::sign::ed25519_t signer;
			// Данные архива
			const uint8_t * data = static_cast <const uint8_t *> (archive);
			// Копируем архив в сообщение
			message.assign(data, (data + size));
			// Обнуляем поле подписи в сообщении
			::memset((message.data() + OFFSET_ARCHIVE_SIGNATURE), 0, SIGNATURE);
			// Если ключ проверки подписи установлен
			if(signer.key(key))
				// Проверяем подпись архива
				result = signer.check(nts::view_t(message.data(), message.size()), nts::view_t((data + OFFSET_ARCHIVE_SIGNATURE), SIGNATURE));
			// Сбрасываем модуль подписи с затиранием состояния
			signer.clear();
			// Выводим результат
			return result;
		}

		/**
		 * @brief Функция разборки архива
		 *
		 * @details Структура архива проверяется до вывода ключа, поэтому отказ на ней одинаков при
		 *          любом пароле. После вывода ключа отказа нет: если индекс не разобрался, архив
		 *          отдаёт обманку — записи и содержимое собираются по объявленным в заголовке размерам.
		 *
		 * @param archive  буфер архива
		 * @param size     размер архива в октетах
		 * @param password пароль вывода ключа
		 * @param entries  записи индекса архива
		 * @param contents содержимое файлов архива
		 * @param verify   ключ проверки подписи либо пустой вид
		 * @return         признак того, что архив разобран
		 *
		 */
		bool unpack(const void * archive, const size_t size, const nts::view_t & password, vector <entry_t> & entries, vector <vector <uint8_t>> & contents, const nts::view_t & verify) noexcept {
			// Результат разборки архива
			bool result = false;
			// Очищаем записи индекса архива
			entries.clear();
			// Очищаем содержимое файлов архива
			contents.clear();
			/**
			 * Выполняем перехват ошибок
			 */
			try {
				// Данные архива
				const uint8_t * data = static_cast <const uint8_t *> (archive);
				// Если архива нет либо он короче заголовка
				if((data == nullptr) || (size < ARCHIVE_HEADER))
					// Разобрать архив нельзя
					return false;
				// Если магия архива не совпала
				if(::memcmp((data + OFFSET_ARCHIVE_MAGIC), ARCHIVE_MAGIC, (sizeof(ARCHIVE_MAGIC) - 1)) != 0)
					// Разобрать архив нельзя
					return false;
				// Если издание архива чужое
				if(data[OFFSET_ARCHIVE_VERSION] != ARCHIVE_VERSION)
					// Разобрать архив нельзя
					return false;
				// Профиль модели имён
				const uint8_t namesProfile = data[OFFSET_ARCHIVE_NAMES];
				// Профиль модели содержимого
				const uint8_t contentProfile = data[OFFSET_ARCHIVE_CONTENT];
				// Если профили моделей недопустимы
				if((namesProfile > 0x01) || (contentProfile > 0x01))
					// Разобрать архив нельзя
					return false;
				// Признак подписи архива
				const uint8_t signed_ = data[OFFSET_ARCHIVE_SIGNED];
				// Если признак подписи недопустим
				if(signed_ > 0x01)
					// Разобрать архив нельзя
					return false;
				// Параметры вывода ключа
				params_t params;
				// Читаем память вывода ключа
				params.memory = static_cast <uint32_t> (getNumber((data + OFFSET_ARCHIVE_MEMORY), 4));
				// Читаем число проходов вывода ключа
				params.passes = static_cast <uint32_t> (getNumber((data + OFFSET_ARCHIVE_PASSES), 4));
				// Читаем число дорожек вывода ключа
				params.lanes = static_cast <uint32_t> (getNumber((data + OFFSET_ARCHIVE_LANES), 4));
				// Если параметры вывода ключа недопустимы
				if(!allowed(params))
					// Разобрать архив нельзя
					return false;
				// Число записей индекса
				const uint64_t count = getNumber((data + OFFSET_ARCHIVE_ENTRIES), 8);
				// Если число записей индекса превышает предел архива
				if(count >= ARCHIVE_FILES)
					// Разобрать архив нельзя
					return false;
				// Размер поля семени индекса
				const uint64_t indexField = getNumber((data + OFFSET_ARCHIVE_INDEX), 8);
				// Суммарный размер полей чанков
				const uint64_t chunkField = getNumber((data + OFFSET_ARCHIVE_CHUNKS), 8);
				// Размер таблицы модели имён
				const size_t namesTable = tableOf(static_cast <profile_t> (namesProfile));
				// Размер таблицы модели содержимого
				const size_t contentTable = tableOf(static_cast <profile_t> (contentProfile));
				// Если размеры полей недопустимы
				if((indexField < FIELD) || ((indexField % 2) != 0) || ((chunkField % 2) != 0))
					// Разобрать архив нельзя
					return false;
				// Если поле чанков не пусто, но короче поля одного чанка
				if((chunkField != 0) && (chunkField < FIELD))
					// Разобрать архив нельзя
					return false;
				// Если число записей и поля чанков не согласуются
				if(((count == 0) && (chunkField != 0)) || ((count != 0) && (chunkField == 0)))
					// Разобрать архив нельзя
					return false;
				// Ожидаемый размер архива
				const uint64_t total = (ARCHIVE_HEADER + namesTable + contentTable + indexField + chunkField);
				// Если размер архива не сошёлся
				if(total != size)
					// Разобрать архив нельзя
					return false;
				// Если архив подписан
				if(signed_ == 0x01){
					// Если ключ проверки подписи не подан либо подпись не сошлась
					if((verify.size != nts::sign::Ed25519::KEY_SIZE) || !checkArchive(archive, size, verify))
						// Разобрать архив нельзя
						return false;
				}
				// Квантованная статистика модели имён
				vector <uint16_t> names;
				// Квантованная статистика модели содержимого
				vector <uint16_t> content;
				// Читаем таблицу модели имён
				if(!getModel((data + ARCHIVE_HEADER), namesTable, names) || !valid(static_cast <profile_t> (namesProfile), names))
					// Разобрать архив нельзя
					return false;
				// Читаем таблицу модели содержимого
				if(!getModel((data + ARCHIVE_HEADER + namesTable), contentTable, content) || !valid(static_cast <profile_t> (contentProfile), content))
					// Разобрать архив нельзя
					return false;
				// Поле семени индекса в архиве
				const uint8_t * index = (data + ARCHIVE_HEADER + namesTable + contentTable);
				// Поля семян чанков в архиве
				const uint8_t * chunkSeeds = (index + indexField);
				// Вид соли вывода ключа
				const nts::view_t saltView((data + OFFSET_ARCHIVE_SALT), SALT);
				// Открываем сессию архива
				if(!sessionOpen(params, password, saltView))
					// Разобрать архив нельзя
					return false;
				// Поле семени индекса
				vector <uint8_t> indexSeed(index, (index + indexField));
				// Снимаем гамму с поля семени индекса
				bool covered = sessionCover(indexSeed.data(), indexSeed.size(), 0);
				// Сериализованный индекс архива
				vector <uint8_t> indexData;
				// Длина груза индекса
				const uint64_t indexLength = ((indexField - FIELD) / 2);
				// Признак разобранного индекса
				bool real = false;
				// Если гамма с поля индекса снята и индекс декодирован
				if(covered && decode(static_cast <profile_t> (namesProfile), names, indexSeed.data(), indexSeed.size(), static_cast <size_t> (indexLength), 0, indexData))
					// Индекс считается настоящим, если разобрался и число записей сошлось
					real = parse(indexData, entries) && (entries.size() == count);
				// Если индекс настоящий, проверяем записи индекса и сумму полей чанков
				if(real){
					// Сумма полей чанков записей
					uint64_t sum = 0;
					// Признак согласованности записей индекса
					bool consistent = true;
					/**
					 * Перебираем записи индекса архива
					 */
					for(const entry_t & entry : entries){
						// Если запись каталог
						if(entry.directory){
							// У каталога чанков содержимого быть не должно
							if(entry.chunks != 0)
								// Записи индекса не согласованы
								consistent = false;
						// Иначе если число чанков не совпало с размером содержимого либо не помещается в поле чанков
						} else if((entry.chunks != chunks(entry.size)) || (entry.chunks > (chunkField / FIELD)))
							// Записи индекса не согласованы
							consistent = false;
						// Иначе запись файла согласована
						else
							// Дополняем сумму областью полей чанков записи
							sum += regionOf(entry.size);
					}
					// Если записи индекса не согласованы либо сумма полей чанков не совпала с заголовком
					if(!consistent || (sum != chunkField))
						// Индекс настоящим не считается
						real = false;
				}
				// Если индекс настоящий
				if(real){
					// Смещение очередной области полей чанков
					size_t offset = 0;
					/**
					 * Перебираем записи индекса архива
					 */
					for(size_t i = 0; i < entries.size(); i++){
						// Содержимое очередного файла
						vector <uint8_t> payload;
						// Если запись не каталог
						if(!entries[i].directory){
							// Размер области полей чанков файла
							const uint64_t region = regionOf(entries[i].size);
							// Поля семян чанков файла
							vector <uint8_t> seeds((chunkSeeds + offset), (chunkSeeds + offset + region));
							// Снимаем гамму с полей семян чанков ключом файла
							if(sessionFile(entries[i].ordinal, seeds.data(), seeds.size(), 0)){
								// Смещение очередного поля семени чанка
								size_t inner = 0;
								/**
								 * Перебираем чанки содержимого файла
								 */
								for(uint64_t j = 0; j < entries[i].chunks; j++){
									// Длина очередного чанка
									const size_t length = static_cast <size_t> (min(static_cast <uint64_t> (CHUNK), (entries[i].size - (j * CHUNK))));
									// Поле семени очередного чанка
									const size_t field = static_cast <size_t> (awh::honey::field(length));
									// Декодированный чанк
									vector <uint8_t> chunk;
									// Декодируем чанк из поля семени
									if(decode(static_cast <profile_t> (contentProfile), content, (seeds.data() + inner), field, length, 0, chunk))
										// Дописываем чанк в содержимое файла
										payload.insert(payload.end(), chunk.begin(), chunk.end());
									// Смещаемся на поле семени чанка
									inner += field;
								}
							}
							// Смещаемся на область полей чанков файла
							offset += static_cast <size_t> (region);
						}
						// Добавляем содержимое очередного файла
						contents.push_back(payload);
					}
				// Иначе архив отдаёт обманку
				} else {
					// Очищаем записи индекса архива
					entries.clear();
					// Очищаем содержимое файлов архива
					contents.clear();
					// Число чанков обманки
					uint64_t total = 0;
					// Если поля чанков в архиве есть
					if(chunkField > 0){
						// Минимальное число чанков, при котором длина чанка не превышает предел
						const uint64_t minimal = ((chunkField + (2 * CHUNK + FIELD) - 1) / (2 * CHUNK + FIELD));
						// Суммарная длина содержимого чанков
						total = ((chunkField - (minimal * FIELD)) / 2);
						/**
						 * Перебираем записи обманки
						 */
						for(uint64_t i = 0; i < count; i++){
							// Запись обманки
							entry_t entry;
							// Порядковый номер записи обманки
							entry.ordinal = (i + 1);
							// Признак каталога
							entry.directory = false;
							// Начало имени записи обманки в декодированном индексе
							const size_t begin = static_cast <size_t> (min(static_cast <uint64_t> (indexData.size()), (i * 16)));
							// Длина имени записи обманки
							const size_t length = static_cast <size_t> (min(static_cast <uint64_t> (16), (static_cast <uint64_t> (indexData.size()) - begin)));
							// Имя записи обманки в шестнадцатеричной записи
							string name = "";
							/**
							 * Перебираем октеты имени записи обманки
							 */
							for(size_t j = begin; j < (begin + length); j++){
								// Дописываем старший разряд октета
								name.push_back(HEX[(indexData[j] >> 4) & 0x0F]);
								// Дописываем младший разряд октета
								name.push_back(HEX[indexData[j] & 0x0F]);
							}
							// Записываем имя записи обманки
							entry.name = name;
							// Права доступа записи обманки
							entry.mode = 0;
							// Размер содержимого файла обманки
							entry.size = 0;
							// Время изменения записи обманки
							entry.mtime = 0;
							// Число чанков содержимого файла обманки
							entry.chunks = 0;
							// Добавляем запись обманки
							entries.push_back(entry);
						}
						// Если записи обманки есть
						if(!entries.empty()){
							// Смещение очередного поля семени чанка
							size_t offset = 0;
							// Остаток длины содержимого чанков
							uint64_t rest = total;
							// Содержимое первой записи обманки
							vector <uint8_t> payload;
							/**
							 * Перебираем чанки обманки
							 */
							for(uint64_t j = 0; j < minimal; j++){
								// Длина очередного чанка обманки
								const uint64_t length = min(static_cast <uint64_t> (CHUNK), rest);
								// Поле семени очередного чанка обманки
								const size_t field = static_cast <size_t> (awh::honey::field(length));
								// Декодированный чанк обманки
								vector <uint8_t> chunk;
								// Декодируем чанк обманки из поля семени
								if(decode(static_cast <profile_t> (contentProfile), content, (chunkSeeds + offset), field, static_cast <size_t> (length), 0, chunk))
									// Дописываем чанк в содержимое обманки
									payload.insert(payload.end(), chunk.begin(), chunk.end());
								// Смещаемся на поле семени чанка
								offset += field;
								// Уменьшаем остаток длины содержимого
								rest -= length;
							}
							// Число чанков первой записи обманки
							entries[0].chunks = minimal;
							// Размер содержимого первой записи обманки
							entries[0].size = payload.size();
							// Содержимое первой записи обманки
							contents.push_back(payload);
							/**
							 * Дополняем остальные записи обманки пустым содержимым
							 */
							for(uint64_t i = 1; i < count; i++)
								// Добавляем пустое содержимое
								contents.push_back(vector <uint8_t> ());
						}
					// Иначе полей чанков в архиве нет
					} else {
						/**
						 * Перебираем записи обманки
						 */
						for(uint64_t i = 0; i < count; i++){
							// Запись обманки
							entry_t entry;
							// Права доступа записи обманки
							entry.mode = 0;
							// Размер содержимого файла обманки
							entry.size = 0;
							// Время изменения записи обманки
							entry.mtime = 0;
							// Число чанков содержимого файла обманки
							entry.chunks = 0;
							// Порядковый номер записи обманки
							entry.ordinal = (i + 1);
							// Признак каталога
							entry.directory = false;
							// Добавляем запись обманки
							entries.push_back(entry);
							// Добавляем пустое содержимое
							contents.push_back(vector <uint8_t> ());
						}
					}
				}
				/**
				 * Перебираем записи индекса архива
				 */
				for(entry_t & entry : entries)
					// Приводим имя записи к безопасному виду
					safeName(entry.name);
				// Закрываем сессию архива
				sessionClose();
				// Разборка архива удалась
				result = true;
			/**
			 * Если возникает ошибка
			 */
			} catch(const exception & error) {
				// Очищаем записи индекса архива
				entries.clear();
				// Очищаем содержимое файлов архива
				contents.clear();
				// Снимаем признак разобранного архива
				result = false;
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в журнал
					log::debug("%s", __PRETTY_FUNCTION__, {archive, size}, log::flag_t::CRITICAL, error.what());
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
		 * @brief Функция сборки архива
		 *
		 * @details Заголовок, таблицы моделей имён и содержимого, поле семени индекса и поля семян
		 *          чанков собираются в один буфер. Поле индекса покрывается гаммой ключа архива,
		 *          поля чанков файла — гаммой ключа этого файла.
		 *
		 * @param names    квантованная статистика модели имён
		 * @param content  квантованная статистика модели содержимого
		 * @param entries  записи индекса архива
		 * @param contents содержимое файлов архива
		 * @param params   параметры вывода ключа
		 * @param password пароль вывода ключа
		 * @param archive  буфер собранного архива
		 * @param limit    предельный размер архива в октетах
		 * @param policy   поля политики
		 * @param secret   закрытый ключ подписи либо пустой вид
		 * @return         признак того, что архив собран
		 *
		 */
		bool pack(const vector <uint16_t> & names, const vector <uint16_t> & content, const vector <entry_t> & entries, const vector <vector <uint8_t>> & contents, const params_t & params, const nts::view_t & password, vector <uint8_t> & archive, const size_t limit, const uint32_t policy, const nts::view_t & secret) noexcept {
			// Результат сборки архива
			bool result = false;
			// Очищаем буфер архива
			archive.clear();
			/**
			 * Выполняем перехват ошибок
			 */
			try {
				// Если число записей и содержимого не совпадает
				if(entries.size() != contents.size())
					// Собрать архив нельзя
					return false;
				// Если модели имён и содержимого непригодны
				if(!valid(profile_t::TEXT, names) || !valid(profile_t::BINARY, content))
					// Собрать архив нельзя
					return false;
				// Если параметры вывода ключа недопустимы либо пароля нет
				if(!allowed(params) || (password.size == 0))
					// Собрать архив нельзя
					return false;
				/**
				 * Перебираем записи индекса архива
				 */
				for(size_t i = 0; i < entries.size(); i++){
					// Если запись каталог
					if(entries[i].directory){
						// У каталога содержимого быть не должно
						if(!contents[i].empty() || (entries[i].chunks != 0))
							// Собрать архив нельзя
							return false;
					// Иначе запись файл
					} else {
						// Размер содержимого обязан совпасть с записью
						if((entries[i].size != contents[i].size()) || (entries[i].chunks != chunks(contents[i].size())))
							// Собрать архив нельзя
							return false;
					}
				}
				// Сериализованный индекс архива
				vector <uint8_t> indexData;
				// Сериализуем индекс архива
				if(!index(entries, indexData))
					// Собрать архив нельзя
					return false;
				// Поле семени индекса
				vector <uint8_t> indexSeed;
				// Кодируем индекс архива в поле семени
				if(!encode(profile_t::TEXT, names, indexData.data(), indexData.size(), indexSeed, limit))
					// Собрать архив нельзя
					return false;
				// Размер поля семени индекса
				const size_t indexField = field(indexData.size());
				// Если семя индекса в поле не помещается
				if(indexSeed.size() > indexField)
					// Собрать архив нельзя
					return false;
				// Размеры областей полей чанков файлов
				vector <uint64_t> regions;
				// Поля семян чанков
				vector <uint8_t> chunkSeeds;
				/**
				 * Перебираем содержимое файлов архива
				 */
				for(size_t i = 0; i < contents.size(); i++){
					// Начало области полей чанков файла
					const uint64_t begin = chunkSeeds.size();
					// Число чанков содержимого файла
					const uint64_t count = chunks(contents[i].size());
					/**
					 * Перебираем чанки содержимого файла
					 */
					for(uint64_t j = 0; j < count; j++){
						// Длина очередного чанка
						const size_t length = static_cast <size_t> (min(static_cast <uint64_t> (CHUNK), (contents[i].size() - (j * CHUNK))));
						// Поле семени очередного чанка
						vector <uint8_t> seed;
						// Кодируем чанк в поле семени
						if(!encode(profile_t::BINARY, content, (contents[i].data() + (j * CHUNK)), length, seed, limit))
							// Собрать архив нельзя
							return false;
						// Размер поля семени очередного чанка
						const size_t size = field(length);
						// Если семя чанка в поле не помещается
						if(seed.size() > size)
							// Собрать архив нельзя
							return false;
						// Начало поля семени очередного чанка
						const size_t place = chunkSeeds.size();
						// Готовим место под поле семени чанка
						chunkSeeds.resize((place + size), 0x00);
						// Наполняем поле семени чанка
						if(!fillField((chunkSeeds.data() + place), size, seed))
							// Собрать архив нельзя
							return false;
					}
					// Записываем размер области полей чанков файла
					regions.push_back(chunkSeeds.size() - begin);
				}
				// Размер таблицы модели имён
				const size_t namesTable = tableOf(profile_t::TEXT);
				// Размер таблицы модели содержимого
				const size_t contentTable = tableOf(profile_t::BINARY);
				// Размер собранного архива
				const uint64_t total = (ARCHIVE_HEADER + namesTable + contentTable + indexField + chunkSeeds.size());
				// Если архив в предел не помещается
				if(total > limit)
					// Собрать архив нельзя
					return false;
				// Соль вывода ключа
				uint8_t salt[SALT];
				// Готовим буфер архива
				archive.assign(static_cast <size_t> (total), 0x00);
				// Наполняем соль вывода ключа
				if(!entropy(salt, SALT)){
					// Очищаем буфер архива
					archive.clear();
					// Собрать архив нельзя
					return false;
				}
				// Данные архива
				uint8_t * data = archive.data();
				// Записываем магию архива
				::memcpy((data + OFFSET_ARCHIVE_MAGIC), ARCHIVE_MAGIC, (sizeof(ARCHIVE_MAGIC) - 1));
				// Записываем издание архива
				data[OFFSET_ARCHIVE_VERSION] = ARCHIVE_VERSION;
				// Записываем профиль модели имён
				data[OFFSET_ARCHIVE_NAMES] = static_cast <uint8_t> (profile_t::TEXT);
				// Записываем профиль модели содержимого
				data[OFFSET_ARCHIVE_CONTENT] = static_cast <uint8_t> (profile_t::BINARY);
				// Признак подписи архива
				const bool signing = (secret.size > 0);
				// Записываем признак подписи
				data[OFFSET_ARCHIVE_SIGNED] = (signing ? 0x01 : 0x00);
				// Записываем поля политики
				putNumber((data + OFFSET_ARCHIVE_POLICY), policy, 4);
				// Записываем параметры вывода ключа
				putNumber((data + OFFSET_ARCHIVE_MEMORY), params.memory, 4);
				putNumber((data + OFFSET_ARCHIVE_PASSES), params.passes, 4);
				putNumber((data + OFFSET_ARCHIVE_LANES), params.lanes, 4);
				// Записываем соль вывода ключа
				::memcpy((data + OFFSET_ARCHIVE_SALT), salt, SALT);
				// Записываем число записей индекса
				putNumber((data + OFFSET_ARCHIVE_ENTRIES), entries.size(), 8);
				// Записываем размер поля индекса
				putNumber((data + OFFSET_ARCHIVE_INDEX), indexField, 8);
				// Записываем суммарный размер полей чанков
				putNumber((data + OFFSET_ARCHIVE_CHUNKS), chunkSeeds.size(), 8);
				// Записываем таблицу модели имён
				putModel(names, (data + ARCHIVE_HEADER));
				// Записываем таблицу модели содержимого
				putModel(content, (data + ARCHIVE_HEADER + namesTable));
				// Поле семени индекса в архиве
				uint8_t * index = (data + ARCHIVE_HEADER + namesTable + contentTable);
				// Если поле семени индекса наполнить не удалось
				if(!fillField(index, indexField, indexSeed)){
					// Очищаем буфер архива
					archive.clear();
					// Собрать архив нельзя
					return false;
				}
				// Поля семян чанков в архиве
				uint8_t * chunks = (index + indexField);
				// Записываем поля семян чанков
				if(!chunkSeeds.empty())
					// Копируем поля семян чанков
					::memcpy(chunks, chunkSeeds.data(), chunkSeeds.size());
				// Вид соли вывода ключа
				const nts::view_t saltView(salt, SALT);
				// Открываем сессию архива
				if(!sessionOpen(params, password, saltView)){
					// Очищаем буфер архива
					archive.clear();
					// Собрать архив нельзя
					return false;
				}
				// Смещение очередной области полей чанков
				size_t offset = 0;
				// Признак покрытия полей архива
				bool covered = sessionCover(index, indexField, 0);
				/**
				 * Перебираем области полей чанков файлов
				 */
				for(size_t i = 0; (i < regions.size()) && covered; i++){
					// Если область полей чанков файла не пуста
					if(regions[i] > 0)
						// Покрываем область полей чанков ключом файла
						covered = sessionFile(entries[i].ordinal, (chunks + offset), static_cast <size_t> (regions[i]), 0);
					// Смещаемся на размер области
					offset += static_cast <size_t> (regions[i]);
				}
				// Закрываем сессию архива
				sessionClose();
				// Если поля архива покрыть не удалось
				if(!covered){
					// Очищаем буфер архива
					archive.clear();
					// Собрать архив нельзя
					return false;
				}
				// Если архив подписывается
				if(signing && !signArchive(data, archive.size(), secret)){
					// Очищаем буфер архива
					archive.clear();
					// Собрать архив нельзя
					return false;
				}
				// Сборка архива удалась
				result = true;
			/**
			 * Если возникает ошибка
			 */
			} catch(const exception & error) {
				// Очищаем буфер архива
				archive.clear();
				// Снимаем признак собранного архива
				result = false;
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в журнал
					log::debug("%s", __PRETTY_FUNCTION__, {
						names.size(), content.size(),
						entries.size(), contents.size(),
						limit, policy
					}, log::flag_t::CRITICAL, error.what());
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

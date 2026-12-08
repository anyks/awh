/**
 * @file frame.cpp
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
 * @brief Реализация открытых каркасов honey-контейнера — синтаксически верные оболочки файлов JPEG,
 *        MP3, PE и ELF, внутри которых лежит сам контейнер; тип файла раскрывается открыто, а байты
 *        каркаса зависят только от размера контейнера
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартные заголовочные файлы
 */
#include <vector>
#include <cstdint>
#include <cstring>
#include <cstddef>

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
		 * @brief Число звуковых кадров в каркасе MP3
		 *
		 * @details Одного кадра мало: разборщики звука ищут два соседних кадра подряд, поэтому каркас
		 *          несёт несколько кадров тишины.
		 *
		 */
		static constexpr size_t MP3_FRAMES = 8;
		/**
		 * @brief Размер звукового кадра MPEG-1 Layer III в октетах
		 *
		 * @details Длина кадра считается по формуле стандарта: 144·битовая скорость / частота
		 *          дискретизации, то есть 144·128000/44100 = 417 октетов вместе с заголовком.
		 *
		 */
		static constexpr size_t MP3_FRAME = 417;
		/**
		 * @brief Размер заголовка тега ID3v2 в октетах
		 *
		 */
		static constexpr size_t MP3_HEADER = 10;
		/**
		 * @brief Наибольший размер тела тега ID3v2 в октетах
		 *
		 * @details Размер тела тега пишется четырьмя октетами по семь разрядов
		 *
		 */
		static constexpr size_t MP3_TAG = 0x0FFFFFFF;
		/**
		 * @brief Размер заголовка кадра ID3v2.3 в октетах
		 *
		 */
		static constexpr size_t MP3_FRAME_HEADER = 10;

		/**
		 * @brief Размер подписи и заголовка COFF в октетах
		 *
		 */
		static constexpr size_t PE_COFF = 0x18;
		/**
		 * @brief Граница выравнивания файла PE в октетах
		 *
		 */
		static constexpr size_t PE_ALIGN = 0x200;
		/**
		 * @brief Смещение заголовка PE в файле
		 *
		 */
		static constexpr size_t PE_OFFSET = 0x40;
		/**
		 * @brief Размер описания секции PE в октетах
		 *
		 */
		static constexpr size_t PE_SECTION = 0x28;
		/**
		 * @brief Размер необязательного заголовка PE в октетах
		 *
		 */
		static constexpr size_t PE_OPTIONAL = 0xF0;
		/**
		 * @brief Размер заголовков файла PE в октетах
		 *
		 * @details Заголовок DOS, подпись PE, заголовок COFF, необязательный заголовок и описание одной
		 *          секции занимают 368 октетов и выравниваются до границы файла.
		 *
		 */
		static constexpr size_t PE_HEADERS = 0x200;
		/**
		 * @brief Магия необязательного заголовка PE
		 *
		 */
		static constexpr uint64_t PE_MAGIC = 0x020B;
		/**
		 * @brief Машина файла PE
		 *
		 */
		static constexpr uint64_t PE_MACHINE = 0x8664;
		/**
		 * @brief Подсистема файла PE
		 *
		 */
		static constexpr uint64_t PE_SUBSYSTEM = 0x03;
		/**
		 * @brief Признаки динамической библиотеки файла PE
		 *
		 */
		static constexpr uint64_t PE_DLL = 0x8160;
		/**
		 * @brief Относительный адрес секции PE
		 *
		 */
		static constexpr uint64_t PE_RVA = 0x1000;
		/**
		 * @brief Базовый адрес образа PE
		 *
		 */
		static constexpr uint64_t PE_BASE = 0x140000000;
		/**
		 * @brief Граница выравнивания секций PE в октетах
		 *
		 */
		static constexpr size_t PE_SECTION_ALIGN = 0x1000;
		/**
		 * @brief Признаки файла PE
		 *
		 */
		static constexpr uint64_t PE_CHARACTERISTICS = 0x0022;
		/**
		 * @brief Признаки секции PE
		 *
		 */
		static constexpr uint64_t PE_SECTION_FLAGS = 0x40000040;

		/**
		 * @brief Размер таблицы имён секций ELF в октетах
		 *
		 */
		static constexpr size_t ELF_STRING = 18;
		/**
		 * @brief Смещение данных секции ELF в октетах
		 *
		 */
		static constexpr size_t ELF_DATA = 0x80;
		/**
		 * @brief Число секций файла ELF
		 *
		 */
		static constexpr size_t ELF_SECTIONS = 3;
		/**
		 * @brief Размер заголовка файла ELF в октетах
		 *
		 */
		static constexpr size_t ELF_HEADER = 0x40;
		/**
		 * @brief Размер заголовка программы ELF в октетах
		 *
		 */
		static constexpr size_t ELF_PROGRAM = 0x38;
		/**
		 * @brief Размер заголовка секции ELF в октетах
		 *
		 */
		static constexpr size_t ELF_SECTION = 0x40;
		/**
		 * @brief Граница выравнивания сегмента ELF в октетах
		 *
		 */
		static constexpr uint64_t ELF_ALIGN = 0x1000;
		/**
		 * @brief Базовый адрес образа ELF
		 *
		 */
		static constexpr uint64_t ELF_BASE = 0x400000;
		/**
		 * @brief Магия файла ELF
		 *
		 */
		static constexpr uint8_t ELF_MAGIC[4] = {0x7F, 'E', 'L', 'F'};

		/**
		 * @brief Идентификатор полезной нагрузки в каркасе
		 *
		 * @details Идентификатор повторяет магию контейнера и отличает сегменты контейнера от прочих
		 *          сегментов файла: без него разбор каркаса не отличил бы данные контейнера от чужих
		 *          данных того же типа.
		 *
		 */
		static constexpr uint8_t MARK[8] = {'A', 'W', 'H', 'H', 'O', 'N', 'E', 'Y'};
		/**
		 * @brief Размер идентификатора полезной нагрузки в октетах
		 *
		 */
		static constexpr size_t MARK_SIZE = sizeof(MARK);
		/**
		 * @brief Наибольший размер сегмента JPEG в октетах
		 *
		 */
		static constexpr size_t JPEG_SEGMENT = 0xFFFF;
		/**
		 * @brief Наибольший размер данных одного сегмента JPEG в октетах
		 *
		 * @details Длина сегмента считается вместе с полем длины и идентификатором полезной нагрузки
		 *
		 */
		static constexpr size_t JPEG_CHUNK = (JPEG_SEGMENT - 2 - MARK_SIZE);

		/**
		 * @brief Функция чтения размера тега ID3v2 из октетов
		 *
		 * @details Размер тела тега пишется четырьмя октетами по семь разрядов от старшего к младшему.
		 *
		 * @param data буфер чтения
		 * @return     прочитанный размер тела тега
		 *
		 */
		static __AWH_INLINE__ uint64_t getSynchsafe(const uint8_t * data) noexcept {
			// Прочитанный размер
			uint64_t result = 0;
			/**
			 * Перебираем октеты чтения от старшего к младшему
			 */
			for(size_t i = 0; i < 4; i++)
				// Дописываем очередной октет в размер
				result = ((result << 7) | static_cast <uint64_t> (data[i] & 0x7F));
			// Выводим прочитанный размер
			return result;
		}
		/**
		 * @brief Функция выравнивания размера по границе
		 *
		 * @param size     исходный размер в октетах
		 * @param boundary граница выравнивания в октетах
		 * @return         выровненный размер в октетах
		 *
		 */
		static __AWH_INLINE__ size_t aligned(const size_t size, const size_t boundary) noexcept {
			// Остаток от деления на границу
			const size_t rest = (size % boundary);
			// Выводим выровненный размер
			return ((rest == 0) ? size : (size + (boundary - rest)));
		}
		/**
		 * @brief Функция чтения беззнакового числа из октетов от старшего к младшему
		 *
		 * @param data буфер чтения
		 * @param size размер чтения в октетах
		 * @return     прочитанное число
		 *
		 */
		static __AWH_INLINE__ uint64_t getBig(const uint8_t * data, const size_t size) noexcept {
			// Прочитанное число
			uint64_t result = 0;
			/**
			 * Перебираем октеты чтения от старшего к младшему
			 */
			for(size_t i = 0; i < size; i++)
				// Дописываем очередной октет в число
				result = ((result << 8) | static_cast <uint64_t> (data[i]));
			// Выводим результат
			return result;
		}
		/**
		 * @brief Функция чтения беззнакового числа из октетов от младшего к старшему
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
		 * @brief Функция дописывания одного октета в буфер
		 *
		 * @param data  буфер записи
		 * @param octet записываемый октет
		 *
		 */
		static __AWH_INLINE__ void appendOctet(vector <uint8_t> & data, const uint8_t octet) noexcept {
			// Дописываем октет в буфер
			data.push_back(octet);
		}
		/**
		 * @brief Функция дописывания размера тега ID3v2 в буфер
		 *
		 * @details Размер тела тега пишется четырьмя октетами по семь разрядов от старшего к младшему
		 *
		 * @param data  буфер записи
		 * @param value записываемый размер
		 *
		 */
		static __AWH_INLINE__ void appendSynchsafe(vector <uint8_t> & data, const uint64_t value) noexcept {
			/**
			 * Перебираем октеты записи от старшего к младшему
			 */
			for(size_t i = 0; i < 4; i++)
				// Дописываем очередной октет размера
				data.push_back(static_cast <uint8_t> ((value >> ((3 - i) * 7)) & 0x7F));
		}
		/**
		 * @brief Функция записи беззнакового числа в октеты от младшего к старшему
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
		 * @brief Функция дописывания числа в буфер от старшего к младшему
		 *
		 * @param data  буфер записи
		 * @param value записываемое число
		 * @param size  размер записи в октетах
		 *
		 */
		static __AWH_INLINE__ void appendBig(vector <uint8_t> & data, const uint64_t value, const size_t size) noexcept {
			/**
			 * Перебираем октеты записи от старшего к младшему
			 */
			for(size_t i = 0; i < size; i++)
				// Дописываем очередной октет числа
				data.push_back(static_cast <uint8_t> ((value >> (((size - i) - 1) * 8)) & 0xFF));
		}
		/**
		 * @brief Функция дописывания октетов в буфер
		 *
		 * @param data   буфер записи
		 * @param source источник октетов
		 * @param size   размер источника в октетах
		 *
		 */
		static __AWH_INLINE__ void appendData(vector <uint8_t> & data, const void * source, const size_t size) noexcept {
			// Указатель на начало источника
			const uint8_t * bytes = static_cast <const uint8_t *> (source);
			/**
			 * Перебираем октеты источника
			 */
			for(size_t i = 0; i < size; i++)
				// Дописываем очередной октет в буфер
				data.push_back(bytes[i]);
		}
		/**
		 * @brief Функция записи сегмента JPEG
		 *
		 * @param output  буфер файла
		 * @param marker  маркер сегмента
		 * @param payload данные сегмента
		 * @param size    размер данных сегмента в октетах
		 *
		 */
		static __AWH_INLINE__ void putSegment(vector <uint8_t> & output, const uint8_t marker, const void * payload, const size_t size) noexcept {
			// Записываем маркер сегмента
			appendOctet(output, 0xFF);
			appendOctet(output, marker);
			// Записываем длину сегмента вместе с полем длины
			appendBig(output, (size + 2), 2);
			// Записываем данные сегмента
			appendData(output, payload, size);
		}
		/**
		 * @brief Функция записи сегментов приложения JPEG с контейнером
		 *
		 * @param container буфер данных контейнера
		 * @param size      размер контейнера в октетах
		 * @param output    файл, в который пишутся сегменты
		 *
		 */
		static __AWH_INLINE__ void putJpegSegments(const void * container, const size_t size, vector <uint8_t> & output) noexcept {
			// Указатель на начало контейнера
			const uint8_t * data = static_cast <const uint8_t *> (container);
			/**
			 * Перебираем сегменты приложения с контейнером
			 */
			for(size_t offset = 0; offset < size; offset += JPEG_CHUNK){
				// Размер данных очередного сегмента
				const size_t chunk = (((size - offset) < JPEG_CHUNK) ? (size - offset) : JPEG_CHUNK);
				// Записываем маркер сегмента приложения
				appendOctet(output, 0xFF);
				appendOctet(output, 0xE1);
				// Записываем длину сегмента вместе с полем длины и идентификатором
				appendBig(output, ((chunk + MARK_SIZE) + 2), 2);
				// Записываем идентификатор полезной нагрузки
				appendData(output, MARK, MARK_SIZE);
				// Записываем данные сегмента
				appendData(output, (data + offset), chunk);
			}
		}
		/**
		 * @brief Функция записи кадра PRIV с контейнером
		 *
		 * @param container буфер данных контейнера
		 * @param size      размер контейнера в октетах
		 * @param version   версия тега ID3v2
		 * @param output    файл, в который пишется кадр
		 *
		 */
		static __AWH_INLINE__ void putMp3Frame(const void * container, const size_t size, const uint8_t version, vector <uint8_t> & output) noexcept {
			// Указатель на начало контейнера
			const uint8_t * data = static_cast <const uint8_t *> (container);
			// Размер данных кадра вместе с идентификатором владельца
			const size_t content = ((MARK_SIZE + 1) + size);
			// Записываем имя кадра
			appendData(output, "PRIV", 4);
			// Если это тег ID3v2.4
			if(version == 0x04)
				// Записываем размер данных кадра синхронной записью
				appendSynchsafe(output, content);
			// Иначе это тег ID3v2.3
			else
				// Записываем размер данных кадра от старшего октета
				appendBig(output, content, 4);
			// Записываем флаги кадра
			appendOctet(output, 0x00);
			appendOctet(output, 0x00);
			// Записываем идентификатор владельца
			appendData(output, MARK, MARK_SIZE);
			// Записываем конец идентификатора владельца
			appendOctet(output, 0x00);
			// Записываем контейнер
			appendData(output, data, size);
		}
		/**
		 * @brief Функция упаковки контейнера в каркас JPEG
		 *
		 * @details Каркас - это наименьший верный файл JPEG: начало файла, сегмент JFIF, сегменты
		 *          приложения с контейнером, таблица квантования, описание кадра, две таблицы Хаффмана,
		 *          начало сканирования с одним блоком и конец файла.
		 *
		 * @param container буфер данных контейнера
		 * @param size      размер контейнера в октетах
		 * @param output    файл, в который пишется каркас вместе с контейнером
		 * @return          признак того, что каркас построен
		 *
		 */
		static __AWH_INLINE__ bool wrapJpeg(const void * container, const size_t size, vector <uint8_t> & output) noexcept {
			// Указатель на начало контейнера
			const uint8_t * data = static_cast <const uint8_t *> (container);
			// Сегмент JFIF: версия 1.1, единицы измерения не заданы, плотность 1×1, миниатюры нет
			static const uint8_t jfif[14] = {'J', 'F', 'I', 'F', 0x00, 0x01, 0x01, 0x00, 0x00, 0x01, 0x00, 0x01, 0x00, 0x00};
			// Описание кадра: точность восемь разрядов, кадр 8×8, одна составляющая
			static const uint8_t sof[9] = {0x08, 0x00, 0x08, 0x00, 0x08, 0x01, 0x01, 0x11, 0x00};
			// Начало сканирования: одна составляющая, таблицы нулевые
			static const uint8_t sos[6] = {0x01, 0x01, 0x00, 0x00, 0x3F, 0x00};
			// Таблица квантования: точность восемь разрядов, таблица нулевая
			uint8_t dqt[65] = {0x00};
			// Таблица Хаффмана: один код длины один на символ нуль
			uint8_t dht[18] = {0x00};
			// Очищаем файл
			output.clear();
			// Записываем начало файла
			appendOctet(output, 0xFF);
			appendOctet(output, 0xD8);
			// Записываем сегмент JFIF
			putSegment(output, 0xE0, jfif, sizeof(jfif));
			// Записываем сегменты приложения с контейнером
			putJpegSegments(data, size, output);
			/**
			 * Заполняем таблицу квантования
			 */
			for(size_t i = 1; i < sizeof(dqt); i++)
				// Записываем очередной шаг квантования
				dqt[i] = 0x10;
			// Записываем таблицу квантования
			putSegment(output, 0xDB, dqt, sizeof(dqt));
			// Записываем описание кадра
			putSegment(output, 0xC0, sof, sizeof(sof));
			// Записываем число кодов длины один
			dht[1] = 0x01;
			// Записываем таблицу Хаффмана постоянной составляющей
			putSegment(output, 0xC4, dht, sizeof(dht));
			// Меняем класс таблицы на таблицу переменной составляющей
			dht[0] = 0x10;
			// Записываем таблицу Хаффмана переменной составляющей
			putSegment(output, 0xC4, dht, sizeof(dht));
			// Записываем начало сканирования
			putSegment(output, 0xDA, sos, sizeof(sos));
			// Записываем один блок сканирования: нулевая постоянная составляющая и конец блока
			appendOctet(output, 0x3F);
			// Записываем конец файла
			appendOctet(output, 0xFF);
			appendOctet(output, 0xD9);
			// Выводим признак построенного каркаса
			return true;
		}
		/**
		 * @brief Функция извлечения контейнера из каркаса JPEG
		 *
		 * @details Разбор идёт по маркерам от начала файла до начала сканирования, а сегменты приложения
		 *          с идентификатором полезной нагрузки собираются в контейнер по порядку следования.
		 *
		 * @param data      буфер данных файла
		 * @param size      размер файла в октетах
		 * @param container контейнер, извлечённый из каркаса
		 * @return          признак того, что контейнер извлечён
		 *
		 */
		static __AWH_INLINE__ bool unwrapJpeg(const uint8_t * data, const size_t size, vector <uint8_t> & container) noexcept {
			// Результат извлечения
			bool result = false;
			// Смещение очередного маркера
			size_t offset = 2;
			// Очищаем контейнер
			container.clear();
			// Если файл начинается и заканчивается верно
			if((size >= 4) && (data[0] == 0xFF) && (data[1] == 0xD8) && (data[size - 2] == 0xFF) && (data[size - 1] == 0xD9)){
				// Признак целого разбора
				bool whole = true;
				/**
				 * Перебираем сегменты файла до начала сканирования
				 */
				while(offset < size){
					// Если маркер на месте
					if(((offset + 2) > size) || (data[offset] != 0xFF))
						// Разбор прерывается
						whole = false;
					// Иначе разбираем сегмент
					else {
						// Маркер сегмента
						const uint8_t marker = data[offset + 1];
						// Если это начало сканирования либо конец файла
						if((marker == 0xDA) || (marker == 0xD9))
							// Разбор сегментов закончен
							break;
						// Если это сегмент без длины
						else if((marker == 0x01) || ((marker >= 0xD0) && (marker <= 0xD8)))
							// Переходим к следующему маркеру
							offset += 2;
						// Иначе это сегмент с длиной
						else {
							// Если поля сегмента помещаются в файл
							if(((offset + 4) <= size)){
								// Длина сегмента вместе с полем длины
								const size_t length = static_cast <size_t> (getBig((data + offset + 2), 2));
								// Если длина сегмента верна
								if((length >= 2) && ((offset + 2 + length) <= size)){
									// Если это сегмент приложения с идентификатором полезной нагрузки
									if((marker == 0xE1) && ((length - 2) >= MARK_SIZE) && (::memcmp((data + offset + 4), MARK, MARK_SIZE) == 0))
										// Дописываем данные сегмента в контейнер
										appendData(container, (data + offset + 4 + MARK_SIZE), (length - 2 - MARK_SIZE));
									// Переходим к следующему сегменту
									offset += (2 + length);
								// Иначе длина сегмента неверна
								} else
									// Разбор прерывается
									whole = false;
							// Иначе поля сегмента в файл не помещаются
							} else
								// Разбор прерывается
								whole = false;
						}
					}
					// Если разбор прерван
					if(!whole)
						// Выходим из перебора
						break;
				}
				// Если разбор цел, а контейнер собран
				result = (whole && !container.empty());
			}
			// Выводим результат
			return result;
		}
		/**
		 * @brief Функция упаковки контейнера в каркас MP3
		 *
		 * @details Каркас - это тег ID3v2.3 с кадром PRIV, в котором лежит контейнер, и несколько
		 *          звуковых кадров MPEG-1 Layer III с тишиной.
		 *
		 * @param container буфер данных контейнера
		 * @param size      размер контейнера в октетах
		 * @param output    файл, в который пишется каркас вместе с контейнером
		 * @return          признак того, что каркас построен
		 *
		 */
		static __AWH_INLINE__ bool wrapMp3(const void * container, const size_t size, vector <uint8_t> & output) noexcept {
			// Результат упаковки
			bool result = false;
			// Указатель на начало контейнера
			const uint8_t * data = static_cast <const uint8_t *> (container);
			// Размер данных кадра вместе с идентификатором владельца
			const size_t content = ((MARK_SIZE + 1) + size);
			// Размер тела тега вместе с заголовком кадра
			const size_t body = (MP3_FRAME_HEADER + content);
			// Если тело тега помещается в размер тега
			if((body <= MP3_TAG) && ((MP3_HEADER + body) <= SIZE_MAX)){
				// Очищаем файл
				output.clear();
				// Записываем магию тега
				appendData(output, "ID3", 3);
				// Записываем версию тега
				appendOctet(output, 0x03);
				// Записываем младшую версию тега
				appendOctet(output, 0x00);
				// Записываем флаги тега
				appendOctet(output, 0x00);
				// Записываем размер тела тега
				appendSynchsafe(output, body);
				// Записываем кадр PRIV с контейнером
				putMp3Frame(data, size, 0x03, output);
				/**
				 * Перебираем звуковые кадры
				 */
				for(size_t frame = 0; frame < MP3_FRAMES; frame++){
					// Записываем заголовок звукового кадра: MPEG-1 Layer III, 128 кбит/с, 44100 Гц
					appendOctet(output, 0xFF);
					appendOctet(output, 0xFB);
					appendOctet(output, 0x90);
					appendOctet(output, 0x00);
					/**
					 * Заполняем звуковой кадр тишиной
					 */
					for(size_t i = 4; i < MP3_FRAME; i++)
						// Записываем очередной октет тишины
						appendOctet(output, 0x00);
				}
				// Признак построенного каркаса
				result = true;
			}
			// Выводим результат
			return result;
		}
		/**
		 * @brief Функция извлечения контейнера из каркаса MP3
		 *
		 * @details Разбор идёт по кадрам тега ID3v2.3, а контейнер берётся из кадра PRIV с идентификатором
		 *          владельца полезной нагрузки.
		 *
		 * @param data      буфер данных файла
		 * @param size      размер файла в октетах
		 * @param container контейнер, извлечённый из каркаса
		 * @return          признак того, что контейнер извлечён
		 *
		 */
		static __AWH_INLINE__ bool unwrapMp3(const uint8_t * data, const size_t size, vector <uint8_t> & container) noexcept {
			// Результат извлечения
			bool result = false;
			// Очищаем контейнер
			container.clear();
			// Если заголовок тега на месте
			if((size >= MP3_HEADER) && (::memcmp(data, "ID3", 3) == 0) && ((data[3] == 0x03) || (data[3] == 0x04)) && (data[4] == 0x00) && ((data[5] & 0xC0) == 0x00)){
				// Размер тела тега
				const size_t body = static_cast <size_t> (getSynchsafe((data + 6)));
				// Конец тела тега
				const size_t end = (MP3_HEADER + body);
				// Смещение очередного кадра
				size_t offset = MP3_HEADER;
				// Если тело тега помещается в файл
				if((end <= size) && (body >= MP3_FRAME_HEADER)){
					/**
					 * Перебираем кадры тега
					 */
					while((offset + MP3_FRAME_HEADER) <= end){
						// Размер данных кадра
						const size_t length = static_cast <size_t> (((data[3] == 0x04) ? getSynchsafe((data + offset + 4)) : getBig((data + offset + 4), 4)));
						// Если данные кадра помещаются в тело тега
						if((length > 0) && ((offset + MP3_FRAME_HEADER + length) <= end)){
							// Если это кадр PRIV с идентификатором владельца полезной нагрузки
							if((result = (::memcmp((data + offset), "PRIV", 4) == 0) && (length > (MARK_SIZE + 1)) && (::memcmp((data + offset + MP3_FRAME_HEADER), MARK, MARK_SIZE) == 0) && (data[offset + MP3_FRAME_HEADER + MARK_SIZE] == 0x00))){
								// Собираем контейнер из данных кадра
								container.assign((data + offset + MP3_FRAME_HEADER + MARK_SIZE + 1), (data + offset + MP3_FRAME_HEADER + length));
								// Выходим из перебора
								break;
							}
							// Переходим к следующему кадру
							offset += (MP3_FRAME_HEADER + length);
						// Иначе данные кадра в тело тега не помещаются
						} else
							// Выходим из перебора
							break;
					}
				}
			}
			// Выводим результат
			return result;
		}
		/**
		 * @brief Функция упаковки контейнера в каркас PE
		 *
		 * @details Каркас - это наименьший верный файл PE32+ для x86-64: заголовок DOS, подпись PE,
		 *          заголовок COFF, необязательный заголовок и одна секция, в которой лежит контейнер.
		 *
		 * @param container буфер данных контейнера
		 * @param size      размер контейнера в октетах
		 * @param output    файл, в который пишется каркас вместе с контейнером
		 * @return          признак того, что каркас построен
		 *
		 */
		static __AWH_INLINE__ bool wrapPe(const void * container, const size_t size, vector <uint8_t> & output) noexcept {
			// Результат упаковки
			bool result = false;
			// Указатель на начало контейнера
			const uint8_t * data = static_cast <const uint8_t *> (container);
			// Размер данных секции вместе с длиной контейнера
			const size_t section = (sizeof(uint64_t) + size);
			// Размер секции, выровненный по границе файла
			const size_t raw = aligned(section, PE_ALIGN);
			// Смещение необязательного заголовка
			const size_t optional = (PE_OFFSET + PE_COFF);
			// Смещение описания секции
			const size_t table = (optional + PE_OPTIONAL);
			// Если размеры секции помещаются в поля заголовка
			if((static_cast <uint64_t> (section) <= 0xFFFFFFFF) && (static_cast <uint64_t> (raw) <= 0xFFFFFFFF) && (raw <= (SIZE_MAX - PE_HEADERS))){
				// Заводим файл: заголовки и секция
				output.assign((PE_HEADERS + raw), 0x00);
				// Указатель на начало файла
				uint8_t * file = output.data();
				// Записываем магию DOS
				::memcpy(file, "MZ", 2);
				// Записываем смещение заголовка PE
				putNumber((file + 0x3C), PE_OFFSET, 4);
				// Записываем подпись PE
				::memcpy((file + PE_OFFSET), "PE\0\0", 4);
				// Записываем машину файла
				putNumber((file + PE_OFFSET + 4), PE_MACHINE, 2);
				// Записываем число секций
				putNumber((file + PE_OFFSET + 6), 1, 2);
				// Записываем размер необязательного заголовка
				putNumber((file + PE_OFFSET + 20), PE_OPTIONAL, 2);
				// Записываем признаки файла
				putNumber((file + PE_OFFSET + 22), PE_CHARACTERISTICS, 2);
				// Записываем магию необязательного заголовка
				putNumber((file + optional), PE_MAGIC, 2);
				// Записываем старшую версию компоновщика
				file[optional + 2] = 0x0E;
				// Записываем размер инициализированных данных
				putNumber((file + optional + 8), raw, 4);
				// Записываем точку входа
				putNumber((file + optional + 16), PE_RVA, 4);
				// Записываем начало кода
				putNumber((file + optional + 20), PE_RVA, 4);
				// Записываем базовый адрес образа
				putNumber((file + optional + 24), PE_BASE, 8);
				// Записываем границу выравнивания секций
				putNumber((file + optional + 32), PE_SECTION_ALIGN, 4);
				// Записываем границу выравнивания файла
				putNumber((file + optional + 36), PE_ALIGN, 4);
				// Записываем старшую версию операционной системы
				putNumber((file + optional + 40), 6, 2);
				// Записываем старшую версию подсистемы
				putNumber((file + optional + 48), 6, 2);
				// Записываем размер образа
				putNumber((file + optional + 56), (PE_RVA + aligned(section, PE_SECTION_ALIGN)), 4);
				// Записываем размер заголовков
				putNumber((file + optional + 60), PE_HEADERS, 4);
				// Записываем подсистему
				putNumber((file + optional + 68), PE_SUBSYSTEM, 2);
				// Записываем признаки динамической библиотеки
				putNumber((file + optional + 70), PE_DLL, 2);
				// Записываем резерв стека
				putNumber((file + optional + 72), 0x100000, 8);
				// Записываем обязательство стека
				putNumber((file + optional + 80), 0x1000, 8);
				// Записываем резерв кучи
				putNumber((file + optional + 88), 0x100000, 8);
				// Записываем обязательство кучи
				putNumber((file + optional + 96), 0x1000, 8);
				// Записываем число каталогов данных
				putNumber((file + optional + 108), 16, 4);
				// Записываем имя секции
				::memcpy((file + table), ".honey", 6);
				// Записываем размер секции в памяти
				putNumber((file + table + 8), section, 4);
				// Записываем относительный адрес секции
				putNumber((file + table + 12), PE_RVA, 4);
				// Записываем размер секции в файле
				putNumber((file + table + 16), raw, 4);
				// Записываем смещение секции в файле
				putNumber((file + table + 20), PE_HEADERS, 4);
				// Записываем признаки секции
				putNumber((file + table + 36), PE_SECTION_FLAGS, 4);
				// Записываем длину контейнера в начало секции
				putNumber((file + PE_HEADERS), size, 8);
				// Записываем контейнер в секцию
				::memcpy((file + PE_HEADERS + 8), data, size);
				// Признак построенного каркаса
				result = true;
			}
			// Выводим результат
			return result;
		}
		/**
		 * @brief Функция извлечения контейнера из каркаса PE
		 *
		 * @details Разбор идёт от заголовка DOS к таблице секций, а контейнер берётся из секции с именем
		 *          полезной нагрузки по длине, записанной в начало секции.
		 *
		 * @param data      буфер данных файла
		 * @param size      размер файла в октетах
		 * @param container контейнер, извлечённый из каркаса
		 * @return          признак того, что контейнер извлечён
		 *
		 */
		static __AWH_INLINE__ bool unwrapPe(const uint8_t * data, const size_t size, vector <uint8_t> & container) noexcept {
			// Результат извлечения
			bool result = false;
			// Очищаем контейнер
			container.clear();
			// Если заголовок DOS на месте
			if((size >= (PE_OFFSET + 4)) && (::memcmp(data, "MZ", 2) == 0)){
				// Смещение заголовка PE
				const size_t offset = static_cast <size_t> (getNumber((data + 0x3C), 4));
				// Если подпись и заголовок COFF помещаются в файл
				if((offset <= size) && ((offset + PE_COFF) <= size) && (::memcmp((data + offset), "PE\0\0", 4) == 0)){
					// Число секций файла
					const size_t sections = static_cast <size_t> (getNumber((data + offset + 6), 2));
					// Размер необязательного заголовка
					const size_t optional = static_cast <size_t> (getNumber((data + offset + 20), 2));
					// Смещение таблицы секций
					const size_t table = ((offset + PE_COFF) + optional);
					// Размер таблицы секций
					const size_t length = (sections * PE_SECTION);
					// Если таблица секций помещается в файл
					if((sections > 0) && (optional >= PE_OPTIONAL) && (table <= size) && (length <= (size - table)) && (getNumber((data + offset + PE_COFF), 2) == PE_MAGIC)){
						/**
						 * Перебираем секции файла
						 */
						for(size_t i = 0; i < sections; i++){
							// Описание очередной секции
							const uint8_t * entry = (data + table + (i * PE_SECTION));
							// Если это секция полезной нагрузки
							if((::memcmp(entry, ".honey", 6) == 0) && (entry[6] == 0x00)){
								// Размер секции в файле
								const size_t raw = static_cast <size_t> (getNumber((entry + 16), 4));
								// Смещение секции в файле
								const size_t pointer = static_cast <size_t> (getNumber((entry + 20), 4));
								// Если секция помещается в файл
								if((pointer <= size) && (raw >= sizeof(uint64_t)) && (raw <= (size - pointer))){
									// Длина контейнера в начале секции
									const size_t payload = static_cast <size_t> (getNumber((data + pointer), 8));
									// Если контейнер помещается в секцию
									if((payload > 0) && (payload <= (raw - sizeof(uint64_t)))){
										// Собираем контейнер из данных секции
										container.assign((data + pointer + sizeof(uint64_t)), (data + pointer + sizeof(uint64_t) + payload));
										// Признак извлечённого контейнера
										result = true;
									}
								}
								// Выходим из перебора
								break;
							}
						}
					}
				}
			}
			// Выводим результат
			return result;
		}
		/**
		 * @brief Функция упаковки контейнера в каркас ELF
		 *
		 * @details Каркас - это наименьший верный файл ELF64 для x86-64: заголовок файла, один заголовок
		 *          программы, секция с контейнером, таблица имён секций и три заголовка секций.
		 *
		 * @param container буфер данных контейнера
		 * @param size      размер контейнера в октетах
		 * @param output    файл, в который пишется каркас вместе с контейнером
		 * @return          признак того, что каркас построен
		 *
		 */
		static __AWH_INLINE__ bool wrapElf(const void * container, const size_t size, vector <uint8_t> & output) noexcept {
			// Результат упаковки
			bool result = false;
			// Указатель на начало контейнера
			const uint8_t * data = static_cast <const uint8_t *> (container);
			// Размер данных секции вместе с длиной контейнера
			const size_t section = (sizeof(uint64_t) + size);
			// Смещение таблицы имён секций
			const size_t strings = (ELF_DATA + section);
			// Смещение заголовков секций
			const size_t table = aligned((strings + ELF_STRING), sizeof(uint64_t));
			// Размер файла
			const size_t total = (table + (ELF_SECTIONS * ELF_SECTION));
			// Таблица имён секций
			static const uint8_t names[ELF_STRING] = {0x00, '.', 'h', 'o', 'n', 'e', 'y', 0x00, '.', 's', 'h', 's', 't', 'r', 't', 'a', 'b', 0x00};
			// Если размеры файла помещаются в поля заголовка
			if((static_cast <uint64_t> (total) <= 0xFFFFFFFFFFFF) && (strings <= (SIZE_MAX - ELF_STRING)) && (table <= (SIZE_MAX - (ELF_SECTIONS * ELF_SECTION)))){
				// Заводим файл
				output.assign(total, 0x00);
				// Указатель на начало файла
				uint8_t * file = output.data();
				// Записываем магию файла
				::memcpy(file, ELF_MAGIC, sizeof(ELF_MAGIC));
				// Записываем разрядность файла
				file[4] = 0x02;
				// Записываем порядок октетов
				file[5] = 0x01;
				// Записываем версию файла
				file[6] = 0x01;
				// Записываем тип файла
				putNumber((file + 0x10), 0x02, 2);
				// Записываем машину файла
				putNumber((file + 0x12), 0x3E, 2);
				// Записываем версию файла
				putNumber((file + 0x14), 0x01, 4);
				// Записываем точку входа
				putNumber((file + 0x18), ELF_BASE, 8);
				// Записываем смещение заголовков программы
				putNumber((file + 0x20), ELF_HEADER, 8);
				// Записываем смещение заголовков секций
				putNumber((file + 0x28), table, 8);
				// Записываем размер заголовка файла
				putNumber((file + 0x34), ELF_HEADER, 2);
				// Записываем размер заголовка программы
				putNumber((file + 0x36), ELF_PROGRAM, 2);
				// Записываем число заголовков программы
				putNumber((file + 0x38), 1, 2);
				// Записываем размер заголовка секции
				putNumber((file + 0x3A), ELF_SECTION, 2);
				// Записываем число заголовков секций
				putNumber((file + 0x3C), ELF_SECTIONS, 2);
				// Записываем номер секции с таблицей имён
				putNumber((file + 0x3E), 2, 2);
				// Записываем тип заголовка программы
				putNumber((file + ELF_HEADER), 0x01, 4);
				// Записываем признаки заголовка программы
				putNumber((file + ELF_HEADER + 4), 0x05, 4);
				// Записываем смещение сегмента
				putNumber((file + ELF_HEADER + 8), 0, 8);
				// Записываем адрес сегмента
				putNumber((file + ELF_HEADER + 0x10), ELF_BASE, 8);
				// Записываем физический адрес сегмента
				putNumber((file + ELF_HEADER + 0x18), ELF_BASE, 8);
				// Записываем размер сегмента в файле
				putNumber((file + ELF_HEADER + 0x20), total, 8);
				// Записываем размер сегмента в памяти
				putNumber((file + ELF_HEADER + 0x28), total, 8);
				// Записываем границу выравнивания сегмента
				putNumber((file + ELF_HEADER + 0x30), ELF_ALIGN, 8);
				// Записываем длину контейнера в начало секции
				putNumber((file + ELF_DATA), size, 8);
				// Записываем контейнер в секцию
				::memcpy((file + ELF_DATA + 8), data, size);
				// Записываем таблицу имён секций
				::memcpy((file + strings), names, sizeof(names));
				// Записываем имя секции полезной нагрузки
				putNumber((file + table + ELF_SECTION), 1, 4);
				// Записываем тип секции полезной нагрузки
				putNumber((file + table + ELF_SECTION + 4), 0x01, 4);
				// Записываем признаки секции полезной нагрузки
				putNumber((file + table + ELF_SECTION + 8), 0x02, 8);
				// Записываем адрес секции полезной нагрузки
				putNumber((file + table + ELF_SECTION + 0x10), (ELF_BASE + ELF_DATA), 8);
				// Записываем смещение секции полезной нагрузки
				putNumber((file + table + ELF_SECTION + 0x18), ELF_DATA, 8);
				// Записываем размер секции полезной нагрузки
				putNumber((file + table + ELF_SECTION + 0x20), section, 8);
				// Записываем границу выравнивания секции полезной нагрузки
				putNumber((file + table + ELF_SECTION + 0x30), sizeof(uint64_t), 8);
				// Записываем имя секции с таблицей имён
				putNumber((file + table + (ELF_SECTION * 2)), 8, 4);
				// Записываем тип секции с таблицей имён
				putNumber((file + table + (ELF_SECTION * 2) + 4), 0x03, 4);
				// Записываем смещение секции с таблицей имён
				putNumber((file + table + (ELF_SECTION * 2) + 0x18), strings, 8);
				// Записываем размер секции с таблицей имён
				putNumber((file + table + (ELF_SECTION * 2) + 0x20), ELF_STRING, 8);
				// Записываем границу выравнивания секции с таблицей имён
				putNumber((file + table + (ELF_SECTION * 2) + 0x30), 1, 8);
				// Признак построенного каркаса
				result = true;
			}
			// Выводим результат
			return result;
		}
		/**
		 * @brief Функция извлечения контейнера из каркаса ELF
		 *
		 * @details Разбор идёт по заголовкам секций, а контейнер берётся из секции с именем полезной
		 *          нагрузки по длине, записанной в начало секции.
		 *
		 * @param data      буфер данных файла
		 * @param size      размер файла в октетах
		 * @param container контейнер, извлечённый из каркаса
		 * @return          признак того, что контейнер извлечён
		 *
		 */
		static __AWH_INLINE__ bool unwrapElf(const uint8_t * data, const size_t size, vector <uint8_t> & container) noexcept {
			// Результат извлечения
			bool result = false;
			// Очищаем контейнер
			container.clear();
			// Если заголовок файла на месте
			if((size >= ELF_HEADER) && (::memcmp(data, ELF_MAGIC, sizeof(ELF_MAGIC)) == 0) && (data[4] == 0x02) && (data[5] == 0x01)){
				// Смещение заголовков секций
				const size_t table = static_cast <size_t> (getNumber((data + 0x28), 8));
				// Размер заголовка секции
				const size_t entry = static_cast <size_t> (getNumber((data + 0x3A), 2));
				// Число заголовков секций
				const size_t sections = static_cast <size_t> (getNumber((data + 0x3C), 2));
				// Номер секции с таблицей имён
				const size_t index = static_cast <size_t> (getNumber((data + 0x3E), 2));
				// Если таблица секций помещается в файл
				if((entry == ELF_SECTION) && (sections > 1) && (index < sections) && (table <= size) && ((sections * ELF_SECTION) <= (size - table))){
					// Описание секции с таблицей имён
					const uint8_t * strings = (data + table + (index * ELF_SECTION));
					// Смещение таблицы имён
					const size_t offset = static_cast <size_t> (getNumber((strings + 0x18), 8));
					// Размер таблицы имён
					const size_t length = static_cast <size_t> (getNumber((strings + 0x20), 8));
					// Если таблица имён помещается в файл
					if((offset <= size) && (length <= (size - offset)) && (length > 0)){
						/**
						 * Перебираем секции файла
						 */
						for(size_t i = 0; i < sections; i++){
							// Описание очередной секции
							const uint8_t * section = (data + table + (i * ELF_SECTION));
							// Смещение имени секции
							const size_t name = static_cast <size_t> (getNumber(section, 4));
							// Если это секция полезной нагрузки
							if(((name + 7) <= length) && (::memcmp((data + offset + name), ".honey", 6) == 0) && (data[offset + name + 6] == 0x00)){
								// Смещение секции в файле
								const size_t start = static_cast <size_t> (getNumber((section + 0x18), 8));
								// Размер секции в файле
								const size_t total = static_cast <size_t> (getNumber((section + 0x20), 8));
								// Если секция помещается в файл
								if((start <= size) && (total >= sizeof(uint64_t)) && (total <= (size - start))){
									// Длина контейнера в начале секции
									const size_t payload = static_cast <size_t> (getNumber((data + start), 8));
									// Если контейнер помещается в секцию
									if((payload > 0) && (payload <= (total - sizeof(uint64_t)))){
										// Собираем контейнер из данных секции
										container.assign((data + start + sizeof(uint64_t)), (data + start + sizeof(uint64_t) + payload));
										// Признак извлечённого контейнера
										result = true;
									}
								}
								// Выходим из перебора
								break;
							}
						}
					}
				}
			}
			// Выводим результат
			return result;
		}
		/**
		 * @brief Функция поиска идентификатора полезной нагрузки в буфере
		 *
		 * @param data буфер поиска
		 * @param size размер буфера в октетах
		 * @return     признак того, что идентификатор найден
		 *
		 */
		static __AWH_INLINE__ bool hasMark(const uint8_t * data, const size_t size) noexcept {
			// Признак найденного идентификатора
			bool result = false;
			// Если буфер не короче идентификатора
			if((data != nullptr) && (size >= MARK_SIZE)){
				/**
				 * Перебираем начала идентификатора в буфере
				 */
				for(size_t offset = 0; offset <= (size - MARK_SIZE); offset++){
					// Если идентификатор совпал
					if((result = ::memcmp((data + offset), MARK, MARK_SIZE) == 0))
						// Выходим из перебора
						break;
				}
			}
			// Выводим результат
			return result;
		}
		/**
		 * @brief Функция упаковки контейнера в файл обманки JPEG
		 *
		 * @details Сегменты приложения с контейнером вставляются сразу после начала файла, остальное
		 *          содержимое обманки сохраняется без изменений.
		 *
		 * @param decoy     буфер файла обманки
		 * @param container буфер данных контейнера
		 * @param size      размер контейнера в октетах
		 * @param output    файл, в который пишется каркас вместе с контейнером
		 * @return          признак того, что каркас построен
		 *
		 */
		static __AWH_INLINE__ bool wrapJpegFile(const vector <uint8_t> & decoy, const void * container, const size_t size, vector <uint8_t> & output) noexcept {
			// Признак построенного каркаса
			bool result = false;
			// Если файл обманки начинается и заканчивается верно и идентификатора в нём нет
			if((result = (decoy.size() >= 4) && (decoy[0] == 0xFF) && (decoy[1] == 0xD8) && (decoy[decoy.size() - 2] == 0xFF) && (decoy[decoy.size() - 1] == 0xD9) && !hasMark(decoy.data(), decoy.size()))){
				// Очищаем файл
				output.clear();
				// Записываем начало файла обманки
				appendData(output, decoy.data(), 2);
				// Записываем сегменты приложения с контейнером
				putJpegSegments(container, size, output);
				// Дописываем остаток файла обманки
				appendData(output, (decoy.data() + 2), (decoy.size() - 2));
			}
			// Выводим результат
			return result;
		}
		/**
		 * @brief Функция упаковки контейнера в файл обманки MP3
		 *
		 * @details Кадр PRIV с контейнером вставляется в существующий тег ID3v2.3 либо ID3v2.4, а при
		 *          его отсутствии тег ID3v2.3 ставится перед звуковыми кадрами.
		 *
		 * @param decoy     буфер файла обманки
		 * @param container буфер данных контейнера
		 * @param size      размер контейнера в октетах
		 * @param output    файл, в который пишется каркас вместе с контейнером
		 * @return          признак того, что каркас построен
		 *
		 */
		static __AWH_INLINE__ bool wrapMp3File(const vector <uint8_t> & decoy, const void * container, const size_t size, vector <uint8_t> & output) noexcept {
			// Признак построенного каркаса
			bool result = false;
			// Размер тела кадра вместе с заголовком кадра
			const size_t frame = (MP3_FRAME_HEADER + (MARK_SIZE + 1) + size);
			// Если идентификатора в файле обманки нет и кадр помещается в размер тега
			if(!hasMark(decoy.data(), decoy.size()) && (frame <= MP3_TAG)){
				// Очищаем файл
				output.clear();
				// Если у файла обманки есть тег ID3v2.3 либо ID3v2.4 без расширенного заголовка и пересинхронизации
				if((decoy.size() >= MP3_HEADER) && (::memcmp(decoy.data(), "ID3", 3) == 0) && ((decoy[3] == 0x03) || (decoy[3] == 0x04)) && (decoy[4] == 0x00) && ((decoy[5] & 0xC0) == 0x00)){
					// Размер тела тега обманки
					const size_t body = static_cast <size_t> (getSynchsafe((decoy.data() + 6)));
					// Конец тела тега обманки
					const size_t end = (MP3_HEADER + body);
					// Если тело тега помещается в файл обманки и вмещает новый кадр
					if((result = (end <= decoy.size()) && (body >= MP3_FRAME_HEADER) && ((body + frame) <= MP3_TAG))){
						// Записываем начало заголовка тега
						appendData(output, decoy.data(), 6);
						// Записываем размер тела тега вместе с новым кадром
						appendSynchsafe(output, (body + frame));
						// Записываем кадр PRIV с контейнером
						putMp3Frame(container, size, decoy[3], output);
						// Дописываем тело тега обманки
						appendData(output, (decoy.data() + MP3_HEADER), body);
						// Дописываем остаток файла обманки
						appendData(output, (decoy.data() + end), (decoy.size() - end));
					}
				// Иначе если файл обманки начинается со звукового кадра
				} else if((result = (decoy.size() >= 4) && (decoy[0] == 0xFF) && ((decoy[1] & 0xE0) == 0xE0) && ((decoy[1] & 0x18) != 0x08) && ((decoy[1] & 0x06) != 0x00) && ((decoy[2] & 0xF0) != 0xF0) && ((decoy[2] & 0x0C) != 0x0C))) {
					// Записываем магию тега
					appendData(output, "ID3", 3);
					// Записываем версию тега
					appendOctet(output, 0x03);
					// Записываем младшую версию тега
					appendOctet(output, 0x00);
					// Записываем флаги тега
					appendOctet(output, 0x00);
					// Записываем размер тела тега
					appendSynchsafe(output, frame);
					// Записываем кадр PRIV с контейнером
					putMp3Frame(container, size, 0x03, output);
					// Дописываем файл обманки
					appendData(output, decoy.data(), decoy.size());
				}
			}
			// Выводим результат
			return result;
		}
		/**
		 * @brief Функция упаковки контейнера в файл обманки PE
		 *
		 * @details В файл добавляется секция полезной нагрузки: запись секции помещается в таблицу
		 *          секций, данные дописываются в конец файла с выравниванием по границе файла.
		 *
		 * @param decoy     буфер файла обманки
		 * @param container буфер данных контейнера
		 * @param size      размер контейнера в октетах
		 * @param output    файл, в который пишется каркас вместе с контейнером
		 * @return          признак того, что каркас построен
		 *
		 */
		static __AWH_INLINE__ bool wrapPeFile(const vector <uint8_t> & decoy, const void * container, const size_t size, vector <uint8_t> & output) noexcept {
			// Признак построенного каркаса
			bool result = false;
			// Размер данных секции вместе с длиной контейнера
			const size_t section = (sizeof(uint64_t) + size);
			// Указатель на начало контейнера
			const uint8_t * data = static_cast <const uint8_t *> (container);
			// Если идентификатора в файле обманки нет и размеры секции помещаются в поля заголовка
			if(!hasMark(decoy.data(), decoy.size()) && (static_cast <uint64_t> (section) <= 0xFFFFFFFF) && (decoy.size() >= (PE_OFFSET + 4)) && (::memcmp(decoy.data(), "MZ", 2) == 0)){
				// Смещение заголовка PE
				const size_t offset = static_cast <size_t> (getNumber((decoy.data() + 0x3C), 4));
				// Если подпись и заголовок COFF помещаются в файл
				if((offset <= decoy.size()) && ((offset + PE_COFF) <= decoy.size()) && (::memcmp((decoy.data() + offset), "PE\0\0", 4) == 0)){
					// Число секций файла
					const size_t sections = static_cast <size_t> (getNumber((decoy.data() + offset + 6), 2));
					// Размер необязательного заголовка
					const size_t optional = static_cast <size_t> (getNumber((decoy.data() + offset + 20), 2));
					// Смещение таблицы секций
					const size_t table = ((offset + PE_COFF) + optional);
					// Если таблица секций помещается в файл и секций не слишком много
					if((sections > 0) && (sections < 0x60) && (optional >= PE_OPTIONAL) && (table <= decoy.size()) && (((sections + 1) * PE_SECTION) <= (decoy.size() - table)) && (getNumber((decoy.data() + offset + PE_COFF), 2) == PE_MAGIC)){
						// Граница выравнивания секций
						const size_t sectionAlign = static_cast <size_t> (getNumber((decoy.data() + offset + PE_COFF + 32), 4));
						// Граница выравнивания файла
						const size_t fileAlign = static_cast <size_t> (getNumber((decoy.data() + offset + PE_COFF + 36), 4));
						// Размер заголовков
						const size_t headers = static_cast <size_t> (getNumber((decoy.data() + offset + PE_COFF + 60), 4));
						// Если границы выравнивания допустимы
						if((sectionAlign > 0) && ((sectionAlign & (sectionAlign - 1)) == 0) && (sectionAlign <= 0x10000000) && (fileAlign >= 0x200) && ((fileAlign & (fileAlign - 1)) == 0)){
							// Признак секции полезной нагрузки в файле обманки
							bool busy = false;
							// Конец данных файла
							uint64_t finish = 0;
							// Наибольший относительный адрес секции
							uint64_t address = 0;
							// Наименьшее смещение данных секции
							uint64_t first = decoy.size();
							/**
							 * Перебираем секции файла обманки
							 */
							for(size_t i = 0; i < sections; i++){
								// Описание очередной секции
								const uint8_t * entry = (decoy.data() + table + (i * PE_SECTION));
								// Если это секция полезной нагрузки
								if((busy = (::memcmp(entry, ".honey", 6) == 0) && (entry[6] == 0x00)))
									// Выходим из перебора
									break;
								// Размер секции в памяти
								const uint64_t virtualSize = getNumber((entry + 8), 4);
								// Относительный адрес секции
								const uint64_t virtualAddress = getNumber((entry + 12), 4);
								// Размер секции в файле
								const uint64_t rawSize = getNumber((entry + 16), 4);
								// Смещение секции в файле
								const uint64_t rawPointer = getNumber((entry + 20), 4);
								// Если секция лежит в файле
								if((rawPointer <= decoy.size()) && (rawSize <= (decoy.size() - rawPointer))){
									// Дополняем наибольший относительный адрес
									address = max(address, (virtualAddress + virtualSize));
									// Дополняем конец данных файла
									finish = max(finish, (rawPointer + rawSize));
									// Уточняем наименьшее смещение данных секции
									first = min(first, rawPointer);
								}
							}
							// Если в таблице секций есть место под новую запись и секции полезной нагрузки нет
							if(!busy && ((table + ((sections + 1) * PE_SECTION)) <= first) && ((table + ((sections + 1) * PE_SECTION)) <= headers)){
								// Относительный адрес новой секции
								const uint64_t place = aligned(static_cast <size_t> (address), sectionAlign);
								// Смещение новой секции в файле
								const uint64_t pointer = aligned(static_cast <size_t> (max(finish, static_cast <uint64_t> (decoy.size()))), fileAlign);
								// Размер новой секции в файле
								const uint64_t raw = aligned(section, fileAlign);
								// Если новые адреса помещаются в поля заголовка
								if((result = ((place + section) <= 0xFFFFFFFF) && ((pointer + raw) <= 0xFFFFFFFF) && ((pointer + raw) <= SIZE_MAX))){
									// Готовим файл обманки с местом под новую секцию
									output.assign(decoy.begin(), decoy.end());
									// Дополняем файл до смещения новой секции
									output.resize(static_cast <size_t> (pointer), 0x00);
									// Дополняем файл до конца новой секции
									output.resize(static_cast <size_t> (pointer + raw), 0x00);
									// Записываем длину контейнера в начало секции
									putNumber((output.data() + pointer), size, 8);
									// Записываем контейнер в секцию
									::memcpy((output.data() + pointer + sizeof(uint64_t)), data, size);
									// Запись новой секции в таблице секций
									uint8_t * entry = (output.data() + table + (sections * PE_SECTION));
									// Очищаем запись новой секции
									::memset(entry, 0x00, PE_SECTION);
									// Записываем имя секции
									::memcpy(entry, ".honey", 6);
									// Записываем размер секции в памяти
									putNumber((entry + 8), section, 4);
									// Записываем относительный адрес секции
									putNumber((entry + 12), place, 4);
									// Записываем размер секции в файле
									putNumber((entry + 16), raw, 4);
									// Записываем смещение секции в файле
									putNumber((entry + 20), pointer, 4);
									// Записываем признаки секции
									putNumber((entry + 36), PE_SECTION_FLAGS, 4);
									// Записываем число секций файла
									putNumber((output.data() + offset + 6), (sections + 1), 2);
									// Записываем размер образа
									putNumber((output.data() + offset + PE_COFF + 56), aligned(static_cast <size_t> (place + section), sectionAlign), 4);
								}
							}
						}
					}
				}
			}
			// Выводим результат
			return result;
		}
		/**
		 * @brief Функция упаковки контейнера в файл обманки ELF
		 *
		 * @details В конец файла дописываются секция полезной нагрузки, новая таблица имён секций и
		 *          таблица заголовков секций с двумя новыми записями.
		 *
		 * @param decoy     буфер файла обманки
		 * @param container буфер данных контейнера
		 * @param size      размер контейнера в октетах
		 * @param output    файл, в который пишется каркас вместе с контейнером
		 * @return          признак того, что каркас построен
		 *
		 */
		static __AWH_INLINE__ bool wrapElfFile(const vector <uint8_t> & decoy, const void * container, const size_t size, vector <uint8_t> & output) noexcept {
			// Признак построенного каркаса
			bool result = false;
			// Размер данных секции вместе с длиной контейнера
			const size_t section = (sizeof(uint64_t) + size);
			// Указатель на начало контейнера
			const uint8_t * data = static_cast <const uint8_t *> (container);
			// Если идентификатора в файле обманки нет и заголовок файла на месте
			if(!hasMark(decoy.data(), decoy.size()) && (decoy.size() >= ELF_HEADER) && (::memcmp(decoy.data(), ELF_MAGIC, sizeof(ELF_MAGIC)) == 0) && (decoy[4] == 0x02) && (decoy[5] == 0x01)){
				// Смещение таблицы заголовков секций
				const size_t table = static_cast <size_t> (getNumber((decoy.data() + 0x28), 8));
				// Размер заголовка секции
				const size_t entry = static_cast <size_t> (getNumber((decoy.data() + 0x3A), 2));
				// Номер секции с таблицей имён
				const size_t index = static_cast <size_t> (getNumber((decoy.data() + 0x3E), 2));
				// Число заголовков секций
				const size_t sections = static_cast <size_t> (getNumber((decoy.data() + 0x3C), 2));
				// Если таблица заголовков секций помещается в файл
				if((entry == ELF_SECTION) && (sections > 0) && (sections < 0xFF00) && (index < sections) && (table <= decoy.size()) && ((sections * ELF_SECTION) <= (decoy.size() - table))){
					// Описание секции с таблицей имён
					const uint8_t * strings = (decoy.data() + table + (index * ELF_SECTION));
					// Смещение таблицы имён
					const size_t offset = static_cast <size_t> (getNumber((strings + 0x18), 8));
					// Размер таблицы имён
					const size_t length = static_cast <size_t> (getNumber((strings + 0x20), 8));
					// Имя секции с таблицей имён
					const uint64_t name = getNumber(strings, 4);
					// Если таблица имён помещается в файл и секции полезной нагрузки в ней нет
					if((offset <= decoy.size()) && (length <= (decoy.size() - offset)) && (length > 0) && !hasMark((decoy.data() + offset), length)){
						// Ищем имя секции полезной нагрузки в таблице имён
						bool found = false;
						/**
						 * Перебираем начала имени в таблице имён
						 */
						for(size_t place = 0; place <= (length - 7); place++){
							// Если имя секции совпало
							if((found = (::memcmp((decoy.data() + offset + place), ".honey", 7) == 0)))
								// Выходим из перебора
								break;
						}
						// Если секции полезной нагрузки в файле обманки нет
						if((result = !found)){
							// Смещение данных новой секции
							const size_t start = aligned(decoy.size(), sizeof(uint64_t));
							// Смещение новой таблицы имён
							const size_t names = (start + section);
							// Смещение новой таблицы заголовков секций
							const size_t headers = aligned((names + length + 7), sizeof(uint64_t));
							// Размер новой таблицы заголовков секций
							const size_t total = ((sections + 2) * ELF_SECTION);
							// Готовим файл обманки с местом под новые данные
							output.assign(decoy.begin(), decoy.end());
							// Дополняем файл до конца новой таблицы заголовков секций
							output.resize((headers + total), 0x00);
							// Записываем длину контейнера в начало секции
							putNumber((output.data() + start), size, 8);
							// Записываем контейнер в секцию
							::memcpy((output.data() + start + sizeof(uint64_t)), data, size);
							// Переносим старую таблицу имён
							::memcpy((output.data() + names), (decoy.data() + offset), length);
							// Дописываем имя секции полезной нагрузки
							::memcpy((output.data() + names + length), ".honey", 7);
							// Переносим старую таблицу заголовков секций
							::memcpy((output.data() + headers), (decoy.data() + table), (sections * ELF_SECTION));
							// Запись секции полезной нагрузки
							uint8_t * first = (output.data() + headers + (sections * ELF_SECTION));
							// Записываем смещение имени секции
							putNumber(first, length, 4);
							// Записываем тип секции
							putNumber((first + 4), 0x01, 4);
							// Записываем признаки секции
							putNumber((first + 8), 0x02, 8);
							// Записываем смещение секции в файле
							putNumber((first + 0x18), start, 8);
							// Записываем размер секции в файле
							putNumber((first + 0x20), section, 8);
							// Записываем границу выравнивания секции
							putNumber((first + 0x30), sizeof(uint64_t), 8);
							// Запись новой таблицы имён
							uint8_t * second = (first + ELF_SECTION);
							// Записываем смещение имени таблицы имён
							putNumber(second, name, 4);
							// Записываем тип таблицы имён
							putNumber((second + 4), 0x03, 4);
							// Записываем смещение таблицы имён в файле
							putNumber((second + 0x18), names, 8);
							// Записываем размер таблицы имён
							putNumber((second + 0x20), (length + 7), 8);
							// Записываем границу выравнивания таблицы имён
							putNumber((second + 0x30), 1, 8);
							// Записываем смещение новой таблицы заголовков секций
							putNumber((output.data() + 0x28), headers, 8);
							// Записываем число заголовков секций
							putNumber((output.data() + 0x3C), (sections + 2), 2);
							// Записываем номер секции с таблицей имён
							putNumber((output.data() + 0x3E), (sections + 1), 2);
						}
					}
				}
			}
			// Выводим результат
			return result;
		}

		/**
		 * @brief Функция извлечения контейнера из открытого каркаса
		 *
		 * @param data      буфер данных файла
		 * @param size      размер файла в октетах
		 * @param container контейнер, извлечённый из каркаса
		 * @param frame     разновидность найденного каркаса
		 * @return          признак того, что файл разобран
		 *
		 */
		bool unwrap(const void * data, const size_t size, vector <uint8_t> & container, frame_t & frame) noexcept {
			// Результат разбора
			bool result = false;
			// Указатель на начало файла
			const uint8_t * bytes = static_cast <const uint8_t *> (data);
			// Разновидность каркаса
			frame = frame_t::NONE;
			// Очищаем контейнер
			container.clear();
			// Если файл на месте
			if((bytes != nullptr) && (size >= MARK_SIZE)){
				// Если это голый контейнер
				if(::memcmp(bytes, MARK, MARK_SIZE) == 0)
					// Файл разобран, каркаса нет
					result = true;
				// Если это каркас JPEG
				else if((bytes[0] == 0xFF) && (bytes[1] == 0xD8)) {
					// Разновидность каркаса
					frame = frame_t::JPEG;
					// Извлекаем контейнер из каркаса
					result = unwrapJpeg(bytes, size, container);
				// Если это каркас MP3
				} else if(::memcmp(bytes, "ID3", 3) == 0) {
					// Разновидность каркаса
					frame = frame_t::MP3;
					// Извлекаем контейнер из каркаса
					result = unwrapMp3(bytes, size, container);
				// Если это каркас PE
				} else if(::memcmp(bytes, "MZ", 2) == 0) {
					// Разновидность каркаса
					frame = frame_t::PE;
					// Извлекаем контейнер из каркаса
					result = unwrapPe(bytes, size, container);
				// Если это каркас ELF
				} else if(::memcmp(bytes, ELF_MAGIC, sizeof(ELF_MAGIC)) == 0) {
					// Разновидность каркаса
					frame = frame_t::ELF;
					// Извлекаем контейнер из каркаса
					result = unwrapElf(bytes, size, container);
				}
			}
			// Выводим результат
			return result;
		}
		/**
		 * @brief Функция упаковки контейнера в открытый каркас
		 *
		 * @details Если задан файл обманки, контейнер встраивается в него, а сам файл остаётся
		 *          пригодным для своей программы. Если файл обманки не задан, каркас строится сам.
		 *
		 * @param frame     разновидность каркаса
		 * @param container буфер данных контейнера
		 * @param size      размер контейнера в октетах
		 * @param output    файл, в который пишется каркас вместе с контейнером
		 * @param decoy     буфер файла обманки либо пустой буфер
		 * @return          признак того, что каркас построен
		 *
		 */
		bool wrap(const frame_t frame, const void * container, const size_t size, vector <uint8_t> & output, const vector <uint8_t> & decoy) noexcept {
			// Результат упаковки
			bool result = false;
			// Указатель на начало контейнера
			const uint8_t * data = static_cast <const uint8_t *> (container);
			// Если контейнер на месте
			if((data != nullptr) && (size > 0)){
				/**
				 * Выбираем разновидность каркаса
				 */
				switch(frame){
					// Если это каркас JPEG
					case frame_t::JPEG:
						// Если файл обманки задан
						if(!decoy.empty())
							// Упаковываем контейнер в файл обманки
							result = wrapJpegFile(decoy, data, size, output);
						// Иначе строим каркас сами
						else
							// Упаковываем контейнер в каркас
							result = wrapJpeg(data, size, output);
					break;
					// Если это каркас MP3
					case frame_t::MP3:
						// Если файл обманки задан
						if(!decoy.empty())
							// Упаковываем контейнер в файл обманки
							result = wrapMp3File(decoy, data, size, output);
						// Иначе строим каркас сами
						else
							// Упаковываем контейнер в каркас
							result = wrapMp3(data, size, output);
					break;
					// Если это каркас PE
					case frame_t::PE:
						// Если файл обманки задан
						if(!decoy.empty())
							// Упаковываем контейнер в файл обманки
							result = wrapPeFile(decoy, data, size, output);
						// Иначе строим каркас сами
						else
							// Упаковываем контейнер в каркас
							result = wrapPe(data, size, output);
					break;
					// Если это каркас ELF
					case frame_t::ELF:
						// Если файл обманки задан
						if(!decoy.empty())
							// Упаковываем контейнер в файл обманки
							result = wrapElfFile(decoy, data, size, output);
						// Иначе строим каркас сами
						else
							// Упаковываем контейнер в каркас
							result = wrapElf(data, size, output);
					break;
					// Если каркас не задан
					case frame_t::NONE: break;
				}
			}
			// Выводим результат
			return result;
		}
	};
};

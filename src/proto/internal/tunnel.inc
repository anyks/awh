/**
 * @file tunnel.inc
 * @date 2026-12-14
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
 * @brief Формат записи потока туннеля прокси: заголовок записи и разбор накопленных записей,
 *        общие для клиента и сервера прокси
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Экранируем повторную инициализацию
 */
#pragma once

/**
 * Подключаем стандартные библиотеки
 */
#include <string>
#include <vector>

/**
 * Подключаем заголовочные файлы проекта
 */
#include "../../../include/sys/macro/global.hpp"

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
	 * @brief Пространство имён протоколов
	 *
	 */
	namespace proto {
		/**
		 * @brief Пространство имён туннеля прокси
		 *
		 */
		namespace tunnel {
			/**
			 * @brief Признак завершения потока в записи
			 *
			 */
			constexpr uint8_t RECORD_FIN = 0x01;
			/**
			 * @brief Размер заголовка записи потока туннеля
			 *
			 */
			constexpr uint16_t RECORD_HEADER = 13;
			/**
			 * @brief Предельный размер полезной нагрузки записи
			 *
			 */
			constexpr uint32_t RECORD_MAX = 1048576;

			/**
			 * @brief Структура записи потока туннеля
			 *
			 * @details Запись несёт номер потока сессии, полезную нагрузку и признак
			 *          завершения потока: границей записи ассоциации он и передаётся.
			 *
			 */
			typedef struct Record {
				// Признак завершения потока
				bool fin;
				// Номер потока сессии
				uint64_t sid;
				// Полезная нагрузка записи
				string data;
				/**
				 * @brief Конструктор структуры Собранное событие разбора
				 *
				 */
				explicit Record() noexcept :
				 fin(false), sid(0), data{""} {}
			} record_t;

			/**
			 * @brief Метод сборки записи потока туннеля
			 *
			 * @param wire проводное представление записи
			 * @param sid  номер потока сессии
			 * @param data полезная нагрузка записи
			 * @param size размер полезной нагрузки записи
			 * @param fin  признак завершения потока
			 *
			 */
			__AWH_INLINE__ void encode(string & wire, const uint64_t sid, const void * data, const size_t size, const bool fin) noexcept {
				// Заголовок записи потока туннеля
				uint8_t header[RECORD_HEADER];
				/**
				 * Раскладываем номер потока сессии по байтам старшего порядка
				 */
				for(uint8_t index = 0; index < 8; index++)
					// Записываем байт номера потока сессии
					header[index] = static_cast <uint8_t> ((sid >> ((7 - index) * 8)) & 0xFF);
				/**
				 * Раскладываем размер полезной нагрузки по байтам старшего порядка
				 */
				for(uint8_t index = 0; index < 4; index++)
					// Записываем байт размера полезной нагрузки
					header[8 + index] = static_cast <uint8_t> ((static_cast <uint64_t> (size) >> ((3 - index) * 8)) & 0xFF);
				// Записываем признак завершения потока
				header[12] = (fin ? RECORD_FIN : static_cast <uint8_t> (0));
				// Дописываем заголовок записи в проводное представление
				wire.append(reinterpret_cast <const char *> (header), RECORD_HEADER);
				// Если полезная нагрузка записи не пуста — дописываем её
				if((data != nullptr) && (size > 0))
					// Дописываем полезную нагрузку записи
					wire.append(static_cast <const char *> (data), size);
			}
			/**
			 * @brief Метод разбора накопленных записей туннеля
			 *
			 * @details Принятые октеты дописываются в накопитель, после чего из него
			 *          извлекаются все полные записи. Неполный хвост остаётся в накопителе
			 *          до следующей порции октетов.
			 *
			 * @param rx      накопитель октетов туннеля
			 * @param buffer  буфер принятых октетов
			 * @param size    размер принятых октетов
			 * @param records список разобранных записей
			 * @return        результат разбора: ложь — запись вышла за предел
			 *
			 */
			__AWH_INLINE__ bool decode(string & rx, const uint8_t * buffer, const size_t size, vector <record_t> & records) noexcept {
				// Если принятые октеты не пусты — дописываем их в накопитель
				if((buffer != nullptr) && (size > 0))
					// Дописываем принятые октеты в накопитель
					rx.append(reinterpret_cast <const char *> (buffer), size);
				// Смещение разобранных байт накопителя
				size_t offset = 0;
				/**
				 * Разбираем записи, пока в накопителе есть полный заголовок
				 */
				while((rx.size() - offset) >= RECORD_HEADER){
					// Номер потока сессии записи
					uint64_t sid = 0;
					// Размер полезной нагрузки записи
					uint32_t length = 0;
					/**
					 * Собираем номер потока сессии из байт старшего порядка
					 */
					for(uint8_t index = 0; index < 8; index++)
						// Добавляем байт номера потока сессии
						sid = ((sid << 8) | static_cast <uint64_t> (static_cast <uint8_t> (rx[offset + index])));
					/**
					 * Собираем размер полезной нагрузки из байт старшего порядка
					 */
					for(uint8_t index = 0; index < 4; index++)
						// Добавляем байт размера полезной нагрузки
						length = ((length << 8) | static_cast <uint32_t> (static_cast <uint8_t> (rx[offset + 8 + index])));
					// Если размер полезной нагрузки вышел за предел — разбор не выполняем
					if(length > RECORD_MAX)
						// Возвращаем отрицательный результат разбора
						return false;
					// Если полезная нагрузка записи ещё не принята — ждём остаток
					if((rx.size() - offset) < (static_cast <size_t> (RECORD_HEADER) + length))
						// Выходим из разбора записей
						break;
					// Запись потока туннеля
					record_t record;
					// Устанавливаем номер потока сессии записи
					record.sid = sid;
					// Устанавливаем признак завершения потока записи
					record.fin = ((static_cast <uint8_t> (rx[offset + 12]) & RECORD_FIN) != 0);
					// Устанавливаем полезную нагрузку записи
					record.data.assign(rx.data() + offset + RECORD_HEADER, length);
					// Добавляем разобранную запись в список
					records.push_back(std::move(record));
					// Продвигаем смещение на размер разобранной записи
					offset += (static_cast <size_t> (RECORD_HEADER) + length);
				}
				// Если разобраны не все байты накопителя — удаляем разобранную часть
				if(offset > 0)
					// Удаляем разобранные байты из накопителя
					rx.erase(0, offset);
				// Возвращаем положительный результат разбора
				return true;
			}
		};
	};
};

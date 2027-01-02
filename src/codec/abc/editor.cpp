/**
 * @file editor.cpp
 * @date 2026-08-19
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
 * @brief Файл реализации правки бинарного контейнера ABC на месте
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартные заголовочные файлы
 */
#include <limits>
#include <cstring>

/**
 * Подключаем заголовочный файл проекта
 */
#include "../../../include/sys/log.hpp"

/**
 * Подключаем заголовочный файл модуля
 */
#include "../../../include/codec/abc/editor.hpp"

/**
 * Используем стандартное пространство имён
 */
using namespace std;

/**
 * @brief Пространство имён работ, доступных лишь этому файлу
 *
 */
namespace {
	/**
	 * @brief Функция снятия целого числа установленной ширины с записи
	 *
	 * @param buffer буфер поданной записи
	 * @param width  ширина записи в октетах
	 * @return       снятое значение
	 *
	 */
	static constexpr uint64_t restore(const uint8_t * buffer, const uint8_t width) noexcept {
		// Собираемое значение
		uint64_t result = 0;
		/**
		 * Выполняем перебор всех октетов записи, от младшего к старшему
		 */
		for(uint8_t i = 0; i < width; i++)
			// Выполняем сборку значения из очередного октета записи
			result |= (static_cast <uint64_t> (buffer[i]) << (i * 8));
		// Выводим собранное значение
		return result;
	}
};

/**
 * @brief Конструктор структуры согласованных параметров SETTINGS (RFC 9113 §6.5.2)
 *
 */
awh::codec::abc::Editor::Settings::Settings() noexcept :
 mode(mode_t::MANUAL), block(0x10000), limit(0x100000), delay(0) {}

/**
 * @brief Метод объявления отказа правки контейнера
 *
 * @param error объявляемый код отказа
 * @return      признак успешности, всегда ложь
 *
 */
bool awh::codec::abc::Editor::fail(const error_t error) noexcept {
	// Выполняем установку кода отказа
	this->_error = error;
	// Сообщаем, что работа отвечена отказом
	return false;
}
/**
 * @brief Метод снятия кадра контейнера с носителя
 *
 * @param origin смещение кадра от начала тела контейнера
 * @return       признак успешно снятого кадра
 *
 */
bool awh::codec::abc::Editor::fetch(const uint64_t origin) noexcept {
	/**
	 * Если затребованный кадр уже удерживается, снимать его наново незачем
	 */
	if(this->_cached && (this->_origin == origin))
		// Выводим признак успешно снятого кадра
		return true;
	// Выполняем сброс признака удержания снятого кадра
	this->_cached = false;
	/**
	 * Если смещение кадра выводит за тело контейнера
	 *
	 * @details Смещение приходит из оглавления, а оглавление недоверенно, и сложение
	 *          `HEADER_LENGTH + origin` при смещении близ предела разрядной сетки
	 *          завернулось бы, подав источнику октетов смещение малое вместо непомерного.
	 *          Оттого сторож и стоит ПРЕЖДЕ первого же чтения
	 *
	 * @note Тело ограничено заголовком опознания, а тот несёт контрольную сумму, и
	 *       объявленное им поверять можно
	 *
	 * @note Сторож этот бережёт от ЗАВОРОТА, а не от чтения за краем. Смещение прочтено
	 *       из строки оглавления и недоверенно; сумма `HEADER_LENGTH + origin` при
	 *       `origin` близ предела разрядной сетки заворачивается и даёт смещение МАЛОЕ -
	 *       на контейнере о трёх записях выходило 95, вполне внутри его. Правщик читал бы
	 *       тогда не за краем, а НЕ ТАМ, оставаясь с виду в границах
	 *
	 * @note `EditorFixture.ChunkOffsetBeyondTheBodyIsRefused` наводит этот сценарий, но
	 *       сторожа НЕ закрепляет: обесточь его - и отказ придёт ниже по течению, назвав
	 *       ту же причину `INVALID_CHUNK`. Прежняя запись здесь гласила «закреплено
	 *       проверкою» и была шире правды; установлено сплошным щупом нужности 07.09.2026.
	 *       Закрепляет сторожа `EditorFixture.RefusedChunkOffsetNeverReachesTheMedium`,
	 *       утверждающая ЧИСЛО обращений к носителю: с ним их ноль, без него - есть.
	 *       Утверждать место обращения негодно ровно из-за заворота
	 *
	 */
	if(origin >= this->_header.length){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("ABC: %s", __PRETTY_FUNCTION__, {origin}, log::flag_t::WARNING, codec::abc::message(error_t::INVALID_CHUNK));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::INVALID_CHUNK));
		#endif
		// Объявляем отказ
		this->fail(error_t::INVALID_CHUNK);
		// Выводим признак неудачного снятия кадра
		return false;
	}
	// Буфер вычитанных октетов кадра
	vector <uint8_t> buffer;
	/**
	 * Если вычитать заголовок кадра не вышло
	 */
	if(!this->_source(HEADER_LENGTH + origin, CHUNK_HEADER, buffer) || (buffer.size() < CHUNK_HEADER)){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("ABC: %s", __PRETTY_FUNCTION__, {origin}, log::flag_t::WARNING, codec::abc::message(error_t::UNREADABLE_SOURCE));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::UNREADABLE_SOURCE));
		#endif
		// Объявляем отказ
		this->fail(error_t::UNREADABLE_SOURCE);
		// Выводим признак неудачного снятия кадра
		return false;
	}
	// Выполняем получение длины уложенного содержимого кадра
	const uint64_t length = restore(buffer.data() + 4, 4);
	/**
	 * Если объявленная длина кадра выводит за тело контейнера
	 *
	 * @details Длина прочитана из САМОГО контейнера и недоверенна, а вычитывается по ней
	 *          кадр целиком: подделка четырёх октетов её заставляла ЗАТРЕБОВАТЬ У
	 *          ИСТОЧНИКА 4 294 967 327 октетов - замерено щупом 29.08.2026 на контейнере
	 *          в 316 октетов. Сторож этот стоял у выборки записей, а у правки его не было
	 *          вовсе, хотя ввод у обеих один
	 *
	 * @note Сторож стоит ЗДЕСЬ, а не в источнике октетов: источник даётся потребителем, и
	 *       полагаться на разумность чужой работы нельзя. Сличение ведётся ВЫЧИТАНИЕМ от
	 *       предела тела, а не сложением: слагаемые недоверенны оба, и сумма их
	 *       завернулась бы, пройдя сторож насквозь
	 *
	 */
	if((this->_header.length - origin) < (static_cast <uint64_t> (CHUNK_HEADER) + length)){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("ABC: %s", __PRETTY_FUNCTION__, {origin}, log::flag_t::WARNING, codec::abc::message(error_t::INVALID_CHUNK));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::INVALID_CHUNK));
		#endif
		// Объявляем отказ
		this->fail(error_t::INVALID_CHUNK);
		// Выводим признак неудачного снятия кадра
		return false;
	}
	// Выполняем очистку буфера вычитанных октетов
	buffer.clear();
	/**
	 * Если вычитать кадр целиком не вышло
	 */
	if(!this->_source(HEADER_LENGTH + origin, static_cast <size_t> (CHUNK_HEADER + length), buffer) ||
	 (buffer.size() < static_cast <size_t> (CHUNK_HEADER + length))){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("ABC: %s", __PRETTY_FUNCTION__, {origin}, log::flag_t::WARNING, codec::abc::message(error_t::UNREADABLE_SOURCE));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::UNREADABLE_SOURCE));
		#endif
		// Объявляем отказ
		this->fail(error_t::UNREADABLE_SOURCE);
		// Выводим признак неудачного снятия кадра
		return false;
	}
	// Сведения о снятом кадре
	chunk_t chunk;
	// Смещение снятия кадра
	size_t offset = 0;
	/**
	 * Если снять кадр не вышло
	 */
	if(!this->_packer.unpack(buffer.data(), buffer.size(), offset, this->_chunk, chunk)){
		// Выполняем установку кода отказа снятия кадра
		this->_error = this->_packer.error();
		// Выводим признак неудачного снятия кадра
		return false;
	}
	// Выполняем установку признака удержания снятого кадра
	this->_cached = true;
	// Выполняем установку смещения удерживаемого кадра
	this->_origin = origin;
	// Выводим признак успешно снятого кадра
	return true;
}
/**
 * @brief Метод сбора свёрток по кадрам тела контейнера
 *
 * @return признак успешного сбора свёрток
 *
 */
bool awh::codec::abc::Editor::harvest() noexcept {
	// Выполняем очистку прежнего дерева свёрток
	this->_merkle.clear();
	/**
	 * Выполняем перебор всех кадров тела контейнера
	 */
	for(uint64_t offset = 0; offset < this->_header.length;){
		// Буфер вычитанных октетов заголовка кадра
		vector <uint8_t> buffer;
		/**
		 * Если вычитать заголовок кадра не вышло
		 */
		if(!this->_source(HEADER_LENGTH + offset, CHUNK_HEADER, buffer) || (buffer.size() < CHUNK_HEADER)){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("ABC: %s", __PRETTY_FUNCTION__, {}, log::flag_t::WARNING, codec::abc::message(error_t::UNREADABLE_SOURCE));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::UNREADABLE_SOURCE));
			#endif
			// Объявляем отказ
			this->fail(error_t::UNREADABLE_SOURCE);
			// Выводим признак неудачного сбора свёрток
			return false;
		}
		// Выполняем получение длины уложенного содержимого кадра
		const uint64_t length = restore(buffer.data() + 4, 4);
		/**
		 * Если объявленная длина кадра выводит за тело контейнера
		 *
		 * @note Сторож тот же, что и у снятия кадра, и по той же причине: длина приходит
		 *       из самого контейнера, а по ней вычитывается кадр целиком. Сверх того он
		 *       стережёт здесь и ЗАВОРОТ сдвига обхода: сдвиг растёт на длину кадра, и
		 *       длина близ предела разрядной сетки вернула бы обход к началу тела
		 *
		 */
		if((this->_header.length - offset) < (static_cast <uint64_t> (CHUNK_HEADER) + length)){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("ABC: %s", __PRETTY_FUNCTION__, {}, log::flag_t::WARNING, codec::abc::message(error_t::INVALID_CHUNK));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::INVALID_CHUNK));
			#endif
			// Объявляем отказ
			this->fail(error_t::INVALID_CHUNK);
			// Выводим признак неудачного сбора свёрток
			return false;
		}
		// Выполняем очистку буфера вычитанных октетов
		buffer.clear();
		/**
		 * Если вычитать кадр целиком не вышло
		 */
		if(!this->_source(HEADER_LENGTH + offset, static_cast <size_t> (CHUNK_HEADER + length), buffer) ||
		  (buffer.size() < static_cast <size_t> (CHUNK_HEADER + length))){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("ABC: %s", __PRETTY_FUNCTION__, {}, log::flag_t::WARNING, codec::abc::message(error_t::UNREADABLE_SOURCE));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::UNREADABLE_SOURCE));
			#endif
			// Объявляем отказ
			this->fail(error_t::UNREADABLE_SOURCE);
			// Выводим признак неудачного сбора свёрток
			return false;
		}
		/**
		 * Если внести кадр свёрткой в дерево не вышло
		 *
		 * @note Заслон этот и все ЕМУ ПОДОБНЫЕ (`SIGNING_FAILED` у правки и у сборки
		 *       вместилища - двадцать мест) суть ПОСЛЕДНЯЯ РУКА, а не пробел охраны, и
		 *       разобрано это сплошным щупом 05.09.2026. Дерево свёрток отказывает ровно
		 *       втроём: нет модуля шифрования, нет буфера, нулевая длина, - а здесь модуль
		 *       отдан, и кадр непуст всегда. Стеречь двадцать устий порознь нельзя, и
		 *       стережётся ДОРОГА, и двумя проверками порознь: внесение кадра -
		 *       `SignatureFixture.MerkleRefusesWithoutItsGear`, сведение с приданным
		 *       кадром - `SignatureFixture.MerkleRootWithAnAppendedChunkRefusesWithoutItsGear`
		 *       (вторая заведена 07.09.2026 щупом нужности: трёхдоводный `root` без
		 *       оснастки не звался никем, а довод ссылался на первую проверку за обе)
		 *
		 */
		if(!this->_merkle.add(buffer.data(), buffer.size())){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("ABC: %s", __PRETTY_FUNCTION__, {}, log::flag_t::WARNING, codec::abc::message(error_t::SIGNING_FAILED));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::SIGNING_FAILED));
			#endif
			// Объявляем отказ
			this->fail(error_t::SIGNING_FAILED);
			// Выводим признак неудачного сбора свёрток
			return false;
		}
		// Выполняем сдвиг смещения разбора на длину кадра
		offset += (CHUNK_HEADER + length);
	}
	// Выводим признак успешного сбора свёрток
	return true;
}
/**
 * @brief Метод укладки накопленных записей кадром в память
 *
 * @return признак успешности укладки
 *
 */
bool awh::codec::abc::Editor::pack() noexcept {
	/**
	 * Если накопленных записей нет, укладывать нечего
	 */
	if(this->_pending.empty())
		// Выводим признак успешной укладки
		return true;
	// Буфер уложенного кадра
	vector <uint8_t> chunk;
	/**
	 * Если уложить накопленные записи кадром не вышло
	 */
	if(!this->_packer.pack(this->_pending.data(), this->_pending.size(), this->_kind,
	    this->_number, static_cast <uint32_t> (this->_header.generation + 1), chunk)){
		// Выполняем установку кода отказа укладки кадра
		this->_error = this->_packer.error();
		/**
		 * Накопленное отказом не сбрасывается: причина отказа может быть устранена,
		 * и следующая попытка пройдёт по тем же данным
		 */
		return false;
	}
	/**
	 * Выполняем перебор накопленных правок оглавления
	 */
	for(edit_t & mark : this->_marks){
		/**
		 * Если правка ещё не привязана к уложенному кадру
		 */
		if(mark.batch == numeric_limits <size_t>::max())
			// Выполняем привязку правки к укладываемому кадру
			mark.batch = this->_batches.size();
	}
	// Выполняем внесение уложенного кадра в череду ожидающих записи
	this->_batches.push_back(::move(chunk));
	// Выполняем увеличение порядкового номера следующего кадра
	this->_number++;
	// Выполняем очистку накопленных записей
	this->_pending.clear();
	// Выводим признак успешной укладки
	return true;
}
/**
 * @brief Метод накопления записи правкой контейнера
 *
 * @param buffer буфер накопляемой записи
 * @param size   размер накопляемой записи
 * @param kind   вид содержимого накопляемой записи
 * @param added  признак того, что запись вносится, а не правится
 * @param number номер правимой строки оглавления
 * @return       признак успешности накопления
 *
 */
bool awh::codec::abc::Editor::add(const void * buffer, const size_t size, const payload_t kind, const bool added, const uint64_t number) noexcept {
	// Выполняем сброс кода отказа правки контейнера
	this->_error = error_t::NONE;
	/**
	 * Если контейнер ещё не открыт
	 */
	if(!this->_opened){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("ABC: %s", __PRETTY_FUNCTION__, {buffer, size, static_cast <uint16_t> (kind), added, number}, log::flag_t::WARNING, codec::abc::message(error_t::INTERNAL));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::INTERNAL));
		#endif
		// Объявляем отказ
		this->fail(error_t::INTERNAL);
		// Выводим признак неудачного накопления записи
		return false;
	}
	/**
	 * Если запись нам не передана
	 */
	if((buffer == nullptr) || (size == 0)){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("ABC: %s", __PRETTY_FUNCTION__, {buffer, size, static_cast <uint16_t> (kind), added, number}, log::flag_t::WARNING, codec::abc::message(error_t::EMPTY_RECORD));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::EMPTY_RECORD));
		#endif
		// Объявляем отказ
		this->fail(error_t::EMPTY_RECORD);
		// Выводим признак неудачного накопления записи
		return false;
	}
	/**
	 * Если длина записи шире отведённого ей поля оглавления
	 *
	 * @note Поверка стоит ДО всякой правки состояния: смещение и длина строки оглавления
	 *       хранятся в uint32, и приведение к нему усекло бы длину молча, а откатывать
	 *       накопленное было бы уже нечем
	 *
	 * @note Закреплено `EditorFixture.DeclaredRecordLengthBeyondTheEntryFieldIsRefused`.
	 *       Место это числилось слепым с доводом «нужен буфер свыше четырёх гигаоктетов»,
	 *       а довод был шире правды: заслон мерит ОБЪЯВЛЕННУЮ длину и буфера не касается,
	 *       и потому поверяется мелким буфером с объявленной длиною (06.09.2026)
	 *
	 */
	if(size > static_cast <size_t> (numeric_limits <uint32_t>::max())){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("ABC: %s", __PRETTY_FUNCTION__, {buffer, size, static_cast <uint16_t> (kind), added, number}, log::flag_t::WARNING, codec::abc::message(error_t::INVALID_LENGTH));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::INVALID_LENGTH));
		#endif
		// Объявляем отказ
		this->fail(error_t::INVALID_LENGTH);
		// Выводим признак неудачного накопления записи
		return false;
	}
	/**
	 * Если вид содержимого сменился, выполняем укладку накопленного кадром
	 */
	if(!this->_pending.empty() && (kind != this->_kind)){
		/**
		 * Если уложить накопленное кадром не вышло
		 */
		if(!this->pack())
			// Выводим признак неудачного накопления записи
			return false;
	}
	/**
	 * Если накопленное вместе с поданной записью шире поля смещения, выполняем укладку
	 * накопленного кадром: смещение записи в кадре хранится тем же uint32
	 *
	 * @warning Путь ПОСЛЕДНЕЙ РУКИ: сюда доходит лишь накопленное свыше четырёх гигабайт,
	 *          и проверкою такое не закрепить - буфер потребен настоящий, и всякий стенд
	 *          набора на нём встанет. Сплошной щуп по заслонам правщика 16.09.2026 нашёл
	 *          место молчащим, и молчание это означает НЕДОСТИЖИМОСТЬ УСЛОВИЯ ценою
	 *          прогона, а не мёртвый путь: укладка накопленного сама по себе хожена всякой
	 *          сменою вида содержимого, соседним заслоном выше
	 *
	 */
	if(!this->_pending.empty() && (size > (static_cast <size_t> (numeric_limits <uint32_t>::max()) - this->_pending.size()))){
		/**
		 * Если уложить накопленное кадром не вышло
		 */
		if(!this->pack())
			// Выводим признак неудачного накопления записи
			return false;
	}
	// Заводимая правка оглавления
	edit_t mark;
	// Выполняем установку вида содержимого накопленных записей
	this->_kind = kind;
	/**
	 * Признак незакреплённых правок, каким он был до накопления
	 *
	 * @note Держится он затем, что откат отвергнутого накопления обязан вернуть и его:
	 *       без того отвергнутая запись оставляла бы правку ОБЪЯВЛЕННОЙ при пустом
	 *       списке правок и пустом накоплении
	 *
	 */
	const bool dirty = this->_dirty;
	// Выполняем установку признака того, что запись вносится, а не правится
	mark.added = added;
	// Выполняем установку номера правимой строки оглавления
	mark.number = number;
	// Выполняем объявление того, что запись кадром ещё не уложена
	mark.batch = numeric_limits <size_t>::max();
	// Выполняем установку длины накопляемой записи
	mark.entry.length = static_cast <uint32_t> (size);
	// Выполняем установку смещения записи в содержимом кадра
	mark.entry.offset = static_cast <uint32_t> (this->_pending.size());
	// Выполняем внесение заведённой правки оглавления
	this->_marks.push_back(::move(mark));
	// Выполняем накопление поданной записи
	this->_pending.insert(this->_pending.end(), reinterpret_cast <const uint8_t *> (buffer), reinterpret_cast <const uint8_t *> (buffer) + size);
	// Выполняем объявление наличия незакреплённых правок
	this->_dirty = true;
	/**
	 * Если накоплено записей больше порога, выполняем укладку их кадром
	 */
	if(this->_pending.size() >= this->_settings.block){
		/**
		 * Если уложить накопленное кадром не вышло
		 */
		if(!this->pack()){
			/**
			 * Выполняем откат внесённой правки: без него отвергнутая запись осталась бы
			 * сосчитанной, выдавалась бы чтением и заклинила бы всякую следующую укладку
			 */
			this->_marks.pop_back();
			// Выполняем снятие накопленных октетов отвергнутой записи
			this->_pending.resize(static_cast <size_t> (mark.entry.offset));
			/**
			 * Выполняем возврат признака незакреплённых правок
			 *
			 * @details Откат возвращал список правок да накопленные октеты, а признак этот
			 *          оставлял выставленным - и правка числилась незакреплённой при пустом
			 *          состоянии. Следующая фиксация ранним выходом «закреплять нечего» не
			 *          уходила, а вела ВСЮ работу: метила прежнее оглавление мусором,
			 *          писала новое, поднимала поколение
			 *
			 * @note Замерено щупом 03.09.2026, а не выведено рассуждением: контейнер о
			 *       197 октетах при НУЛЕ накопленного и НУЛЕ правок рос до 349 октетов,
			 *       мусор с нуля до 56, поколение с нуля до единицы. Круг повторяется
			 *       сколько угодно, и файл растёт без предела
			 *
			 * @note Отказ этот достижим открытым API: настройка укладчика `encrypt` при
			 *       неотданном модуле шифрования. Закреплено
			 *       `EditorFixture.RefusedAddLeavesNothingToCommit`
			 *
			 */
			this->_dirty = dirty;
			// Выводим признак неудачного накопления записи
			return false;
		}
	}
	/**
	 * Если способ фиксации велит закреплять правки по размеру их
	 */
	if((this->_settings.mode == mode_t::SIZE) && (this->pending() >= this->_settings.limit))
		// Выводим результат самочинной фиксации накопленных правок
		return this->commit();
	/**
	 * Если способ фиксации велит закреплять правки по количеству их
	 */
	if((this->_settings.mode == mode_t::RECORDS) && (this->_marks.size() >= this->_settings.limit))
		// Выводим результат самочинной фиксации накопленных правок
		return this->commit();
	/**
	 * Если способ фиксации велит поверять срок при обращении и срок наступил
	 */
	if((this->_settings.mode == mode_t::DEADLINE) && this->_schedule.touch())
		// Выводим результат самочинной фиксации накопленных правок
		return this->commit();
	// Выводим признак успешного накопления записи
	return true;
}
/**
 * @brief Метод установки модуля сжатия
 *
 * @param value устанавливаемый модуль сжатия, ноль - снятие модуля
 *
 */
void awh::codec::abc::Editor::compressor(const compressor::block_t * value) noexcept {
	// Выполняем установку модуля сжатия укладчику кадра
	this->_packer.compressor(value);
}
/**
 * @brief Метод установки модуля шифрования
 *
 * @param value устанавливаемый модуль шифрования, ноль - снятие модуля
 *
 */
void awh::codec::abc::Editor::crypto(const crypto_t * value) noexcept {
	// Выполняем установку модуля шифрования укладчику кадра
	this->_packer.crypto(value);
}
/**
 * @brief Метод объявления подписи правимого контейнера
 *
 * @param crypto модуль шифрования, ноль - снятие подписи
 * @param name   имя ключа владельца контейнера
 * @param hash   желаемый вид хэш-суммы подписи
 * @return       признак успешно объявленной подписи
 *
 */
bool awh::codec::abc::Editor::sign(const crypto_t * crypto, const string & name, const crypto_t::hash_t hash) noexcept {
	// Выполняем сброс кода отказа правки контейнера
	this->_error = error_t::NONE;
	/**
	 * Если контейнер ещё не открыт, собрать свёртки не с чего
	 *
	 * @note Поверка стоит ПРЕЖДЕ всякой правки состояния: подписант, поставленный перед
	 *       нею, переживал отказ и доставался следующей фиксации
	 *
	 */
	if((crypto != nullptr) && !this->_opened){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("ABC: %s", __PRETTY_FUNCTION__, {crypto, name, static_cast <uint16_t> (hash)}, log::flag_t::WARNING, codec::abc::message(error_t::INTERNAL));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::INTERNAL));
		#endif
		// Объявляем отказ
		this->fail(error_t::INTERNAL);
		// Выводим признак неудачно объявленной подписи
		return false;
	}
	// Выполняем установку имени ключа владельца контейнера
	this->_name = name;
	// Выполняем установку желаемого вида хэш-суммы подписи
	this->_hash = hash;
	// Выполняем установку модуля шифрования для подписи контейнера
	this->_signer = crypto;
	// Выполняем установку модуля шифрования дереву свёрток
	this->_merkle.crypto(crypto);
	/**
	 * Выполняем объявление наличия незакреплённых правок
	 *
	 * @note Смена подписанта - такая же правка, как дописывание записи: без этого признака
	 *       фиксация выходила бы успехом, не сделав ничего, и заголовок обещал бы подпись,
	 *       какой на носителе нет
	 *
	 */
	this->_dirty = true;
	/**
	 * Если подпись снимается, собирать свёртки незачем
	 */
	if(crypto == nullptr){
		// Выполняем очистку дерева свёрток
		this->_merkle.clear();
		// Выводим признак успешно снятой подписи
		return true;
	}
	/**
	 * Если собрать свёртки по кадрам тела контейнера не вышло
	 *
	 * @details Дерево свёрток остаётся собранным наполовину, и подписывать по нему нельзя:
	 *          фиксация докладывала успех и клала контейнер, объявляющий себя подписанным,
	 *          а поверка подписи его отвечала расхождением. Такой контейнер хуже
	 *          неподписанного - он выглядит подделанным
	 *
	 * @note Подписант при отказе СНИМАЕТСЯ, а не удерживается прежний: дерево уже разрушено
	 *       сбором, и удержание прежнего подписанта дало бы ту же несходящуюся подпись.
	 *       Отказ объявлен, и объявить подписанта заново - дело зовущего
	 *
	 */
	if(!this->harvest()){
		// Выполняем очистку имени ключа владельца контейнера
		this->_name.clear();
		// Выполняем очистку дерева свёрток
		this->_merkle.clear();
		// Выполняем снятие модуля шифрования для подписи контейнера
		this->_signer = nullptr;
		// Выполняем снятие модуля шифрования у дерева свёрток
		this->_merkle.crypto(nullptr);
		// Выводим признак неудачно объявленной подписи
		return false;
	}
	// Выводим признак успешно объявленной подписи
	return true;
}
/**
 * @brief Метод открытия контейнера отданными работами чтения и записи
 *
 * @param source устанавливаемая работа чтения октетов контейнера
 * @param sink   устанавливаемая работа записи октетов контейнера
 * @param length полная длина контейнера на носителе
 * @return       признак успешно открытого контейнера
 *
 */
bool awh::codec::abc::Editor::open(source_t source, sink_t sink, const uint64_t length) noexcept {
	/**
	 * Если работы чтения либо записи октетов контейнера нам не переданы
	 */
	if((source == nullptr) || (sink == nullptr)){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("ABC: %s", __PRETTY_FUNCTION__, {length}, log::flag_t::WARNING, codec::abc::message(error_t::INTERNAL));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::INTERNAL));
		#endif
		// Объявляем отказ
		this->fail(error_t::INTERNAL);
		// Выводим признак неудачного открытия контейнера
		return false;
	}
	// Выполняем сброс состояния правки после проверки работ чтения и записи
	this->reset();
	// Буфер вычитанных октетов заголовка опознания контейнера
	vector <uint8_t> buffer;
	// Выполняем установку полной длины контейнера на носителе
	this->_length = length;
	// Выполняем установку работы записи октетов контейнера
	this->_sink = ::move(sink);
	// Выполняем установку работы чтения октетов контейнера
	this->_source = ::move(source);
	/**
	 * Если вычитать головной заголовок опознания контейнера не вышло
	 */
	if(!this->_source(0, HEADER_LENGTH, buffer) || (buffer.size() < HEADER_LENGTH)){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("ABC: %s", __PRETTY_FUNCTION__, {length}, log::flag_t::WARNING, codec::abc::message(error_t::UNREADABLE_SOURCE));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::UNREADABLE_SOURCE));
		#endif
		// Объявляем отказ
		this->fail(error_t::UNREADABLE_SOURCE);
		// Выводим признак неудачного открытия контейнера
		return false;
	}
	/**
	 * Если хвостовой заголовок опознания на носителе поместился, выполняем чтение его
	 */
	if(length >= static_cast <uint64_t> (HEADER_LENGTH * 2)){
		// Буфер вычитанных октетов хвостового заголовка опознания
		vector <uint8_t> tail;
		/**
		 * Если хвостовой заголовок вычитан и опознан
		 */
		if(this->_source(length - HEADER_LENGTH, HEADER_LENGTH, tail) && probe(tail.data(), tail.size())){
			// Выполняем установку признака наличия хвостового заголовка
			this->_tailed = true;
			/**
			 * Если головной заголовок опознан не был, берём хвостовой: негодный
			 * головной значит обрыв посреди правки, и контейнер откатывается к
			 * поколению, какое было до неё
			 */
			if(!probe(buffer.data(), buffer.size()))
				// Выполняем перенесение хвостового заголовка головному
				buffer = ::move(tail);
		}
	}
	/**
	 * Если снять заголовок опознания контейнера не вышло
	 */
	{
		// Код отказа снятия заголовка опознания
		error_t error = error_t::NONE;
		/**
		 * Если снять заголовок опознания контейнера не вышло
		 */
		if(!this->_header.unpack(buffer.data(), buffer.size(), error)){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("ABC: %s", __PRETTY_FUNCTION__, {length}, log::flag_t::WARNING, codec::abc::message(error));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error));
			#endif
			// Объявляем отказ
			return this->fail(error);
		}
	}
	/**
	 * Если оглавление контейнера заголовком не объявлено, правка невозможна:
	 * без оглавления неведомо, где какая запись лежит
	 */
	if(this->_header.index == 0){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("ABC: %s", __PRETTY_FUNCTION__, {length}, log::flag_t::WARNING, codec::abc::message(error_t::MISSING_INDEX));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::MISSING_INDEX));
		#endif
		// Объявляем отказ
		this->fail(error_t::MISSING_INDEX);
		// Выводим признак неудачного открытия контейнера
		return false;
	}
	// Выполняем очистку буфера вычитанных октетов
	buffer.clear();
	/**
	 * Если вычитать заголовок кадра оглавления не вышло
	 */
	if(!this->_source(this->_header.index, CHUNK_HEADER, buffer) || (buffer.size() < CHUNK_HEADER)){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("ABC: %s", __PRETTY_FUNCTION__, {length}, log::flag_t::WARNING, codec::abc::message(error_t::UNREADABLE_SOURCE));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::UNREADABLE_SOURCE));
		#endif
		// Объявляем отказ
		this->fail(error_t::UNREADABLE_SOURCE);
		// Выводим признак неудачного открытия контейнера
		return false;
	}
	// Выполняем получение длины уложенного содержимого кадра оглавления
	const uint64_t packed = restore(buffer.data() + 4, 4);
	/**
	 * Если длина, объявленная кадром оглавления, расходится с объявленной заголовком
	 *
	 * @note Длина из кадра недоверенна, а заголовок несёт контрольную сумму: им и
	 *       поверяется прочитанное из кадра
	 *
	 */
	if(packed != static_cast <uint64_t> (this->_header.extent)){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("ABC: %s", __PRETTY_FUNCTION__, {length}, log::flag_t::WARNING, codec::abc::message(error_t::INVALID_CHUNK));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::INVALID_CHUNK));
		#endif
		// Объявляем отказ
		this->fail(error_t::INVALID_CHUNK);
		// Выводим признак неудачи
		return false;
	}
	/**
	 * Если кадр оглавления в контейнер не умещается
	 *
	 * @details Длина эта сличена с объявленной заголовком, а заголовок несёт контрольную
	 *          сумму, - но сумму эту подделыватель пересчитывает, и обе длины приходят
	 *          какими он положит. По ней же вычитывается кадр ЦЕЛИКОМ: подделка на
	 *          `0xFFFFFFFF` заставляла ЗАТРЕБОВАТЬ У ИСТОЧНИКА 4 294 967 327 октетов -
	 *          замерено щупом 03.09.2026 на контейнере в 197 октетов
	 *
	 * @note Сторож этот стоял у снятия кадра (`fetch`), у сбора свёрток (`harvest`), у
	 *       выборки записей и у обхода счёта мусора, что ниже в этой же `open` (сличение
	 *       `(bound - place) < whole`), - а у самого открытия его не было вовсе, хотя
	 *       открытие первым и встречает недоверенный контейнер
	 *
	 * @warning Прежде здесь стояло «ДЕСЯТЬЮ СТРОКАМИ НИЖЕ». Указание износилось молча:
	 *          замерено 07.09.2026 - между записью и названным местом 136 строк, а не десять.
	 *          Расстояние в записи стареет БЫСТРЕЕ числа и так же беззвучно: его разносит всякая
	 *          правка соседнего кода, ни единого вызова не тронув. Оттого место указывается ИМЕНЕМ
	 *          работы да видом сличения, каковые розыском и берутся, - разряд принесён со стороны
	 *
	 * @note Сличение ведётся ВЫЧИТАНИЕМ от полной длины контейнера, а не сложением
	 *       смещения с длиною: слагаемые недоверенны оба, и сумма их завернулась бы,
	 *       пройдя сторож насквозь. От заворота вычитания бережёт ПЕРВОЕ слагаемое самого
	 *       сторожа - `index > _length`, - и ничто иное
	 *
	 * @warning Прежде здесь стояло «смещение поверено выше тем, что кадр его вычитан по
	 *          нему успешно». Довод неверен по существу: успешное чтение есть отдача ИСТОЧНИКА, а
	 *          источник даётся потребителем, и полагаться на разумность чужой работы нельзя - то
	 *          же самое сказано при обходе счёта мусора ниже по файлу. Сторож на чужую отдачу и не
	 *          опирается; опиралась одна лишь запись. Найдено 07.09.2026 сплошным ситом доводов: довод,
	 *          ссылающийся на поверку «выше», сличается с телом ТОЙ ЖЕ работы
	 *
	 * @note Мерою взята полная длина контейнера, а не длина тела: оглавление лежит ЗА
	 *       телом, и предел тела отверг бы годный контейнер
	 *
	 */
	if((this->_header.index > this->_length) ||
	  ((this->_length - this->_header.index) < (static_cast <uint64_t> (CHUNK_HEADER) + packed))){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("ABC: %s", __PRETTY_FUNCTION__, {length}, log::flag_t::WARNING, codec::abc::message(error_t::INVALID_CHUNK));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::INVALID_CHUNK));
		#endif
		// Объявляем отказ
		this->fail(error_t::INVALID_CHUNK);
		// Выводим признак неудачного открытия контейнера
		return false;
	}
	// Выполняем очистку буфера вычитанных октетов
	buffer.clear();
	/**
	 * Если вычитать кадр оглавления целиком не вышло
	 */
	if(!this->_source(this->_header.index, static_cast <size_t> (CHUNK_HEADER + packed), buffer) ||
	  (buffer.size() < static_cast <size_t> (CHUNK_HEADER + packed))){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("ABC: %s", __PRETTY_FUNCTION__, {length}, log::flag_t::WARNING, codec::abc::message(error_t::UNREADABLE_SOURCE));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::UNREADABLE_SOURCE));
		#endif
		// Объявляем отказ
		this->fail(error_t::UNREADABLE_SOURCE);
		// Выводим признак неудачного открытия контейнера
		return false;
	}
	// Сведения о снятом кадре оглавления
	chunk_t chunk;
	// Смещение снятия кадра оглавления
	size_t offset = 0;
	// Содержимое снятого кадра оглавления
	vector <uint8_t> payload;
	/**
	 * Если снять кадр оглавления не вышло
	 *
	 * @note Причина ПЕРЕНОСИТСЯ от укладчика: разжиматель отдаёт зовущий, и сжатый
	 *       контейнер волен попасть правщику, сжатия не знающему, - тогда отказ настигает
	 *       уже открытие. Закреплено проверкою
	 *       `EditorFixture.OpeningCompressedWithoutTheCompressorCarriesThePackerCause`,
	 *       и подмена переносимой причины красит одну лишь её (2019 прогнано, 2018
	 *       прошло, 05.09.2026)
	 *
	 */
	if(!this->_packer.unpack(buffer.data(), buffer.size(), offset, payload, chunk)){
		// Выполняем установку кода отказа снятия кадра оглавления
		this->_error = this->_packer.error();
		// Выводим признак неудачного открытия контейнера
		return false;
	}
	/**
	 * Если снять оглавление контейнера не вышло
	 */
	{
		// Код отказа снятия оглавления контейнера
		error_t error = error_t::NONE;
		/**
		 * Если снять оглавление контейнера не вышло
		 */
		if(!this->_index.unpack(payload.data(), payload.size(), error)){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("ABC: %s", __PRETTY_FUNCTION__, {length}, log::flag_t::WARNING, codec::abc::message(error));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error));
			#endif
			// Объявляем отказ
			return this->fail(error);
		}
	}
	/**
	 * Выполняем счёт мусора, УЖЕ лежащего на носителе
	 *
	 * @details Прежде счёт этот начинался нулём, и работа `garbage()` на свежеоткрытом
	 *          контейнере отвечала нулём всегда - сколько бы мусора ни оставили прошлые
	 *          сессии. Замер 02.09.2026: контейнер, где правкой обращены в мусор 154
	 *          октета, при повторном открытии показывал 0, и потребитель, спрашивающий
	 *          «пора ли убирать?», не убрал бы никогда. Работа, ради этого и заведённая,
	 *          на свой вопрос не отвечала
	 *
	 * @warning Счёт этот - НИЖНЯЯ ГРАНИЦА, и точным быть не может. Складывается он из
	 *          двух слагаемых, обоих точных: длин снесённых строк оглавления и кадров,
	 *          целиком обращённых в мусор. Третьего слагаемого - записей, вытесненных
	 *          правкой внутри ЖИВОГО кадра, - на носителе не сыскать: строка оглавления
	 *          вытесненной записи перезаписана новой, а длина её нигде более не хранится.
	 *          Точный счёт потребовал бы места в заголовке, сиречь смены вида записи
	 *
	 * @note Нижняя граница безопасна для решения об уборке: она НЕ ОБЕЩАЕТ уборке
	 *       больше, чем та выручит. Обратная ошибка - завышение - гнала бы уборку за
	 *       мусором, какого нет
	 *
	 * @note Обход читает лишь ЗАГОЛОВКИ кадров, по тридцать два октета, не трогая
	 *       содержимого их: ни разжатия, ни расшифровки здесь не делается
	 *
	 */
	{
		/**
		 * Выполняем перебор всех строк оглавления контейнера
		 */
		for(const entry_t & entry : this->_index.entries()){
			// Если запись снесена правкой, длина её есть мусор на носителе
			if(entry.is(mark_t::ERASED))
				// Выполняем учёт октетов снесённой записи
				this->_garbage += static_cast <uint64_t> (entry.length);
		}
		// Смещение очередного кадра тела контейнера
		uint64_t place = static_cast <uint64_t> (HEADER_LENGTH);
		// Предел тела контейнера
		const uint64_t bound = (static_cast <uint64_t> (HEADER_LENGTH) + this->_header.length);
		/**
		 * Выполняем обход заголовков кадров тела контейнера
		 */
		while(place < bound){
			// Буфер вычитанного заголовка кадра
			vector <uint8_t> head;
			/**
			 * Если вычитать заголовок очередного кадра не вышло, обход прекращается
			 *
			 * @note Отказом открытия это НЕ объявляется: счёт мусора совещателен, и
			 *       отвергать годный контейнер из-за него значило бы отнимать у
			 *       потребителя работоспособную правку ради подсказки об уборке
			 *
			 */
			if(!this->_source(place, CHUNK_HEADER, head) || (head.size() < CHUNK_HEADER))
				// Прекращаем обход заголовков кадров
				break;
			// Выполняем получение полной длины очередного кадра
			const uint64_t whole = (static_cast <uint64_t> (CHUNK_HEADER) + restore(head.data() + 4, 4));
			/**
			 * Если кадр в теле контейнера не умещается, обход прекращается
			 *
			 * @note Сличение ведётся ВЫЧИТАНИЕМ от предела тела, а не сложением смещения
			 *       с длиною: длина прочитана из самого кадра и недоверенна, и сумма их
			 *       завернулась бы, пройдя сторож насквозь
			 *
			 * @note Закреплено `ChunkLengthBeyondTheBodyStopsTheWasteWalk`: щуп нужности
			 *       08.09.2026 нашёл это место МОЛЧАЩИМ. Порча кладётся на кадр МУСОРНЫЙ
			 *       намеренно - живой в счёт не идёт и при снятом заслоне, и проверка на
			 *       нём была бы зелена всегда
			 *
			 */
			if((bound - place) < whole)
				// Прекращаем обход заголовков кадров
				break;
			// Если кадр целиком обращён в мусор, учитываем его целиком
			if((head[1] & CHUNK_WASTE) != 0)
				// Выполняем учёт октетов мусорного кадра
				this->_garbage += whole;
			// Выполняем переход к следующему кадру тела контейнера
			place += whole;
		}
	}
	// Выполняем установку признака открытого контейнера
	this->_opened = true;
	/**
	 * Выполняем установку порядкового номера следующего кадра счётом записей:
	 * номер этот лишь бы рос, а сквозным счётом кадров он не ведётся
	 */
	this->_number = this->_header.records;
	// Выводим признак успешно открытого контейнера
	return true;
}
/**
 * @brief Метод внесения записи в конец контейнера
 *
 * @param buffer буфер вносимой записи
 * @param size   размер вносимой записи
 * @param kind   вид содержимого вносимой записи
 * @return       признак успешности внесения
 *
 */
bool awh::codec::abc::Editor::append(const void * buffer, const size_t size, const payload_t kind) noexcept {
	// Выводим результат накопления вносимой записи
	return this->add(buffer, size, kind, true, 0);
}
/**
 * @brief Метод правки записи контейнера по номеру
 *
 * @param number порядковый номер правимой записи
 * @param buffer буфер новой записи
 * @param size   размер новой записи
 * @param kind   вид содержимого новой записи
 * @return       признак успешности правки
 *
 */
bool awh::codec::abc::Editor::replace(const uint64_t number, const void * buffer, const size_t size, const payload_t kind) noexcept {
	// Выполняем сброс кода отказа правки контейнера
	this->_error = error_t::NONE;
	/**
	 * Если правимой записи в контейнере нет
	 *
	 * Если правится запись, внесённая, но ещё не закреплённая, выполняем закрепление
	 * накопленного
	 *
	 * @details Заголовок обещает: накопленное читается наравне с закреплённым. Строки
	 *          оглавления у накопленного, однако, ещё нет, и править её нечем - потому
	 *          накопленное сперва ложится кадром, а правится уже обычным путём
	 *
	 */
	if(this->_opened && (number >= static_cast <uint64_t> (this->_index.size())) && (number < this->records()) && !this->commit())
		// Выводим признак неудачной правки записи
		return false;
	// Проверяем, открыт ли контейнер и входит ли номер в перечень записей
	if(!this->_opened || (number >= static_cast <uint64_t> (this->_index.size()))){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("ABC: %s", __PRETTY_FUNCTION__, {number, buffer, size, static_cast <uint16_t> (kind)}, log::flag_t::WARNING, codec::abc::message(this->_opened ? error_t::INVALID_INDEX : error_t::INTERNAL));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(this->_opened ? error_t::INVALID_INDEX : error_t::INTERNAL));
		#endif
		// Объявляем отказ
		this->fail(this->_opened ? error_t::INVALID_INDEX : error_t::INTERNAL);
		// Выводим признак неудачной правки записи
		return false;
	}
	/**
	 * Выводим результат накопления новой записи: правка ведётся дописыванием, а
	 * прежние октеты остаются на носителе мусором до уборки
	 */
	return this->add(buffer, size, kind, false, number);
}
/**
 * @brief Метод сноса записи контейнера по номеру
 *
 * @param number порядковый номер сносимой записи
 * @return       признак успешности сноса
 *
 */
bool awh::codec::abc::Editor::erase(const uint64_t number) noexcept {
	// Выполняем сброс кода отказа правки контейнера
	this->_error = error_t::NONE;
	/**
	 * Если сносится запись, внесённая, но ещё не закреплённая, выполняем закрепление
	 * накопленного
	 *
	 * @details Заголовок обещает: накопленное читается наравне с закреплённым. Строки
	 *          оглавления у накопленного, однако, ещё нет, и сносить её нечем - потому
	 *          накопленное сперва ложится кадром, а сносится уже обычным путём
	 *
	 */
	if(this->_opened && (number >= static_cast <uint64_t> (this->_index.size())) && (number < this->records()) && !this->commit())
		// Выводим признак неудачного сноса записи
		return false;
	/**
	 * Если сносимой записи в контейнере нет
	 */
	if(!this->_opened || (number >= static_cast <uint64_t> (this->_index.size()))){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("ABC: %s", __PRETTY_FUNCTION__, {number}, log::flag_t::WARNING, codec::abc::message(this->_opened ? error_t::INVALID_INDEX : error_t::INTERNAL));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(this->_opened ? error_t::INVALID_INDEX : error_t::INTERNAL));
		#endif
		// Объявляем отказ
		this->fail(this->_opened ? error_t::INVALID_INDEX : error_t::INTERNAL);
		// Выводим признак неудачного сноса записи
		return false;
	}
	/**
	 * Выполняем снятие накопленных правок сносимой записи
	 *
	 * @details Снос помечает строку оглавления, а правка копится отдельным списком, и
	 *          выдача записи ищет накопленное ПЕРВЫМ. Оттого накопленная правка побеждала снос
	 *          независимо от порядка: «правка, а следом снос» отдавала правленую запись и до
	 *          фиксации, и после неё. Ныне снос снимает накопленное той же записи, и побеждает
	 *          действие ПОСЛЕДНЕЕ - как и в обратном порядке, где правка воскрешает снесённое.
	 *
	 * @note Снятие звена номеров не сдвигает: номер сдвигают лишь правки ВНОСЯЩИЕ, а
	 *       вносимую запись ни снести, ни править нельзя - обе работы отвергают номер сверх
	 *       оглавления, покуда внесённое не закреплено
	 *
	 * @warning Снятие идёт ПРЕЖДЕ поверки на снос повторный. Правка воскрешает запись
	 *          лишь накопленным списком, признака сноса в оглавлении не трогая, и ход «правка,
	 *          снос, правка, снос» на втором сносе уходил бы ранним выходом «снесено ранее»,
	 *          оставив накопленное второй правки жить
	 *
	 */
	for(size_t i = this->_marks.size(); i > 0; i--){
		// Выполняем получение очередной накопленной правки оглавления
		const edit_t & mark = this->_marks.at(i - 1);
		// Если правка эта ведает сносимой записью
		if(!mark.added && (mark.number == number))
			// Выполняем снятие накопленной правки сносимой записи
			this->_marks.erase(this->_marks.begin() + static_cast <ptrdiff_t> (i - 1));
	}
	// Выполняем получение строки оглавления сносимой записи
	entry_t entry = this->_index.entries().at(static_cast <size_t> (number));
	/**
	 * Если запись снесена ранее, сносить её повторно незачем
	 *
	 * @details Признак незакреплённых правок здесь НЕ ставится: повторный снос состояния
	 *          не меняет, а поставленный признак гнал бы следующую фиксацию к переписи
	 *          целого поколения без единой перемены. Замер 05.10.2026: снос, фиксация,
	 *          повторный снос той же записи и вторая фиксация переписывали поколение -
	 *          четыре записи на носитель, восемьдесят октетов роста да столько же мусора, -
	 *          тогда как правок не было вовсе
	 *
	 * @note Накопленные правки сносимой записи сняты выше, и, буде они были, признак
	 *       стоит со времени их накопления: правки вносящие признак ставят сами, и
	 *       сторожа им здесь не нужно
	 *
	 */
	if(entry.is(mark_t::ERASED)){
		// Выводим признак успешного сноса записи
		return true;
	}
	// Выполняем объявление сноса записи правкой контейнера
	entry.set(mark_t::ERASED, true);
	/**
	 * Если правка строки оглавления отвечена отказом, дело внутреннее: номер
	 * поверен выше, и отказ здесь означал бы расхождение оглавления с самим собою
	 */
	if(!this->_index.replace(number, entry)){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("ABC: %s", __PRETTY_FUNCTION__, {number}, log::flag_t::WARNING, codec::abc::message(error_t::INVALID_INDEX));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::INVALID_INDEX));
		#endif
		// Объявляем отказ
		this->fail(error_t::INVALID_INDEX);
		// Выводим признак неудачного сноса записи
		return false;
	}
	// Выполняем объявление наличия незакреплённых правок
	this->_dirty = true;
	/**
	 * Выполняем увеличение количества октетов, обращённых в мусор
	 *
	 * @details Счёт ведётся ОТДЕЛЬНЫМ полем и переливается в общий лишь удавшейся
	 *          фиксацией. Договор работы `garbage()` гласит «мусора НА НОСИТЕЛЕ», а снос
	 *          копится в памяти и носителя до фиксации не трогает: сосчитанный сразу, он
	 *          обещал бы уборке мусор, какого на носителе ещё нет. Замер 02.09.2026 до
	 *          правки: после `erase` и ДО фиксации счёт показывал 13 при нетронутом носителе.
	 *
	 * @note Учёт стоит ПОСЛЕ правки строки оглавления, а не до неё: отказ правки оставлял
	 *       бы мусор сосчитанным, а запись НЕ снесённой. Отказ через открытый API
	 *       недостижим (номер поверен выше), и переставлено ради порядка
	 *
	 * @note Недостижимо УСЛОВИЕ, а не сам путь, и разница эта ИЗМЕРЕНА 05.09.2026
	 *       щупом пути: заслон, принуждённый срабатывать всегда, краснит 17 проверок.
	 *       Число это есть цена ошибки следующего - снос места, объявленного
	 *       недостижимым, валит именно столько, - а не мера ширины дороги
	 *
	 */
	this->_erasing += static_cast <uint64_t> (entry.length);
	// Выводим признак успешного сноса записи
	return true;
}
/**
 * @brief Метод выборки записи контейнера по номеру
 *
 * @param number порядковый номер выбираемой записи
 * @param result буфер, куда следует положить выбранную запись
 * @return       признак успешно выбранной записи
 *
 */
bool awh::codec::abc::Editor::record(const uint64_t number, vector <uint8_t> & result) noexcept {
	// Выполняем очистку буфера выбираемой записи
	result.clear();
	// Выполняем сброс кода отказа правки контейнера
	this->_error = error_t::NONE;
	/**
	 * Если контейнер ещё не открыт
	 */
	if(!this->_opened){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("ABC: %s", __PRETTY_FUNCTION__, {number}, log::flag_t::WARNING, codec::abc::message(error_t::INTERNAL));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::INTERNAL));
		#endif
		// Объявляем отказ
		this->fail(error_t::INTERNAL);
		// Выводим признак неудачной выборки записи
		return false;
	}
	// Номер накопленной правки, отвечающей затребованной записи
	size_t found = numeric_limits <size_t>::max();
	/**
	 * Порядковый номер, какой получит следующая внесённая, но ещё не
	 * закреплённая запись: внесённые становятся в конец оглавления по порядку
	 */
	uint64_t added = static_cast <uint64_t> (this->_index.size());
	/**
	 * Выполняем перебор накопленных правок оглавления по порядку: последняя
	 * правка записи и есть нынешнее её содержимое, оттого перебор идёт до конца
	 */
	for(size_t i = 0; i < this->_marks.size(); i++){
		// Выполняем получение очередной накопленной правки оглавления
		const edit_t & mark = this->_marks.at(i);
		// Порядковый номер записи, какой ведает очередная правка
		uint64_t current = mark.number;
		/**
		 * Если правка эта вносит новую запись
		 */
		if(mark.added){
			// Выполняем получение порядкового номера вносимой записи
			current = added;
			// Выполняем увеличение номера следующей вносимой записи
			added++;
		}
		// Если правка эта ведает затребованной записью
		if(current == number)
			// Выполняем установку номера найденной правки
			found = i;
	}
	/**
	 * Если накопленная правка затребованной записи найдена
	 */
	if(found != numeric_limits <size_t>::max()){
		// Выполняем получение найденной накопленной правки оглавления
		const edit_t & mark = this->_marks.at(found);
		/**
		 * Если запись лежит в уложенном кадре, выдать её без снятия кадра нельзя
		 */
		if(mark.batch != numeric_limits <size_t>::max()){
			// Смещение снятия уложенного кадра
			size_t offset = 0;
			// Содержимое снятого кадра
			vector <uint8_t> payload;
			// Сведения о снятом кадре
			chunk_t chunk;
			// Выполняем получение уложенного кадра, несущего запись
			const vector <uint8_t> & storage = this->_batches.at(mark.batch);
			/**
			 * Если снять уложенный кадр не вышло
			 *
			 * @details Кадр этот УЛОЖЕН нами же, и порче взяться неоткуда - зато оснастка
			 *          правщику не принадлежит: сжатие и шифрование отдаёт зовущий, и отдать
			 *          он волен когда угодно, в том числе ПОСЛЕ укладки. Тогда кадр, уложенный
			 *          сжимающим правщиком, снимает правщик, сжатия уже не знающий.
			 *
			 * @note Причина здесь не заводится своя, а ПЕРЕНОСИТСЯ от укладчика: слою выше
			 *       знать нечего о разжимателе. Закреплено проверкою
			 *       `EditorFixture.PendingUnpackFailureCarriesThePackerCause`, и подмена
			 *       переносимой причины красит одну лишь её (2014 прогнано, 2013 прошло).
			 *       До 05.09.2026 место было слепым: набор оснастку по ходу работы не менял
			 *
			 */
			if(!this->_packer.unpack(storage.data(), storage.size(), offset, payload, chunk)){
				// Выполняем установку кода отказа снятия кадра
				this->_error = this->_packer.error();
				// Выводим признак неудачной выборки записи
				return false;
			}
			/**
			 * Если строка правки указывает за содержимое снятого кадра
			 *
			 * @note Заслон стережёт СВОЮ бухгалтерию, а не провод: кадр этот уложен самим
			 *       правщиком в нынешнем ходу, и строка правки посчитана им же. Оттого
			 *       навести отказ подделкой нельзя, и сплошной щуп 16.09.2026 нашёл место
			 *       молчащим законно. Близнец его, стерегущий строку оглавления С ПРОВОДА,
			 *       живёт у выборщика и закреплён порознь: там недоверенность настоящая
			 *
			 * @warning Убирать нельзя: без него порча собственного учёта - правка, что
			 *          собьёт смещение либо длину, - обратилась бы в чтение за концом
			 *          содержимого, а не в отказ
			 *
			 */
			if((static_cast <uint64_t> (mark.entry.offset) + mark.entry.length) > static_cast <uint64_t> (payload.size())){
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем отказ в журнал работы
					log::debug("ABC: %s", __PRETTY_FUNCTION__, {number}, log::flag_t::WARNING, codec::abc::message(error_t::INVALID_INDEX));
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем отказ в журнал работы
					log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::INVALID_INDEX));
				#endif
				// Объявляем отказ
				this->fail(error_t::INVALID_INDEX);
				// Выводим признак неудачной выборки записи
				return false;
			}
			// Выполняем выборку записи из содержимого снятого кадра
			result.assign(payload.begin() + static_cast <ptrdiff_t> (mark.entry.offset), payload.begin() + static_cast <ptrdiff_t> (mark.entry.offset + mark.entry.length));
			// Выводим признак успешно выбранной записи
			return true;
		}
		/**
		 * Выполняем выборку записи из накопления, кадром ещё не уложенного:
		 * накопленное читается наравне с закреплённым, ибо оно уже в памяти
		 *
		 * @note Поверки отрезка на выход за накопление здесь НЕТ намеренно, тогда как у
		 *       близнеца - выборки из уложенного кадра - она стоит. Разнятся они
		 *       источником: там отрезок сличается с содержимым, СНЯТЫМ С НОСИТЕЛЯ, то
		 *       есть недоверенным, а здесь - со своей же памятью, куда отрезок и попал
		 *       из `_pending.size()` в тот же миг
		 *
		 * @warning Держится это тем, что накопление усекается лишь ВМЕСТЕ с ведающими им
		 *          правками: укладка кадром перепривязывает их все и чистит накопление
		 *          разом, откат отвергнутого накопления снимает ровно ту правку, чьи
		 *          октеты и усекает, снос звена накопления не трогает вовсе, а сброс
		 *          состояния чистит всё вместе. Заведи усечение накопления, правок не
		 *          трогающее, - и выборка уйдёт за конец вместилища МОЛЧА, ибо сторожа
		 *          здесь нет
		 *
		 */
		result.assign(this->_pending.begin() + static_cast <ptrdiff_t> (mark.entry.offset), this->_pending.begin() + static_cast <ptrdiff_t> (mark.entry.offset + mark.entry.length));
		// Выводим признак успешно выбранной записи
		return true;
	}
	/**
	 * Если затребованной записи в оглавлении контейнера нет
	 */
	if(number >= static_cast <uint64_t> (this->_index.size())){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("ABC: %s", __PRETTY_FUNCTION__, {number}, log::flag_t::WARNING, codec::abc::message(error_t::INVALID_INDEX));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::INVALID_INDEX));
		#endif
		// Объявляем отказ
		this->fail(error_t::INVALID_INDEX);
		// Выводим признак неудачной выборки записи
		return false;
	}
	// Выполняем получение строки оглавления затребованной записи
	const entry_t & entry = this->_index.entries().at(static_cast <size_t> (number));
	/**
	 * Если затребованная запись снесена правкой контейнера
	 */
	if(entry.is(mark_t::ERASED)){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("ABC: %s", __PRETTY_FUNCTION__, {number}, log::flag_t::WARNING, codec::abc::message(error_t::MISSING_RECORD));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::MISSING_RECORD));
		#endif
		// Объявляем отказ
		this->fail(error_t::MISSING_RECORD);
		// Выводим признак неудачной выборки записи
		return false;
	}
	/**
	 * Если снять кадр затребованной записи не вышло
	 */
	if(!this->fetch(entry.chunk))
		// Выводим признак неудачной выборки записи
		return false;
	/**
	 * Если строка оглавления указывает за содержимое снятого кадра
	 *
	 * @note Строка приходит С НОСИТЕЛЯ и недоверенна, оттого заслон этот - НЕ последняя
	 *       рука, в отличие от близнеца своего у накопленного, где отрезок сличается со
	 *       своей же памятью. Закреплено проверкою `EditorFixture.EntryBeyondChunkIsRefused`
	 *       (близнец `IndexFixture.EntryBeyondChunk`, но у правщика): подмена причины
	 *       красит одну лишь её (2029 прогнано, 2028 прошло, 05.09.2026). До того у
	 *       выборщика заслон стерегли, а у правщика он стоял слепым
	 *
	 */
	if((static_cast <uint64_t> (entry.offset) + entry.length) > static_cast <uint64_t> (this->_chunk.size())){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("ABC: %s", __PRETTY_FUNCTION__, {number}, log::flag_t::WARNING, codec::abc::message(error_t::INVALID_INDEX));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::INVALID_INDEX));
		#endif
		// Объявляем отказ
		this->fail(error_t::INVALID_INDEX);
		// Выводим признак неудачной выборки записи
		return false;
	}
	// Выполняем выборку записи из содержимого снятого кадра
	result.assign(this->_chunk.begin() + static_cast <ptrdiff_t> (entry.offset), this->_chunk.begin() + static_cast <ptrdiff_t> (entry.offset + entry.length));
	/**
	 * Если способ фиксации велит поверять срок при обращении и срок наступил
	 *
	 * @note Чтение - такое же обращение, как правка: срок, поверяемый одними правками, не
	 *       наступает никогда там, где правки кончились, а именно этот случай он и стережёт.
	 *       Отказ фиксации выборке не вредит: запись уже выбрана, и её выдаём
	 *
	 */
	if(this->_dirty && (this->_settings.mode == mode_t::DEADLINE) && this->_schedule.touch())
		// Выполняем самочинную фиксацию накопленных правок
		(void) this->commit();
	// Выводим признак успешно выбранной записи
	return true;
}
/**
 * @brief Метод фиксации накопленных правок на носителе
 *
 * @return признак успешности фиксации
 *
 */
bool awh::codec::abc::Editor::commit() noexcept {
	// Выполняем сброс кода отказа правки контейнера
	this->_error = error_t::NONE;
	/**
	 * Если контейнер ещё не открыт
	 */
	if(!this->_opened){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("ABC: %s", __PRETTY_FUNCTION__, {}, log::flag_t::WARNING, codec::abc::message(error_t::INTERNAL));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::INTERNAL));
		#endif
		// Объявляем отказ
		this->fail(error_t::INTERNAL);
		// Выводим признак неудачной фиксации правок
		return false;
	}
	/**
	 * Если незакреплённых правок нет, закреплять нечего
	 */
	if(!this->_dirty)
		// Выводим признак успешной фиксации правок
		return true;
	/**
	 * Если уложить накопленные записи кадром не вышло
	 */
	if(!this->pack())
		// Выводим признак неудачной фиксации правок
		return false;
	/**
	 * Заголовок опознания контейнера, каким он был до фиксации
	 *
	 * @details Фиксация вносит строки в оглавление ПО ХОДУ записи кадров: смещение кадра
	 *          известно лишь по записи его. Отказ посреди фиксации оставлял внесённое
	 *          жить, а накопленные правки при том не снимались, и повторная фиксация
	 *          вносила их ЗАНОВО - записи двоились молча. Замер 25.08.2026: шесть записей
	 *          плюс четыре дописанных давали четырнадцать, и все четырнадцать читались.
	 *
	 * @note Снимок состояния, правимого фиксацией, вместе с работой отката
	 *
	 * @note Откат ведётся ЖУРНАЛОМ, а не копией оглавления: правок за фиксацию немного, а
	 *       строк в оглавлении бывают миллионы, и копия стоила бы всякой фиксации
	 *
	 */
	const header_t header = this->_header;
	// Количество октетов мусора, каким оно было до фиксации
	const uint64_t garbage = this->_garbage;
	// Количество строк оглавления, каким оно было до фиксации
	const size_t rows = this->_index.size();
	// Журнал перенаправленных строк оглавления вместе с прежним видом их
	vector <pair <uint64_t, entry_t>> undo;
	/**
	 * @brief Работа отката состояния, правимого фиксацией
	 *
	 */
	auto rollback = [this, &header, &garbage, &rows, &undo]() noexcept -> void {
		/**
		 * Выполняем возврат перенаправленных строк оглавления в обратном порядке
		 */
		for(size_t i = undo.size(); i > 0; i--)
			// Выполняем возврат очередной строки оглавления к прежнему её виду
			(void) this->_index.replace(undo.at(i - 1).first, undo.at(i - 1).second);
		// Выполняем усечение оглавления до прежнего количества строк
		this->_index.truncate(rows);
		// Выполняем возврат заголовка опознания контейнера
		this->_header = header;
		// Выполняем возврат количества октетов мусора
		this->_garbage = garbage;
		/**
		 * Если контейнер подписывается, дерево свёрток собирается наново
		 *
		 * @note Кадры, внесённые в дерево до отказа, из него не изымаются иначе: дерево
		 *       свёрток растёт лишь вперёд, и вернуть его к прежнему виду можно только
		 *       сбором заново по кадрам тела
		 *
		 */
		if(this->_signer != nullptr){
			/**
			 * @note Пересборка закреплена `RefusedCommitRebuildsTheSigningTree`: щуп
			 *       нужности 08.09.2026 нашёл это место МОЛЧАЩИМ, ибо отказ и откат
			 *       поверялись лишь причиною да состоянием оглавления, а СЛЕДУЮЩАЯ
			 *       фиксация после отката не звучала нигде. Без пересборки она уложила
			 *       бы корень, считанный по лишним кадрам, и прошла бы УСПЕШНО - подпись
			 *       не сходилась бы на теле молча
			 *
			 * Выполняем запоминание объявленной причины отказа
			 *
			 * @warning Откат ЧИТАЕТ носитель сбором свёрток, и чтение это отказать может
			 *          тоже - а всякий отказ причину ПЕРЕЗАПИСЫВАЕТ. Без запоминания
			 *          наружу выходила причина отката, а не причина самого отказа:
			 *          зовущий, встретивший отказ шифрования, читал бы «работа чтения
			 *          октетов отвечена отказом» и чинил бы не то. На обрыве носителя обе
			 *          причины совпадают, оттого подмена и была невидима - вскрыта щупом
			 *          05.09.2026 сличением МЕСТА отказа с причиной, вышедшей наружу:
			 *          место срабатывало, а закрепляющая проверка не краснела
			 *
			 */
			const error_t standing = this->_error;
			// Выполняем очистку дерева свёрток
			this->_merkle.clear();
			/**
			 * Если собрать свёртки по кадрам тела наново не вышло, подписант снимается:
			 * подписывать по наполовину собранному дереву нельзя
			 */
			if(!this->harvest()){
				// Выполняем снятие модуля шифрования для подписи контейнера
				this->_signer = nullptr;
				// Выполняем очистку имени ключа владельца контейнера
				this->_name.clear();
				// Выполняем снятие модуля шифрования у дерева свёрток
				this->_merkle.crypto(nullptr);
				// Выполняем очистку дерева свёрток
				this->_merkle.clear();
			}
			/**
			 * Выполняем возврат объявленной причины отказа: откат состояния причины не
			 * заводит, он лишь возвращает прежнее
			 */
			this->_error = standing;
		}
	};
	// Смещение записи новых кадров правимого контейнера
	uint64_t offset = 0;
	// Буфер вычитанных октетов заголовка кадра оглавления
	vector <uint8_t> buffer;
	/**
	 * Если вычитать заголовок кадра прежнего оглавления не вышло
	 */
	if(!this->_source(this->_header.index, CHUNK_HEADER, buffer) || (buffer.size() < CHUNK_HEADER)){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("ABC: %s", __PRETTY_FUNCTION__, {}, log::flag_t::WARNING, codec::abc::message(error_t::UNREADABLE_SOURCE));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::UNREADABLE_SOURCE));
		#endif
		// Объявляем отказ
		this->fail(error_t::UNREADABLE_SOURCE);
		// Выводим признак неудачной фиксации правок
		return false;
	}
	/**
	 * Выполняем пометку прежнего оглавления мусором правкой одного октета:
	 * перезапись кадра обязала бы шифровать содержимое наново, ничего в нём не
	 * меняя, а подрядное чтение обязано его пропустить
	 */
	const uint8_t marked = static_cast <uint8_t> (buffer.at(CHUNK_FLAGS) | CHUNK_WASTE);
	/**
	 * Если записать пометку прежнего оглавления не вышло
	 *
	 * @note Пометка кладётся ПЕРВОЙ намеренно, и перенос её в конец фиксации испробован и
	 *       отвергнут замером: октет её лежит внутри тела, тело подписывается, и новая
	 *       подпись обязана покрывать этот октет уже помеченным. Обрыв фиксации оттого
	 *       ломает подпись ПРЕЖНЕГО поколения при целых записях - порядком записи это не
	 *       лечится, лечится снятием разряда мусора со свёртки кадра
	 *
	 */
	if(!this->_sink(this->_header.index + CHUNK_FLAGS, &marked, 1)){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("ABC: %s", __PRETTY_FUNCTION__, {}, log::flag_t::WARNING, codec::abc::message(error_t::UNWRITABLE_SINK));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::UNWRITABLE_SINK));
		#endif
		// Объявляем отказ
		this->fail(error_t::UNWRITABLE_SINK);
		// Выводим признак неудачной фиксации правок
		return false;
	}
	// Выполняем получение длины уложенного содержимого прежнего оглавления
	const uint64_t packed = restore(buffer.data() + 4, 4);
	/**
	 * Если длина, объявленная кадром оглавления, расходится с объявленной заголовком
	 *
	 * @note Длина из кадра недоверенна, а заголовок несёт контрольную сумму: им и
	 *       поверяется прочитанное из кадра
	 *
	 */
	if(packed != static_cast <uint64_t> (this->_header.extent)){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("ABC: %s", __PRETTY_FUNCTION__, {}, log::flag_t::WARNING, codec::abc::message(error_t::INVALID_CHUNK));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::INVALID_CHUNK));
		#endif
		// Объявляем отказ
		this->fail(error_t::INVALID_CHUNK);
		// Выводим признак неудачи
		return false;
	}
	// Кадр прежней записи подписи, вносимый в дерево свёрток
	vector <uint8_t> stale;
	/**
	 * Выполняем увеличение количества октетов, обращённых в мусор
	 *
	 * @note Отсюда и до конца фиксации ВСЯКИЙ отказ обязан звать откат: счёт мусора уже
	 *       увеличен, а кадры прежнего поколения уже внесены в дерево свёрток, - и
	 *       повторная фиксация без отката считала бы мусор дважды да вносила бы те же
	 *       кадры в дерево вторично. Замер 30.08.2026: отказ чтения на втором обращении к
	 *       носителю оставлял счёт мусора 117 при прежних 13
	 *
	 */
	this->_garbage += (CHUNK_HEADER + packed);
	/**
	 * Выполняем получение смещения записи новых кадров концом прежнего оглавления:
	 * за ним лежат подпись да хвостовой заголовок прежнего поколения, и оба пишутся
	 * наново, а прежнее оглавление остаётся мусором внутри тела
	 */
	offset = (this->_header.index + CHUNK_HEADER + packed);
	// Проверяем, задевает ли правка подпись прежней записи
	if(this->_header.is(flag_t::SIGNED) && (this->_header.signature >= offset)){
		// Буфер вычитанного заголовка кадра прежней записи подписи
		vector <uint8_t> record;
		/**
		 * Если вычитать заголовок кадра прежней записи подписи не вышло
		 */
		if(!this->_source(this->_header.signature, CHUNK_HEADER, record) || (record.size() < CHUNK_HEADER)){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("ABC: %s", __PRETTY_FUNCTION__, {}, log::flag_t::WARNING, codec::abc::message(error_t::UNREADABLE_SOURCE));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::UNREADABLE_SOURCE));
			#endif
			// Объявляем отказ
			this->fail(error_t::UNREADABLE_SOURCE);
			// Выполняем откат состояния, правимого фиксацией
			rollback();
			// Выводим признак неудачной фиксации правок
			return false;
		}
		// Выполняем получение длины содержимого кадра прежней записи подписи
		const uint64_t width = abc::gather(record.data() + 4, 4);
		/**
		 * Если вычитать кадр прежней записи подписи целиком не вышло
		 */
		if(!this->_source(this->_header.signature, static_cast <size_t> (CHUNK_HEADER + width), stale) || (stale.size() < static_cast <size_t> (CHUNK_HEADER + width))){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("ABC: %s", __PRETTY_FUNCTION__, {}, log::flag_t::WARNING, codec::abc::message(error_t::UNREADABLE_SOURCE));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::UNREADABLE_SOURCE));
			#endif
			// Объявляем отказ
			this->fail(error_t::UNREADABLE_SOURCE);
			// Выполняем откат состояния, правимого фиксацией
			rollback();
			// Выводим признак неудачной фиксации правок
			return false;
		}
		// Выполняем отодвигание записи новых кадров за кадр прежней записи подписи
		offset = (this->_header.signature + CHUNK_HEADER + width);
	}
	/**
	 * Если контейнер подпись объявлял, новые кадры ложатся ЗА кадром прежней подписи
	 *
	 * @details Прежде новые кадры ложились прямо на запись подписи прежнего поколения.
	 *          Обрыв фиксации оставлял контейнер, где все записи целы, головной заголовок
	 *          прежний, а запись подписи, на какую он указывает, затёрта наполовину:
	 *          поверка отвечала «запись подписи повреждена». Замер 26.08.2026: обрыв на
	 *          любой из записей 2..5 губил подпись при двадцати целых записях. Запись
	 *          подписи обёрнута кадром, и обход кадров подряд идёт по ней как по
	 *          мусорному, - оттого прежнее поколение переживает обрыв целиком
	 *
	 * @note Место прежней записи подписи остаётся мусором внутри тела - как и прежнее
	 *       оглавление. Уборка вернёт его, а целость прежнего поколения того стоит
	 *
	 * @note Хвостовой заголовок прежнего поколения затирать МОЖНО: он запасной, а
	 *       головной цел до последней записи фиксации, и к тому мигу хвостовой нового
	 *       поколения уже лежит на носителе
	 *
	 */
	if(this->_signer != nullptr){
		// Буфер вычитанных октетов прежнего оглавления
		vector <uint8_t> waste;
		/**
		 * Если вычитать кадр прежнего оглавления целиком не вышло
		 */
		if(!this->_source(this->_header.index, static_cast <size_t> (CHUNK_HEADER + packed), waste) ||
		  (waste.size() < static_cast <size_t> (CHUNK_HEADER + packed))){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("ABC: %s", __PRETTY_FUNCTION__, {}, log::flag_t::WARNING, codec::abc::message(error_t::UNREADABLE_SOURCE));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::UNREADABLE_SOURCE));
			#endif
			// Объявляем отказ
			this->fail(error_t::UNREADABLE_SOURCE);
			// Выполняем откат состояния, правимого фиксацией
			rollback();
			// Выводим признак неудачной фиксации правок
			return false;
		}
		/**
		 * Выполняем внесение кадра прежнего оглавления в дерево свёрток тем видом,
		 * какой он принял пометкой: свёртка обязана отвечать октетам на носителе
		 */
		if(!this->_merkle.add(waste.data(), waste.size())){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("ABC: %s", __PRETTY_FUNCTION__, {}, log::flag_t::WARNING, codec::abc::message(error_t::SIGNING_FAILED));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::SIGNING_FAILED));
			#endif
			// Объявляем отказ
			this->fail(error_t::SIGNING_FAILED);
			// Выполняем откат состояния, правимого фиксацией
			rollback();
			// Выводим признак неудачной фиксации правок
			return false;
		}
		/**
		 * Если контейнер подпись объявлял, вносим кадр прежней записи её
		 *
		 * @note Порядок внесения обязан отвечать порядку кадров на носителе: поверка
		 *       обходит их подряд, и свёртка, снятая в ином порядке, не сойдётся
		 *
		 */
		if(!stale.empty() && !this->_merkle.add(stale.data(), stale.size())){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("ABC: %s", __PRETTY_FUNCTION__, {}, log::flag_t::WARNING, codec::abc::message(error_t::SIGNING_FAILED));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::SIGNING_FAILED));
			#endif
			// Объявляем отказ
			this->fail(error_t::SIGNING_FAILED);
			// Выполняем откат состояния, правимого фиксацией
			rollback();
			// Выводим признак неудачной фиксации правок
			return false;
		}
	}
	/**
	 * Выполняем перебор всех уложенных кадров, ожидающих записи
	 */
	for(size_t i = 0; i < this->_batches.size(); i++){
		/**
		 * Если записать очередной кадр на носитель не вышло
		 */
		if(!this->_sink(offset, this->_batches.at(i).data(), this->_batches.at(i).size())){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("ABC: %s", __PRETTY_FUNCTION__, {}, log::flag_t::WARNING, codec::abc::message(error_t::UNWRITABLE_SINK));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::UNWRITABLE_SINK));
			#endif
			// Объявляем отказ
			this->fail(error_t::UNWRITABLE_SINK);
			// Выполняем откат состояния, правимого фиксацией
			rollback();
			// Выводим признак неудачной фиксации правок
			return false;
		}
		/**
		 * Если контейнер подписывается, выполняем внесение кадра в дерево свёрток
		 */
		if(this->_signer != nullptr){
			/**
			 * Если внести кадр свёрткой в дерево не вышло
			 */
			if(!this->_merkle.add(this->_batches.at(i).data(), this->_batches.at(i).size())){
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем отказ в журнал работы
					log::debug("ABC: %s", __PRETTY_FUNCTION__, {}, log::flag_t::WARNING, codec::abc::message(error_t::SIGNING_FAILED));
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем отказ в журнал работы
					log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::SIGNING_FAILED));
				#endif
				// Объявляем отказ
				this->fail(error_t::SIGNING_FAILED);
				// Выполняем откат состояния, правимого фиксацией
				rollback();
				// Выводим признак неудачной фиксации правок
				return false;
			}
		}
		/**
		 * Выполняем перебор накопленных правок оглавления
		 */
		for(edit_t & mark : this->_marks){
			/**
			 * Если правка эта не о записанном кадре
			 */
			if(mark.batch != i)
				// Переходим к следующей накопленной правке оглавления
				continue;
			// Выполняем установку смещения кадра от начала тела контейнера
			mark.entry.chunk = (offset - HEADER_LENGTH);
			/**
			 * Если правка эта вносит новую запись
			 */
			if(mark.added)
				// Выполняем внесение строки в оглавление контейнера
				this->_index.add(mark.entry);
			/**
			 * Иначе выполняем перенаправление строки оглавления на новую запись
			 */
			else {
				/**
				 * Выполняем запоминание прежнего вида перенаправляемой строки оглавления:
				 * откат при отказе фиксации возвращает её именно этой записью
				 */
				undo.emplace_back(mark.number, this->_index.entries().at(static_cast <size_t> (mark.number)));
				/**
				 * Выполняем увеличение количества октетов, обращённых в мусор:
				 * прежняя запись остаётся на носителе до уборки
				 */
				this->_garbage += static_cast <uint64_t> (this->_index.entries().at(static_cast <size_t> (mark.number)).length);
				/**
				 * Если правка строки оглавления отвечена отказом, фиксация обрывается:
				 * номер поверен при накоплении правки, и отказ здесь означал бы
				 * расхождение оглавления с накопленными правками
				 */
				if(!this->_index.replace(mark.number, mark.entry)){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем отказ в журнал работы
						log::debug("ABC: %s", __PRETTY_FUNCTION__, {}, log::flag_t::WARNING, codec::abc::message(error_t::INVALID_INDEX));
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем отказ в журнал работы
						log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::INVALID_INDEX));
					#endif
					// Объявляем отказ
					this->fail(error_t::INVALID_INDEX);
					// Выполняем откат состояния, правимого фиксацией
					rollback();
					// Выводим признак неудачной фиксации правок
					return false;
				}
			}
		}
		// Выполняем сдвиг смещения записи на длину записанного кадра
		offset += static_cast <uint64_t> (this->_batches.at(i).size());
	}
	// Буфер уложенного кадра оглавления контейнера
	vector <uint8_t> tail;
	// Буфер уложенного оглавления контейнера
	vector <uint8_t> entries;
	// Выполняем укладку оглавления контейнера в октеты
	this->_index.pack(entries);
	/**
	 * Если уложить оглавление кадром не вышло
	 *
	 * @note Причина ПЕРЕНОСИТСЯ от укладчика. Закреплено проверкою
	 *       `EditorFixture.PackFailureCarriesThePackerCause`; устье разводится с укладкой
	 *       накопленного порогом накопления (05.09.2026)
	 *
	 */
	if(!this->_packer.pack(entries.data(), entries.size(), payload_t::NUMERIC, this->_number, static_cast <uint32_t> (this->_header.generation + 1), tail)){
		// Выполняем установку кода отказа укладки кадра оглавления
		this->_error = this->_packer.error();
		// Выполняем откат состояния, правимого фиксацией
		rollback();
		// Выводим признак неудачной фиксации правок
		return false;
	}
	/**
	 * Если записать кадр оглавления на носитель не вышло
	 */
	if(!this->_sink(offset, tail.data(), tail.size())){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("ABC: %s", __PRETTY_FUNCTION__, {}, log::flag_t::WARNING, codec::abc::message(error_t::UNWRITABLE_SINK));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::UNWRITABLE_SINK));
		#endif
		// Объявляем отказ
		this->fail(error_t::UNWRITABLE_SINK);
		// Выполняем откат состояния, правимого фиксацией
		rollback();
		// Выводим признак неудачной фиксации правок
		return false;
	}
	// Буфер уложенной записи подписи владельца контейнера
	vector <uint8_t> signature;
	/**
	 * Если контейнер подписывается, выполняем выработку подписи владельца
	 */
	if(this->_signer != nullptr){
		// Собираемая подпись владельца контейнера
		sign_t sign;
		// Выполняем получение вида подписи по ключу владельца
		sign.kind = this->_signer->signature(this->_name);
		// Выполняем подбор вида хэш-суммы под вид подписи
		sign.hash = digest(sign.kind, this->_hash);
		/**
		 * Если свести дерево свёрток к корню не вышло.
		 *
		 * Кадр оглавления придаётся сведению, но в дереве не оседает: при следующей
		 * фиксации он ляжет наново, и осевшую свёртку пришлось бы править задним числом
		 */
		if(!this->_merkle.root(sign.root, tail.data(), tail.size())){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("ABC: %s", __PRETTY_FUNCTION__, {}, log::flag_t::WARNING, codec::abc::message(error_t::SIGNING_FAILED));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::SIGNING_FAILED));
			#endif
			// Объявляем отказ
			this->fail(error_t::SIGNING_FAILED);
			// Выполняем откат состояния, правимого фиксацией
			rollback();
			// Выводим признак неудачной фиксации правок
			return false;
		}
		/**
		 * Если выработать подпись корня дерева не вышло
		 */
		if(!this->_signer->sign(this->_name, sign.root.data(), sign.root.size(), sign.hash, sign.signature) ||
		   sign.signature.empty() || (sign.signature.size() > 0xFFFF) || (sign.root.size() > 0xFFFF)){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("ABC: %s", __PRETTY_FUNCTION__, {}, log::flag_t::WARNING, codec::abc::message(error_t::SIGNING_FAILED));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::SIGNING_FAILED));
			#endif
			// Объявляем отказ
			this->fail(error_t::SIGNING_FAILED);
			// Выполняем откат состояния, правимого фиксацией
			rollback();
			// Выводим признак неудачной фиксации правок
			return false;
		}
		/**
		 * Если уложить запись подписи владельца контейнера не вышло
		 *
		 * @note Отказ укладки здесь ОБЯЗАН быть поверен: запись, не уложенная, остаётся
		 *       пустой, а обёртка кадром принимает пустое содержимое безропотно, - и на
		 *       носитель лёг бы безупречный кадр при заголовке, объявляющем контейнер
		 *       подписанным
		 *
		 */
		if(!abc::pack(sign, signature)){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("ABC: %s", __PRETTY_FUNCTION__, {}, log::flag_t::WARNING, codec::abc::message(error_t::SIGNING_FAILED));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::SIGNING_FAILED));
			#endif
			// Объявляем отказ
			this->fail(error_t::SIGNING_FAILED);
			// Выполняем откат состояния, правимого фиксацией
			rollback();
			// Выводим признак неудачной фиксации правок
			return false;
		}
		/**
		 * Выполняем обёртку записи подписи кадром: следующая фиксация обойдёт её как
		 * мусорный кадр, не затирая, и прежнее поколение переживёт обрыв целиком
		 *
		 * Если обернуть запись подписи кадром не вышло
		 */
		if(!abc::envelope(signature, this->_number, static_cast <uint32_t> (this->_header.generation + 1))){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("ABC: %s", __PRETTY_FUNCTION__, {}, log::flag_t::WARNING, codec::abc::message(error_t::SIGNING_FAILED));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::SIGNING_FAILED));
			#endif
			// Объявляем отказ
			this->fail(error_t::SIGNING_FAILED);
			// Выполняем откат состояния, правимого фиксацией
			rollback();
			// Выводим признак неудачной фиксации правок
			return false;
		}
		/**
		 * Если записать подпись владельца на носитель не вышло
		 */
		if(!this->_sink(offset + static_cast <uint64_t> (tail.size()), signature.data(), signature.size())){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("ABC: %s", __PRETTY_FUNCTION__, {}, log::flag_t::WARNING, codec::abc::message(error_t::UNWRITABLE_SINK));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::UNWRITABLE_SINK));
			#endif
			// Объявляем отказ
			this->fail(error_t::UNWRITABLE_SINK);
			// Выполняем откат состояния, правимого фиксацией
			rollback();
			// Выводим признак неудачной фиксации правок
			return false;
		}
		// Буфер усечённого отпечатка открытого ключа владельца
		vector <uint8_t> print;
		// Выполняем установку смещения подписи от начала контейнера
		this->_header.signature = (offset + static_cast <uint64_t> (tail.size()));
		// Выполняем объявление подписанности контейнера
		this->_header.set(flag_t::SIGNED, true);
		/**
		 * Если отпечаток открытого ключа владельца выработан
		 */
		if(abc::fingerprint(* this->_signer, this->_name, print))
			// Выполняем установку отпечатка открытого ключа владельца
			::memcpy(this->_header.fingerprint, print.data(), (print.size() < FINGERPRINT_LENGTH ? print.size() : FINGERPRINT_LENGTH));
	/**
	 * Если подписанта нет, а контейнер подпись объявлял, выполняем снятие объявления
	 *
	 * @details Тело и оглавление переписаны, и прежняя запись подписи на них не сходится
	 *          и сойтись не должна. Оставленное объявление обратило бы контейнер в
	 *          подписанный ИСПОРЧЕННОЙ подписью - состояние худшее обоих внятных
	 *
	 */
	} else if(this->_header.is(flag_t::SIGNED)) {
		// Выполняем снятие признака подписанного контейнера
		this->_header.set(flag_t::SIGNED, false);
		// Выполняем снятие смещения записи подписи
		this->_header.signature = 0;
		// Выполняем очистку отпечатка открытого ключа владельца
		::memset(this->_header.fingerprint, 0, FINGERPRINT_LENGTH);
	}
	// Выполняем установку длины тела контейнера
	this->_header.length = (offset - HEADER_LENGTH);
	// Выполняем установку смещения оглавления контейнера
	this->_header.index = offset;
	/**
	 * Выполняем объявление длины содержимого кадра оглавления: заголовок несёт
	 * контрольную сумму, и длина, им объявленная, поверяет прочитанную из кадра
	 */
	this->_header.extent = static_cast <uint32_t> (tail.size() - CHUNK_HEADER);
	// Выполняем установку количества записей контейнера
	this->_header.records = static_cast <uint64_t> (this->_index.size());
	// Выполняем увеличение поколения записи контейнера
	this->_header.generation++;
	// Буфер уложенного заголовка опознания контейнера
	vector <uint8_t> head;
	// Выполняем укладку заголовка опознания контейнера
	this->_header.pack(head);
	/**
	 * Выполняем запись хвостового заголовка опознания прежде головного: обрыв
	 * посреди правки головного оставит контейнер прежнего поколения, а хвостовой
	 * заголовок нового поколения к тому времени уже цел
	 */
	if(!this->_sink(offset + static_cast <uint64_t> (tail.size() + signature.size()), head.data(), head.size())){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("ABC: %s", __PRETTY_FUNCTION__, {}, log::flag_t::WARNING, codec::abc::message(error_t::UNWRITABLE_SINK));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::UNWRITABLE_SINK));
		#endif
		// Объявляем отказ
		this->fail(error_t::UNWRITABLE_SINK);
		// Выполняем откат состояния, правимого фиксацией
		rollback();
		// Выводим признак неудачной фиксации правок
		return false;
	}
	/**
	 * Если записать головной заголовок опознания не вышло
	 */
	if(!this->_sink(0, head.data(), head.size())){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("ABC: %s", __PRETTY_FUNCTION__, {}, log::flag_t::WARNING, codec::abc::message(error_t::UNWRITABLE_SINK));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::UNWRITABLE_SINK));
		#endif
		// Объявляем отказ
		this->fail(error_t::UNWRITABLE_SINK);
		/**
		 * Выполняем возврат прежних октетов заголовка записи подписи
		 *
		 * @details Заглушка уже легла, а головной заголовок остался прежнего поколения и
		 *          указывает на запись подписи, ею затёртую. Возврат закрывает то
		 *          единственное окно, где обрыв губил подпись прежнего поколения при целых
		 *          записях. Отказ возврата разбирать нечем и незачем: носитель уже отвечает
		 *          отказом, и второй отказ ничего не прибавит
		 *
		 */
		rollback();
		// Выводим признак неудачной фиксации правок
		return false;
	}
	// Выполняем установку признака наличия хвостового заголовка
	this->_tailed = true;
	// Выполняем снятие признака наличия незакреплённых правок
	this->_dirty = false;
	// Выполняем сброс признака удержания снятого кадра
	this->_cached = false;
	// Выполняем очистку накопленных правок оглавления
	this->_marks.clear();
	// Выполняем очистку уложенных кадров, ожидавших записи
	this->_batches.clear();
	// Выполняем установку полной длины контейнера на носителе
	this->_length = (offset + static_cast <uint64_t> (tail.size() + signature.size()) + HEADER_LENGTH);
	/**
	 * Выполняем перелив счёта накопленного сноса в счёт мусора на носителе
	 *
	 * @note Перелив стоит ЗДЕСЬ, за последним отказом фиксации, а не под откатом: откат
	 *       возвращает лишь то, что фиксация УЖЕ правила, а счёт сноса до этой строки не
	 *       тронут вовсе. Отказ фиксации оставляет его целым, и правки, им сосчитанные,
	 *       лягут следующей фиксацией
	 *
	 */
	this->_garbage += this->_erasing;
	// Выполняем сброс счёта накопленного сноса записей
	this->_erasing = 0;
	// Выводим признак успешной фиксации правок
	return true;
}
/**
 * @brief Метод уборки мусора перестройкой контейнера
 *
 * @param target работа записи октетов убираемого контейнера
 * @param kind   вид содержимого записей убираемого контейнера
 * @param length полная длина убранного контейнера
 * @return       признак успешности уборки
 *
 */
bool awh::codec::abc::Editor::compact(sink_t target, const payload_t kind, uint64_t & length) noexcept {
	// Выполняем сброс кода отказа правки контейнера
	this->_error = error_t::NONE;
	// Выполняем сброс полной длины убранного контейнера
	length = 0;
	/**
	 * Если контейнер ещё не открыт либо работа записи нам не передана
	 *
	 * @note Закреплено проверкою `EditorFixture.CompactingRefusesWithoutItsGear`: уборке
	 *       потребны открытый контейнер, откуда брать, и работа записи, куда класть, -
	 *       нет одного, работать не с чем (05.09.2026)
	 *
	 */
	if(!this->_opened || (target == nullptr)){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("ABC: %s", __PRETTY_FUNCTION__, {static_cast <uint16_t> (kind), length}, log::flag_t::WARNING, codec::abc::message(error_t::INTERNAL));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::INTERNAL));
		#endif
		// Объявляем отказ
		this->fail(error_t::INTERNAL);
		// Выводим признак неудачной уборки контейнера
		return false;
	}
	/**
	 * Если закрепить накопленные правки не вышло, убирать нельзя: уборка по
	 * оглавлению, разошедшемуся с памятью, потеряла бы накопленное
	 */
	if(!this->commit())
		// Выводим признак неудачной уборки контейнера
		return false;
	// Оглавление убранного контейнера
	index_t index;
	// Дерево свёрток по кадрам убранного контейнера
	merkle_t merkle;
	// Буфер уложенного кадра убранного контейнера
	vector <uint8_t> chunk;
	// Накопленные записи убранного контейнера
	vector <uint8_t> pending;
	/**
	 * Номера строк накопленных записей в оглавлении убранного контейнера.
	 *
	 * Строка заводится сразу же, а смещением кадра дополняется по укладке его:
	 * заводить её лишь при укладке значило бы ставить строки снесённых записей
	 * впереди живых и тем перемешать номера
	 */
	vector <uint64_t> marks;
	// Порядковый номер следующего кадра убранного контейнера
	uint64_t number = 0;
	/**
	 * Смещение записи убранного контейнера
	 *
	 * @note Отката у уборки нет, и это не упущение, а свойство её устройства: уборка
	 *       живого состояния правки НЕ ТРОГАЕТ ВОВСЕ - пишет она в поданный сток, а из
	 *       своих полей правит один лишь код отказа. Откатывать здесь попросту нечего,
	 *       тогда как фиксация выше состояние правит и откат оттого держит журналом
	 *
	 * @note Записано это 03.09.2026 по разбору всех дорог кодека на один порок: правка
	 *       состояния, отказом не откаченная. Разбор нашёл ровно одно вхождение - у
	 *       `Document::parse`, где отказ на середине оставлял обломок дерева, - и
	 *       уборка была вторым подозреваемым по числу отказов. Довод этот стоит здесь
	 *       затем, чтобы разбирающий после нас не искал отката, какому не быть
	 *
	 * @warning Довод держится на том, что уборка пишет ЛИШЬ в сток. Заведи кто-нибудь
	 *          здесь правку своих полей - и откат станет обязателен, а отсутствие его
	 *          обратится в тот самый порок
	 *
	 */
	uint64_t offset = HEADER_LENGTH;
	// Выполняем установку модуля шифрования дереву свёрток уборки
	merkle.crypto(this->_signer);
	/**
	 * @brief Работа укладки накопленных записей кадром убранного контейнера
	 *
	 * @details Работа эта зовётся ДВУМЯ дорогами: набором кадра до объявленного размера и
	 *          переполнением поля смещения. Заведена она посредником оттого, что дороги
	 *          эти делают одно и то же, а расхождение их означало бы кадр, записанный без
	 *          внесения в дерево свёрток либо без правки строк оглавления.
	 *
	 * @return признак успешной укладки накопленных записей кадром
	 *
	 */
	auto deliver = [&]() noexcept -> bool {
		// Выполняем очистку буфера уложенного кадра
		chunk.clear();
		/**
		 * Если уложить накопленные записи кадром не вышло
		 *
		 * @note Причина ПЕРЕНОСИТСЯ от укладчика. Закреплено проверкою
		 *       `EditorFixture.PackFailureCarriesThePackerCause` (05.09.2026)
		 *
		 */
		if(!this->_packer.pack(pending.data(), pending.size(), kind, number, 0, chunk)){
			// Выполняем установку кода отказа укладки кадра
			this->_error = this->_packer.error();
			// Выводим признак неудачной укладки накопленных записей
			return false;
		}
		/**
		 * Если записать уложенный кадр на носитель не вышло
		 */
		if(!target(offset, chunk.data(), chunk.size())){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("ABC: %s", __PRETTY_FUNCTION__, {}, log::flag_t::WARNING, codec::abc::message(error_t::UNWRITABLE_SINK));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::UNWRITABLE_SINK));
			#endif
			// Объявляем отказ
			this->fail(error_t::UNWRITABLE_SINK);
			// Выводим признак неудачной укладки накопленных записей
			return false;
		}
		/**
		 * Если контейнер подписан, выполняем внесение кадра в дерево свёрток уборки
		 */
		if((this->_signer != nullptr) && !merkle.add(chunk.data(), chunk.size())){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("ABC: %s", __PRETTY_FUNCTION__, {}, log::flag_t::WARNING, codec::abc::message(error_t::SIGNING_FAILED));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::SIGNING_FAILED));
			#endif
			// Объявляем отказ
			this->fail(error_t::SIGNING_FAILED);
			// Выводим признак неудачной укладки накопленных записей
			return false;
		}
		/**
		 * Выполняем перебор номеров строк накопленных записей
		 */
		for(const uint64_t mark : marks){
			// Выполняем получение строки оглавления накопленной записи
			entry_t entry = index.entries().at(static_cast <size_t> (mark));
			// Выполняем установку смещения кадра от начала тела контейнера
			entry.chunk = (offset - HEADER_LENGTH);
			/**
			 * Если правка строки оглавления отвечена отказом, уборка обрывается:
			 * номер взят из самого оглавления, и отказ означал бы порчу его
			 *
			 * @note Отсюда и молчание сплошного щупа 16.09.2026: условие недостижимо по
			 *       устройству - правка отвечает отказом одному лишь номеру за пределом
			 *       оглавления, а номер взят из него же. Заслон держится сторожем СВОЕГО
			 *       учёта, как и близнец его у выборки накопленной записи
			 *
			 */
			if(!index.replace(mark, entry)){
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем отказ в журнал работы
					log::debug("ABC: %s", __PRETTY_FUNCTION__, {}, log::flag_t::WARNING, codec::abc::message(error_t::INVALID_INDEX));
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем отказ в журнал работы
					log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::INVALID_INDEX));
				#endif
				// Объявляем отказ
				this->fail(error_t::INVALID_INDEX);
				// Выводим признак неудачной укладки накопленных записей
				return false;
			}
		}
		// Выполняем увеличение порядкового номера следующего кадра
		number++;
		// Выполняем очистку строк оглавления накопленных записей
		marks.clear();
		// Выполняем очистку накопленных записей
		pending.clear();
		// Выполняем сдвиг смещения записи на длину записанного кадра
		offset += static_cast <uint64_t> (chunk.size());
		// Выводим признак успешной укладки накопленных записей
		return true;
	};
	/**
	 * Выполняем перебор всех строк оглавления правимого контейнера
	 */
	for(size_t i = 0; i <= this->_index.size(); i++){
		/**
		 * Если строки перебраны не все, выполняем перенесение очередной живой записи
		 */
		if(i < this->_index.size()){
			// Выполняем получение очередной строки оглавления
			const entry_t & entry = this->_index.entries().at(i);
			/**
			 * Если запись снесена, выполняем перенесение строки её пустою: изъятие
			 * строки сдвинуло бы номера соседей, а номера эти живут и вне контейнера
			 */
			if(entry.is(mark_t::ERASED)){
				// Заводимая строка снесённой записи
				entry_t erased;
				// Выполняем объявление сноса записи
				erased.set(mark_t::ERASED, true);
				// Выполняем внесение строки в оглавление убранного контейнера
				index.add(erased);
				// Переходим к следующей строке оглавления
				continue;
			}
			// Буфер перенесённой записи контейнера
			vector <uint8_t> item;
			/**
			 * Если выбрать очередную живую запись не вышло
			 */
			if(!this->record(static_cast <uint64_t> (i), item))
				// Выводим признак неудачной уборки контейнера
				return false;
			/**
			 * Если накопленное вместе с перенесённой записью шире поля смещения,
			 * выполняем укладку накопленного кадром
			 *
			 * @details Смещение записи в содержимом кадра хранится в uint32, и приведение
			 *          к нему усекло бы его молча: строка оглавления указывала бы не туда, а
			 *          поверить это чтением нельзя - усечённое смещение читается как исправное.
			 *          Накопление правок ту же поверку ведёт (`Editor::account`), уборка же её не
			 *          вела вовсе, и расхождение это было НЕЯВНЫМ: размер кадра берётся настройкой,
			 *          и запас поля держался лишь умолчанием её.
			 *
			 * @note Поверка стоит ДО заведения строки: строка несёт смещение, и укладка
			 *       кадром после неё оставила бы её со смещением от кадра уже уложенного
			 *
			 */
			if(!pending.empty() && (item.size() > (static_cast <size_t> (numeric_limits <uint32_t>::max()) - pending.size())) && !deliver())
				// Выводим признак неудачной уборки контейнера
				return false;
			// Заводимая строка перенесённой записи
			entry_t moved;
			// Выполняем установку смещения записи в содержимом кадра
			moved.offset = static_cast <uint32_t> (pending.size());
			// Выполняем установку длины перенесённой записи
			moved.length = static_cast <uint32_t> (item.size());
			// Выполняем внесение номера строки перенесённой записи
			marks.push_back(static_cast <uint64_t> (index.size()));
			// Выполняем внесение строки в оглавление убранного контейнера
			index.add(moved);
			// Выполняем накопление перенесённой записи
			pending.insert(pending.end(), item.begin(), item.end());
		}
		/**
		 * Если накопленного на кадр не набралось, а строки перебраны не все
		 */
		if((pending.size() < this->_settings.block) && (i < this->_index.size()))
			// Переходим к следующей строке оглавления
			continue;
		/**
		 * Если накопленных записей нет, укладывать нечего
		 */
		if(pending.empty())
			// Переходим к следующей строке оглавления
			continue;
		/**
		 * Если уложить накопленные записи кадром не вышло
		 */
		if(!deliver())
			// Выводим признак неудачной уборки контейнера
			return false;
	}
	// Буфер уложенного кадра оглавления
	vector <uint8_t> tail;
	// Буфер уложенного оглавления убранного контейнера
	vector <uint8_t> entries;
	// Выполняем укладку оглавления убранного контейнера в октеты
	index.pack(entries);
	/**
	 * Если уложить оглавление кадром не вышло
	 *
	 * @note Причина ПЕРЕНОСИТСЯ от укладчика. Устье достижимо ЛИШЬ при пустом итоге уборки:
	 *       уборка перекладывает всякую уцелевшую запись, и укладка их идёт прежде укладки
	 *       оглавления. Оттого закрепляющая проверка
	 *       `EditorFixture.PackFailureCarriesThePackerCause` сносит все записи до единой
	 *       (05.09.2026)
	 *
	 */
	if(!this->_packer.pack(entries.data(), entries.size(), payload_t::NUMERIC, number, 0, tail)){
		// Выполняем установку кода отказа укладки кадра оглавления
		this->_error = this->_packer.error();
		// Выводим признак неудачной уборки контейнера
		return false;
	}
	/**
	 * Если записать кадр оглавления на носитель не вышло
	 */
	if(!target(offset, tail.data(), tail.size())){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("ABC: %s", __PRETTY_FUNCTION__, {static_cast <uint16_t> (kind), length}, log::flag_t::WARNING, codec::abc::message(error_t::UNWRITABLE_SINK));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::UNWRITABLE_SINK));
		#endif
		// Объявляем отказ
		this->fail(error_t::UNWRITABLE_SINK);
		// Выводим признак неудачной уборки контейнера
		return false;
	}
	// Буфер уложенной записи подписи убранного контейнера
	vector <uint8_t> signature;
	// Заголовок опознания убранного контейнера
	header_t header = this->_header;
	/**
	 * Если убранный контейнер надлежит подписать
	 */
	if(this->_signer != nullptr){
		// Заводимая запись подписи убранного контейнера
		sign_t sign;
		// Выполняем установку вида подписи владельца контейнера
		sign.kind = this->_signer->signature(this->_name);
		// Выполняем установку вида хэш-суммы подписи
		sign.hash = digest(sign.kind, this->_hash);
		/**
		 * Если снять свёртку по кадрам убранного контейнера не вышло
		 */
		if(!merkle.root(sign.root, tail.data(), tail.size())){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("ABC: %s", __PRETTY_FUNCTION__, {static_cast <uint16_t> (kind), length}, log::flag_t::WARNING, codec::abc::message(error_t::SIGNING_FAILED));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::SIGNING_FAILED));
			#endif
			// Объявляем отказ
			this->fail(error_t::SIGNING_FAILED);
			// Выводим признак неудачной уборки контейнера
			return false;
		}
		/**
		 * Если подписать свёртку по кадрам убранного контейнера не вышло
		 */
		if(!this->_signer->sign(this->_name, sign.root.data(), sign.root.size(), sign.hash, sign.signature) ||
		   sign.signature.empty() || (sign.signature.size() > 0xFFFF) || (sign.root.size() > 0xFFFF)){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("ABC: %s", __PRETTY_FUNCTION__, {static_cast <uint16_t> (kind), length}, log::flag_t::WARNING, codec::abc::message(error_t::SIGNING_FAILED));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::SIGNING_FAILED));
			#endif
			// Объявляем отказ
			this->fail(error_t::SIGNING_FAILED);
			// Выводим признак неудачной уборки контейнера
			return false;
		}
		/**
		 * Если уложить запись подписи владельца контейнера не вышло
		 *
		 * @note Отказ укладки здесь ОБЯЗАН быть поверен: запись, не уложенная, остаётся
		 *       пустой, а обёртка кадром принимает пустое содержимое безропотно, - и на
		 *       носитель лёг бы безупречный кадр при заголовке, объявляющем контейнер
		 *       подписанным
		 *
		 */
		if(!abc::pack(sign, signature)){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("ABC: %s", __PRETTY_FUNCTION__, {static_cast <uint16_t> (kind), length}, log::flag_t::WARNING, codec::abc::message(error_t::SIGNING_FAILED));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::SIGNING_FAILED));
			#endif
			// Объявляем отказ
			this->fail(error_t::SIGNING_FAILED);
			// Выводим признак неудачной уборки контейнера
			return false;
		}
		/**
		 * Если обернуть запись подписи кадром убранного контейнера не вышло
		 */
		if(!abc::envelope(signature, number, 0)){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("ABC: %s", __PRETTY_FUNCTION__, {static_cast <uint16_t> (kind), length}, log::flag_t::WARNING, codec::abc::message(error_t::SIGNING_FAILED));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::SIGNING_FAILED));
			#endif
			// Объявляем отказ
			this->fail(error_t::SIGNING_FAILED);
			// Выводим признак неудачной уборки контейнера
			return false;
		}
		/**
		 * Если записать запись подписи на носитель не вышло
		 */
		if(!target(offset + static_cast <uint64_t> (tail.size()), signature.data(), signature.size())){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем отказ в журнал работы
				log::debug("ABC: %s", __PRETTY_FUNCTION__, {static_cast <uint16_t> (kind), length}, log::flag_t::WARNING, codec::abc::message(error_t::UNWRITABLE_SINK));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем отказ в журнал работы
				log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::UNWRITABLE_SINK));
			#endif
			// Объявляем отказ
			this->fail(error_t::UNWRITABLE_SINK);
			// Выводим признак неудачной уборки контейнера
			return false;
		}
		// Буфер усечённого отпечатка открытого ключа владельца
		vector <uint8_t> print;
		// Выполняем установку смещения записи подписи убранного контейнера
		header.signature = (offset + static_cast <uint64_t> (tail.size()));
		// Выполняем объявление убранного контейнера подписанным
		header.set(flag_t::SIGNED, true);
		/**
		 * Если отпечаток открытого ключа владельца выработан
		 *
		 * @note **Место это и близнец его у фиксации ЗАТЕНЯЮТ ДРУГ ДРУГА, и порознь ни
		 *       одно проверкою не закрепить.** Уборка первым делом зовёт `commit()` безусловно,
		 *       а та отпечаток кладёт сама, - оттого к сему месту в заголовке уже лежит верное
		 *       значение, и обесточение любого ОДНОГО из двух не меняет ничего. Установлено
		 *       щупом 08.09.2026: порознь молчат оба, обесточенные же РАЗОМ красят
		 *       `EditorFixture.CompactionStoresTheFingerprintOfTheCurrentSigner`
		 *
		 * @warning Отсюда следует, что укладка эта ИЗБЫТОЧНА при нынешнем устройстве, - но
		 *          снимать её нельзя: избыточность держится на том, что уборка зовёт фиксацию
		 *          БЕЗУСЛОВНО. Пропади это условие правкой, отпечаток пропал бы молча, а проверка
		 *          осталась бы зелёной, ибо закрепляет она договор («заголовок несёт отпечаток
		 *          нынешнего подписанта»), а не место его исполнения
		 *
		 * @note Проверка ведёт уборку ключом ИНЫМ, нежели подписан прежний контейнер: при
		 *       одном ключе новая выработка от унаследованного значения неотличима, и утверждение
		 *       отпечатка не закрепляет ничего - щуп отверг такое написание
		 *
		 */
		if(abc::fingerprint(* this->_signer, this->_name, print))
			// Выполняем установку отпечатка открытого ключа владельца
			::memcpy(header.fingerprint, print.data(), (print.size() < FINGERPRINT_LENGTH ? print.size() : FINGERPRINT_LENGTH));
	/**
	 * Если подписанта нет, а прежний контейнер подпись объявлял, выполняем снятие
	 * объявления: тело уборкою переписано, и прежняя подпись на него не сходится
	 */
	} else if(header.is(flag_t::SIGNED)) {
		// Выполняем снятие признака подписанного контейнера
		header.set(flag_t::SIGNED, false);
		// Выполняем снятие смещения записи подписи
		header.signature = 0;
		// Выполняем очистку отпечатка открытого ключа владельца
		::memset(header.fingerprint, 0, FINGERPRINT_LENGTH);
	}
	// Выполняем установку длины тела убранного контейнера
	header.length = (offset - HEADER_LENGTH);
	// Выполняем установку смещения оглавления убранного контейнера
	header.index = offset;
	// Выполняем объявление длины содержимого кадра оглавления убранного контейнера
	header.extent = static_cast <uint32_t> (tail.size() - CHUNK_HEADER);
	// Выполняем установку количества записей убранного контейнера
	header.records = static_cast <uint64_t> (index.size());
	// Выполняем увеличение поколения записи контейнера
	header.generation++;
	// Буфер уложенного заголовка опознания
	vector <uint8_t> head;
	// Выполняем укладку заголовка опознания убранного контейнера
	header.pack(head);
	/**
	 * Если записать хвостовой заголовок опознания не вышло
	 */
	if(!target(offset + static_cast <uint64_t> (tail.size() + signature.size()), head.data(), head.size())){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("ABC: %s", __PRETTY_FUNCTION__, {static_cast <uint16_t> (kind), length}, log::flag_t::WARNING, codec::abc::message(error_t::UNWRITABLE_SINK));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::UNWRITABLE_SINK));
		#endif
		// Объявляем отказ
		this->fail(error_t::UNWRITABLE_SINK);
		// Выводим признак неудачной уборки контейнера
		return false;
	}
	/**
	 * Если записать головной заголовок опознания не вышло
	 */
	if(!target(0, head.data(), head.size())){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("ABC: %s", __PRETTY_FUNCTION__, {static_cast <uint16_t> (kind), length}, log::flag_t::WARNING, codec::abc::message(error_t::UNWRITABLE_SINK));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("ABC: %s", log::flag_t::WARNING, codec::abc::message(error_t::UNWRITABLE_SINK));
		#endif
		// Объявляем отказ
		this->fail(error_t::UNWRITABLE_SINK);
		// Выводим признак неудачной уборки контейнера
		return false;
	}
	// Выполняем установку полной длины убранного контейнера
	length = (offset + static_cast <uint64_t> (tail.size() + signature.size()) + HEADER_LENGTH);
	// Выводим признак успешной уборки контейнера
	return true;
}
/**
 * @brief Метод сброса состояния правки контейнера
 *
 */
void awh::codec::abc::Editor::reset() noexcept {
	// Выполняем сброс полной длины контейнера на носителе
	this->_length = 0;
	// Выполняем сброс количества октетов, обращённых в мусор
	this->_garbage = 0;
	// Выполняем сброс счёта накопленного сноса записей
	this->_erasing = 0;
	// Выполняем сброс порядкового номера следующего кадра
	this->_number = 0;
	// Выполняем сброс смещения удерживаемого кадра
	this->_origin = 0;
	// Выполняем сброс признака открытого контейнера
	this->_opened = false;
	// Выполняем сброс признака наличия хвостового заголовка
	this->_tailed = false;
	// Выполняем сброс признака наличия незакреплённых правок
	this->_dirty = false;
	// Выполняем сброс признака удержания снятого кадра
	this->_cached = false;
	// Выполняем сброс кода отказа правки контейнера
	this->_error = error_t::NONE;
	// Выполняем сброс вида содержимого накопленных записей
	this->_kind = payload_t::MIXED;
	// Выполняем очистку имени ключа владельца контейнера
	this->_name.clear();
	// Выполняем сброс накопленных правок оглавления
	this->_marks.clear();
	// Выполняем сброс содержимого удерживаемого кадра
	this->_chunk.clear();
	// Выполняем сброс оглавления контейнера
	this->_index.clear();
	// Выполняем сброс дерева свёрток по кадрам контейнера
	this->_merkle.clear();
	// Выполняем сброс накопленных записей
	this->_pending.clear();
	// Выполняем сброс уложенных кадров, ожидающих записи
	this->_batches.clear();
	// Выполняем сброс работы записи октетов контейнера
	this->_sink = nullptr;
	// Выполняем сброс работы чтения октетов контейнера
	this->_source = nullptr;
	/**
	 * Выполняем снятие подписанта правимого контейнера
	 *
	 * @note Подписант снимается наравне с прочим: дерево свёрток собирается лишь из
	 *       sign(), и уцелевший подписант положил бы на СЛЕДУЮЩИЙ контейнер подпись,
	 *       какой тот удовлетворить не может - свёртки покрывали бы одни дописанные кадры
	 *
	 */
	this->_signer = nullptr;
	// Выполняем возврат вида хэш-суммы подписи к умолчанию
	this->_hash = crypto_t::hash_t::SHA256;
	// Выполняем сброс заголовка опознания контейнера
	this->_header = header_t();
}
/**
 * @brief Метод извлечения количества записей контейнера
 *
 * @return количество записей контейнера, снесённые в счёт входят
 *
 */
uint64_t awh::codec::abc::Editor::records() const noexcept {
	// Количество внесённых, но ещё не закреплённых записей
	uint64_t added = 0;
	/**
	 * Выполняем перебор накопленных правок оглавления
	 */
	for(const edit_t & mark : this->_marks){
		// Если правка эта вносит новую запись
		if(mark.added)
			// Выполняем увеличение количества внесённых записей
			added++;
	}
	// Выводим количество записей контейнера
	return (static_cast <uint64_t> (this->_index.size()) + added);
}
/**
 * @brief Метод извлечения количества октетов, обращённых в мусор
 *
 * @return количество октетов мусора на носителе
 *
 */
uint64_t awh::codec::abc::Editor::garbage() const noexcept {
	// Выводим количество октетов мусора на носителе
	return this->_garbage;
}
/**
 * @brief Метод извлечения размера накопленных правок
 *
 * @return размер накопленных записей в октетах
 *
 */
size_t awh::codec::abc::Editor::pending() const noexcept {
	// Собираемый размер накопленных правок
	size_t result = this->_pending.size();
	/**
	 * Выполняем перебор всех уложенных кадров, ожидающих записи
	 */
	for(const vector <uint8_t> & batch : this->_batches)
		// Выполняем накопление размера уложенного кадра
		result += batch.size();
	// Выводим размер накопленных правок
	return result;
}
/**
 * @brief Метод извлечения полной длины контейнера на носителе
 *
 * @return полная длина контейнера в октетах
 *
 */
uint64_t awh::codec::abc::Editor::length() const noexcept {
	// Выводим полную длину контейнера на носителе
	return this->_length;
}
/**
 * @brief Метод извлечения заголовка опознания правимого контейнера
 *
 * @return заголовок опознания контейнера
 *
 */
const awh::codec::abc::header_t & awh::codec::abc::Editor::header() const noexcept {
	// Выводим заголовок опознания правимого контейнера
	return this->_header;
}
/**
 * @brief Метод извлечения оглавления правимого контейнера
 *
 * @return оглавление контейнера
 *
 */
const awh::codec::abc::index_t & awh::codec::abc::Editor::index() const noexcept {
	// Выводим оглавление правимого контейнера
	return this->_index;
}
/**
 * @brief Метод извлечения кода отказа правки контейнера
 *
 * @return код отказа
 *
 */
awh::codec::abc::error_t awh::codec::abc::Editor::error() const noexcept {
	// Выводим код отказа правки контейнера
	return this->_error;
}
/**
 * @brief Метод извлечения модуля укладки и снятия кадра
 *
 * @return модуль укладки и снятия кадра
 *
 */
awh::codec::abc::packer_t & awh::codec::abc::Editor::packer() noexcept {
	// Выводим модуль укладки и снятия кадра
	return this->_packer;
}
/**
 * @brief Метод извлечения настроек правки контейнера
 *
 * @return настройки правки контейнера
 *
 */
const awh::codec::abc::Editor::settings_t & awh::codec::abc::Editor::settings() const noexcept {
	// Выводим настройки правки контейнера
	return this->_settings;
}
/**
 * @brief Метод установки настроек правки контейнера
 *
 * @param settings устанавливаемые настройки правки контейнера
 *
 */
void awh::codec::abc::Editor::settings(const settings_t & settings) noexcept {
	// Выполняем установку настроек правки контейнера
	this->_settings = settings;
	/**
	 * Если порог накопления записей не установлен, ставим его наименьшим
	 */
	if(this->_settings.block == 0)
		// Выполняем установку наименьшего порога накопления записей
		this->_settings.block = 1;
	/**
	 * Если порог самочинной фиксации не установлен, ставим его наименьшим
	 */
	if(this->_settings.limit == 0)
		// Выполняем установку наименьшего порога самочинной фиксации
		this->_settings.limit = 1;
	/**
	 * Налаживаем отбой срока по способу фиксации
	 */
	switch(static_cast <uint8_t> (settings.mode)){
		// Если фиксация ведётся своим потоком
		case static_cast <uint8_t> (mode_t::THREAD): {
			// Выполняем установку работы, зовомой по наступлении срока
			this->_schedule.callback([this]() noexcept -> void {
				/**
				 * Выполняем фиксацию накопленных правок на носителе.
				 *
				 * Исход её отбою срока сообщать некуда, и отбрасывается он намеренно:
				 * код отказа остаётся у правщика, а накопленное отказом не сброшено и
				 * ляжет следующей фиксацией
				 */
				(void) this->commit();
			});
			/**
			 * Выполняем запуск отбоя срока своим потоком.
			 *
			 * Нулевой срок отбоя не запускает вовсе: срок в ноль означал бы фиксацию
			 * без остановки, и отказ запуска здесь равен ручному способу
			 */
			(void) this->_schedule.start(schedule_t::mode_t::THREAD, settings.delay);
		} break;
		// Если срок поверяется при обращении
		case static_cast <uint8_t> (mode_t::DEADLINE):
			// Выполняем запуск отбоя срока поверкой при обращении, см. выше о нулевом сроке
			(void) this->_schedule.start(schedule_t::mode_t::DEADLINE, settings.delay);
		break;
		// Иначе выполняем остановку отбоя срока
		default: this->_schedule.stop();
	}
}
/**
 * @brief Конструктор класса правки контейнера на месте
 *
 */
awh::codec::abc::Editor::Editor() noexcept :
 _dirty(false), _opened(false), _tailed(false),
 _cached(false), _number(0), _length(0), _origin(0),
 _garbage(0), _erasing(0), _sink(nullptr), _index(),
 _error(error_t::NONE), _kind(payload_t::MIXED),
 _merkle(), _packer(), _source(nullptr),
 _hash(crypto_t::hash_t::SHA256), _signer(nullptr) {}
/**
 * @brief Деструктор класса правки контейнера на месте
 *
 */
awh::codec::abc::Editor::~Editor() noexcept {
	/**
	 * Выполняем остановку отбоя срока прежде разрушения состояния: поток отбоя
	 * ходит в фиксацию, и разрушать состояние под ним значило бы отдать ему
	 * разрушенное
	 */
	this->_schedule.stop();
}
/**
 * @brief Конструктор структуры Накопленная правка оглавления
 *
 */
awh::codec::abc::Editor::Edit::Edit() noexcept : added(true), batch(0), number(0) {}

/**
 * @file compressor.cpp
 * @date 2026-01-21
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
 * @brief Реализация блочной (one-shot) компрессии —
 *        сжатие и распаковка данных целиком за один вызов с управлением контекстами GZip, Zlib, Deflate, Brotli, LZ4,
 *        Zstd, LZma, BZip2, Lzip и других поддерживаемых алгоритмов
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Заголовочные файлы для работы с LZ4
 */
#include <lz4.h>
#include <lz4hc.h>

/**
 * Заголовочный файл для работы с GZip
 */
#include <zlib.h>

/**
 * Заголовочный файл для работы с Zstandard
 */
#include <zstd.h>

/**
 * Заголовочный файл для работы с BZip2
 */
#include <bzlib.h>

/**
 * Заголовочный файл для работы с LZma
 */
#include <lzma.h>

/**
 * Заголовочный файл для работы с Snappy
 */
#include <snappy.h>

/**
 * Заголовочный файл для работы с Density
 */
#include <density_api.h>

/**
 * Заголовочные файлы для работы с Brotli
 */
#include <brotli/decode.h>
#include <brotli/encode.h>

/**
 * Заголовочные файлы для работы с Lizard
 */
#include "lizard_compress.h"
#include "lizard_decompress.h"

/**
 * Стандартные заголовочные файлы
 */
#include <cstdio>
#include <cstring>
#include <csignal>
#include <sys/stat.h>
#include <sys/types.h>

/**
 * Подключаем заголовочный файл проекта
 */
#include "../../include/compressor/block.hpp"
#include "../../include/sys/log.hpp"

/**
 * Используем стандартное пространство имён
 */
using namespace std;

/**
 * @brief Полное определение непрозрачного контекста потока Deflate
 *
 * @details Обёртка над потоком zlib, скрывающая прямую зависимость от zlib в публичном заголовке
 *
 */
struct awh::compressor::deflate_stream_t {
	// Поток zlib
	z_stream stream;
};

/**
 * Если размер буфера чанка не определён
 */
#if !defined(AWH_COMPRESSOR_CHUNK_BUFFER_SIZE)
	/**
	 * Устанавливаем размер буфера чанка для компрессии/декомпрессии
	 */
	#define AWH_COMPRESSOR_CHUNK_BUFFER_SIZE 0x4000
#endif

/**
 * @brief пространство имён драйвера
 *
 */
namespace driver {
	/**
	 * Подписываемся на пространства имён AWH
	 */
	using namespace awh;

	/**
	 * @brief Шаблон RAII-обёртки для гарантированного освобождения ресурса
	 *
	 * @tparam F тип функции освобождения ресурса
	 *
	 */
	template <typename F>
	/**
	 * @brief Класс RAII-обёртки для гарантированного освобождения ресурса
	 *
	 * @details Вызывает переданную функцию очистки при выходе из области видимости
	 *          (в том числе при возникновении исключения), если не был вызван dismiss().
	 *
	 */
	class Scope_Exit {
		private:
			// Функция освобождения ресурса
			F _fn;
			// Флаг активности обёртки
			bool _active;
		public:
			/**
			 * @brief Метод отмены вызова функции освобождения ресурса
			 *
			 */
			void dismiss() noexcept {
				// Деактивируем вызов функции очистки
				this->_active = false;
			}
		public:
			/**
			 * @brief Конструктор класса "Scope_Exit"
			 *
			 * @param fn функция освобождения ресурса
			 *
			 */
			explicit Scope_Exit(F fn) noexcept : _fn(::move(fn)), _active(true) {}
			/**
			 * @brief Запрещаем копирование обёртки
			 *
			 */
			Scope_Exit(const Scope_Exit &) = delete;
			/**
			 * @brief Запрещаем присваивание обёртки
			 *
			 */
			Scope_Exit & operator = (const Scope_Exit &) = delete;
			/**
			 * @brief Деструктор класса "Scope_Exit"
			 *
			 */
			~Scope_Exit() noexcept {
				// Если обёртка активна, выполняем освобождение ресурса
				if(this->_active)
					// Выполняем вызов функции очистки
					this->_fn();
			}
	};

	/**
	 * @brief Шаблон класса компрессора данных
	 *
	 * @tparam F тип функции освобождения ресурса
	 *
	 */
	template <typename F>
	/**
	 * Создаём тип данных работы с локом
	 */
	using scope_exit_t = Scope_Exit <F>;

	/**
	 * @brief Шаблон функции создания RAII-обёртки освобождения ресурса
	 *
	 * @tparam F тип функции освобождения ресурса
	 *
	 */
	template <typename F>
	/**
	 * @brief Функция создания RAII-обёртки освобождения ресурса
	 *
	 * @param fn функция освобождения ресурса
	 * @return   созданная RAII-обёртка
	 *
	 */
	static scope_exit_t <F> makeScopeExit(F fn) noexcept {
		// Возвращаем созданную RAII-обёртку
		return scope_exit_t <F> (std::move(fn));
	}
	/**
	 * @brief Класс хранителя контекстов Zstandard
	 *
	 * @details Заведение контекста стоит дороже самого сжатия кадра: образец из 256
	 *          кадров по 64 КБ идёт 46 МБ/с у OpenBSD при заведении контекста на всякий
	 *          кадр и 2356 МБ/с при его переиспользовании, у FreeBSD - 1029 против 3298.
	 *          Плату эту берёт возврат памяти контекста ядру, а не само сжатие
	 *
	 * @note Контекст держится в памяти ПОТОКА, а не в самом объекте компрессии: объект
	 *       делится между потоками по договору модуля, а контекст движка изменяем и
	 *       общим быть не может. Освобождается он вместе с потоком
	 *
	 */
	class Zstd {
		private:
			// Контекст потока декомпрессии
			ZSTD_DStream * _decompress;
		private:
			// Контекст разового сжатия
			ZSTD_CCtx * _oneshot;
		public:
			/**
			 * @brief Метод извлечения контекста разового сжатия
			 *
			 * @details Блочный режим сжимает известный наперёд буфер целиком, и разовый
			 *          вызов обходится дешевле потокового цикла: у OpenBSD 2933 МБ/с
			 *          против 2356, у FreeBSD 4183 против 3298
			 *
			 * @return контекст разового сжатия либо nullptr, если завести его не удалось
			 *
			 */
			ZSTD_CCtx * oneshot() noexcept {
				// Если контекст разового сжатия ещё не заведён
				if(this->_oneshot == nullptr)
					// Выполняем заведение контекста разового сжатия
					this->_oneshot = ::ZSTD_createCCtx();
				// Выводим контекст разового сжатия
				return this->_oneshot;
			}
			/**
			 * @brief Метод извлечения контекста потока декомпрессии
			 *
			 * @return контекст потока декомпрессии либо nullptr, если завести его не удалось
			 *
			 */
			ZSTD_DStream * decompress() noexcept {
				// Если контекст потока декомпрессии ещё не заведён
				if(this->_decompress == nullptr)
					// Выполняем заведение контекста потока декомпрессии
					this->_decompress = ::ZSTD_createDStream();
				// Выводим контекст потока декомпрессии
				return this->_decompress;
			}
		public:
			/**
			 * @brief Метод снятия разросшегося контекста потока декомпрессии
			 *
			 * @param limit предел размера удерживаемого контекста в октетах
			 *
			 */
			void trimOneshot(const size_t limit) noexcept {
				// Если контекст разового сжатия заведён и предел им превышен
				if((this->_oneshot != nullptr) && (::ZSTD_sizeof_CCtx(this->_oneshot) > limit))
					// Выполняем снятие контекста разового сжатия
					this->resetOneshot();
			}
			/**
			 * @brief Метод снятия разросшегося контекста потока декомпрессии
			 *
			 * @param limit предел размера удерживаемого контекста в октетах
			 *
			 */
			void trimDecompress(const size_t limit) noexcept {
				// Если контекст потока декомпрессии заведён и предел им превышен
				if((this->_decompress != nullptr) && (::ZSTD_sizeof_DStream(this->_decompress) > limit))
					// Выполняем снятие контекста потока декомпрессии
					this->resetDecompress();
			}
		public:
			/**
			 * @brief Метод снятия контекста потока декомпрессии
			 *
			 */
			void resetOneshot() noexcept {
				// Если контекст разового сжатия заведён
				if(this->_oneshot != nullptr){
					// Выполняем освобождение контекста разового сжатия
					::ZSTD_freeCCtx(this->_oneshot);
					// Выполняем сброс контекста разового сжатия
					this->_oneshot = nullptr;
				}
			}
			/**
			 * @brief Метод снятия контекста потока декомпрессии
			 *
			 */
			void resetDecompress() noexcept {
				// Если контекст потока декомпрессии заведён
				if(this->_decompress != nullptr){
					// Выполняем освобождение контекста потока декомпрессии
					::ZSTD_freeDStream(this->_decompress);
					// Выполняем сброс контекста потока декомпрессии
					this->_decompress = nullptr;
				}
			}
		public:
			/**
			 * @brief Конструктор класса "Zstd"
			 *
			 */
			Zstd() noexcept : _decompress(nullptr), _oneshot(nullptr) {}
			/**
			 * @brief Деструктор класса "Zstd"
			 *
			 */
			~Zstd() noexcept {
				// Выполняем снятие контекста потока декомпрессии
				this->resetDecompress();
				// Выполняем снятие контекста разового сжатия
				this->resetOneshot();
			}
	};
	/**
	 * @brief Предел размера удерживаемого между кадрами контекста Zstandard
	 *
	 * @details Контекст уровня по умолчанию укладывается в единицы мегабайт, контекст
	 *          наивысшего уровня занимает сотни. Удерживается лишь первый
	 *
	 */
	static constexpr size_t ZSTD_CONTEXT_LIMIT = (8 * 1024 * 1024);
	/**
	 * @brief Функция извлечения контекстов Zstandard потока исполнения
	 *
	 * @return контексты Zstandard потока исполнения
	 *
	 */
	static Zstd & zstdContexts() noexcept {
		// Контексты Zstandard потока исполнения
		static thread_local Zstd result;
		// Выводим контексты Zstandard потока исполнения
		return result;
	}
	/**
	 * @brief Шаблон функции проверки распакованных данных на превышение допустимого предела
	 *
	 * @tparam T тип контейнера результата
	 *
	 */
	template <typename T>
	/**
	 * @brief Функция проверки распакованных данных на превышение допустимого предела
	 *
	 * @details Ограждает от недоверенного кадра, разворачивающегося в гигабайты: без
	 *          предела память отводилась бы по указанию отправляющей стороны. Договор
	 *          общий с потоковым режимом, где ту же работу делает coder_t::overflowed
	 *
	 * @param result контейнер с распакованными данными
	 * @param tag    название движка для записи в лог
	 * @param limit  допустимый предел распакованных данных
	 * @return       результат проверки
	 *
	 */
	static bool overflowed(const T & result, const char * tag, const size_t limit) noexcept {
		// Если объём распакованных данных допустимого предела не превышает
		if(static_cast <uint64_t> (result.size()) <= static_cast <uint64_t> (limit))
			// Выводим отрицательный результат
			return false;
		// Записываем ошибку в лог
		awh::log::print("%s: %s", awh::log::flag_t::WARNING, tag, "Decompressed data exceeds the allowed limit");
		// Выводим положительный результат
		return true;
	}
	/**
	 * @brief Функция проверки объёма распакованных данных на превышение допустимого предела
	 *
	 * @details Заведена для движков, отводящих буфер наперёд: у них длина контейнера
	 *          есть отведённое место, а не собранные данные, и сверять предел следует
	 *          с объёмом, движком выданным
	 *
	 * @param produced объём распакованных данных
	 * @param tag      название движка для записи в лог
	 * @param limit    допустимый предел распакованных данных
	 * @return         результат проверки
	 *
	 */
	static bool overflowed(const uint64_t produced, const char * tag, const size_t limit) noexcept {
		// Если объём распакованных данных допустимого предела не превышает
		if(produced <= static_cast <uint64_t> (limit))
			// Выводим отрицательный результат
			return false;
		// Записываем ошибку в лог
		awh::log::print("%s: %s", awh::log::flag_t::WARNING, tag, "Decompressed data exceeds the allowed limit");
		// Выводим положительный результат
		return true;
	}
	/**
	 * @brief Шаблон функции работы с компрессором LZma
	 *
	 * @tparam T сигнатура функции
	 *
	 */
	template <typename T>
	/**
	 * @brief Функция работы с компрессором LZma
	 *
	 * @param buffer буфер данных для компрессии
	 * @param size   размер данных для компрессии
	 * @param level  пресет компрессии (0 - 9)
	 * @param event  событие выполнения операции
	 * @param result строка куда следует положить результат
	 * @param limit  допустимый предел распакованных данных
	 *
	 */
	static void lzma(const void * buffer, const size_t size, const int32_t level, const compressor::event_t event, T & result, const size_t limit = static_cast <size_t> (AWH_COMPRESSOR_MAX_OUTPUT)) noexcept {
		// Если буфер данных передан
		if((buffer != nullptr) && (size > 0)){
			/**
			 * Выполняем отлов ошибок
			 */
			try {
				// Выполняем очистку блока с результатом
				result.clear();
				/**
				 * Определяем событие выполнения операции
				 */
				switch(static_cast <uint8_t> (event)){
					// Если необходимо выполнить компрессию данных
					case static_cast <uint8_t> (compressor::event_t::ENCODE): {
						// Инициализируем опции компрессора LZma
						lzma_options_lzma options{};
						// Выполняем нормализацию переданного пресета компрессии
						const uint32_t preset = (((level >= 0) && (level <= 9)) ? static_cast <uint32_t> (level) : static_cast <uint32_t> (LZMA_PRESET_DEFAULT));
						// Если применить пресет компрессии не удалось
						if(::lzma_lzma_preset(&options, preset)){
							/**
							 * Если включён режим отладки
							 */
							#if defined(DEBUG_MODE)
								// Записываем ошибку в лог
								awh::log::debug("LZMA: %s", __PRETTY_FUNCTION__, {buffer, size, level, static_cast <uint16_t> (event)}, awh::log::flag_t::WARNING, "Error during data compression");
							/**
							 * Если режим отладки не включён
							 */
							#else
								// Записываем ошибку в лог в лог
								awh::log::print("LZMA: %s", awh::log::flag_t::WARNING, "Error during data compression");
							#endif
							// Выходим из функции
							return;
						}
						// Инициализируем фильтры компрессора LZma
						const lzma_filter filters[] = {
							{LZMA_FILTER_LZMA2, &options},
							{LZMA_VLI_UNKNOWN, nullptr}
						};
						// Актуальный размер сжатых данных
						size_t actual = 0;
						// Вычисляем максимально возможный размер сжатых данных (с учётом заголовка/подвала контейнера)
						const size_t bound = ::lzma_stream_buffer_bound(size);
						// Выделяем буфер памяти нужного нам размера
						result.resize(bound, 0);
						// Выполняем компрессию буфера данных
						lzma_ret rv = ::lzma_stream_buffer_encode(const_cast <lzma_filter *> (filters), LZMA_CHECK_CRC32, nullptr, reinterpret_cast <const uint8_t *> (buffer), size, reinterpret_cast <uint8_t *> (&result[0]), &actual, bound);
						// Если мы получили ошибку
						if(rv != LZMA_OK){
							// Выполняем очистку результата
							result.clear();
							/**
							 * Если включён режим отладки
							 */
							#if defined(DEBUG_MODE)
								// Записываем ошибку в лог
								awh::log::debug("LZMA: %s", __PRETTY_FUNCTION__, {buffer, size, level, static_cast <uint16_t> (event)}, awh::log::flag_t::WARNING, "Error during data compression");
							/**
							 * Если режим отладки не включён
							 */
							#else
								// Записываем ошибку в лог в лог
								awh::log::print("LZMA: %s", awh::log::flag_t::WARNING, "Error during data compression");
							#endif
							// Выходим из функции
							return;
						}
						// Корректируем размер результирующего буфера
						result.resize(actual);
					} break;
					// Если необходимо выполнить декомпрессию данных
					case static_cast <uint8_t> (compressor::event_t::DECODE): {
						// Начало входного буфера
						const uint8_t * input = reinterpret_cast <const uint8_t *> (buffer);
						// Лимит доступной памяти
						uint64_t memlimit = AWH_COMPRESSOR_LZMA_MEMLIMIT;
						// Позиция записи в буфере и актуальный размер данных результата
						size_t outpos = 0, actual = 0;
						// Размер распакованных данных в разрядности движка
						uint64_t expected = 0;
						/**
						 * Файл .xz по спецификации формата (раздел 2) есть ряд потоков, идущих
						 * подряд, с заполнением из нулей кратным четырём октетам между ними и
						 * после них; утилита xz разбирает его весь. Разбор одного лишь первого
						 * потока молча терял бы остальные, поэтому размер складывается по всем
						 * потокам. Потоки обходятся с конца: подвал каждого указывает на его
						 * индекс, индекс - на полный размер потока, и так до начала буфера.
						 * Размеры приходят от отправляющей стороны и до разбора ничем не
						 * подтверждены, поэтому служат лишь для сверки с пределом и отвода
						 * памяти; сверку данных с индексами делает сам движок
						 */
						{
							// Конец ещё не пройденной части буфера
							size_t end = size;
							// Количество найденных потоков
							size_t streams = 0;
							/**
							 * Обходим потоки от конца буфера к началу
							 */
							while(end > 0){
								// Пропускаем заполнение из нулей, кратное четырём октетам
								while((end >= 4) && (::memcmp(input + (end - 4), "\x00\x00\x00\x00", 4) == 0))
									// Смещаем конец на заполнение
									end -= 4;
								// Если до начала буфера осталось одно заполнение
								if(end == 0)
									// Выходим из цикла
									break;
								/**
								 * Подвал потока занимает 12 октетов, и на входе короче него
								 * вычитание ушло бы за ноль беззнаковой разрядностью, уводя указатель за буфер
								 */
								if(end < 12)
									// Переходим к выводу ошибки
									goto Error;
								// Список флагов потока LZma
								lzma_stream_flags flags;
								// Пытаемся декодировать подвал потока
								if(::lzma_stream_footer_decode(&flags, input + (end - 12)) != LZMA_OK)
									// Переходим к выводу ошибки
									goto Error;
								/**
								 * Сличаем смещения, а не указатели: вычитание испорченного размера
								 * увело бы указатель за начало буфера ещё до сравнения, а такая
								 * арифметика неопределена сама по себе, независимо от того, чем кончится сличение
								 */
								if(flags.backward_size > (end - 12))
									// Переходим к выводу ошибки
									goto Error;
								// Индекс потока LZma
								lzma_index * index = nullptr;
								// Позиция начала индекса в буфере
								size_t inpos = ((end - 12) - static_cast <size_t> (flags.backward_size));
								// Сбрасываем лимит доступной памяти
								memlimit = AWH_COMPRESSOR_LZMA_MEMLIMIT;
								// Если индекс потока декодировать не удалось
								if(::lzma_index_buffer_decode(&index, &memlimit, nullptr, input, &inpos, end - 12) != LZMA_OK)
									// Переходим к выводу ошибки
									goto Error;
								// Полный размер потока вместе с заголовком и подвалом
								const lzma_vli length = ::lzma_index_stream_size(index);
								/**
								 * Размер снимается в разрядность движка, а не в разрядность памяти:
								 * приведение к размеру памяти обрезало бы старшую половину, и
								 * подделанный подвал прошёл бы стража с обрезком
								 */
								const lzma_vli unpacked = ::lzma_index_uncompressed_size(index);
								// Выполняем закрытие индекса компрессора LZma
								::lzma_index_end(index, nullptr);
								// Если поток длиннее оставшейся части буфера либо размер не извлечён
								if((length == LZMA_VLI_UNKNOWN) || (unpacked == LZMA_VLI_UNKNOWN) || (length > static_cast <lzma_vli> (end)))
									// Переходим к выводу ошибки
									goto Error;
								// Если сумма размеров превысит допустимый предел
								if(unpacked > (static_cast <uint64_t> (limit) - ::min <uint64_t> (expected, static_cast <uint64_t> (limit)))){
									// Записываем ошибку в лог
									awh::log::print("%s: %s", awh::log::flag_t::WARNING, "LZMA", "Decompressed data exceeds the allowed limit");
									// Переходим к выводу ошибки
									goto Error;
								}
								// Учитываем размер потока
								expected += unpacked;
								// Смещаем конец на начало потока
								end -= static_cast <size_t> (length);
								// Увеличиваем количество найденных потоков
								streams++;
							}
							/**
							 * Отвергаем вход без потоков и нулевой размер: и то, и другое
							 * означает подделанный подвал. Нулевой распакованный размер
							 * законным контейнером не бывает — пустой вход модуль до движка не доводит
							 */
							if((streams == 0) || (expected == 0) || (expected > static_cast <uint64_t> (SIZE_MAX)))
								// Переходим к выводу ошибки
								goto Error;
						}
						// Снимаем размер в разрядность памяти сборки
						actual = static_cast <size_t> (expected);
						/**
						 * Размер из индекса приходит от отправляющей стороны и до разбора ничем
						 * не подтверждён: заполни буфер по нему нулями сразу - и полсотни октетов
						 * с подделанным индексом заняли бы гигабайт памяти, прежде чем движок
						 * наткнулся бы на порчу. Поэтому объявленный размер только резервируется,
						 * а страницы касаются по мере того, как движок их выписывает: на исправном
						 * кадре это та же единственная выдача памяти, на подделанном - считанные
						 * мегабайты
						 */
						{
							// Шаг наращивания записываемой части буфера
							constexpr size_t STEP = (AWH_COMPRESSOR_CHUNK_BUFFER_SIZE * 64);
							/**
							 * Резерв режется соразмерно входу: страниц он не касается, но на
							 * системах, где резерв засчитывается в обязательства памяти либо
							 * адресное пространство ограничено, единичный запрос в гигабайт по
							 * указанию шестидесяти октетов сам по себе стал бы отказом. Кадр,
							 * сжатый сильнее 64:1, дорастёт шагами - буфер растёт вслед за
							 * движком. Цена тому - пик памяти: ступени удвоения распределитель
							 * держит, и законный кадр предельного сжатия (768 МиБ нулей) даёт
							 * пик 1,76 ГиБ против 0,81 при полном резерве. Обычные данные .xz
							 * сжимаются в разы, а не в десятки раз, и под множитель укладываются
							 */
							result.reserve(static_cast <size_t> (::min <uint64_t> (static_cast <uint64_t> (actual), ::max <uint64_t> (static_cast <uint64_t> (size) * 64, static_cast <uint64_t> (STEP)))));
							// Поток декодера LZma
							lzma_stream strm = LZMA_STREAM_INIT;
							/**
							 * Декодер заводится разбором ряда потоков: без признака LZMA_CONCATENATED
							 * он встал бы на конце первого и прочие молча отбросил
							 */
							// Если декодер создать не удалось
							if(::lzma_stream_decoder(&strm, AWH_COMPRESSOR_LZMA_MEMLIMIT, LZMA_CONCATENATED) != LZMA_OK)
								// Переходим к выводу ошибки
								goto Error;
							// Гарантируем освобождение декодера при любом выходе из области видимости
							auto guard = driver::makeScopeExit([&strm]() noexcept {
								// Выполняем освобождение декодера
								::lzma_end(&strm);
							});
							// Указываем буфер входящих данных
							strm.next_in = reinterpret_cast <const uint8_t *> (buffer);
							// Указываем размер входящих данных
							strm.avail_in = size;
							// Результат работы декодера
							lzma_ret ret = LZMA_OK;
							/**
							 * Выполняем разбор, пока движок не дойдёт до конца потока
							 */
							do {
								// Если записываемая часть буфера исчерпана
								if(outpos == result.size()){
									/**
									 * Поток выписал уже всё, что объявлено индексами, а конца не
									 * достиг: кадр расходится с собственными индексами. Однократный
									 * разбор отказал бы здесь же, упершись в размер буфера
									 */
									if(result.size() >= actual)
										// Переходим к выводу ошибки
										goto Error;
									// Новый размер записываемой части буфера, не выходящий за объявленное
									const size_t enlarged = ::min <size_t> (result.size() + STEP, actual);
									/**
									 * Ёмкость наращивается удвоением самостоятельно, а не отдаётся контейнеру:
									 * тот удваивает её, не зная объявленного размера, и на последнем шаге
									 * отводил бы с запасом сверх него - выход же одного потока объявленного
									 * не превысит
									 */
									if(enlarged > result.capacity())
										// Удваиваем ёмкость, не выходя за объявленный размер
										result.reserve(::min <size_t> (::max <size_t> (result.capacity() * 2, enlarged), actual));
									// Наращиваем записываемую часть буфера
									result.resize(enlarged, 0);
								}
								// Указываем буфер для записи
								strm.next_out = reinterpret_cast <uint8_t *> (&result[0] + outpos);
								// Указываем размер буфера для записи
								strm.avail_out = (result.size() - outpos);
								// Выполняем разбор очередной части кадра
								ret = ::lzma_code(&strm, LZMA_FINISH);
								// Учитываем выписанное движком
								outpos = (result.size() - strm.avail_out);
							/**
							 * Пока движок продвигается: вход отдан целиком и с признаком конца,
							 * поэтому отсутствие продвижения движок сам объявляет LZMA_BUF_ERROR
							 */
							} while(ret == LZMA_OK);
							// Если поток разобран до конца
							if(ret == LZMA_STREAM_END){
								/**
								 * Буфер режется по выписанному движком, а не по размеру из подвала:
								 * величины эти у исправного кадра совпадают, но берётся первая -
								 * подвал приходит от отправляющей стороны, а выписанное движок знает
								 * сам, и расхождение дало бы наружу хвост неписаных октетов
								 */
								// Корректируем размер результирующего буфера по выписанному движком
								result.resize(outpos);
								// Выходим из функции
								return;
							}
						}
						// Устанавливаем метку вывода ошибки
						Error:
						// Выполняем очистку результата
						result.clear();
						/**
						 * Если включён режим отладки
						 */
						#if defined(DEBUG_MODE)
							// Записываем ошибку в лог
							awh::log::debug("LZMA: %s", __PRETTY_FUNCTION__, {buffer, size, level, static_cast <uint16_t> (event)}, awh::log::flag_t::WARNING, "Error during data decompression");
						/**
						 * Если режим отладки не включён
						 */
						#else
							// Записываем ошибку в лог в лог
							awh::log::print("LZMA: %s", awh::log::flag_t::WARNING, "Error during data decompression");
						#endif
						// Выходим из функции
						return;
					}
				}
			/**
			 * Если возникает ошибка
			 */
			} catch(const exception & error) {
				// Выполняем очистку блока с результатом
				result.clear();
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					awh::log::debug("LZMA: %s", __PRETTY_FUNCTION__, {buffer, size, level, static_cast <uint16_t> (event)}, awh::log::flag_t::CRITICAL, error.what());
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог в лог
					awh::log::print("LZMA: %s", awh::log::flag_t::CRITICAL, error.what());
				#endif
			}
		}
	}
	/**
	 * @brief Функция получения собранного движком BZip2 объёма данных
	 *
	 * @details Счётчик собранного разложен движком на две половины по 32 бита,
	 *          и чтение одной лишь младшей обрезало бы объём свыше четырёх гигабайт
	 *
	 * @param stream объект потока BZip2
	 * @return       собранный объём данных
	 *
	 */
	static uint64_t produced(const bz_stream & stream) noexcept {
		// Выводим собранный объём, склеенный из обеих половин счётчика
		return ((static_cast <uint64_t> (stream.total_out_hi32) << 32) | static_cast <uint64_t> (stream.total_out_lo32));
	}
	/**
	 * @brief Шаблон функции работы с компрессором BZip2
	 *
	 * @tparam T сигнатура функции
	 *
	 */
	template <typename T>
	/**
	 * @brief Функция работы с компрессором BZip2
	 *
	 * @param buffer буфер данных для компрессии
	 * @param size   размер данных для компрессии
	 * @param level  размер рабочего блока в единицах по 100 килобайт (1 - 9)
	 * @param event  событие выполнения операции
	 * @param result строка куда следует положить результат
	 * @param limit  допустимый предел распакованных данных
	 *
	 */
	static void bzip2(const void * buffer, const size_t size, const int32_t level, const compressor::event_t event, T & result, const size_t limit = static_cast <size_t> (AWH_COMPRESSOR_MAX_OUTPUT)) noexcept {
		// Если буфер данных передан
		if((buffer != nullptr) && (size > 0)){
			/**
			 * Выполняем отлов ошибок
			 */
			try {
				// Выполняем очистку блока с результатом
				result.clear();
				// Выполняем создание объекта потока
				bz_stream stream{};
				// Выполняем зануление параметров потока
				stream.bzfree  = nullptr;
				stream.opaque  = nullptr;
				stream.bzalloc = nullptr;
				/**
				 * Определяем событие выполнения операции
				 */
				switch(static_cast <uint8_t> (event)){
					// Если необходимо выполнить компрессию данных
					case static_cast <uint8_t> (compressor::event_t::ENCODE): {
						// Выполняем нормализацию размера рабочего блока
						const int32_t block = (((level >= 1) && (level <= 9)) ? level : 9);
						// Выполняем инициализацию потока
						if(::BZ2_bzCompressInit(&stream, block, 0, 0) != BZ_OK){
							/**
							 * Если включён режим отладки
							 */
							#if defined(DEBUG_MODE)
								// Записываем ошибку в лог
								awh::log::debug("Bzip2: %s", __PRETTY_FUNCTION__, {buffer, size, level, static_cast <uint16_t> (event)}, awh::log::flag_t::WARNING, "Error during data compression");
							/**
							 * Если режим отладки не включён
							 */
							#else
								// Записываем ошибку в лог в лог
								awh::log::print("Bzip2: %s", awh::log::flag_t::WARNING, "Error during data compression");
							#endif
							// Выходим из функции
							return;
						}
						// Гарантируем освобождение потока при любом выходе из области видимости
						auto guard = driver::makeScopeExit([&stream]() noexcept {
							// Выполняем завершение работы с потоком
							::BZ2_bzCompressEnd(&stream);
						});
						/**
						 * Начальный размер выходного буфера: bzip2 может увеличить данные!
						 * Согласно документации: worst case = input + 1% + 600 bytes
						 */
						uint64_t capacity = (static_cast <uint64_t> (size) + (static_cast <uint64_t> (size) / 100) + 600);
						// Минимальный размер буфера должен быть не менее 1024 байт
						if(capacity < 1024)
							// Устанавливаем минимальный размер буфера
							capacity = 1024;
						/**
						 * Разрядность указателя ниже разрядности расчёта: на 32-разрядной сборке
						 * оценка худшего случая за размер памяти выйти может, и приведение её
						 * обрезало бы величину, а не отвергло. Отвергаем прямо
						 */
						// Если оценка выходит за разрядность памяти сборки
						if(capacity > static_cast <uint64_t> (SIZE_MAX)){
							// Записываем ошибку в лог
							awh::log::print("Bzip2: %s", awh::log::flag_t::WARNING, "Invalid compression size");
							// Выходим из функции
							return;
						}
						// Выделяем память на результирующий буфер
						result.resize(static_cast <size_t> (capacity), 0);
						// Заполняем входные данные буфера
						stream.next_in = const_cast <char *> (reinterpret_cast <const char *> (buffer));
						// Указываем размер входного буфера
						stream.avail_in = static_cast <uint32_t> (size);
						// Устанавливаем буфер для получения результата
						stream.next_out = reinterpret_cast <char *> (&result[0]);
						// Устанавливаем максимальный размер буфера, не выходя за разрядность движка
						stream.avail_out = static_cast <uint32_t> (::min <uint64_t> (static_cast <uint64_t> (result.size()), static_cast <uint64_t> (UINT32_MAX)));
						// Результат выполнения компрессии
						int32_t ret = BZ_OK;
						// Переменная подсчёта сжатых данных
						size_t produced = 0;
						/**
						 * Выполняем компрессию до завершения данных
						 */
						do {
							// Запоминаем остаток непринятого входа до захода
							const uint32_t remaining = stream.avail_in;
							// Запоминаем собранный движком объём до захода
							const uint64_t collected = driver::produced(stream);
							// Выполняем компрессию ещё одной порции данных
							ret = ::BZ2_bzCompress(&stream, BZ_FINISH);
							/**
							 * Заход, ничего не взявший и ничего не выдавший при незаполненном
							 * выходе, не возьмёт и не выдаст их и впредь: доводы захода те же
							 * самые. Заполненный выход застоем не является - там движку и правда
							 * недостаёт места, и работа его добавляет
							 */
							if((ret == BZ_FINISH_OK) && (stream.avail_out > 0) && (stream.avail_in == remaining) && (driver::produced(stream) == collected)){
								// Выполняем очистку буфера данных
								result.clear();
								// Записываем ошибку в лог
								awh::log::print("Bzip2: %s", awh::log::flag_t::WARNING, "Error during data compression");
								// Выходим из функции
								return;
							}
							// Если нужно больше места для данных
							if(ret == BZ_FINISH_OK){
								// Нужно больше места — расширяем буфер
								produced = static_cast <size_t> (driver::produced(stream));
								/**
								 * Удвоение считается с запасом по разрядности и режется по размеру
								 * памяти сборки: обрезанная величина дала бы буфер меньше собранного,
								 * а разность длины и собранного ушла бы в переполнение - движок
								 * получил бы окно записи за концом буфера
								 */
								// Вычисляем новую длину буфера, не выходя за разрядность памяти
								const uint64_t enlarged = ::min <uint64_t> (static_cast <uint64_t> (result.size()) * 2, static_cast <uint64_t> (SIZE_MAX));
								// Если места под запись не прибавилось, работу продолжать нельзя
								if(enlarged <= static_cast <uint64_t> (produced)){
									// Выполняем очистку результата
									result.clear();
									// Записываем ошибку в лог
									awh::log::print("Bzip2: %s", awh::log::flag_t::WARNING, "Error during data compression");
									// Выходим из функции
									return;
								}
								// Увеличиваем буфер в два раза
								result.resize(static_cast <size_t> (enlarged));
								// Устанавливаем максимальный размер буфера, не выходя за разрядность движка
								stream.avail_out = static_cast <uint32_t> (::min <uint64_t> (static_cast <uint64_t> (result.size() - produced), static_cast <uint64_t> (UINT32_MAX)));
								// Устанавливаем буфер для получения результата
								stream.next_out = reinterpret_cast <char *> (&result[0] + produced);
							// Если произошла ошибка компрессии
							} else if(ret != BZ_STREAM_END) {
								// Выполняем очистку буфера данных
								result.clear();
								/**
								 * Если включён режим отладки
								 */
								#if defined(DEBUG_MODE)
									// Записываем ошибку в лог
									awh::log::debug("Bzip2: %s", __PRETTY_FUNCTION__, {buffer, size, level, static_cast <uint16_t> (event)}, awh::log::flag_t::WARNING, "Error during data compression");
								/**
								 * Если режим отладки не включён
								 */
								#else
									// Записываем ошибку в лог в лог
									awh::log::print("Bzip2: %s", awh::log::flag_t::WARNING, "Error during data compression");
								#endif
								// Выходим из функции
								return;
							}
						/**
						 * Если данные ещё не сжаты
						 */
						} while(ret == BZ_FINISH_OK);
						// Обрезаем до реального размера
						result.resize(static_cast <size_t> (driver::produced(stream)));
					} break;
					// Если необходимо выполнить декомпрессию данных
					case static_cast <uint8_t> (compressor::event_t::DECODE): {
						// Выполняем инициализацию потока
						if(::BZ2_bzDecompressInit(&stream, 0, 0) != BZ_OK){
							/**
							 * Если включён режим отладки
							 */
							#if defined(DEBUG_MODE)
								// Записываем ошибку в лог
								awh::log::debug("Bzip2: %s", __PRETTY_FUNCTION__, {buffer, size, level, static_cast <uint16_t> (event)}, awh::log::flag_t::WARNING, "Error during data decompression");
							/**
							 * Если режим отладки не включён
							 */
							#else
								// Записываем ошибку в лог в лог
								awh::log::print("Bzip2: %s", awh::log::flag_t::WARNING, "Error during data decompression");
							#endif
							// Выходим из функции
							return;
						}
						// Гарантируем освобождение потока при любом выходе из области видимости
						auto guard = driver::makeScopeExit([&stream]() noexcept {
							// Выполняем завершение работы с потоком
							::BZ2_bzDecompressEnd(&stream);
						});
						// Заполняем входные данные буфера
						stream.next_in = const_cast <char *> (reinterpret_cast <const char *> (buffer));
						// Указываем размер входного буфера
						stream.avail_in = static_cast <uint32_t> (size);
						/**
						 * Начальный размер буфера — эвристика, и предел ей не указ: буфер
						 * есть отведённое место, а не собранные данные, и отвергать по нему
						 * значило бы отвергать законный кадр, до предела не доходящий.
						 * Само отведение всё же ограничивается сверху пределом, чтобы
						 * догадка не забрала памяти больше, чем работе позволено выдать
						 */
						// Начальный размер буфера — эвристика
						const size_t capacity = static_cast <size_t> (::min <uint64_t> (::max <uint64_t> (1024, static_cast <uint64_t> (size) * 2), static_cast <uint64_t> (limit)));
						// Выделяем память на результирующий буфер
						result.resize(capacity, 0);
						// Результат выполнения компрессии
						int32_t ret = BZ_OK;
						/**
						 * Объём, собранный прежними потоками ряда: счётчик движка у каждого
						 * заведённого заново потока начинается с нуля
						 */
						uint64_t base = 0;
						/**
						 * Выполняем компрессию всех данных
						 */
						do {
							// Получаем собранный движком объём данных
							const size_t collected = static_cast <size_t> (base + driver::produced(stream));
							// Запоминаем остаток неразобранного входа до захода
							const uint32_t remaining = stream.avail_in;
							// Убедимся, что есть место для записи
							if(collected >= result.size()){
								/**
								 * Предел сверяется с объёмом, движком выданным, а не с длиной
								 * буфера: буфер растёт удвоением и предел перешагивает, его не
								 * достигнув, - сверка по нему отвергала бы законный кадр, до
								 * предела не дошедший
								 */
								// Если распакованные данные превысили допустимый предел
								if(driver::overflowed(static_cast <uint64_t> (collected), "Bzip2", limit)){
									// Выполняем очистку результата
									result.clear();
									// Выходим из функции
									return;
								}
								/**
								 * Удвоение предел перешагивает, не достигнув его: прежде чем счесть
								 * данные повреждёнными, отводим буфер ровно по пределу и пробуем ещё раз
								 */
								// Увеличиваем буфер в два раза, не выходя за допустимый предел
								result.resize(static_cast <size_t> (::min <uint64_t> (static_cast <uint64_t> (result.size()) * 2, static_cast <uint64_t> (limit))));
								// Если места под запись не прибавилось, предел исчерпан
								if(collected >= result.size()){
									// Записываем ошибку в лог
									awh::log::print("%s: %s", awh::log::flag_t::WARNING, "Bzip2", "Decompressed data exceeds the allowed limit");
									// Выполняем очистку результата
									result.clear();
									// Выходим из функции
									return;
								}
							}
							// Устанавливаем буфер для получения результата
							stream.next_out = reinterpret_cast <char *> (&result[0] + collected);
							// Устанавливаем максимальный размер буфера, не выходя за разрядность движка
							stream.avail_out = static_cast <uint32_t> (::min <uint64_t> (static_cast <uint64_t> (result.size() - collected), static_cast <uint64_t> (UINT32_MAX)));
							// Выполняем декомпрессию
							ret = ::BZ2_bzDecompress(&stream);
							// Если мы завершили сбор данных
							if((ret != BZ_OK) && (ret != BZ_STREAM_END)){
								// Выполняем очистку буфера данных
								result.clear();
								/**
								 * Если включён режим отладки
								 */
								#if defined(DEBUG_MODE)
									// Записываем ошибку в лог
									awh::log::debug("Bzip2: %s", __PRETTY_FUNCTION__, {buffer, size, level, static_cast <uint16_t> (event)}, awh::log::flag_t::WARNING, "Error during data decompression");
								/**
								 * Если режим отладки не включён
								 */
								#else
									// Записываем ошибку в лог в лог
									awh::log::print("Bzip2: %s", awh::log::flag_t::WARNING, "Error during data decompression");
								#endif
								// Выходим из функции
								return;
							}
							// Если входные данные исчерпаны, но поток не завершён и есть свободное место в буфере — данные усечены
							if((ret == BZ_OK) && (stream.avail_in == 0) && (stream.avail_out > 0)){
								// Выполняем очистку буфера данных
								result.clear();
								/**
								 * Если включён режим отладки
								 */
								#if defined(DEBUG_MODE)
									// Записываем ошибку в лог
									awh::log::debug("Bzip2: %s", __PRETTY_FUNCTION__, {buffer, size, level, static_cast <uint16_t> (event)}, awh::log::flag_t::WARNING, "Truncated or corrupted data");
								/**
								 * Если режим отладки не включён
								 */
								#else
									// Записываем ошибку в лог в лог
									awh::log::print("Bzip2: %s", awh::log::flag_t::WARNING, "Truncated or corrupted data");
								#endif
								// Выходим из функции
								return;
							}
							/**
							 * Заход, оставивший неразобранный вход нетронутым и не выдавший ни
							 * октета выхода, не разберёт его и впредь: доводы захода те же самые.
							 * Тот же страж стоит у потокового кодека
							 */
							if((ret != BZ_STREAM_END) && (stream.avail_in > 0) && (stream.avail_in == remaining) && (static_cast <size_t> (base + driver::produced(stream)) == collected)){
								// Выполняем очистку буфера данных
								result.clear();
								/**
								 * Если включён режим отладки
								 */
								#if defined(DEBUG_MODE)
									// Записываем ошибку в лог
									awh::log::debug("Bzip2: %s", __PRETTY_FUNCTION__, {buffer, size, level, static_cast <uint16_t> (event)}, awh::log::flag_t::WARNING, "Error during data decompression");
								/**
								 * Если режим отладки не включён
								 */
								#else
									// Записываем ошибку в лог
									awh::log::print("Bzip2: %s", awh::log::flag_t::WARNING, "Error during data decompression");
								#endif
								// Выходим из функции
								return;
							}
							/**
							 * Файл bzip2 может нести несколько потоков подряд, и утилита bzip2
							 * разбирает их все. Конец потока при неразобранном входе - начало
							 * следующего: поток заводится заново, и разбор продолжается. Хвост,
							 * потоком не являющийся, движок отвергнет как порчу - молча
							 * отбросить его значило бы выдать неполные данные за целые
							 */
							if((ret == BZ_STREAM_END) && (stream.avail_in > 0)){
								// Учитываем объём, собранный разобранным потоком
								base += driver::produced(stream);
								// Запоминаем неразобранный вход
								char * next = stream.next_in;
								// Запоминаем размер неразобранного входа
								const uint32_t avail = stream.avail_in;
								// Выполняем завершение работы с разобранным потоком
								::BZ2_bzDecompressEnd(&stream);
								// Обнуляем объект потока
								stream = bz_stream{};
								// Если поток завести заново не удалось
								if(::BZ2_bzDecompressInit(&stream, 0, 0) != BZ_OK){
									// Выполняем очистку буфера данных
									result.clear();
									// Записываем ошибку в лог
									awh::log::print("Bzip2: %s", awh::log::flag_t::WARNING, "Error during data decompression");
									// Выходим из функции
									return;
								}
								// Возвращаем неразобранный вход
								stream.next_in = next;
								// Возвращаем размер неразобранного входа
								stream.avail_in = avail;
								// Продолжаем разбор следующего потока
								ret = BZ_OK;
							}
						/**
						 * Если данные ещё не извлечены
						 */
						} while(ret != BZ_STREAM_END);
						// Обрезаем до фактически распакованного размера
						result.resize(static_cast <size_t> (base + driver::produced(stream)));
					} break;
				}
			/**
			 * Если возникает ошибка
			 */
			} catch(const exception & error) {
				// Выполняем очистку блока с результатом
				result.clear();
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					awh::log::debug("Bzip2: %s", __PRETTY_FUNCTION__, {buffer, size, level, static_cast <uint16_t> (event)}, awh::log::flag_t::CRITICAL, error.what());
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог в лог
					awh::log::print("Bzip2: %s", awh::log::flag_t::CRITICAL, error.what());
				#endif
			}
		}
	}
	/**
	 * @brief Шаблон функции работы с компрессором Brotli
	 *
	 * @tparam T сигнатура функции
	 *
	 */
	template <typename T>
	/**
	 * @brief Функция работы с компрессором Brotli
	 *
	 * @param buffer буфер данных для компрессии
	 * @param size   размер данных для компрессии
	 * @param level  качество компрессии (0 - 11)
	 * @param event  событие выполнения операции
	 * @param result строка куда следует положить результат
	 * @param limit  допустимый предел распакованных данных
	 *
	 */
	static void brotli(const void * buffer, const size_t size, const int32_t level, const compressor::event_t event, T & result, const size_t limit = static_cast <size_t> (AWH_COMPRESSOR_MAX_OUTPUT)) noexcept {
		// Если буфер данных передан
		if((buffer != nullptr) && (size > 0)){
			/**
			 * Выполняем отлов ошибок
			 */
			try {
				// Выполняем очистку блока с результатом
				result.clear();
				// Получаем размер бинарного буфера входящих данных
				size_t sizeInput = size;
				// Создаём временный буфер данных
				vector <uint8_t> data(AWH_COMPRESSOR_CHUNK_BUFFER_SIZE, 0);
				// Получаем бинарный буфер входящих данных
				const uint8_t * nextInput = reinterpret_cast <const uint8_t *> (buffer);
				/**
				 * Определяем событие выполнения операции
				 */
				switch(static_cast <uint8_t> (event)){
					// Если необходимо выполнить компрессию данных
					case static_cast <uint8_t> (compressor::event_t::ENCODE): {
						// Инициализируем стейт энкодера Brotli
						BrotliEncoderState * encoder = ::BrotliEncoderCreateInstance(nullptr, nullptr, nullptr);
						// Если энкодер создать не удалось
						if(encoder == nullptr){
							/**
							 * Если включён режим отладки
							 */
							#if defined(DEBUG_MODE)
								// Записываем ошибку в лог
								awh::log::debug("Brotli: %s", __PRETTY_FUNCTION__, {buffer, size, level, static_cast <uint16_t> (event)}, awh::log::flag_t::WARNING, "Error during data compression");
							/**
							 * Если режим отладки не включён
							 */
							#else
								// Записываем ошибку в лог в лог
								awh::log::print("Brotli: %s", awh::log::flag_t::WARNING, "Error during data compression");
							#endif
							// Выходим из функции
							return;
						}
						// Гарантируем освобождение энкодера при любом выходе из области видимости
						auto guard = driver::makeScopeExit([encoder]() noexcept {
							// Выполняем освобождение энкодера
							::BrotliEncoderDestroyInstance(encoder);
						});
						// Устанавливаем качество компрессии (если оно укладывается в допустимый диапазон)
						if((level >= BROTLI_MIN_QUALITY) && (level <= BROTLI_MAX_QUALITY))
							// Выполняем установку качества компрессии
							::BrotliEncoderSetParameter(encoder, BROTLI_PARAM_QUALITY, static_cast <uint32_t> (level));
						// Резервируем память под результат для снижения числа реаллокаций
						result.reserve(size);
						/**
						 * Выполняем сжатие данных
						 */
						while(!::BrotliEncoderIsFinished(encoder)){
							// Запоминаем остаток неразобранного входа до захода
							const size_t remaining = sizeInput;
							// Получаем размер буфера закодированных бинарных данных
							size_t sizeOutput = data.size();
							// Получаем буфер закодированных бинарных данных
							uint8_t * nextOutput = &data[0];
							// Если сжатие данных закончено, то завершаем работу
							if(!::BrotliEncoderCompressStream(encoder, BROTLI_OPERATION_FINISH, &sizeInput, &nextInput, &sizeOutput, &nextOutput, nullptr)){
								// Выполняем очистку результата
								result.clear();
								/**
								 * Если включён режим отладки
								 */
								#if defined(DEBUG_MODE)
									// Записываем ошибку в лог
									awh::log::debug("Brotli: %s", __PRETTY_FUNCTION__, {buffer, size, level, static_cast <uint16_t> (event)}, awh::log::flag_t::WARNING, "Error during data compression");
								/**
								 * Если режим отладки не включён
								 */
								#else
									// Записываем ошибку в лог в лог
									awh::log::print("Brotli: %s", awh::log::flag_t::WARNING, "Error during data compression");
								#endif
								// Выходим из функции
								return;
							}
							// Получаем размер полученных данных
							const size_t produced = (data.size() - sizeOutput);
							// Если данные получены, формируем результирующий буфер
							if(produced > 0){
								// Получаем буфер полученных данных
								const char * chunk = reinterpret_cast <const char *> (&data[0]);
								// Формируем результирующий буфер бинарных данных
								result.insert(result.end(), chunk, chunk + produced);
							}
							/**
							 * Заход, ничего не взявший и ничего не выдавший, не возьмёт и не
							 * выдаст их и впредь: доводы захода те же самые. Заход, выставивший
							 * признак завершённости, под стража не идёт - работа на нём и кончается
							 */
							if(!::BrotliEncoderIsFinished(encoder) && !::BrotliEncoderHasMoreOutput(encoder) && (sizeInput == remaining) && (produced == 0)){
								// Выполняем очистку результата
								result.clear();
								// Записываем ошибку в лог
								awh::log::print("Brotli: %s", awh::log::flag_t::WARNING, "Error during data compression");
								// Выходим из функции
								return;
							}
						}
					} break;
					// Если необходимо выполнить декомпрессию данных
					case static_cast <uint8_t> (compressor::event_t::DECODE): {
						// Полный размер обработанных данных и размер очередной полученной порции
						size_t total = 0, produced = 0;
						// Активируем работу декодера
						BrotliDecoderResult ret = BROTLI_DECODER_RESULT_NEEDS_MORE_OUTPUT;
						// Инициализируем стейт декодера Brotli
						BrotliDecoderState * decoder = ::BrotliDecoderCreateInstance(nullptr, nullptr, nullptr);
						// Если декодер создать не удалось
						if(decoder == nullptr){
							/**
							 * Если включён режим отладки
							 */
							#if defined(DEBUG_MODE)
								// Записываем ошибку в лог
								awh::log::debug("Brotli: %s", __PRETTY_FUNCTION__, {buffer, size, level, static_cast <uint16_t> (event)}, awh::log::flag_t::WARNING, "Error during data decompression");
							/**
							 * Если режим отладки не включён
							 */
							#else
								// Записываем ошибку в лог в лог
								awh::log::print("Brotli: %s", awh::log::flag_t::WARNING, "Error during data decompression");
							#endif
							// Выходим из функции
							return;
						}
						// Гарантируем освобождение декодера при любом выходе из области видимости
						auto guard = driver::makeScopeExit([decoder]() noexcept {
							// Выполняем освобождение декодера
							::BrotliDecoderDestroyInstance(decoder);
						});
						// Резервируем память под результат для снижения числа реаллокаций, не больше допустимого предела выхода
						result.reserve(static_cast <size_t> (::min <uint64_t> (static_cast <uint64_t> (sizeInput) * 3, static_cast <uint64_t> (limit))));
						/**
						 * Если декодеру есть с чем работать
						 */
						while(ret == BROTLI_DECODER_RESULT_NEEDS_MORE_OUTPUT){
							// Запоминаем остаток неразобранного входа до захода
							const size_t remaining = sizeInput;
							// Получаем размер буфера декодированных бинарных данных
							size_t sizeOutput = data.size();
							// Получаем буфер декодированных бинарных данных
							char * nextOutput = reinterpret_cast <char *> (&data[0]);
							// Выполняем декодирование бинарных данных
							ret = ::BrotliDecoderDecompressStream(decoder, &sizeInput, &nextInput, &sizeOutput, reinterpret_cast <uint8_t **> (&nextOutput), &total);
							// Если декодирование данных не выполнено
							if(ret == BROTLI_DECODER_RESULT_ERROR){
								/**
								 * Если включён режим отладки
								 */
								#if defined(DEBUG_MODE)
									// Записываем ошибку в лог
									awh::log::debug("Brotli: %s", __PRETTY_FUNCTION__, {buffer, size, level, static_cast <uint16_t> (event)}, awh::log::flag_t::WARNING, "Error during data decompression");
								/**
								 * Если режим отладки не включён
								 */
								#else
									// Записываем ошибку в лог в лог
									awh::log::print("Brotli: %s", awh::log::flag_t::WARNING, "Error during data decompression");
								#endif
								// Выходим из цикла
								break;
							}
							// Получаем размер полученных данных
							produced = (data.size() - sizeOutput);
							// Если данные получены, формируем результирующий буфер
							if(produced > 0){
								// Получаем буфер полученных данных
								const char * chunk = reinterpret_cast <const char *> (&data[0]);
								// Формируем результирующий буфер бинарных данных
								result.insert(result.end(), chunk, chunk + produced);
								// Если распакованные данные превысили допустимый предел
								if(driver::overflowed(result, "Brotli", limit)){
									// Выполняем очистку результата
									result.clear();
									// Выходим из функции
									return;
								}
							}
							/**
							 * Движок просит места под выход, но выхода не даёт и входа не убавляет:
							 * доводы следующего захода те же самые, и просьба эта не кончится
							 */
							if((sizeInput == remaining) && (produced == 0)){
								// Выполняем очистку результата
								result.clear();
								/**
								 * Если включён режим отладки
								 */
								#if defined(DEBUG_MODE)
									// Записываем ошибку в лог
									awh::log::debug("Brotli: %s", __PRETTY_FUNCTION__, {buffer, size, level, static_cast <uint16_t> (event)}, awh::log::flag_t::WARNING, "Error during data decompression");
								/**
								 * Если режим отладки не включён
								 */
								#else
									// Записываем ошибку в лог
									awh::log::print("Brotli: %s", awh::log::flag_t::WARNING, "Error during data decompression");
								#endif
								// Выходим из функции
								return;
							}
						}
						// Если декомпрессия данных выполнена не удачно (в т.ч. усечённый вход — NEEDS_MORE_INPUT)
						if(ret != BROTLI_DECODER_RESULT_SUCCESS){
							/**
							 * Если включён режим отладки
							 */
							#if defined(DEBUG_MODE)
								// Записываем ошибку в лог
								awh::log::debug("Brotli: %s", __PRETTY_FUNCTION__, {buffer, size, level, static_cast <uint16_t> (event)}, awh::log::flag_t::WARNING, "Error during data decompression");
							/**
							 * Если режим отладки не включён
							 */
							#else
								// Записываем ошибку в лог в лог
								awh::log::print("Brotli: %s", awh::log::flag_t::WARNING, "Error during data decompression");
							#endif
							// Выполняем очистку результата
							result.clear();
						}
					} break;
				}
			/**
			 * Если возникает ошибка
			 */
			} catch(const exception & error) {
				// Выполняем очистку блока с результатом
				result.clear();
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					awh::log::debug("Brotli: %s", __PRETTY_FUNCTION__, {buffer, size, level, static_cast <uint16_t> (event)}, awh::log::flag_t::CRITICAL, error.what());
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог в лог
					awh::log::print("Brotli: %s", awh::log::flag_t::CRITICAL, error.what());
				#endif
			}
		}
	}
	/**
	 * @brief Шаблон функции работы с компрессором Snappy
	 *
	 * @tparam T сигнатура функции
	 *
	 */
	template <typename T>
	/**
	 * @brief Функция работы с компрессором Snappy
	 *
	 * @param buffer буфер данных для компрессии
	 * @param size   размер данных для компрессии
	 * @param event  событие выполнения операции
	 * @param result строка куда следует положить результат
	 * @param limit  допустимый предел распакованных данных
	 *
	 */
	static void snappy(const void * buffer, const size_t size, const compressor::event_t event, T & result, const size_t limit = static_cast <size_t> (AWH_COMPRESSOR_MAX_OUTPUT)) noexcept {
		// Если буфер данных передан
		if((buffer != nullptr) && (size > 0)){
			/**
			 * Выполняем отлов ошибок
			 */
			try {
				// Выполняем очистку блока с результатом
				result.clear();
				/**
				 * Распакованный размер записан в самом кадре, и движок отводит по нему память
				 * прежде, чем разбирать данные: без сверки крошечный кадр недоверенной стороны
				 * заставил бы отвести гигабайты. Прочие движки о том же событии узнают по ходу
				 * накопления, здесь же оно известно наперёд - тем и пользуемся
				 */
				// Если производится декомпрессия данных
				if(event == compressor::event_t::DECODE){
					// Распакованный размер, записанный в кадре
					size_t expected = 0;
					// Если распакованный размер из кадра не извлекается, кадр повреждён
					if(!snappy::GetUncompressedLength(reinterpret_cast <const char *> (buffer), size, &expected)){
						// Записываем ошибку в лог
						awh::log::print("%s: %s", awh::log::flag_t::WARNING, "Snappy", "Error during data decompression");
						// Выходим из функции
						return;
					}
					// Если распакованные данные превысят допустимый предел
					if(driver::overflowed(static_cast <uint64_t> (expected), "Snappy", limit))
						// Выходим из функции
						return;
					/**
					 * Объявленная длина сверяется ещё и со степенью сжатия, которую формат
					 * вообще способен дать: самая выгодная операция - копия с двухоктетным
					 * смещением - выдаёт не более 64 октетов на 3 октета входа, прочие
					 * выдают меньше, а литералы не длиннее, чем на входе. Кадр, объявляющий
					 * больше 22 октетов на октет входа, заведомо подделан, и отвод памяти
					 * под его объявление обошёлся бы в гигабайт на шести октетах. Сверка
					 * стоит одного сравнения, а не прохода по всему кадру
					 */
					if(static_cast <uint64_t> (expected) > (static_cast <uint64_t> (size) * 22)){
						// Записываем ошибку в лог
						awh::log::print("%s: %s", awh::log::flag_t::WARNING, "Snappy", "Declared length exceeds the format compression ratio");
						// Выходим из функции
						return;
					}
				}
				// Результат выполнения операции
				bool ok = false;
				/**
				 * Если результат уже требуемого типа, движок пишет прямо в него — без промежуточной копии
				 */
				if constexpr(is_same <T, string>::value){
					/**
					 * Определяем событие выполнения операции
					 */
					switch(static_cast <uint8_t> (event)){
						// Если необходимо выполнить компрессию данных
						case static_cast <uint8_t> (compressor::event_t::ENCODE):
							// Выполняем компрессию данных
							ok = (snappy::Compress(reinterpret_cast <const char *> (buffer), size, &result) > 0);
						break;
						// Если необходимо выполнить декомпрессию данных
						case static_cast <uint8_t> (compressor::event_t::DECODE):
							// Выполняем декомпрессию данных
							ok = snappy::Uncompress(reinterpret_cast <const char *> (buffer), size, &result);
						break;
					}
				/**
				 * Для остальных типов контейнера используем промежуточный буфер
				 */
				} else {
					// Временный промежуточный буфер данных
					string data = "";
					/**
					 * Определяем событие выполнения операции
					 */
					switch(static_cast <uint8_t> (event)){
						// Если необходимо выполнить компрессию данных
						case static_cast <uint8_t> (compressor::event_t::ENCODE):
							// Выполняем компрессию данных
							ok = (snappy::Compress(reinterpret_cast <const char *> (buffer), size, &data) > 0);
						break;
						// Если необходимо выполнить декомпрессию данных
						case static_cast <uint8_t> (compressor::event_t::DECODE):
							// Выполняем декомпрессию данных
							ok = snappy::Uncompress(reinterpret_cast <const char *> (buffer), size, &data);
						break;
					}
					// Если результат получен, формируем его
					if(ok && !data.empty())
						// Формируем результат
						result.assign(data.begin(), data.end());
				}
				// Если операция не выполнена
				if(!ok){
					// Выполняем очистку блока с результатом
					result.clear();
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						awh::log::debug("Snappy: %s", __PRETTY_FUNCTION__, {buffer, size, static_cast <uint16_t> (event)}, awh::log::flag_t::WARNING, "Error during data processing");
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог в лог
						awh::log::print("Snappy: %s", awh::log::flag_t::WARNING, "Error during data processing");
					#endif
				}
			/**
			 * Если возникает ошибка
			 */
			} catch(const exception & error) {
				// Выполняем очистку блока с результатом
				result.clear();
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					awh::log::debug("Snappy: %s", __PRETTY_FUNCTION__, {buffer, size, static_cast <uint16_t> (event)}, awh::log::flag_t::CRITICAL, error.what());
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог в лог
					awh::log::print("Snappy: %s", awh::log::flag_t::CRITICAL, error.what());
				#endif
			}
		}
	}
	/**
	 * @brief Шаблон функции работы с компрессором Density
	 *
	 * @tparam T сигнатура функции
	 *
	 */
	template <typename T>
	/**
	 * @brief Функция работы с компрессором Density
	 *
	 * @param buffer буфер данных для компрессии
	 * @param size   размер данных для компрессии
	 * @param level  уровень компрессии
	 * @param event  событие выполнения операции
	 * @param result строка куда следует положить результат
	 * @param limit  допустимый предел распакованных данных
	 *
	 */
	static void density(const void * buffer, const size_t size, const int32_t level, const compressor::event_t event, T & result, const size_t limit = static_cast <size_t> (AWH_COMPRESSOR_MAX_OUTPUT)) noexcept {
		// Если буфер данных передан
		if((buffer != nullptr) && (size > 0)){
			/**
			 * Выполняем отлов ошибок
			 */
			try {
				// Выполняем очистку блока с результатом
				result.clear();
				/**
				 * Определяем событие выполнения операции
				 */
				switch(static_cast <uint8_t> (event)){
					// Если необходимо выполнить компрессию данных
					case static_cast <uint8_t> (compressor::event_t::ENCODE): {
						// Выполняем получение размер результирующего буфера
						const uint_fast64_t actual = ::density_compress_safe_size(size);
						/**
						 * Предел выхода здесь не сторожит: он заведён от усиления недоверенного
						 * входа, а на сжатии выход ограничен входом, который подала сама
						 * вызывающая сторона - отказ был бы ложным
						 */
						/**
						 * Оценка сличается и с размером памяти сборки: движок считает её в своей
						 * разрядности, а буфер отводится в разрядности памяти - на 32-разрядной
						 * сборке приведение обрезало бы величину, и движок, получив под запись
						 * необрезанную, ушёл бы за конец буфера
						 */
						// Если размер выделить не удалось либо он выходит за разрядность памяти
						if((actual == 0) || (actual > static_cast <uint_fast64_t> (SIZE_MAX))){
							/**
							 * Если включён режим отладки
							 */
							#if defined(DEBUG_MODE)
								// Записываем ошибку в лог
								awh::log::debug("Density: %s", __PRETTY_FUNCTION__, {buffer, size, level, static_cast <uint16_t> (event)}, awh::log::flag_t::WARNING, "Invalid compression size");
							/**
							 * Если режим отладки не включён
							 */
							#else
								// Записываем ошибку в лог в лог
								awh::log::print("Density: %s", awh::log::flag_t::WARNING, "Invalid compression size");
							#endif
							// Выходим из функции
							return;
						}
						// Выделяем буфер памяти нужного нам размера
						result.resize(static_cast <size_t> (actual), 0);
						// Выполняем компрессию буфера данных
						const auto & status = ::density_compress(reinterpret_cast <const uint8_t *> (buffer), size, reinterpret_cast <uint8_t *> (&result[0]), actual, static_cast <DENSITY_ALGORITHM> (level));
						// Если мы получили ошибку
						if((status.state != DENSITY_STATE_OK) || (status.bytesWritten == 0)){
							// Выполняем очистку блока с результатом
							result.clear();
							/**
							 * Если включён режим отладки
							 */
							#if defined(DEBUG_MODE)
								// Записываем ошибку в лог
								awh::log::debug("Density: %s", __PRETTY_FUNCTION__, {buffer, size, level, static_cast <uint16_t> (event)}, awh::log::flag_t::WARNING, "Error during data compression");
							/**
							 * Если режим отладки не включён
							 */
							#else
								// Записываем ошибку в лог в лог
								awh::log::print("Density: %s", awh::log::flag_t::WARNING, "Error during data compression");
							#endif
							// Выходим из функции
							return;
						}
						// Корректируем размер результирующего буфера
						result.resize(static_cast <size_t> (status.bytesWritten));
					} break;
					// Если необходимо выполнить декомпрессию данных
					case static_cast <uint8_t> (compressor::event_t::DECODE): {
						/**
						 * Движок принимает ожидаемый размер РАСПАКОВАННЫХ данных, а формат его
						 * не несёт: степень сжатия заранее неизвестна, поэтому предположение
						 * наращивается, пока движку хватает места
						 */
						uint_fast64_t expected = (static_cast <uint_fast64_t> (size) * 4);
						/**
						 * Движку нужен выходной буфер с запасом сверх самих данных: без запаса он
						 * встаёт на нехватке места, даже когда данные в буфер уже укладываются.
						 * Потому буфер ограничивается пределом вместе с запасом, а сам предел
						 * сверяется с выписанным движком - иначе кадр ровно по пределу, переданному
						 * вызывающей стороной, отвергался бы
						 */
						const uint64_t ceiling = static_cast <uint64_t> (::density_decompress_safe_size(static_cast <uint_fast64_t> (limit)));
						// Признак попытки на всём допустимом пределе
						bool clamped = false;
						/**
						 * Выполняем извлечение данных пока не извлечём
						 */
						for(;;){
							// Выполняем получение размера результирующего буфера
							uint_fast64_t actual = ::density_decompress_safe_size(expected);
							/**
							 * Удвоение предположения предел перешагивает, не достигнув его: прежде
							 * чем счесть данные повреждёнными, отводим буфер ровно по пределу и
							 * пробуем ещё раз - тот же порядок у LZ4 и Lizard
							 */
							// Если предположение предел перешагнуло, а попытки на нём ещё не было
							if((actual > ceiling) && !clamped){
								// Отводим буфер ровно по допустимому пределу
								actual = ceiling;
								// Отмечаем попытку на всём допустимом пределе
								clamped = true;
							}
							// Если размер выделить не удалось либо он превышает допустимый предел
							if((actual == 0) || (actual > ceiling)){
								// Выполняем очистку блока с результатом
								result.clear();
								/**
								 * Если включён режим отладки
								 */
								#if defined(DEBUG_MODE)
									// Записываем ошибку в лог
									awh::log::debug("Density: %s", __PRETTY_FUNCTION__, {buffer, size, level, static_cast <uint16_t> (event)}, awh::log::flag_t::WARNING, "Invalid decompression size");
								/**
								 * Если режим отладки не включён
								 */
								#else
									// Записываем ошибку в лог в лог
									awh::log::print("Density: %s", awh::log::flag_t::WARNING, "Invalid decompression size");
								#endif
								// Выходим из функции
								return;
							}
							// Выделяем буфер памяти нужного нам размера
							result.resize(static_cast <size_t> (actual), 0);
							// Выполняем декомпрессию буфера данных
							const auto & status = ::density_decompress(reinterpret_cast <const uint8_t *> (buffer), size, reinterpret_cast <uint8_t *> (&result[0]), actual);
							// Если движку не хватило места, наращиваем предположение и повторяем
							if(status.state == DENSITY_STATE_ERROR_OUTPUT_BUFFER_TOO_SMALL){
								// Выполняем удвоение ожидаемого размера распакованных данных
								expected <<= 1;
								// Переходим к следующей попытке
								continue;
							}
							// Если мы получили ошибку
							if((status.state != DENSITY_STATE_OK) || (status.bytesWritten == 0)){
								// Выполняем очистку блока с результатом
								result.clear();
								/**
								 * Если включён режим отладки
								 */
								#if defined(DEBUG_MODE)
									// Записываем ошибку в лог
									awh::log::debug("Density: %s", __PRETTY_FUNCTION__, {buffer, size, level, static_cast <uint16_t> (event)}, awh::log::flag_t::WARNING, "Error during data decompression");
								/**
								 * Если режим отладки не включён
								 */
								#else
									// Записываем ошибку в лог в лог
									awh::log::print("Density: %s", awh::log::flag_t::WARNING, "Error during data decompression");
								#endif
								// Выходим из функции
								return;
							}
							// Если распакованные данные превысили допустимый предел
							if(driver::overflowed(static_cast <uint64_t> (status.bytesWritten), "Density", limit)){
								// Выполняем очистку блока с результатом
								result.clear();
								// Выходим из функции
								return;
							}
							// Корректируем размер результирующего буфера
							result.resize(static_cast <size_t> (status.bytesWritten));
							// Выходим из цикла
							break;
						}
					} break;
				}
			/**
			 * Если возникает ошибка
			 */
			} catch(const exception & error) {
				// Выполняем очистку блока с результатом
				result.clear();
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					awh::log::debug("Density: %s", __PRETTY_FUNCTION__, {buffer, size, level, static_cast <uint16_t> (event)}, awh::log::flag_t::CRITICAL, error.what());
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог в лог
					awh::log::print("Density: %s", awh::log::flag_t::CRITICAL, error.what());
				#endif
			}
		}
	}
	/**
	 * @brief Шаблон функции работы с компрессором Lizard
	 *
	 * @tparam T сигнатура функции
	 *
	 */
	template <typename T>
	/**
	 * @brief Функция работы с компрессором Lizard
	 *
	 * @param buffer буфер данных для компрессии
	 * @param size   размер данных для компрессии
	 * @param level  уровень компрессии
	 * @param event  событие выполнения операции
	 * @param result строка куда следует положить результат
	 * @param limit  допустимый предел распакованных данных
	 *
	 */
	static void lizard(const void * buffer, const size_t size, const int32_t level, const compressor::event_t event, T & result, const size_t limit = static_cast <size_t> (AWH_COMPRESSOR_MAX_OUTPUT)) noexcept {
		// Если буфер данных передан
		if((buffer != nullptr) && (size > 0)){
			/**
			 * Выполняем отлов ошибок
			 */
			try {
				// Выполняем очистку блока с результатом
				result.clear();
				/**
				 * Определяем событие выполнения операции
				 */
				switch(static_cast <uint8_t> (event)){
					// Если необходимо выполнить компрессию данных
					case static_cast <uint8_t> (compressor::event_t::ENCODE): {
						// Выполняем получение размер результирующего буфера
						int32_t actual = ::Lizard_compressBound(static_cast <int32_t> (size));
						/**
						 * Предел выхода здесь не сторожит: он заведён от усиления недоверенного
						 * входа, а на сжатии выход ограничен входом, который подала сама
						 * вызывающая сторона - отказ был бы ложным
						 */
						// Если размер выделен
						if(actual <= 0){
							/**
							 * Если включён режим отладки
							 */
							#if defined(DEBUG_MODE)
								// Записываем ошибку в лог
								awh::log::debug("Lizard: %s", __PRETTY_FUNCTION__, {buffer, size, level, static_cast <uint16_t> (event)}, awh::log::flag_t::WARNING, "Invalid input size");
							/**
							 * Если режим отладки не включён
							 */
							#else
								// Записываем ошибку в лог в лог
								awh::log::print("Lizard: %s", awh::log::flag_t::WARNING, "Invalid input size");
							#endif
							// Выходим из функции
							return;
						}
						// Выделяем буфер памяти нужного нам размера
						result.resize(static_cast <size_t> (actual), 0);
						// Выполняем компрессию буфера данных
						actual = ::Lizard_compress(reinterpret_cast <const char *> (buffer), reinterpret_cast <char *> (&result[0]), static_cast <int32_t> (size), actual, level);
						// Если мы получили ошибку
						if(actual <= 0){
							// Выполняем очистку блока с результатом
							result.clear();
							/**
							 * Если включён режим отладки
							 */
							#if defined(DEBUG_MODE)
								// Записываем ошибку в лог
								awh::log::debug("Lizard: %s", __PRETTY_FUNCTION__, {buffer, size, level, static_cast <uint16_t> (event)}, awh::log::flag_t::WARNING, "Error during data compression");
							/**
							 * Если режим отладки не включён
							 */
							#else
								// Записываем ошибку в лог в лог
								awh::log::print("Lizard: %s", awh::log::flag_t::WARNING, "Error during data compression");
							#endif
							// Выходим из функции
							return;
						}
						// Корректируем размер результирующего буфера
						result.resize(static_cast <size_t> (actual));
					} break;
					// Если необходимо выполнить декомпрессию данных
					case static_cast <uint8_t> (compressor::event_t::DECODE): {
						/**
						 * Верхний предел размера выходного буфера (защита от повреждённых данных).
						 *
						 * Допустимый предел режется здесь разрядностью самого движка: длина буфера
						 * уходит ему знаковым 32-разрядным числом, и предел выше этой величины -
						 * а он настраивается сборкой и вызывающей стороной - обратился бы при
						 * передаче в отрицательный.
						 *
						 * Предел по размеру входа здесь не ставится: у формата Lizard длины кодируются
						 * многобайтно, и степень сжатия сверху ничем не ограничена - замер дал 3275:1 на
						 * законном кадре, и кратный предел отвергал бы его. Испорченный кадр поэтому
						 * вправе обойтись отводом во весь допустимый предел; ограничить это можно лишь
						 * им самим - вызывающая сторона, знающая размер кадра, передаёт его пределом, -
						 * либо потоковым режимом, где память растёт вслед за выписанным
						 */
						const size_t ceiling = static_cast <size_t> (::min <uint64_t> (static_cast <uint64_t> (limit), static_cast <uint64_t> (INT32_MAX)));
						/**
						 * Начальная догадка взята с запасом: движок отвечает одним отрицательным
						 * числом и на нехватку места, и на порчу, поэтому каждая недостача стоит
						 * полной распаковки заново. Догадка вдвое от входа не покрывает даже
						 * обычной степени сжатия, и честный кадр платил бы несколькими заходами
						 */
						// Начальный размер выходного буфера
						size_t capacity = static_cast <size_t> (::min <uint64_t> (::max <uint64_t> (static_cast <uint64_t> (size) * 4, 0x10000), static_cast <uint64_t> (ceiling)));
						/**
						 * Выполняем извлечение данных пока не извлечём
						 */
						for(;;){
							// Выделяем буфер памяти нужного нам размера
							result.resize(capacity, 0);
							// Выполняем декомпрессию буфера бинарных данных
							const int32_t actual = ::Lizard_decompress_safe(reinterpret_cast <const char *> (buffer), reinterpret_cast <char *> (&result[0]), static_cast <int32_t> (size), static_cast <int32_t> (capacity));
							// Если декомпрессия не выполнена из-за нехватки места либо порчи данных
							if(actual < 0){
								/**
								 * Попытка шла уже во весь допустимый предел: места больше не прибавить,
								 * и отказ движка означает порчу данных, а не нехватку места
								 */
								if(capacity >= ceiling){
									// Выполняем очистку блока с результатом
									result.clear();
									/**
									 * Если включён режим отладки
									 */
									#if defined(DEBUG_MODE)
										// Записываем ошибку в лог
										awh::log::debug("Lizard: %s", __PRETTY_FUNCTION__, {buffer, size, level, static_cast <uint16_t> (event)}, awh::log::flag_t::WARNING, "Error during data decompression");
									/**
									 * Если режим отладки не включён
									 */
									#else
										// Записываем ошибку в лог в лог
										awh::log::print("Lizard: %s", awh::log::flag_t::WARNING, "Error during data decompression");
									#endif
									// Выходим из функции
									return;
								}
								/**
								 * Удвоение режется пределом: попытка на самом пределе делается ровно
								 * одна, и заход того же размера повторно не выполняется
								 */
								capacity = static_cast <size_t> (::min <uint64_t> (static_cast <uint64_t> (capacity) * 2, static_cast <uint64_t> (ceiling)));
							}
							// Если декомпрессия не выполнена
							else if(actual == 0) {
								// Выполняем очистку блока с результатом
								result.clear();
								/**
								 * Если включён режим отладки
								 */
								#if defined(DEBUG_MODE)
									// Записываем ошибку в лог
									awh::log::debug("Lizard: %s", __PRETTY_FUNCTION__, {buffer, size, level, static_cast <uint16_t> (event)}, awh::log::flag_t::WARNING, "Error during data decompression");
								/**
								 * Если режим отладки не включён
								 */
								#else
									// Записываем ошибку в лог в лог
									awh::log::print("Lizard: %s", awh::log::flag_t::WARNING, "Error during data decompression");
								#endif
								// Выходим из функции
								return;
							// Если данные извлечены удачно
							} else {
								// Корректируем размер результирующего буфера
								result.resize(static_cast <size_t> (actual));
								// Выходим из цикла
								break;
							}
						}
					} break;
				}
			/**
			 * Если возникает ошибка
			 */
			} catch(const exception & error) {
				// Выполняем очистку блока с результатом
				result.clear();
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					awh::log::debug("Lizard: %s", __PRETTY_FUNCTION__, {buffer, size, level, static_cast <uint16_t> (event)}, awh::log::flag_t::CRITICAL, error.what());
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог в лог
					awh::log::print("Lizard: %s", awh::log::flag_t::CRITICAL, error.what());
				#endif
			}
		}
	}
	/**
	 * @brief Шаблон функции работы с компрессором Lz4
	 *
	 * @tparam T сигнатура функции
	 *
	 */
	template <typename T>
	/**
	 * @brief Функция работы с компрессором Lz4
	 *
	 * @param buffer буфер данных
	 * @param size   размер данных
	 * @param level  уровень компрессии
	 * @param event  событие выполнения операции
	 * @param result строка куда следует положить результат
	 * @param limit  допустимый предел распакованных данных
	 *
	 */
	static void lz4(const void * buffer, const size_t size, const int32_t level, const compressor::event_t event, T & result, const size_t limit = static_cast <size_t> (AWH_COMPRESSOR_MAX_OUTPUT)) noexcept {
		// Если буфер данных передан
		if((buffer != nullptr) && (size > 0)){
			/**
			 * Выполняем отлов ошибок
			 */
			try {
				// Выполняем очистку блока с результатом
				result.clear();
				/**
				 * Определяем событие выполнения операции
				 */
				switch(static_cast <uint8_t> (event)){
					// Если необходимо выполнить компрессию данных
					case static_cast <uint8_t> (compressor::event_t::ENCODE): {
						// Выполняем получение размер результирующего буфера
						int32_t actual = ::LZ4_compressBound(static_cast <int32_t> (size));
						// Если размер выделен
						if(actual <= 0){
							// Выполняем очистку результата
							result.clear();
							/**
							 * Если включён режим отладки
							 */
							#if defined(DEBUG_MODE)
								// Записываем ошибку в лог
								awh::log::debug("LZ4: %s", __PRETTY_FUNCTION__, {buffer, size, level, static_cast <uint16_t> (event)}, awh::log::flag_t::WARNING, "Error during data compression");
							/**
							 * Если режим отладки не включён
							 */
							#else
								// Записываем ошибку в лог в лог
								awh::log::print("LZ4: %s", awh::log::flag_t::WARNING, "Error during data compression");
							#endif
							// Выходим из функции
							return;
						}
						// Выделяем буфер памяти нужного нам размера
						result.resize(actual, 0);
						/**
						 * Уровень трактуется так же, как его трактует кадровый формат LZ4:
						 * от LZ4HC_CLEVEL_MIN включается режим высокой степени сжатия, а
						 * отрицательное значение задаёт ускорение быстрого режима.
						 * Один смысл на оба режима избавляет от переворота направления уровня
						 */
						if(level >= LZ4HC_CLEVEL_MIN)
							// Выполняем компрессию буфера бинарных данных режимом высокой степени сжатия
							actual = ::LZ4_compress_HC(reinterpret_cast <const char *> (buffer), reinterpret_cast <char *> (&result[0]), static_cast <int32_t> (size), actual, level);
						// Если задан быстрый режим компрессии
						else actual = ::LZ4_compress_fast(reinterpret_cast <const char *> (buffer), reinterpret_cast <char *> (&result[0]), static_cast <int32_t> (size), actual, ((level < 0) ? (1 - level) : 1));
						// Если компрессия не выполнена (расширение данных при сжатии не является ошибкой)
						if(actual <= 0){
							// Выполняем очистку результата
							result.clear();
							/**
							 * Если включён режим отладки
							 */
							#if defined(DEBUG_MODE)
								// Записываем ошибку в лог
								awh::log::debug("LZ4: %s", __PRETTY_FUNCTION__, {buffer, size, level, static_cast <uint16_t> (event)}, awh::log::flag_t::WARNING, "Error during data compression");
							/**
							 * Если режим отладки не включён
							 */
							#else
								// Записываем ошибку в лог в лог
								awh::log::print("LZ4: %s", awh::log::flag_t::WARNING, "Error during data compression");
							#endif
							// Выходим из функции
							return;
						}
						// Корректируем размер результирующего буфера
						result.resize(actual);
					} break;
					// Если необходимо выполнить декомпрессию данных
					case static_cast <uint8_t> (compressor::event_t::DECODE): {
						/**
						 * Верхний предел размера выходного буфера (защита от повреждённых данных).
						 *
						 * Допустимый предел режется здесь разрядностью самого движка: длина буфера
						 * уходит ему знаковым 32-разрядным числом, и предел выше этой величины -
						 * а он настраивается сборкой и вызывающей стороной - обратился бы при
						 * передаче в отрицательный
						 */
						const size_t bounded = static_cast <size_t> (::min <uint64_t> (static_cast <uint64_t> (limit), static_cast <uint64_t> (INT32_MAX)));
						/**
						 * Формат LZ4 степень сжатия сверху ограничивает: длина совпадения растёт не
						 * более чем на 255 за октет входа, а литералы на выходе не длиннее, чем на входе
						 * (спецификация блока: «maximum achievable compression ratio of about ~250»).
						 * Предел по входу не даёт шестнадцати испорченным октетам отвести гигабайт, а
						 * законный кадр любой степени сжатия под него укладывается
						 */
						const size_t ceiling = static_cast <size_t> (::min <uint64_t> ((static_cast <uint64_t> (size) * 255) + 0x40, static_cast <uint64_t> (bounded)));
						/**
						 * Начальная догадка взята с запасом: движок отвечает одним отрицательным
						 * числом и на нехватку места, и на порчу, поэтому каждая недостача стоит
						 * полной распаковки заново. Догадка вдвое от входа не покрывает даже
						 * обычной степени сжатия, и честный кадр платил бы несколькими заходами
						 */
						// Начальный размер выходного буфера
						size_t capacity = static_cast <size_t> (::min <uint64_t> (::max <uint64_t> (static_cast <uint64_t> (size) * 4, 0x10000), static_cast <uint64_t> (ceiling)));
						/**
						 * Выполняем извлечение данных пока не извлечём
						 */
						for(;;){
							// Выделяем буфер памяти нужного нам размера
							result.resize(capacity, 0);
							// Выполняем декомпрессию буфера бинарных данных
							const int32_t actual = ::LZ4_decompress_safe(reinterpret_cast <const char *> (buffer), reinterpret_cast <char *> (&result[0]), static_cast <int32_t> (size), static_cast <int32_t> (capacity));
							// Если декомпрессия не выполнена из-за нехватки места либо порчи данных
							if(actual < 0){
								/**
								 * Попытка шла уже во весь допустимый предел: места больше не прибавить,
								 * и отказ движка означает порчу данных, а не нехватку места
								 */
								if(capacity >= ceiling){
									// Выполняем очистку блока с результатом
									result.clear();
									/**
									 * Если включён режим отладки
									 */
									#if defined(DEBUG_MODE)
										// Записываем ошибку в лог
										awh::log::debug("LZ4: %s", __PRETTY_FUNCTION__, {buffer, size, level, static_cast <uint16_t> (event)}, awh::log::flag_t::WARNING, "Error during data decompression");
									/**
									 * Если режим отладки не включён
									 */
									#else
										// Записываем ошибку в лог в лог
										awh::log::print("LZ4: %s", awh::log::flag_t::WARNING, "Error during data decompression");
									#endif
									// Выходим из функции
									return;
								}
								/**
								 * Удвоение режется пределом: попытка на самом пределе делается ровно
								 * одна, и заход того же размера повторно не выполняется
								 */
								capacity = static_cast <size_t> (::min <uint64_t> (static_cast <uint64_t> (capacity) * 2, static_cast <uint64_t> (ceiling)));
							}
							// Если декомпрессия не выполнена
							else if(actual == 0) {
								// Выполняем очистку результата
								result.clear();
								/**
								 * Если включён режим отладки
								 */
								#if defined(DEBUG_MODE)
									// Записываем ошибку в лог
									awh::log::debug("LZ4: %s", __PRETTY_FUNCTION__, {buffer, size, level, static_cast <uint16_t> (event)}, awh::log::flag_t::WARNING, "Error during data decompression");
								/**
								 * Если режим отладки не включён
								 */
								#else
									// Записываем ошибку в лог в лог
									awh::log::print("LZ4: %s", awh::log::flag_t::WARNING, "Error during data decompression");
								#endif
								// Выходим из функции
								return;
							// Если данные извлечены удачно
							} else {
								// Корректируем размер результирующего буфера
								result.resize(static_cast <size_t> (actual));
								// Выходим из цикла
								break;
							}
						}
					} break;
				}
			/**
			 * Если возникает ошибка
			 */
			} catch(const exception & error) {
				// Выполняем очистку блока с результатом
				result.clear();
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					awh::log::debug("LZ4: %s", __PRETTY_FUNCTION__, {buffer, size, level, static_cast <uint16_t> (event)}, awh::log::flag_t::CRITICAL, error.what());
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог в лог
					awh::log::print("LZ4: %s", awh::log::flag_t::CRITICAL, error.what());
				#endif
			}
		}
	}
	/**
	 * @brief Шаблон функции работы с компрессором Zstandard
	 *
	 * @tparam T сигнатура функции
	 *
	 */
	template <typename T>
	/**
	 * @brief Функция работы с компрессором Zstandard
	 *
	 * @param buffer буфер данных
	 * @param size   размер данных
	 * @param level  уровень компрессии
	 * @param event  событие выполнения операции
	 * @param result строка куда следует положить результат
	 * @param limit  допустимый предел распакованных данных
	 *
	 */
	static void zstd(const void * buffer, const size_t size, const int32_t level, const compressor::event_t event, T & result, const size_t limit = static_cast <size_t> (AWH_COMPRESSOR_MAX_OUTPUT)) noexcept {
		// Если буфер данных передан
		if((buffer != nullptr) && (size > 0)){
			/**
			 * Выполняем отлов ошибок
			 */
			try {
				// Выполняем очистку блока с результатом
				result.clear();
				/**
				 * Определяем событие выполнения операции
				 */
				switch(static_cast <uint8_t> (event)){
					// Если необходимо выполнить компрессию данных
					case static_cast <uint8_t> (compressor::event_t::ENCODE): {
						/**
						 * Блочный режим сжимает буфер, известный целиком наперёд, потому и
						 * идёт разовым вызовом, а не потоковым циклом: у OpenBSD это 2933
						 * МБ/с против 2356, у FreeBSD - 4183 против 3298. Кадр выходит той
						 * же выделки, только с объявленным размером содержимого в заголовке
						 */
						ZSTD_CCtx * ctx = driver::zstdContexts().oneshot();
						// Если контекст сжатия завести не удалось
						if(ctx == nullptr){
							// Выполняем очистку результата
							result.clear();
							/**
							 * Если включён режим отладки
							 */
							#if defined(DEBUG_MODE)
								// Записываем ошибку в лог
								awh::log::debug("Zstandard: %s", __PRETTY_FUNCTION__, {buffer, size, level, static_cast <uint16_t> (event)}, awh::log::flag_t::WARNING, "Error during data compression");
							/**
							 * Если режим отладки не включён
							 */
							#else
								// Записываем ошибку в лог в лог
								awh::log::print("Zstandard: %s", awh::log::flag_t::WARNING, "Error during data compression");
							#endif
							// Выходим из функции
							return;
						}
						/**
						 * Контекст живёт в памяти потока исполнения и между кадрами не
						 * рушится: заведение его стоит дороже самого сжатия. Снимаем его
						 * лишь при отказе, а на успешном выходе страж отзывается
						 */
						auto guard = driver::makeScopeExit([]() noexcept {
							// Выполняем снятие контекста разового сжатия
							driver::zstdContexts().resetOneshot();
						});
						// Выполняем установку уровня сжатия
						size_t status = ::ZSTD_CCtx_setParameter(ctx, ZSTD_c_compressionLevel, ((level != -1) ? level : ZSTD_CLEVEL_DEFAULT));
						// Если установить уровень сжатия не удалось
						if(::ZSTD_isError(status)){
							// Выполняем очистку результата
							result.clear();
							/**
							 * Если включён режим отладки
							 */
							#if defined(DEBUG_MODE)
								// Записываем ошибку в лог
								awh::log::debug("Zstandard: %s", __PRETTY_FUNCTION__, {buffer, size, level, static_cast <uint16_t> (event)}, awh::log::flag_t::WARNING, ::ZSTD_getErrorName(status));
							/**
							 * Если режим отладки не включён
							 */
							#else
								// Записываем ошибку в лог в лог
								awh::log::print("Zstandard: %s", awh::log::flag_t::WARNING, ::ZSTD_getErrorName(status));
							#endif
							// Выходим из функции
							return;
						}
						// Получаем предельную длину сжатого кадра
						const size_t length = ::ZSTD_compressBound(size);
						// Отводим память под сжатый кадр по предельной длине
						result.resize(length);
						// Выполняем сжатие кадра одним вызовом
						status = ::ZSTD_compress2(ctx, static_cast <void *> (result.data()), length, buffer, size);
						// Если сжатие кадра отвечено отказом
						if(::ZSTD_isError(status)){
							// Выполняем очистку результата
							result.clear();
							/**
							 * Если включён режим отладки
							 */
							#if defined(DEBUG_MODE)
								// Записываем ошибку в лог
								awh::log::debug("Zstandard: %s", __PRETTY_FUNCTION__, {buffer, size, level, static_cast <uint16_t> (event)}, awh::log::flag_t::WARNING, ::ZSTD_getErrorName(status));
							/**
							 * Если режим отладки не включён
							 */
							#else
								// Записываем ошибку в лог в лог
								awh::log::print("Zstandard: %s", awh::log::flag_t::WARNING, ::ZSTD_getErrorName(status));
							#endif
							// Выходим из функции
							return;
						}
						// Выполняем усечение результата по действительной длине кадра
						result.resize(status);
						// Кадр выписан целиком - контекст годен под следующий, страж отзывается
						guard.dismiss();
						// Выполняем снятие контекста, коли тот разросся сверх предела
						driver::zstdContexts().trimOneshot(driver::ZSTD_CONTEXT_LIMIT);
					} break;
					// Если необходимо выполнить декомпрессию данных
					case static_cast <uint8_t> (compressor::event_t::DECODE): {
						// Выполняем извлечение контекста потока из памяти потока исполнения
						ZSTD_DStream * ctx = driver::zstdContexts().decompress();
						// Если контекст потока создан
						if(ctx == nullptr){
							// Выполняем очистку результата
							result.clear();
							/**
							 * Если включён режим отладки
							 */
							#if defined(DEBUG_MODE)
								// Записываем ошибку в лог
								awh::log::debug("Zstandard: %s", __PRETTY_FUNCTION__, {buffer, size, level, static_cast <uint16_t> (event)}, awh::log::flag_t::WARNING, "Error during data decompression");
							/**
							 * Если режим отладки не включён
							 */
							#else
								// Записываем ошибку в лог в лог
								awh::log::print("Zstandard: %s", awh::log::flag_t::WARNING, "Error during data decompression");
							#endif
							// Выходим из функции
							return;
						}
						/**
						 * Контекст живёт в памяти потока исполнения и между кадрами не
						 * рушится: заведение его стоит дороже самой распаковки. Снимаем
						 * его лишь при отказе, а на успешном выходе страж отзывается
						 */
						auto guard = driver::makeScopeExit([]() noexcept {
							// Выполняем снятие контекста потока декомпрессии
							driver::zstdContexts().resetDecompress();
						});
						// Резервируем память под результат для снижения числа реаллокаций, не больше допустимого предела выхода
						result.reserve(static_cast <size_t> (::min <uint64_t> (static_cast <uint64_t> (size) * 3, static_cast <uint64_t> (limit))));
						// Выполняем инициализацию потока
						size_t status = ::ZSTD_initDStream(ctx);
						// Если мы получили ошибку инициализации
						if(::ZSTD_isError(status)){
							// Выполняем очистку результата
							result.clear();
							/**
							 * Если включён режим отладки
							 */
							#if defined(DEBUG_MODE)
								// Записываем ошибку в лог
								awh::log::debug("Zstandard: %s", __PRETTY_FUNCTION__, {buffer, size, level, static_cast <uint16_t> (event)}, awh::log::flag_t::WARNING, ::ZSTD_getErrorName(status));
							/**
							 * Если режим отладки не включён
							 */
							#else
								// Записываем ошибку в лог в лог
								awh::log::print("Zstandard: %s", awh::log::flag_t::WARNING, ::ZSTD_getErrorName(status));
							#endif
							// Выходим из функции
							return;
						}
						// Инициализируем переменные смещения в буфере и актуальный размер данных
						size_t offset = 0, actual = 0;
						// Получаем длину итогового буфера данных
						const size_t length = ::ZSTD_DStreamOutSize();
						// Выполняем инициализацию итогового буфера данных
						const auto data = make_unique <char []> (length);
						// Выполняем создание буфера исходящих данных
						ZSTD_outBuffer output = {data.get(), length, 0};
						/**
						 * Выполняем обработку всех входящих данных
						 */
						while(offset < size){
							// Определяем актуальный размер данных
							actual = (((size - offset) > static_cast <size_t> (::ZSTD_DStreamInSize())) ? static_cast <size_t> (::ZSTD_DStreamInSize()) : (size - offset));
							// Выполняем создание буфера данных для входящих сжатых данных
							ZSTD_inBuffer input = {reinterpret_cast <const char *> (buffer) + offset, actual, 0};
							/**
							 * Выполняем обработку до тех пор пока все не обработаем
							 */
							while(input.pos < input.size){
								// Запоминаем положение разбора до захода
								const size_t consumed = input.pos;
								// Сбрасываем позицию буфера
								output.pos = 0;
								// Выполняем декомпрессию полученных данных
								status = ::ZSTD_decompressStream(ctx, &output, &input);
								// Если мы получили ошибку инициализации
								if(::ZSTD_isError(status)){
									// Выполняем очистку результата
									result.clear();
									/**
									 * Если включён режим отладки
									 */
									#if defined(DEBUG_MODE)
										// Записываем ошибку в лог
										awh::log::debug("Zstandard: %s", __PRETTY_FUNCTION__, {buffer, size, level, static_cast <uint16_t> (event)}, awh::log::flag_t::WARNING, ::ZSTD_getErrorName(status));
									/**
									 * Если режим отладки не включён
									 */
									#else
										// Записываем ошибку в лог в лог
										awh::log::print("Zstandard: %s", awh::log::flag_t::WARNING, ::ZSTD_getErrorName(status));
									#endif
									// Выходим из функции
									return;
								}
								// Выполняем формирование полученных данных
								result.insert(result.end(), data.get(), data.get() + output.pos);
								// Если распакованные данные превысили допустимый предел
								if(driver::overflowed(result, "Zstandard", limit)){
									// Выполняем очистку результата
									result.clear();
									// Выходим из функции
									return;
								}
								/**
								 * Заход, не взявший ни октета входа и не выдавший ни октета выхода,
								 * не возьмёт и не выдаст их и впредь: доводы захода те же самые.
								 * Тот же страж стоит у потокового кодека
								 */
								if((input.pos == consumed) && (output.pos == 0)){
									// Выполняем очистку результата
									result.clear();
									/**
									 * Если включён режим отладки
									 */
									#if defined(DEBUG_MODE)
										// Записываем ошибку в лог
										awh::log::debug("Zstandard: %s", __PRETTY_FUNCTION__, {buffer, size, level, static_cast <uint16_t> (event)}, awh::log::flag_t::WARNING, "Error during data decompression");
									/**
									 * Если режим отладки не включён
									 */
									#else
										// Записываем ошибку в лог в лог
										awh::log::print("Zstandard: %s", awh::log::flag_t::WARNING, "Error during data decompression");
									#endif
									// Выходим из функции
									return;
								}
							}
							// Увеличиваем смещение в исходном буфере необработанных данных
							offset += actual;
						}
						/**
						 * Вход исчерпан, но накопленное движком могло не уместиться в выходной
						 * буфер: дожимаем пустой подачей, пока движок продолжает выдавать.
						 * Без этого полный кадр, чей хвост остался при движке, был бы сочтён усечённым
						 */
						if(status != 0){
							// Выполняем создание пустого буфера входящих данных
							ZSTD_inBuffer input = {reinterpret_cast <const char *> (buffer), 0, 0};
							/**
							 * Дожимаем накопленное движком
							 */
							do {
								// Сбрасываем позицию буфера
								output.pos = 0;
								// Выполняем декомпрессию накопленных данных
								status = ::ZSTD_decompressStream(ctx, &output, &input);
								// Если мы получили ошибку декомпрессии
								if(::ZSTD_isError(status)){
									// Выполняем очистку результата
									result.clear();
									/**
									 * Если включён режим отладки
									 */
									#if defined(DEBUG_MODE)
										// Записываем ошибку в лог
										awh::log::debug("Zstandard: %s", __PRETTY_FUNCTION__, {buffer, size, level, static_cast <uint16_t> (event)}, awh::log::flag_t::WARNING, ::ZSTD_getErrorName(status));
									/**
									 * Если режим отладки не включён
									 */
									#else
										// Записываем ошибку в лог в лог
										awh::log::print("Zstandard: %s", awh::log::flag_t::WARNING, ::ZSTD_getErrorName(status));
									#endif
									// Выходим из функции
									return;
								}
								// Выполняем формирование полученных данных
								result.insert(result.end(), data.get(), data.get() + output.pos);
								// Если распакованные данные превысили допустимый предел
								if(driver::overflowed(result, "Zstandard", limit)){
									// Выполняем очистку результата
									result.clear();
									// Выходим из функции
									return;
								}
							/**
							 * Пока кадр не завершён и движок продолжает выдавать накопленное
							 */
							} while((status != 0) && (output.pos > 0));
						}
						/**
						 * Ненулевой ответ движка означает, что кадр не завершён: движок ждёт
						 * продолжения, которого больше нет — вход усечён либо испорчен
						 */
						if(status != 0){
							// Выполняем очистку результата
							result.clear();
							/**
							 * Если включён режим отладки
							 */
							#if defined(DEBUG_MODE)
								// Записываем ошибку в лог
								awh::log::debug("Zstandard: %s", __PRETTY_FUNCTION__, {buffer, size, level, static_cast <uint16_t> (event)}, awh::log::flag_t::WARNING, "Truncated or corrupted data");
							/**
							 * Если режим отладки не включён
							 */
							#else
								// Записываем ошибку в лог в лог
								awh::log::print("Zstandard: %s", awh::log::flag_t::WARNING, "Truncated or corrupted data");
							#endif
						// Если кадр разобран целиком
						} else
							// Кадр разобран целиком - контекст годен под следующий, страж отзывается
							guard.dismiss();
						// Выполняем снятие контекста, коли тот разросся сверх предела
						driver::zstdContexts().trimDecompress(driver::ZSTD_CONTEXT_LIMIT);
					} break;
				}
			/**
			 * Если возникает ошибка
			 */
			} catch(const exception & error) {
				// Выполняем очистку блока с результатом
				result.clear();
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					awh::log::debug("Zstandard: %s", __PRETTY_FUNCTION__, {buffer, size, level, static_cast <uint16_t> (event)}, awh::log::flag_t::CRITICAL, error.what());
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог в лог
					awh::log::print("Zstandard: %s", awh::log::flag_t::CRITICAL, error.what());
				#endif
			}
		}
	}
	/**
	 * @brief Шаблон функции работы с компрессором GZip
	 *
	 * @tparam T сигнатура функции
	 *
	 */
	template <typename T>
	/**
	 * @brief Функция работы с компрессором GZip
	 *
	 * @param buffer буфер данных
	 * @param size   размер данных
	 * @param level  уровень компрессии
	 * @param wbits  размер скользящего окна
	 * @param event  событие выполнения операции
	 * @param result строка куда следует положить результат
	 * @param limit  допустимый предел распакованных данных
	 *
	 */
	static void gzip(const void * buffer, const size_t size, const int32_t level, const int16_t wbits, const compressor::event_t event, T & result, const size_t limit = static_cast <size_t> (AWH_COMPRESSOR_MAX_OUTPUT)) noexcept {
		// Если буфер данных передан
		if((buffer != nullptr) && (size > 0)){
			/**
			 * Выполняем отлов ошибок
			 */
			try {
				// Выполняем очистку блока с результатом
				result.clear();
				// Создаем поток Zip
				z_stream zs{};
				// Инициализируем поля структуры
				zs.zalloc = Z_NULL;
				zs.zfree  = Z_NULL;
				zs.opaque = Z_NULL;
				// Вычисляем размер скользящего окна
				const int32_t windowBits = (wbits + 16);
				/**
				 * Определяем событие выполнения операции
				 */
				switch(static_cast <uint8_t> (event)){
					// Если необходимо выполнить компрессию данных
					case static_cast <uint8_t> (compressor::event_t::ENCODE): {
						// Если поток инициализировать не удалось, выходим
						if(::deflateInit2(&zs, level, Z_DEFLATED, windowBits, MAX_MEM_LEVEL, Z_DEFAULT_STRATEGY) == Z_OK){
							// Гарантируем освобождение потока при любом выходе из области видимости (в т.ч. при исключении)
							auto guard = driver::makeScopeExit([&zs]() noexcept {
								// Выполняем завершение работы с потоком
								::deflateEnd(&zs);
							});
							// Указываем размер входного буфера
							zs.avail_in = static_cast <uInt> (size);
							// Заполняем входные данные буфера
							zs.next_in = reinterpret_cast <Bytef *> (const_cast <void *> (buffer));
							// Оценка максимального размера (включая заголовок и хвост)
							const size_t maxSize = ::deflateBound(&zs, static_cast <uLong> (size));
							// Выделяем память на результирующий буфер
							result.resize(maxSize);
							// Смещение в результирующем буфере
							size_t offset = 0;
							// Результат выполнения компрессии
							int32_t ret = Z_OK;
							/**
							 * Выходное окно движка ограничено его разрядностью, а оценка размера
							 * её превысить может: сжатие ведётся окнами, пока кадр не будет дожат
							 */
							do {
								// Устанавливаем размер выходного окна
								const uInt window = static_cast <uInt> (::min <uint64_t> (static_cast <uint64_t> (maxSize - offset), static_cast <uint64_t> (UINT32_MAX)));
								// Устанавливаем максимальный размер буфера
								zs.avail_out = window;
								// Устанавливаем буфер для получения результата
								zs.next_out = reinterpret_cast <Bytef *> (&result[0] + offset);
								// Выполняем сжатие данных
								ret = ::deflate(&zs, Z_FINISH);
								// Увеличиваем смещение на собранный движком объём
								offset += static_cast <size_t> (window - zs.avail_out);
							/**
							 * Пока кадр не дожат и выходное окно заполняется целиком
							 */
							} while((ret == Z_OK) && (zs.avail_out == 0) && (offset < maxSize));
							// Если мы успешно завершили сжатие
							if(ret == Z_STREAM_END)
								// Корректируем размер результирующего буфера
								result.resize(offset);
							// Если произошла ошибка компрессии
							else {
								// Выполняем очистку буфера данных
								result.clear();
								/**
								 * Если включён режим отладки
								 */
								#if defined(DEBUG_MODE)
									// Записываем ошибку в лог
									awh::log::debug("GZip: %s", __PRETTY_FUNCTION__, {buffer, size, level, wbits, static_cast <uint16_t> (event)}, awh::log::flag_t::WARNING, "Error during data compression");
								/**
								 * Если режим отладки не включён
								 */
								#else
									// Записываем ошибку в лог в лог
									awh::log::print("GZip: %s", awh::log::flag_t::WARNING, "Error during data compression");
								#endif
							}
						// Если поток инициализировать не удалось
						} else {
							/**
							 * Если включён режим отладки
							 */
							#if defined(DEBUG_MODE)
								// Записываем ошибку в лог
								awh::log::debug("GZip: %s", __PRETTY_FUNCTION__, {buffer, size, level, wbits, static_cast <uint16_t> (event)}, awh::log::flag_t::WARNING, "Error initializing compression stream");
							/**
							 * Если режим отладки не включён
							 */
							#else
								// Записываем ошибку в лог в лог
								awh::log::print("GZip: %s", awh::log::flag_t::WARNING, "Error initializing compression stream");
							#endif
						}
					} break;
					// Если необходимо выполнить декомпрессию данных
					case static_cast <uint8_t> (compressor::event_t::DECODE): {
						// Если поток инициализировать не удалось, выходим
						if(::inflateInit2(&zs, windowBits) == Z_OK){
							// Гарантируем освобождение потока при любом выходе из области видимости (в т.ч. при исключении)
							auto guard = driver::makeScopeExit([&zs]() noexcept {
								// Выполняем завершение работы с потоком
								::inflateEnd(&zs);
							});
							// Устанавливаем размер входного буфера
							zs.avail_in = static_cast <uInt> (size);
							// Устанавливаем буфер входящих данных
							zs.next_in = reinterpret_cast <Bytef *> (const_cast <void *> (buffer));
							// Резервируем память под результат для снижения числа реаллокаций, не больше допустимого предела выхода
							result.reserve(static_cast <size_t> (::min <uint64_t> (static_cast <uint64_t> (size) * 3, static_cast <uint64_t> (limit))));
							// Буфер для извлечённых данных
							vector <uint8_t> output(AWH_COMPRESSOR_CHUNK_BUFFER_SIZE, 0);
							// Результат проверки декомпрессии
							int32_t ret = Z_OK;
							// Переменная подсчёта сжатых данных
							size_t produced = 0;
							/**
							 * Выполняем декомпрессию всех данных
							 */
							do {
								// Устанавливаем буфер для получения результата
								zs.next_out = &output[0];
								// Устанавливаем максимальный размер буфера
								zs.avail_out = static_cast <uInt> (output.size());
								// Выполняем декомпрессию данных
								ret = ::inflate(&zs, Z_NO_FLUSH);
								/**
								 * Исчерпание входа без конца потока движок объявляет отсутствием
								 * продвижения на следующем заходе, и звать это порчей нельзя:
								 * кадр недополучен, а не испорчен. Выходим из цикла, чтобы имя
								 * случаю дала проверка конца потока, стоящая ниже
								 */
								if((ret == Z_BUF_ERROR) && (zs.avail_in == 0))
									// Выходим из цикла
									break;
								// Если произошла ошибка декомпрессии
								if((ret != Z_OK) && (ret != Z_STREAM_END)){
									// Выполняем очистку буфера данных
									result.clear();
									/**
									 * Если включён режим отладки
									 */
									#if defined(DEBUG_MODE)
										// Записываем ошибку в лог
										awh::log::debug("GZip: %s", __PRETTY_FUNCTION__, {buffer, size, level, wbits, static_cast <uint16_t> (event)}, awh::log::flag_t::WARNING, "Error during data decompression");
									/**
									 * Если режим отладки не включён
									 */
									#else
										// Записываем ошибку в лог в лог
										awh::log::print("GZip: %s", awh::log::flag_t::WARNING, "Error during data decompression");
									#endif
									// Выходим из функции
									return;
								}
								// Вычисляем количество извлечённых данных
								produced = (output.size() - static_cast <size_t> (zs.avail_out));
								// Если данные извлечены, формируем результирующий буфер
								if(produced > 0){
									// Формируем результирующий буфер бинарных данных
									result.insert(result.end(), &output[0], &output[0] + produced);
									// Если распакованные данные превысили допустимый предел
									if(driver::overflowed(result, "GZip", limit)){
										// Выполняем очистку результата
										result.clear();
										// Выходим из функции
										return;
									}
								}
								/**
								 * Файл gzip по RFC 1952 (раздел 2.2) есть ряд членов, идущих подряд,
								 * и gunzip разбирает его весь. Конец члена при неразобранном входе -
								 * начало следующего: поток заводится заново, и разбор продолжается.
								 * Хвост, членом не являющийся, движок отвергнет как порчу - молча
								 * отбросить его значило бы выдать неполные данные за целые
								 */
								if((ret == Z_STREAM_END) && (zs.avail_in > 0)){
									// Если поток завести заново не удалось
									if(::inflateReset(&zs) != Z_OK){
										// Выполняем очистку результата
										result.clear();
										// Записываем ошибку в лог
										awh::log::print("GZip: %s", awh::log::flag_t::WARNING, "Error initializing decompression stream");
										// Выходим из функции
										return;
									}
									// Продолжаем разбор следующего члена
									ret = Z_OK;
								}
							/**
							 * Если данные ещё не извлечены
							 */
							} while(ret == Z_OK);
							/**
							 * Формат RFC 1952 несёт признак конца потока и контрольную сумму,
							 * поэтому исчерпание входа без конца потока означает усечённый кадр
							 */
							if(ret != Z_STREAM_END){
								// Выполняем очистку результата
								result.clear();
								/**
								 * Если включён режим отладки
								 */
								#if defined(DEBUG_MODE)
									// Записываем ошибку в лог
									awh::log::debug("GZip: %s", __PRETTY_FUNCTION__, {buffer, size, level, wbits, static_cast <uint16_t> (event)}, awh::log::flag_t::WARNING, "Truncated or corrupted data");
								/**
								 * Если режим отладки не включён
								 */
								#else
									// Записываем ошибку в лог в лог
									awh::log::print("GZip: %s", awh::log::flag_t::WARNING, "Truncated or corrupted data");
								#endif
							}
						// Если поток инициализировать не удалось
						} else {
							/**
							 * Если включён режим отладки
							 */
							#if defined(DEBUG_MODE)
								// Записываем ошибку в лог
								awh::log::debug("GZip: %s", __PRETTY_FUNCTION__, {buffer, size, level, wbits, static_cast <uint16_t> (event)}, awh::log::flag_t::WARNING, "Error initializing decompression stream");
							/**
							 * Если режим отладки не включён
							 */
							#else
								// Записываем ошибку в лог в лог
								awh::log::print("GZip: %s", awh::log::flag_t::WARNING, "Error initializing decompression stream");
							#endif
						}
					} break;
				}
			/**
			 * Если возникает ошибка
			 */
			} catch(const exception & error) {
				// Выполняем очистку блока с результатом
				result.clear();
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					awh::log::debug("GZip: %s", __PRETTY_FUNCTION__, {buffer, size, level, wbits, static_cast <uint16_t> (event)}, awh::log::flag_t::CRITICAL, error.what());
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог в лог
					awh::log::print("GZip: %s", awh::log::flag_t::CRITICAL, error.what());
				#endif
			}
		}
	}
	/**
	 * @brief Шаблон функции компрессии/декомпрессии данных в формате Zlib (RFC 1950)
	 *
	 * @tparam T выходной контейнер (например, string или vector <char>)
	 *
	 */
	template <typename T>
	/**
	 * @brief Функция компрессии/декомпрессии данных в формате Zlib (RFC 1950)
	 *
	 * @details Формат: 2-байтовый zlib-заголовок (CMF/FLG) + DEFLATE-поток + 4-байтовая
	 *          контрольная сумма Adler-32. В отличие от GZip не добавляет gzip-заголовок.
	 *
	 * @param buffer буфер входных данных
	 * @param size   размер входных данных
	 * @param level  уровень компрессии
	 * @param wbits  размер скользящего окна
	 * @param event  событие выполнения операции
	 * @param result выходной контейнер
	 * @param limit  допустимый предел распакованных данных
	 *
	 */
	static void zlib(const void * buffer, const size_t size, const int32_t level, const int16_t wbits, const compressor::event_t event, T & result, const size_t limit = static_cast <size_t> (AWH_COMPRESSOR_MAX_OUTPUT)) noexcept {
		// Если буфер данных передан
		if((buffer != nullptr) && (size > 0)){
			/**
			 * Выполняем отлов ошибок
			 */
			try {
				// Выполняем очистку блока с результатом
				result.clear();
				// Создаем поток Zip
				z_stream zs{};
				// Инициализируем поля структуры
				zs.zalloc = Z_NULL;
				zs.zfree  = Z_NULL;
				zs.opaque = Z_NULL;
				// Размер скользящего окна: положительный без +16 → zlib-формат (RFC 1950)
				const int32_t windowBits = static_cast <int32_t> (wbits);
				/**
				 * Определяем событие выполнения операции
				 */
				switch(static_cast <uint8_t> (event)){
					// Если необходимо выполнить компрессию данных
					case static_cast <uint8_t> (compressor::event_t::ENCODE): {
						// Если поток инициализировать не удалось, выходим
						if(::deflateInit2(&zs, level, Z_DEFLATED, windowBits, MAX_MEM_LEVEL, Z_DEFAULT_STRATEGY) == Z_OK){
							// Гарантируем освобождение потока при любом выходе из области видимости (в т.ч. при исключении)
							auto guard = driver::makeScopeExit([&zs]() noexcept {
								// Выполняем завершение работы с потоком
								::deflateEnd(&zs);
							});
							// Указываем размер входного буфера
							zs.avail_in = static_cast <uInt> (size);
							// Заполняем входные данные буфера
							zs.next_in = reinterpret_cast <Bytef *> (const_cast <void *> (buffer));
							// Оценка максимального размера (включая zlib-заголовок и Adler-32)
							const size_t maxSize = ::deflateBound(&zs, static_cast <uLong> (size));
							// Выделяем память на результирующий буфер
							result.resize(maxSize);
							// Смещение в результирующем буфере
							size_t offset = 0;
							// Результат выполнения компрессии
							int32_t ret = Z_OK;
							/**
							 * Выходное окно движка ограничено его разрядностью, а оценка размера
							 * её превысить может: сжатие ведётся окнами, пока кадр не будет дожат
							 */
							do {
								// Устанавливаем размер выходного окна
								const uInt window = static_cast <uInt> (::min <uint64_t> (static_cast <uint64_t> (maxSize - offset), static_cast <uint64_t> (UINT32_MAX)));
								// Указываем размер выходного буфера
								zs.avail_out = window;
								// Заполняем буфер выходными данными
								zs.next_out = reinterpret_cast <Bytef *> (&result[0] + offset);
								// Выполняем компрессию данных
								ret = ::deflate(&zs, Z_FINISH);
								// Увеличиваем смещение на собранный движком объём
								offset += static_cast <size_t> (window - zs.avail_out);
							/**
							 * Пока кадр не дожат и выходное окно заполняется целиком
							 */
							} while((ret == Z_OK) && (zs.avail_out == 0) && (offset < maxSize));
							// Если компрессия данных выполнена
							if(ret == Z_STREAM_END)
								// Устанавливаем реальный размер результирующего буфера
								result.resize(offset);
							// Если компрессия данных не выполнена
							else {
								// Выполняем очистку результата
								result.clear();
								/**
								 * Если включён режим отладки
								 */
								#if defined(DEBUG_MODE)
									// Записываем ошибку в лог
									awh::log::debug("Zlib: %s", __PRETTY_FUNCTION__, {buffer, size, level, wbits, static_cast <uint16_t> (event)}, awh::log::flag_t::WARNING, "Error during data compression");
								/**
								 * Если режим отладки не включён
								 */
								#else
									// Записываем ошибку в лог в лог
									awh::log::print("Zlib: %s", awh::log::flag_t::WARNING, "Error during data compression");
								#endif
							}
						/**
						 * Если инициализация не удалась
						 */
						} else {
							/**
							 * Если включён режим отладки
							 */
							#if defined(DEBUG_MODE)
								// Записываем ошибку в лог
								awh::log::debug("Zlib: %s", __PRETTY_FUNCTION__, {buffer, size, level, wbits, static_cast <uint16_t> (event)}, awh::log::flag_t::WARNING, "Error initializing compression stream");
							/**
							 * Если режим отладки не включён
							 */
							#else
								// Записываем ошибку в лог в лог
								awh::log::print("Zlib: %s", awh::log::flag_t::WARNING, "Error initializing compression stream");
							#endif
						}
					} break;
					// Если необходимо выполнить декомпрессию данных
					case static_cast <uint8_t> (compressor::event_t::DECODE): {
						// Инициализируем поток для декомпрессии
						if(::inflateInit2(&zs, windowBits) == Z_OK){
							// Гарантируем освобождение потока при любом выходе из области видимости (в т.ч. при исключении)
							auto guard = driver::makeScopeExit([&zs]() noexcept {
								// Выполняем завершение работы с потоком
								::inflateEnd(&zs);
							});
							// Указываем размер входного буфера
							zs.avail_in = static_cast <uInt> (size);
							// Заполняем входные данные буфера
							zs.next_in = reinterpret_cast <Bytef *> (const_cast <void *> (buffer));
							// Резервируем память под результат для снижения числа реаллокаций, не больше допустимого предела выхода
							result.reserve(static_cast <size_t> (::min <uint64_t> (static_cast <uint64_t> (size) * 3, static_cast <uint64_t> (limit))));
							// Создаём временный буфер данных
							vector <Bytef> data(AWH_COMPRESSOR_CHUNK_BUFFER_SIZE, 0);
							// Переменная результата
							int32_t ret = Z_OK;
							/**
							 * Выполняем декомпрессию данных
							 */
							do {
								// Указываем размер выходного буфера
								zs.avail_out = static_cast <uInt> (data.size());
								// Заполняем буфер выходными данными
								zs.next_out = &data[0];
								// Выполняем декомпрессию данных
								ret = ::inflate(&zs, Z_NO_FLUSH);
								/**
								 * Исчерпание входа без конца потока движок объявляет отсутствием
								 * продвижения на следующем заходе, и звать это порчей нельзя:
								 * кадр недополучен, а не испорчен. Выходим из цикла, чтобы имя
								 * случаю дала проверка конца потока, стоящая ниже
								 */
								if((ret == Z_BUF_ERROR) && (zs.avail_in == 0))
									// Выходим из цикла
									break;
								// Если возникает ошибка
								if((ret != Z_OK) && (ret != Z_STREAM_END)){
									// Выполняем очистку результата
									result.clear();
									/**
									 * Если включён режим отладки
									 */
									#if defined(DEBUG_MODE)
										// Записываем ошибку в лог
										awh::log::debug("Zlib: %s", __PRETTY_FUNCTION__, {buffer, size, level, wbits, static_cast <uint16_t> (event)}, awh::log::flag_t::WARNING, "Error during data decompression");
									/**
									 * Если режим отладки не включён
									 */
									#else
										// Записываем ошибку в лог в лог
										awh::log::print("Zlib: %s", awh::log::flag_t::WARNING, "Error during data decompression");
									#endif
									// Выходим из функции
									return;
								}
								// Вычисляем количество декомпрессированных данных
								const size_t produced = (data.size() - static_cast <size_t> (zs.avail_out));
								// Если декомпрессировано хоть что-то
								if(produced > 0){
									// Получаем буфер данных
									const char * chunk = reinterpret_cast <const char *> (&data[0]);
									// Добавляем декомпрессированные данные в результат
									result.insert(result.end(), chunk, chunk + produced);
									// Если распакованные данные превысили допустимый предел
									if(driver::overflowed(result, "Zlib", limit)){
										// Выполняем очистку результата
										result.clear();
										// Выходим из функции
										return;
									}
								}
							/**
							 * Пока нет конца потока
							 */
							} while(ret == Z_OK);
							/**
							 * Формат RFC 1950 несёт признак конца потока и контрольную сумму,
							 * поэтому исчерпание входа без конца потока означает усечённый кадр
							 */
							if(ret != Z_STREAM_END){
								// Выполняем очистку результата
								result.clear();
								/**
								 * Если включён режим отладки
								 */
								#if defined(DEBUG_MODE)
									// Записываем ошибку в лог
									awh::log::debug("Zlib: %s", __PRETTY_FUNCTION__, {buffer, size, level, wbits, static_cast <uint16_t> (event)}, awh::log::flag_t::WARNING, "Truncated or corrupted data");
								/**
								 * Если режим отладки не включён
								 */
								#else
									// Записываем ошибку в лог в лог
									awh::log::print("Zlib: %s", awh::log::flag_t::WARNING, "Truncated or corrupted data");
								#endif
							}
						/**
						 * Если инициализация не удалась
						 */
						} else {
							/**
							 * Если включён режим отладки
							 */
							#if defined(DEBUG_MODE)
								// Записываем ошибку в лог
								awh::log::debug("Zlib: %s", __PRETTY_FUNCTION__, {buffer, size, level, wbits, static_cast <uint16_t> (event)}, awh::log::flag_t::WARNING, "Error initializing decompression stream");
							/**
							 * Если режим отладки не включён
							 */
							#else
								// Записываем ошибку в лог в лог
								awh::log::print("Zlib: %s", awh::log::flag_t::WARNING, "Error initializing decompression stream");
							#endif
						}
					} break;
				}
			/**
			 * Если возникает ошибка
			 */
			} catch(const exception & error) {
				// Выполняем очистку блока с результатом
				result.clear();
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					awh::log::debug("Zlib: %s", __PRETTY_FUNCTION__, {buffer, size, level, wbits, static_cast <uint16_t> (event)}, awh::log::flag_t::CRITICAL, error.what());
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог в лог
					awh::log::print("Zlib: %s", awh::log::flag_t::CRITICAL, error.what());
				#endif
			}
		}
	}
	/**
	 * @brief Шаблон функции компрессии/декомпрессии данных в формате raw deflate
	 *
	 * @tparam T выходной контейнер (например, string или vector <char>)
	 *
	 */
	template <typename T>
	/**
	 * @brief Функция компрессии/декомпрессии данных в формате raw deflate
	 *
	 * @details Поддерживает два режима:
	 *           - streaming == false: каждый вызов независим (контекст создаётся и уничтожается внутри).
	 *           - streaming == true:  контекст (z_stream) переиспользуется между вызовами (должен быть проинициализирован извне).
	 *
	 * @details Для WebSocket:
	 *           - streaming = true  → permessage-deflate с context takeover.
	 *           - streaming = false → permessage-deflate без context takeover (каждое сообщение независимо).
	 *
	 * @param buffer    буфер входных данных
	 * @param size      размер входных данных
	 * @param level     уровень компрессии
	 * @param wbits     размер скользящего окна
	 * @param streaming флаг потокового режима (переиспользование контекста)
	 * @param stream    объект потока zlib
	 * @param event     событие выполнения операции
	 * @param result    выходной контейнер
	 * @param limit     допустимый предел распакованных данных
	 *
	 */
	static void deflate(const void * buffer, const size_t size, const int32_t level, const int16_t wbits, const bool streaming, z_stream & stream, const compressor::event_t event, T & result, const size_t limit = static_cast <size_t> (AWH_COMPRESSOR_MAX_OUTPUT)) noexcept {
		// Если буфер данных передан
		if((buffer != nullptr) && (size > 0)){
			/**
			 * Выполняем отлов ошибок
			 */
			try {
				// Выполняем очистку блока с результатом
				result.clear();
				// Локальный поток (если не streaming)
				z_stream local{};
				// Создаем поток Zip
				z_stream * zs = (streaming ? &stream : &local);
				/**
				 * Создаём выходной буфер. Верхний предел заведён затем, чтобы крупное
				 * сообщение не оплачивало заполнение нулями буфера в два своих размера:
				 * оба цикла ниже наращивают буфер сами, как только его перестаёт хватать
				 */
				vector <Bytef> output(::min <size_t> (::max <size_t> (0xFF, size * 2), (AWH_COMPRESSOR_CHUNK_BUFFER_SIZE * 4)));
				// Потолок роста рабочего буфера: результат копится отдельно, и буфер нужен лишь для реже зовущих движок заходов
				constexpr size_t WORKING_LIMIT = (AWH_COMPRESSOR_CHUNK_BUFFER_SIZE * 64);
				// Результат проверки декомпрессии
				int32_t ret = Z_OK;
				// Признак доведённого до конца сообщения
				bool completed = false;
				/**
				 * Определяем событие выполнения операции
				 */
				switch(static_cast <uint8_t> (event)){
					// Если необходимо выполнить компрессию данных
					case static_cast <uint8_t> (compressor::event_t::ENCODE): {
						// Если не используется streaming
						if(!streaming){
							// Инициализируем локальный поток для компрессии
							local.zalloc = Z_NULL;
							local.zfree  = Z_NULL;
							local.opaque = Z_NULL;
							// Инициализируем поток для компрессии
							ret = ::deflateInit2(&local, level, Z_DEFLATED, static_cast <int32_t> (-1 * wbits), MAX_MEM_LEVEL, Z_DEFAULT_STRATEGY);
							// Если инициализация не удалась, выходим
							if(ret != Z_OK){
								/**
								 * Если включён режим отладки
								 */
								#if defined(DEBUG_MODE)
									// Записываем ошибку в лог
									awh::log::debug("Deflate: %s", __PRETTY_FUNCTION__, {buffer, size, level, wbits, streaming, static_cast <uint16_t> (event)}, awh::log::flag_t::WARNING, "Error initializing compression stream");
								/**
								 * Если режим отладки не включён
								 */
								#else
									// Записываем ошибку в лог в лог
									awh::log::print("Deflate: %s", awh::log::flag_t::WARNING, "Error initializing compression stream");
								#endif
								// Выходим из функции
								return;
							}
						}
						// Гарантируем освобождение локального потока при любом выходе (в т.ч. при исключении), кроме streaming-режима
						auto guard = driver::makeScopeExit([&local, &stream, streaming, &completed]() noexcept {
							// Если не используется streaming
							if(!streaming)
								// Выполняем завершение работы с локальным потоком
								::deflateEnd(&local);
							/**
							 * Переиспользуемый контекст остаётся жить дальше, поэтому недоведённое
							 * до конца сообщение обязано быть с него снято: иначе следующее сжатие
							 * продолжило бы поток с середины брошенного
							 */
							else if(!completed)
								// Выполняем сброс переиспользуемого потока к исходному состоянию
								::deflateReset(&stream);
						});
						// Устанавливаем размер входных данных
						zs->avail_in = static_cast <uInt> (size);
						// Устанавливаем буфер входящих данных
						zs->next_in = reinterpret_cast <Bytef *> (const_cast <void *> (buffer));
						// Резервируем память под результат для снижения числа реаллокаций
						result.reserve(size);
						// Переменная подсчёта сжатых данных
						size_t produced = 0;
						/**
						 * Сжатие основного тела (без flush)
						 */
						while(zs->avail_in > 0){
							// Устанавливаем выходной буфер данных
							zs->next_out = &output[0];
							// Устанавливаем размер выходного буфера данных
							zs->avail_out = static_cast <uInt> (output.size());
							// Выполняем сжатие данных
							ret = ::deflate(zs, Z_NO_FLUSH);
							// Если возникает ошибка
							if(ret != Z_OK){
								// Выполняем очистку блока с результатом
								result.clear();
								/**
								 * Если включён режим отладки
								 */
								#if defined(DEBUG_MODE)
									// Записываем ошибку в лог
									awh::log::debug("Deflate: %s", __PRETTY_FUNCTION__, {buffer, size, level, wbits, streaming, static_cast <uint16_t> (event)}, awh::log::flag_t::WARNING, "Error during data compression");
								/**
								 * Если режим отладки не включён
								 */
								#else
									// Записываем ошибку в лог в лог
									awh::log::print("Deflate: %s", awh::log::flag_t::WARNING, "Error during data compression");
								#endif
								// Выходим из функции
								return;
							}
							// Вычисляем количество сжатых данных
							produced = (output.size() - static_cast <size_t> (zs->avail_out));
							// Если сжато хоть что-то
							if(produced > 0)
								// Добавляем сжатые данные в результат
								result.insert(result.end(), &output[0], &output[0] + produced);
							/**
							 * Рабочий буфер растёт лишь затем, чтобы реже звать движок, и рост его
							 * режется потолком: без потолка буфер удваивался на каждом заполнении и
							 * следовал за результатом по пятам, добавляя к пику памяти ещё столько же.
							 * Результат копится отдельно, и расти сверх потолка буферу незачем
							 */
							if((zs->avail_out == 0) && (output.size() < WORKING_LIMIT))
								// Увеличиваем размер выходного буфера, не выходя за потолок
								output.resize(::min <size_t> (output.size() * 2, WORKING_LIMIT));
						}
						/**
						 * Завершение сообщения: один Z_SYNC_FLUSH
						 */
						do {
							// Устанавливаем выходной буфер данных
							zs->next_out = &output[0];
							// Устанавливаем размер выходного буфера данных
							zs->avail_out = static_cast <uInt> (output.size());
							// Выполняем сжатие данных
							ret = ::deflate(zs, Z_SYNC_FLUSH);
							// Если возникает ошибка
							if(ret != Z_OK){
								// Выполняем очистку блока с результатом
								result.clear();
								/**
								 * Если включён режим отладки
								 */
								#if defined(DEBUG_MODE)
									// Записываем ошибку в лог
									awh::log::debug("Deflate: %s", __PRETTY_FUNCTION__, {buffer, size, level, wbits, streaming, static_cast <uint16_t> (event)}, awh::log::flag_t::WARNING, "Error during data compression");
								/**
								 * Если режим отладки не включён
								 */
								#else
									// Записываем ошибку в лог в лог
									awh::log::print("Deflate: %s", awh::log::flag_t::WARNING, "Error during data compression");
								#endif
								// Выходим из функции
								return;
							}
							// Вычисляем количество сжатых данных
							produced = (output.size() - static_cast <size_t> (zs->avail_out));
							// Если сжато хоть что-то
							if(produced > 0)
								// Добавляем сжатые данные в результат
								result.insert(result.end(), &output[0], &output[0] + produced);
							/**
							 * Рабочий буфер растёт лишь затем, чтобы реже звать движок, и рост его
							 * режется потолком: без потолка буфер удваивался на каждом заполнении и
							 * следовал за результатом по пятам, добавляя к пику памяти ещё столько же.
							 * Результат копится отдельно, и расти сверх потолка буферу незачем
							 */
							if((zs->avail_out == 0) && (output.size() < WORKING_LIMIT))
								// Увеличиваем размер выходного буфера, не выходя за потолок
								output.resize(::min <size_t> (output.size() * 2, WORKING_LIMIT));
						/**
						 * Пока выходной буфер полностью заполнен
						 */
						} while(zs->avail_out == 0);
						// Отмечаем сообщение доведённым до конца
						completed = true;
					} break;
					// Если необходимо выполнить декомпрессию данных
					case static_cast <uint8_t> (compressor::event_t::DECODE): {
						// Если не используется streaming
						if(!streaming){
							// Инициализируем локальный поток для декомпрессии
							local.zalloc = Z_NULL;
							local.zfree  = Z_NULL;
							local.opaque = Z_NULL;
							// Инициализируем поток для декомпрессии
							ret = ::inflateInit2(&local, static_cast <int32_t> (-1 * wbits));
							// Если инициализация не удалась, выходим
							if(ret != Z_OK){
								/**
								 * Если включён режим отладки
								 */
								#if defined(DEBUG_MODE)
									// Записываем ошибку в лог
									awh::log::debug("Deflate: %s", __PRETTY_FUNCTION__, {buffer, size, level, wbits, streaming, static_cast <uint16_t> (event)}, awh::log::flag_t::WARNING, "Error initializing decompression stream");
								/**
								 * Если режим отладки не включён
								 */
								#else
									// Записываем ошибку в лог в лог
									awh::log::print("Deflate: %s", awh::log::flag_t::WARNING, "Error initializing decompression stream");
								#endif
								// Выходим из функции
								return;
							}
						}
						// Гарантируем освобождение локального потока при любом выходе (в т.ч. при исключении), кроме streaming-режима
						auto guard = driver::makeScopeExit([&local, &stream, streaming, &completed]() noexcept {
							// Если не используется streaming
							if(!streaming)
								// Выполняем завершение работы с локальным потоком
								::inflateEnd(&local);
							/**
							 * Переиспользуемый контекст остаётся жить дальше, поэтому недоведённое
							 * до конца сообщение обязано быть с него снято: иначе следующая распаковка
							 * продолжила бы поток с середины брошенного
							 */
							else if(!completed)
								// Выполняем сброс переиспользуемого потока к исходному состоянию
								::inflateReset(&stream);
						});
						// Устанавливаем размер входных данных
						zs->avail_in = static_cast <uInt> (size);
						// Устанавливаем буфер входящих данных
						zs->next_in = reinterpret_cast <Bytef *> (const_cast <void *> (buffer));
						// Резервируем память под результат для снижения числа реаллокаций, не больше допустимого предела выхода
						result.reserve(static_cast <size_t> (::min <uint64_t> (static_cast <uint64_t> (size) * 3, static_cast <uint64_t> (limit))));
						// Переменная подсчёта декомпрессированных данных
						size_t produced = 0;
						// Признак остановки разбора на законной границе: перед заголовком блока либо на конце потока
						bool boundary = false;
						// Признак конца потока (BFINAL), пришедшегося ровно на последний октет входа
						bool ended = false;
						/**
						 * Декомпрессия данных
						 */
						do {
							// Устанавливаем выходной буфер данных
							zs->next_out = &output[0];
							// Устанавливаем размер выходного буфера данных
							zs->avail_out = static_cast <uInt> (output.size());
							// Запоминаем остаток неразобранного входа до захода
							const uInt remaining = zs->avail_in;
							// inflate игнорирует flush — всегда Z_NO_FLUSH
							ret = ::inflate(zs, Z_NO_FLUSH);
							/**
							 * Заполнение выходного буфера ровно по краю уводит работу на ещё один
							 * заход: вход к тому времени съеден, и движок отвечает Z_BUF_ERROR -
							 * продвижения нет, потому что и делать больше нечего. Отказом это не
							 * является, и у потокового кодека тот же код уже допущен. Кадр raw
							 * DEFLATE конца потока не несёт вовсе (RFC 7692), так что выход по
							 * исчерпании работы здесь законен - при условии, что разбор встал на
							 * границе блока: это сверяется ниже, по выходе из цикла.
							 * Допускается один лишь этот случай: тот же код с неразобранным
							 * входом означает, что движок дальше не идёт, а данные ещё есть, -
							 * сообщение недоведено, и объявлять его законченным нельзя, иначе
							 * переиспользуемый контекст остался бы с брошенным потоком внутри
							 */
							// Если возникает ошибка
							if((ret != Z_OK) && (ret != Z_STREAM_END) && !((ret == Z_BUF_ERROR) && (zs->avail_in == 0))){
								// Выполняем очистку блока с результатом
								result.clear();
								/**
								 * Если включён режим отладки
								 */
								#if defined(DEBUG_MODE)
									// Записываем ошибку в лог
									awh::log::debug("Deflate: %s", __PRETTY_FUNCTION__, {buffer, size, level, wbits, streaming, static_cast <uint16_t> (event)}, awh::log::flag_t::WARNING, "Error during data decompression");
								/**
								 * Если режим отладки не включён
								 */
								#else
									// Записываем ошибку в лог в лог
									awh::log::print("Deflate: %s", awh::log::flag_t::WARNING, "Error during data decompression");
								#endif
								// Выходим из функции
								return;
							}
							// Вычисляем количество декомпрессированных данных
							produced = (output.size() - static_cast <size_t> (zs->avail_out));
							// Если декомпрессировано хоть что-то
							if(produced > 0){
								// Добавляем декомпрессированные данные в результат
								result.insert(result.end(), &output[0], &output[0] + produced);
								// Если распакованные данные превысили допустимый предел
								if(driver::overflowed(result, "Deflate", limit)){
									// Выполняем очистку результата
									result.clear();
									// Выходим из функции
									return;
								}
							}
							/**
							 * Рабочий буфер растёт лишь затем, чтобы реже звать движок, и рост его
							 * режется потолком: без потолка буфер удваивался на каждом заполнении и
							 * следовал за результатом по пятам, добавляя к пику памяти ещё столько же.
							 * Результат копится отдельно, и расти сверх потолка буферу незачем
							 */
							if((zs->avail_out == 0) && (output.size() < WORKING_LIMIT))
								// Увеличиваем размер выходного буфера, не выходя за потолок
								output.resize(::min <size_t> (output.size() * 2, WORKING_LIMIT));
							/**
							 * Движок отмечает в data_type (128) остановку перед заголовком очередного
							 * блока. Сообщение по RFC 7692 кончается пустым хранимым блоком (хвост
							 * 00 00 FF FF), после которого разбор и стоит на такой границе.
							 * Признак снимается лишь с захода, который продвинулся: холостой заход
							 * состояния не меняет, но движок в начале всякого захода переводит TYPE
							 * в TYPEDO, и признак на холостом заходе пропадает при той же границе -
							 * а холостым бывает как раз заход после выхода, вставшего ровно по краю
							 */
							if((ret == Z_STREAM_END) || (zs->avail_in != remaining) || (produced > 0)){
								// Снимаем признак остановки на границе блока
								boundary = ((ret == Z_STREAM_END) || ((zs->data_type & 128) != 0));
								// Снимаем признак конца потока, пришедшегося на исчерпание входа
								ended = ((ret == Z_STREAM_END) && (zs->avail_in == 0));
							}
							/**
							 * Блок с BFINAL = 1 закрывает поток движка, но не сообщение: RFC 7692
							 * (раздел 7.2.3.4) разбирает такое сообщение как законное, и за блоком
							 * следуют ещё октеты. Раздел 7.2.2 при этом требует разбирать каждое
							 * следующее сообщение с тем же окном LZ77. Поток поэтому заводится
							 * заново, но с прежним окном: без этого переиспользуемый контекст
							 * остался бы в состоянии конца и на всякое следующее сообщение отвечал
							 * бы пустым результатом, а хвост текущего не был бы разобран вовсе
							 */
							if(ret == Z_STREAM_END){
								// Длина окна LZ77 разобранного потока
								uInt length = 0;
								// Буфер под окно LZ77 наибольшего допустимого размера
								vector <Bytef> window(static_cast <size_t> (1) << MAX_WBITS);
								// Если окно не удалось перенести в заведённый заново поток
								if((::inflateGetDictionary(zs, window.data(), &length) != Z_OK) || (::inflateReset(zs) != Z_OK) || ((length > 0) && (::inflateSetDictionary(zs, window.data(), length) != Z_OK))){
									// Выполняем очистку блока с результатом
									result.clear();
									// Записываем ошибку в лог
									awh::log::print("Deflate: %s", awh::log::flag_t::WARNING, "Sliding window cannot be carried over the final block");
									// Выходим из функции
									return;
								}
								// Продолжаем разбор оставшихся октетов сообщения, если они есть
								ret = Z_OK;
							}
						/**
						 * Пока есть входные данные либо выходной буфер полон: движок мог
						 * упереться в место как раз на исчерпании входа, и накопленное осталось бы при нём
						 */
						} while((ret == Z_OK) && ((zs->avail_in > 0) || (zs->avail_out == 0)));
						/**
						 * Сообщение признаётся целым в одном из двух случаев. Первый - поток
						 * закрыт блоком с BFINAL ровно на последнем октете входа: конец задан
						 * самим форматом, так кончается и выход потокового сжатия. Второй -
						 * разбор встал на границе блока, а вход кончается хвостом 00 00 FF FF,
						 * который принимающая сторона обязана дописать к сообщению (RFC 7692,
						 * раздел 7.2.2). Одна лишь граница блока ничего не доказывает: хранимые
						 * блоки выровнены по октету, и срез ровно по их краю вставал бы на
						 * границу, выдавая обрывок за целое сообщение. Неотличимым остаётся лишь
						 * срез ровно по промежуточному Z_SYNC_FLUSH отправителя - он кончается
						 * тем же хвостом
						 */
						const bool tail = ((size >= 4) && (::memcmp(reinterpret_cast <const uint8_t *> (buffer) + (size - 4), "\x00\x00\xFF\xFF", 4) == 0));
						// Если сообщение не признано целым
						if(!ended && !(boundary && tail)){
							// Выполняем очистку блока с результатом
							result.clear();
							// Записываем ошибку в лог
							awh::log::print("Deflate: %s", awh::log::flag_t::WARNING, "Incomplete message: neither a final block nor a 00 00 FF FF tail at a block boundary");
							// Выходим из функции
							return;
						}
						// Отмечаем сообщение доведённым до конца
						completed = true;
					} break;
				}
			/**
			 * Если возникает ошибка
			 */
			} catch(const exception & error) {
				// Выполняем очистку блока с результатом
				result.clear();
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					awh::log::debug("Deflate: %s", __PRETTY_FUNCTION__, {buffer, size, level, wbits, streaming, static_cast <uint16_t> (event)}, awh::log::flag_t::CRITICAL, error.what());
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог в лог
					awh::log::print("Deflate: %s", awh::log::flag_t::CRITICAL, error.what());
				#endif
			}
		}
	}
};

/**
 * @brief Конструктор структуры "BufferDeflate"
 *
 */
awh::compressor::Block::BufferDeflate::BufferDeflate() noexcept :
 compress(nullptr), decompress(nullptr) {}

/**
 * @brief Конструктор структуры "Takeover"
 *
 */
awh::compressor::Block::Takeover::Takeover() noexcept :
 compress(false), decompress(false) {}

/**
 * @brief Конструктор структуры "Window"
 *
 */
awh::compressor::Block::Window::Window() noexcept : wbits(0) {}

/**
 * @brief Конструктор структуры "Deflate"
 *
 */
awh::compressor::Block::Deflate::Deflate() noexcept : wbits(0) {}

/**
 * @brief Метод установки уровня компрессии
 *
 * @param level уровень компрессии
 *
 */
void awh::compressor::Block::level(const level_t level) noexcept {
	/**
	 * Определяем переданный уровень компрессии
	 */
	switch(static_cast <uint8_t> (level)){
		// Выполняем установку максимального уровня компрессии
		case static_cast <uint8_t> (level_t::BEST): {
			// Выполняем установку максимальной степени сжатия Lz4
			this->_level[0] = LZ4HC_CLEVEL_MAX;
			// Выполняем установку уровня компрессии семейства Zlib (GZip, Zlib, Deflate)
			this->_level[1] = Z_BEST_COMPRESSION;
			// Выполняем установку уровня максимальной компрессии Zstandard
			this->_level[2] = static_cast <uint32_t> (::ZSTD_maxCLevel());
			// Выполняем установку уровня компрессии Lizard
			this->_level[3] = LIZARD_MAX_CLEVEL;
			// Выполняем установку уровня компрессии Lion (Density) — самый сильный алгоритм
			this->_level[4] = DENSITY_ALGORITHM_LION;
			// Выполняем установку качества компрессии Brotli
			this->_level[5] = BROTLI_MAX_QUALITY;
			// Выполняем установку пресета компрессии LZMA
			this->_level[6] = 9;
			// Выполняем установку размера рабочего блока BZip2
			this->_level[7] = 9;
		} break;
		// Выполняем установку уровня компрессии на максимальную производительность
		case static_cast <uint8_t> (level_t::SPEED): {
			// Выполняем установку ускорения Lz4 (отрицательный уровень задаёт ускорение)
			this->_level[0] = -2;
			// Выполняем установку уровня компрессии семейства Zlib (GZip, Zlib, Deflate)
			this->_level[1] = Z_BEST_SPEED;
			// Выполняем установку уровня минимальной компрессии Zstandard
			this->_level[2] = 1;
			// Выполняем установку уровня компрессии Lizard
			this->_level[3] = LIZARD_MIN_CLEVEL;
			// Выполняем установку уровня компрессии Chameleon (Density) — самый быстрый алгоритм
			this->_level[4] = DENSITY_ALGORITHM_CHAMELEON;
			// Выполняем установку качества компрессии Brotli
			this->_level[5] = BROTLI_MIN_QUALITY;
			// Выполняем установку пресета компрессии LZMA
			this->_level[6] = 1;
			// Выполняем установку размера рабочего блока BZip2
			this->_level[7] = 1;
		} break;
		// Выполняем установку нормального уровня компрессии
		case static_cast <uint8_t> (level_t::NORMAL): {
			// Выполняем установку уровня компрессии Lz4 по умолчанию
			this->_level[0] = 0;
			// Выполняем установку уровня компрессии семейства Zlib (GZip, Zlib, Deflate)
			this->_level[1] = Z_DEFAULT_COMPRESSION;
			// Выполняем установку уровня компрессии Zstandard по умолчанию
			this->_level[2] = ZSTD_CLEVEL_DEFAULT;
			// Выполняем установку уровня компрессии Lizard
			this->_level[3] = LIZARD_DEFAULT_CLEVEL;
			// Выполняем установку уровня компрессии Cheetah (Density) — сбалансированный алгоритм
			this->_level[4] = DENSITY_ALGORITHM_CHEETAH;
			// Выполняем установку качества компрессии Brotli
			this->_level[5] = 5;
			// Выполняем установку пресета компрессии LZMA
			this->_level[6] = LZMA_PRESET_DEFAULT;
			// Выполняем установку размера рабочего блока BZip2
			this->_level[7] = 5;
		} break;
	}
	/**
	 * Переиспользуемый контекст компрессии держит уровень внутри себя: он был задан
	 * при заведении контекста, и смена таблицы сама по себе его не меняет. Движок
	 * умеет подменять параметры на живом потоке — новый уровень вступит в силу со
	 * следующего сообщения, а накопленное к этому времени выдавливается движком
	 */
	if(this->_deflate.takeover.compress.load(std::memory_order_acquire)){
		// Выполняем подмену параметров живого контекста компрессии
		const int32_t ret = ::deflateParams(&this->_deflate.buffer.compress->stream, this->_level[1].load(std::memory_order_acquire), Z_DEFAULT_STRATEGY);
		// Если подменить параметры не удалось
		if(ret != Z_OK){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				awh::log::debug("Deflate stream parameters are not changed", __PRETTY_FUNCTION__, {static_cast <uint16_t> (level)}, awh::log::flag_t::WARNING);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				awh::log::print("Deflate stream parameters are not changed", awh::log::flag_t::WARNING);
			#endif
		}
	}
}
/**
 * @brief Метод установки размера скользящего окна Zlib
 *
 * @param wbits размер скользящего окна
 *
 */
void awh::compressor::Block::wbitsZlib(const int16_t wbits) noexcept {
	/**
	 * Нижняя граница — девять по тому же доводу, что и у GZip: сжатие с окном в
	 * восемь разрядов движок заводит, но поднимает окно до девяти молча, а разбор
	 * тем же значением получившийся поток уже не берёт
	 */
	// Если размер скользящего окна лежит вне допустимого промежутка
	if((wbits < 9) || (wbits > MAX_WBITS)){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			awh::log::debug("Zlib window bits are out of range", __PRETTY_FUNCTION__, {wbits}, awh::log::flag_t::WARNING);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			awh::log::print("Zlib window bits are out of range", awh::log::flag_t::WARNING);
		#endif
		// Выходим из функции, оставляя прежнее значение
		return;
	}
	// Устанавливаем размер скользящего окна Zlib
	this->_zlib.wbits = wbits;
}
/**
 * @brief Метод установки размера скользящего окна GZip
 *
 * @param wbits размер скользящего окна
 *
 */
void awh::compressor::Block::wbitsGZip(const int16_t wbits) noexcept {
	/**
	 * Нижняя граница — девять, а не восемь: окно в восемь разрядов движок не заводит
	 * ни «сырым» потоком, ни потоком с заголовком gzip, а у формата zlib заводит
	 * сжатие, но поднимает окно до девяти молча - и разбор тем же значением
	 * получившийся поток уже не берёт. Восьмёрка, словом, не работает нигде
	 */
	// Если размер скользящего окна лежит вне допустимого промежутка
	if((wbits < 9) || (wbits > MAX_WBITS)){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			awh::log::debug("GZip window bits are out of range", __PRETTY_FUNCTION__, {wbits}, awh::log::flag_t::WARNING);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			awh::log::print("GZip window bits are out of range", awh::log::flag_t::WARNING);
		#endif
		// Выходим из функции, оставляя прежнее значение
		return;
	}
	// Устанавливаем размер скользящего окна GZip
	this->_gzip.wbits = wbits;
}
/**
 * @brief Метод установки размера скользящего окна Deflate
 *
 * @param wbits размер скользящего окна
 * @return      результат установки размера
 *
 */
bool awh::compressor::Block::wbitsDeflate(const int16_t wbits) noexcept {
	// Переменная результата
	bool result = false;
	/**
	 * Значение вне допустимого промежутка отвергается до записи: иначе отказ
	 * обнаруживался бы лишь при работе, да и то не всегда — при выключенном
	 * переиспользовании контекста установщик отвечал бы успехом.
	 *
	 * Нижняя граница — девять, общая у всего семейства: «сырой» поток с окном в
	 * восемь разрядов движок не заводит вовсе, отвечая отказом доводов. RFC 7692
	 * восьмёрку в согласовании допускает, но выполнить её нечем, и принять её
	 * значило бы оставить объект с настройкой, при которой Deflate не работает
	 */
	if((wbits < 9) || (wbits > MAX_WBITS)){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			awh::log::debug("Deflate window bits are out of range", __PRETTY_FUNCTION__, {wbits}, awh::log::flag_t::WARNING);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			awh::log::print("Deflate window bits are out of range", awh::log::flag_t::WARNING);
		#endif
		// Выходим из функции, оставляя прежнее значение
		return result;
	}
	// Запоминаем прежний размер скользящего окна
	const int16_t previous = this->_deflate.wbits.load(std::memory_order_acquire);
	// Устанавливаем размер скользящего окна Deflate
	this->_deflate.wbits = wbits;
	// Выполняем пересборку контекстов LZ77 для компрессии
	result = this->takeoverDeflate(event_t::ENCODE, this->_deflate.takeover.compress.load(std::memory_order_acquire));
	// Выполняем пересборку контекстов LZ77 для декомпрессии
	result = (this->takeoverDeflate(event_t::DECODE, this->_deflate.takeover.decompress.load(std::memory_order_acquire)) && result);
	/**
	 * Пересборка идёт двумя половинами, и удавшаяся половина при отказе второй
	 * оставила бы объект наполовину переиспользующим контекст: снимаем обе разом,
	 * чтобы обе стороны работали на локальных контекстах одинаково
	 */
	if(!result){
		/**
		 * Прежнее значение возвращается на место: не вернув его, работа оставила бы
		 * объект с размером окна, на котором пересборка только что и отказала, -
		 * и всякое следующее сжатие Deflate отказывало бы уже на своём контексте
		 */
		// Возвращаем прежний размер скользящего окна
		this->_deflate.wbits = previous;
		// Снимаем флаг переиспользования контекста компрессии
		this->takeoverDeflate(event_t::ENCODE, false);
		// Снимаем флаг переиспользования контекста декомпрессии
		this->takeoverDeflate(event_t::DECODE, false);
	}
	// Возвращаем результат
	return result;
}
/**
 * @brief Метод включения/отключения переиспользования контекста Deflate
 *
 * @param event событие выполнения операции
 * @param flag  флаг переиспользования контекста компрессии/декомпрессии
 * @return      результат установки флага
 *
 */
bool awh::compressor::Block::takeoverDeflate(const event_t event, const bool flag) noexcept {
	// Переменная результата
	bool result = false;
	/**
	 * Выполняем отлов ошибок
	 */
	try {
		/**
		 * Определяем событие выполнения операции
		 */
		switch(static_cast <uint8_t> (event)){
			// Выполняем установку флага переиспользования контекста компрессии
			case static_cast <uint8_t> (event_t::ENCODE): {
				// Извлекаем переиспользуемый контекст Deflate
				z_stream & buffer = this->_deflate.buffer.compress->stream;
				// Если уже выделена память для компрессора
				if(this->_deflate.takeover.compress.load(std::memory_order_acquire))
					// Очищаем выделенную память для компрессора
					::deflateEnd(&buffer);
				// Если флаг установлен
				if(!(result = !flag)){
					// Заполняем его нулями потока для компрессора
					::memset(&buffer, 0, sizeof(buffer));
					// Обнуляем структуру потока для компрессора
					buffer.zalloc = Z_NULL;
					buffer.zfree  = Z_NULL;
					buffer.opaque = Z_NULL;
					// Если поток инициализировать не удалось, выходим
					if(!(result = (::deflateInit2(&buffer, this->_level[1], Z_DEFLATED, static_cast <int32_t> (-1 * this->_deflate.wbits), MAX_MEM_LEVEL, Z_DEFAULT_STRATEGY) == Z_OK))){
						/**
						 * Если включён режим отладки
						 */
						#if defined(DEBUG_MODE)
							// Записываем ошибку в лог
							awh::log::debug("Deflate stream is not create", __PRETTY_FUNCTION__, {static_cast <uint16_t> (event), flag}, awh::log::flag_t::CRITICAL);
						/**
						 * Если режим отладки не включён
						 */
						#else
							// Записываем ошибку в лог
							awh::log::print("Deflate stream is not create", awh::log::flag_t::CRITICAL);
						#endif
						// Сбрасываем флаг переиспользования контекста, так как рабочего потока больше нет
						this->_deflate.takeover.compress.store(false, std::memory_order_release);
						// Выходим из функции
						return result;
					}
				}
				// Устанавливаем переданный флаг
				this->_deflate.takeover.compress.store(flag, std::memory_order_release);
			} break;
			// Выполняем установку флага переиспользования контекста декомпрессии
			case static_cast <uint8_t> (event_t::DECODE): {
				// Извлекаем переиспользуемый контекст Deflate
				z_stream & buffer = this->_deflate.buffer.decompress->stream;
				// Если уже выделена память для декомпрессора
				if(this->_deflate.takeover.decompress.load(std::memory_order_acquire))
					// Очищаем выделенную память для декомпрессора
					::inflateEnd(&buffer);
				// Если флаг установлен
				if(!(result = !flag)){
					// Заполняем его нулями потока для декомпрессора
					::memset(&buffer, 0, sizeof(buffer));
					// Обнуляем структуру потока для декомпрессора
					buffer.avail_in = 0;
					// Инициализируем остальные поля структуры потока для декомпрессора
					buffer.zalloc  = Z_NULL;
					buffer.zfree   = Z_NULL;
					buffer.opaque  = Z_NULL;
					buffer.next_in = Z_NULL;
					// Если поток инициализировать не удалось, выходим
					if(!(result = (::inflateInit2(&buffer, static_cast <int32_t> (-1 * this->_deflate.wbits)) == Z_OK))){
						/**
						 * Если включён режим отладки
						 */
						#if defined(DEBUG_MODE)
							// Записываем ошибку в лог
							awh::log::debug("Inflate stream is not create", __PRETTY_FUNCTION__, {static_cast <uint16_t> (event), flag}, awh::log::flag_t::CRITICAL);
						/**
						 * Если режим отладки не включён
						 */
						#else
							// Записываем ошибку в лог
							awh::log::print("Inflate stream is not create", awh::log::flag_t::CRITICAL);
						#endif
						// Сбрасываем флаг переиспользования контекста, так как рабочего потока больше нет
						this->_deflate.takeover.decompress.store(false, std::memory_order_release);
						// Выходим из функции
						return result;
					}
				}
				// Устанавливаем переданный флаг
				this->_deflate.takeover.decompress.store(flag, std::memory_order_release);
			} break;
		}
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			awh::log::debug("%s", __PRETTY_FUNCTION__, {static_cast <uint16_t> (event), flag}, awh::log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			awh::log::print("%s", awh::log::flag_t::CRITICAL, error.what());
		#endif
	}
	// Возвращаем результат
	return result;
}
/**
 * @brief Метод проверки поддержки потокового режима методом компрессии
 *
 * @param method метод компрессии
 * @return       результат проверки
 *
 */
bool awh::compressor::Block::streamable(const method_t method) noexcept {
	/**
	 * Определяем метод компрессии
	 */
	switch(static_cast <uint8_t> (method)){
		// Методы, поддерживающие потоковый режим
		case static_cast <uint8_t> (method_t::LZ4):
		case static_cast <uint8_t> (method_t::GZIP):
		case static_cast <uint8_t> (method_t::ZLIB):
		case static_cast <uint8_t> (method_t::ZSTD):
		case static_cast <uint8_t> (method_t::LZMA):
		case static_cast <uint8_t> (method_t::BZIP2):
		case static_cast <uint8_t> (method_t::BROTLI):
		case static_cast <uint8_t> (method_t::LIZARD):
		case static_cast <uint8_t> (method_t::DEFLATE):
			// Возвращаем положительный результат
			return true;
	}
	// Для остальных методов потоковый режим не поддерживается
	return false;
}
/**
 * @brief Метод создания потоковой сессии
 *
 * @details Создаёт объект потоковой (streaming) компрессии/декомпрессии,
 *          инициализированный текущей конфигурацией. Для методов, не
 *          поддерживающих потоковый режим, возвращается невалидный поток.
 *
 * @param method метод компрессии
 * @param event  направление операции
 * @param limit  предел распакованных данных всей сессии (0 - общий предел на подачу)
 * @return       объект потоковой сессии
 *
 */
awh::compressor::stream_t awh::compressor::Block::stream(const method_t method, const event_t event, const size_t limit) const noexcept {
	// Если метод не поддерживает потоковый режим, возвращаем невалидный поток
	if(!block_t::streamable(method))
		// Возвращаем невалидный поток
		return stream_t();
	// Формируем параметры инициализации
	params_t params;
	/**
	 * Определяем метод компрессии для выбора параметров
	 */
	switch(static_cast <uint8_t> (method)){
		// Для GZip (RFC 1952)
		case static_cast <uint8_t> (method_t::GZIP): {
			// Устанавливаем размер окна
			params.wbits = this->_gzip.wbits.load(std::memory_order_acquire);
			// Устанавливаем уровень компрессии
			params.level = this->_level[1].load(std::memory_order_acquire);
		} break;
		// Для Deflate (RFC 1951)
		case static_cast <uint8_t> (method_t::DEFLATE): {
			// Устанавливаем размер окна
			params.wbits = this->_deflate.wbits.load(std::memory_order_acquire);
			// Устанавливаем уровень компрессии
			params.level = this->_level[1].load(std::memory_order_acquire);
		} break;
		// Для Zlib (RFC 1950)
		case static_cast <uint8_t> (method_t::ZLIB): {
			// Устанавливаем размер окна
			params.wbits = this->_zlib.wbits.load(std::memory_order_acquire);
			// Устанавливаем уровень компрессии
			params.level = this->_level[1].load(std::memory_order_acquire);
		} break;
		// Для Zstandard
		case static_cast <uint8_t> (method_t::ZSTD):
			// Устанавливаем уровень компрессии
			params.level = this->_level[2].load(std::memory_order_acquire);
		break;
		// Для LZ4
		case static_cast <uint8_t> (method_t::LZ4):
			// Устанавливаем уровень компрессии
			params.level = this->_level[0].load(std::memory_order_acquire);
		break;
		// Для Lizard
		case static_cast <uint8_t> (method_t::LIZARD):
			// Устанавливаем уровень компрессии
			params.level = this->_level[3].load(std::memory_order_acquire);
		break;
		// Для LZMA
		case static_cast <uint8_t> (method_t::LZMA):
			// Устанавливаем пресет компрессии
			params.level = this->_level[6].load(std::memory_order_acquire);
		break;
		// Для BZip2
		case static_cast <uint8_t> (method_t::BZIP2):
			// Устанавливаем размер рабочего блока в единицах по 100 килобайт
			params.level = this->_level[7].load(std::memory_order_acquire);
		break;
		// Для Brotli
		case static_cast <uint8_t> (method_t::BROTLI):
			// Устанавливаем качество компрессии
			params.level = this->_level[5].load(std::memory_order_acquire);
		break;
	}
	// Устанавливаем предел распакованных данных всей сессии
	params.limit = limit;
	// Создаём и возвращаем потоковую сессию
	return stream_t(method, event, params);
}
/**
 * @brief Шаблон метода компрессии данных
 *
 * @tparam T тип возвращаемого результата
 *
 */
template <typename T>
/**
 * @brief Метод компрессии данных
 *
 * @param buffer буфер данных для компрессии
 * @param method метод компрессии
 * @return       результат компрессии
 *
 */
auto awh::compressor::Block::compress(string_view buffer, const method_t method) const noexcept -> T {
	// Переменная результата
	T result;
	// Если буфер данных передан
	if(!buffer.empty())
		// Выполняем кодирование
		this->compress(&buffer[0], buffer.size(), method, result);
	// Возвращаем результат
	return result;
}
/**
 * @brief Явный специализированный шаблон метода компрессии данных из строки с выводом результата в строку
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ string awh::compressor::Block::compress(string_view, const method_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода компрессии данных из строки с выводом результата в буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ vector <char> awh::compressor::Block::compress(string_view, const method_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода компрессии данных из строки с выводом результата в бинарный буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ vector <uint8_t> awh::compressor::Block::compress(string_view, const method_t) const noexcept;
/**
 * @brief Шаблон метода компрессии данных
 *
 * @tparam A тип возвращаемого результата
 * @tparam B тип буфера данных
 *
 */
template <typename A, typename B>
/**
 * @brief Метод компрессии данных
 *
 * @param buffer буфер данных для компрессии
 * @param method метод компрессии
 * @return       результат компрессии
 *
 */
auto awh::compressor::Block::compress(const B & buffer, const method_t method) const noexcept -> A {
	// Переменная результата
	A result;
	// Если буфер данных передан
	if(!buffer.empty())
		// Выполняем кодирование
		this->compress(&buffer[0], buffer.size(), method, result);
	// Возвращаем результат
	return result;
}
/**
 * @brief Явный специализированный шаблон метода компрессии данных из строки с выводом результата в строку
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ string awh::compressor::Block::compress(const string &, const method_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода компрессии данных из буфера с выводом результата в строку
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ string awh::compressor::Block::compress(const vector <char> &, const method_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода компрессии данных из бинарного буфера с выводом результата в строку
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ string awh::compressor::Block::compress(const vector <uint8_t> &, const method_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода компрессии данных из строки с выводом результата в буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ vector <char> awh::compressor::Block::compress(const string &, const method_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода компрессии данных из буфера с выводом результата в буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ vector <char> awh::compressor::Block::compress(const vector <char> &, const method_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода компрессии данных из бинарного буфера с выводом результата в буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ vector <char> awh::compressor::Block::compress(const vector <uint8_t> &, const method_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода компрессии данных из строки с выводом результата в бинарный буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ vector <uint8_t> awh::compressor::Block::compress(const string &, const method_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода компрессии данных из буфера с выводом результата в бинарный буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ vector <uint8_t> awh::compressor::Block::compress(const vector <char> &, const method_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода компрессии данных из бинарного буфера с выводом результата в бинарный буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ vector <uint8_t> awh::compressor::Block::compress(const vector <uint8_t> &, const method_t) const noexcept;
/**
 * @brief Шаблон метода компрессии данных
 *
 * @tparam T тип возвращаемого результата
 *
 */
template <typename T>
/**
 * @brief Метод компрессии данных
 *
 * @param buffer буфер данных для компрессии
 * @param size   размер данных для компрессии
 * @param method метод компрессии
 * @return       результат компрессии
 *
 */
auto awh::compressor::Block::compress(const void * buffer, const size_t size, const method_t method) const noexcept -> T {
	// Переменная результата
	T result;
	// Если буфер данных передан
	if((buffer != nullptr) && (size > 0))
		// Выполняем кодирование
		this->compress(buffer, size, method, result);
	// Возвращаем результат
	return result;
}
/**
 * @brief Явный специализированный шаблон метода компрессии данных с выводом результата в строку
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ string awh::compressor::Block::compress(const void *, const size_t, const method_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода компрессии данных с выводом результата в буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ vector <char> awh::compressor::Block::compress(const void *, const size_t, const method_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода компрессии данных с выводом результата в бинарный буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ vector <uint8_t> awh::compressor::Block::compress(const void *, const size_t, const method_t) const noexcept;
/**
 * @brief Шаблон метода компрессии данных
 *
 * @tparam T тип возвращаемого результата
 *
 */
template <typename T>
/**
 * @brief Метод компрессии данных
 *
 * @param buffer буфер данных для компрессии
 * @param size   размер данных для компрессии
 * @param method метод компрессии
 * @param result контейнер куда следует положить результат
 *
 */
void awh::compressor::Block::compress(const void * buffer, const size_t size, const method_t method, T & result) const noexcept {
	/**
	 * Очищаем результат до всякой проверки: наружу не должно уйти прежнее содержимое
	 * контейнера ни на пустом входе, ни на незаданном методе
	 */
	result.clear();
	/**
	 * Подача без буфера при ненулевом размере — ошибка вызывающей стороны, а не
	 * пустой вход: работа получила указание разобрать данные, которых ей не дали.
	 * Договор здесь общий с потоковым режимом, где та же подача отвергается с записью
	 */
	if((buffer == nullptr) && (size > 0)){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			awh::log::debug("Compressor: %s", __PRETTY_FUNCTION__, {buffer, size, static_cast <uint16_t> (method)}, awh::log::flag_t::WARNING, "Buffer is not passed");
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			awh::log::print("Compressor: %s", awh::log::flag_t::WARNING, "Buffer is not passed");
		#endif
		// Выходим из функции
		return;
	}
	// Если буфер данных передан
	if((buffer != nullptr) && (size > 0)){
		// Если размер входного буфера выбранному движку не по разрядности
		if(!compressor::fits(size, method)){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				awh::log::debug("Compressor: %s", __PRETTY_FUNCTION__, {buffer, size, static_cast <uint16_t> (method)}, awh::log::flag_t::WARNING, "Input buffer is too large for the selected method");
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				awh::log::print("Compressor: %s", awh::log::flag_t::WARNING, "Input buffer is too large for the selected method");
			#endif
			// Выходим из функции
			return;
		}
		/**
		 * Определяем метод компрессии данных
		 */
		switch(static_cast <uint8_t> (method)){
			// Если метод компрессии установлен Lz4
			case static_cast <uint8_t> (method_t::LZ4): {
				// Выполняем компрессию данных методом Lz4
				driver::lz4(buffer, size, this->_level[0], event_t::ENCODE, result);
				// Если результат операции пустой - значит произошла ошибка
				if(result.empty()){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						awh::log::debug("LZ4: %s", __PRETTY_FUNCTION__, {buffer, size, static_cast <uint16_t> (method)}, awh::log::flag_t::WARNING, "Compress failed");
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						awh::log::print("LZ4: %s", awh::log::flag_t::WARNING, "Compress failed");
					#endif
				}
			} break;
			// Если метод компрессии установлен LZMA
			case static_cast <uint8_t> (method_t::LZMA): {
				// Выполняем компрессию данных методом LZMA
				driver::lzma(buffer, size, this->_level[6], event_t::ENCODE, result);
				// Если результат операции пустой - значит произошла ошибка
				if(result.empty()){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						awh::log::debug("LZMA: %s", __PRETTY_FUNCTION__, {buffer, size, static_cast <uint16_t> (method)}, awh::log::flag_t::WARNING, "Compress failed");
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						awh::log::print("LZMA: %s", awh::log::flag_t::WARNING, "Compress failed");
					#endif
				}
			} break;
			// Если метод компрессии установлен Zstandard
			case static_cast <uint8_t> (method_t::ZSTD): {
				// Выполняем компрессию данных методом Zstandard
				driver::zstd(buffer, size, this->_level[2], event_t::ENCODE, result);
				// Если результат операции пустой - значит произошла ошибка
				if(result.empty()){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						awh::log::debug("Zstandard: %s", __PRETTY_FUNCTION__, {buffer, size, static_cast <uint16_t> (method)}, awh::log::flag_t::WARNING, "Compress failed");
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						awh::log::print("Zstandard: %s", awh::log::flag_t::WARNING, "Compress failed");
					#endif
				}
			} break;
			// Если метод компрессии установлен GZip
			case static_cast <uint8_t> (method_t::GZIP): {
				// Выполняем компрессию данных методом GZip
				driver::gzip(buffer, size, this->_level[1], this->_gzip.wbits, event_t::ENCODE, result);
				// Если результат операции пустой - значит произошла ошибка
				if(result.empty()){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						awh::log::debug("GZip: %s", __PRETTY_FUNCTION__, {buffer, size, static_cast <uint16_t> (method)}, awh::log::flag_t::WARNING, "Compress failed");
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						awh::log::print("GZip: %s", awh::log::flag_t::WARNING, "Compress failed");
					#endif
				}
			} break;
			// Если метод компрессии установлен Bzip2
			case static_cast <uint8_t> (method_t::BZIP2): {
				// Выполняем компрессию данных методом Bzip2
				driver::bzip2(buffer, size, this->_level[7], event_t::ENCODE, result);
				// Если результат операции пустой - значит произошла ошибка
				if(result.empty()){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						awh::log::debug("Bzip2: %s", __PRETTY_FUNCTION__, {buffer, size, static_cast <uint16_t> (method)}, awh::log::flag_t::WARNING, "Compress failed");
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						awh::log::print("Bzip2: %s", awh::log::flag_t::WARNING, "Compress failed");
					#endif
				}
			} break;
			// Если метод компрессии установлен Lizard
			case static_cast <uint8_t> (method_t::LIZARD): {
				// Выполняем компрессию данных методом Lizard
				driver::lizard(buffer, size, this->_level[3], event_t::ENCODE, result);
				// Если результат операции пустой - значит произошла ошибка
				if(result.empty()){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						awh::log::debug("Lizard: %s", __PRETTY_FUNCTION__, {buffer, size, static_cast <uint16_t> (method)}, awh::log::flag_t::WARNING, "Compress failed");
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						awh::log::print("Lizard: %s", awh::log::flag_t::WARNING, "Compress failed");
					#endif
				}
			} break;
			// Если метод компрессии установлен Snappy
			case static_cast <uint8_t> (method_t::SNAPPY): {
				// Выполняем компрессию данных методом Snappy
				driver::snappy(buffer, size, event_t::ENCODE, result);
				// Если результат операции пустой - значит произошла ошибка
				if(result.empty()){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						awh::log::debug("Snappy: %s", __PRETTY_FUNCTION__, {buffer, size, static_cast <uint16_t> (method)}, awh::log::flag_t::WARNING, "Compress failed");
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						awh::log::print("Snappy: %s", awh::log::flag_t::WARNING, "Compress failed");
					#endif
				}
			} break;
			// Если метод компрессии установлен Density
			case static_cast <uint8_t> (method_t::DENSITY): {
				// Выполняем компрессию данных методом Density
				driver::density(buffer, size, this->_level[4], event_t::ENCODE, result);
				// Если результат операции пустой - значит произошла ошибка
				if(result.empty()){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						awh::log::debug("Density: %s", __PRETTY_FUNCTION__, {buffer, size, static_cast <uint16_t> (method)}, awh::log::flag_t::WARNING, "Compress failed");
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						awh::log::print("Density: %s", awh::log::flag_t::WARNING, "Compress failed");
					#endif
				}
			} break;
			// Если метод компрессии установлен Brotli
			case static_cast <uint8_t> (method_t::BROTLI): {
				// Выполняем компрессию данных методом Brotli
				driver::brotli(buffer, size, this->_level[5], event_t::ENCODE, result);
				// Если результат операции пустой - значит произошла ошибка
				if(result.empty()){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						awh::log::debug("Brotli: %s", __PRETTY_FUNCTION__, {buffer, size, static_cast <uint16_t> (method)}, awh::log::flag_t::WARNING, "Compress failed");
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						awh::log::print("Brotli: %s", awh::log::flag_t::WARNING, "Compress failed");
					#endif
				}
			} break;
			// Если метод компрессии установлен Deflate
			case static_cast <uint8_t> (method_t::DEFLATE): {
				// Выполняем компрессию данных методом Deflate
				driver::deflate(buffer, size, this->_level[1], this->_deflate.wbits, this->_deflate.takeover.compress.load(std::memory_order_acquire), this->_deflate.buffer.compress->stream, event_t::ENCODE, result);
				// Если результат операции пустой - значит произошла ошибка
				if(result.empty()){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						awh::log::debug("Deflate: %s", __PRETTY_FUNCTION__, {buffer, size, static_cast <uint16_t> (method)}, awh::log::flag_t::WARNING, "Compress failed");
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						awh::log::print("Deflate: %s", awh::log::flag_t::WARNING, "Compress failed");
					#endif
				}
			} break;
			// Если метод компрессии установлен Zlib (RFC 1950)
			case static_cast <uint8_t> (method_t::ZLIB): {
				// Выполняем компрессию данных методом Zlib
				driver::zlib(buffer, size, this->_level[1], this->_zlib.wbits, event_t::ENCODE, result);
				// Если результат операции пустой - значит произошла ошибка
				if(result.empty()){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						awh::log::debug("Zlib: %s", __PRETTY_FUNCTION__, {buffer, size, static_cast <uint16_t> (method)}, awh::log::flag_t::WARNING, "Compress failed");
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						awh::log::print("Zlib: %s", awh::log::flag_t::WARNING, "Compress failed");
					#endif
				}
			} break;
			// Если метод компрессии не установлен
			case static_cast <uint8_t> (method_t::NONE):
				// Возвращаем переданный буфер данных
				result.assign(reinterpret_cast <const char *> (buffer), reinterpret_cast <const char *> (buffer) + size);
			break;
			/**
			 * Значение вне перечисления методов получить можно только приведением,
			 * и сквозным проходом оно быть не должно: результат остаётся пустым
			 */
			default: {
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					awh::log::debug("Compressor: %s", __PRETTY_FUNCTION__, {buffer, size, static_cast <uint16_t> (method)}, awh::log::flag_t::WARNING, "Unknown compression method");
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог
					awh::log::print("Compressor: %s", awh::log::flag_t::WARNING, "Unknown compression method");
				#endif
			}
		}
	}
}
/**
 * @brief Явный специализированный шаблон метода компрессии данных с выводом результата в строку
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ void awh::compressor::Block::compress(const void *, const size_t, const method_t, string &) const noexcept;
/**
 * @brief Явный специализированный шаблон метода компрессии данных с выводом результата в буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ void awh::compressor::Block::compress(const void *, const size_t, const method_t, vector <char> &) const noexcept;
/**
 * @brief Явный специализированный шаблон метода компрессии данных с выводом результата в бинарный буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ void awh::compressor::Block::compress(const void *, const size_t, const method_t, vector <uint8_t> &) const noexcept;
/**
 * @brief Шаблон метода декомпрессии данных
 *
 * @tparam T тип возвращаемого результата
 *
 */
template <typename T>
/**
 * @brief Метод декомпрессии данных
 *
 * @param buffer буфер данных для декомпрессии
 * @param method метод компрессии
 * @param limit  предел распакованных данных (0 - общий предел)
 * @return       результат декомпрессии
 *
 */
auto awh::compressor::Block::decompress(string_view buffer, const method_t method, const size_t limit) const noexcept -> T {
	// Переменная результата
	T result;
	// Если буфер данных передан
	if(!buffer.empty())
		// Выполняем декомпрессию
		this->decompress(&buffer[0], buffer.size(), method, result, limit);
	// Возвращаем результат
	return result;
}
/**
 * @brief Явный специализированный шаблон метода декомпрессии данных из строки с выводом результата в строку
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ string awh::compressor::Block::decompress(string_view, const method_t, const size_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода декомпрессии данных из строки с выводом результата в буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ vector <char> awh::compressor::Block::decompress(string_view, const method_t, const size_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода декомпрессии данных из строки с выводом результата в бинарный буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ vector <uint8_t> awh::compressor::Block::decompress(string_view, const method_t, const size_t) const noexcept;
/**
 * @brief Шаблон метода декомпрессии данных
 *
 * @tparam A тип возвращаемого результата
 * @tparam B тип буфера данных
 *
 */
template <typename A, typename B>
/**
 * @brief Метод декомпрессии данных
 *
 * @param buffer буфер данных для декомпрессии
 * @param method метод компрессии
 * @param limit  предел распакованных данных (0 - общий предел)
 * @return       результат декомпрессии
 *
 */
auto awh::compressor::Block::decompress(const B & buffer, const method_t method, const size_t limit) const noexcept -> A {
	// Переменная результата
	A result;
	// Если буфер данных передан
	if(!buffer.empty())
		// Выполняем декомпрессию
		this->decompress(&buffer[0], buffer.size(), method, result, limit);
	// Возвращаем результат
	return result;
}
/**
 * @brief Явный специализированный шаблон метода декомпрессии данных из строки с выводом результата в строку
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ string awh::compressor::Block::decompress(const string &, const method_t, const size_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода декомпрессии данных из буфера с выводом результата в строку
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ string awh::compressor::Block::decompress(const vector <char> &, const method_t, const size_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода декомпрессии данных из бинарного буфера с выводом результата в строку
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ string awh::compressor::Block::decompress(const vector <uint8_t> &, const method_t, const size_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода декомпрессии данных из строки с выводом результата в буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ vector <char> awh::compressor::Block::decompress(const string &, const method_t, const size_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода декомпрессии данных из буфера с выводом результата в буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ vector <char> awh::compressor::Block::decompress(const vector <char> &, const method_t, const size_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода декомпрессии данных из бинарного буфера с выводом результата в буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ vector <char> awh::compressor::Block::decompress(const vector <uint8_t> &, const method_t, const size_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода декомпрессии данных из строки с выводом результата в бинарный буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ vector <uint8_t> awh::compressor::Block::decompress(const string &, const method_t, const size_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода декомпрессии данных из буфера с выводом результата в бинарный буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ vector <uint8_t> awh::compressor::Block::decompress(const vector <char> &, const method_t, const size_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода декомпрессии данных из бинарного буфера с выводом результата в бинарный буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ vector <uint8_t> awh::compressor::Block::decompress(const vector <uint8_t> &, const method_t, const size_t) const noexcept;
/**
 * @brief Шаблон метода декомпрессии данных
 *
 * @tparam T тип возвращаемого результата
 *
 */
template <typename T>
/**
 * @brief Метод декомпрессии данных
 *
 * @param buffer буфер данных для декомпрессии
 * @param size   размер данных для декомпрессии
 * @param method метод компрессии
 * @param limit  предел распакованных данных (0 - общий предел)
 * @return       результат декомпрессии
 *
 */
auto awh::compressor::Block::decompress(const void * buffer, const size_t size, const method_t method, const size_t limit) const noexcept -> T {
	// Переменная результата
	T result;
	// Если буфер данных передан
	if((buffer != nullptr) && (size > 0))
		// Выполняем декомпрессию
		this->decompress(buffer, size, method, result, limit);
	// Возвращаем результат
	return result;
}
/**
 * @brief Явный специализированный шаблон метода декомпрессии данных с выводом результата в строку
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ string awh::compressor::Block::decompress(const void *, const size_t, const method_t, const size_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода декомпрессии данных с выводом результата в буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ vector <char> awh::compressor::Block::decompress(const void *, const size_t, const method_t, const size_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода декомпрессии данных с выводом результата в бинарный буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ vector <uint8_t> awh::compressor::Block::decompress(const void *, const size_t, const method_t, const size_t) const noexcept;
/**
 * @brief Шаблон метода декомпрессии данных
 *
 * @tparam T тип возвращаемого результата
 *
 */
template <typename T>
/**
 * @brief Метод декомпрессии данных
 *
 * @param buffer буфер данных для декомпрессии
 * @param size   размер данных для декомпрессии
 * @param method метод компрессии
 * @param result контейнер куда следует положить результат
 * @param limit  предел распакованных данных (0 - общий предел)
 *
 */
void awh::compressor::Block::decompress(const void * buffer, const size_t size, const method_t method, T & result, const size_t limit) const noexcept {
	/**
	 * Очищаем результат до всякой проверки: наружу не должно уйти прежнее содержимое
	 * контейнера ни на пустом входе, ни на незаданном методе
	 */
	result.clear();
	/**
	 * Подача без буфера при ненулевом размере — ошибка вызывающей стороны, а не
	 * пустой вход: работа получила указание разобрать данные, которых ей не дали.
	 * Договор здесь общий с потоковым режимом, где та же подача отвергается с записью
	 */
	if((buffer == nullptr) && (size > 0)){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			awh::log::debug("Compressor: %s", __PRETTY_FUNCTION__, {buffer, size, static_cast <uint16_t> (method)}, awh::log::flag_t::WARNING, "Buffer is not passed");
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			awh::log::print("Compressor: %s", awh::log::flag_t::WARNING, "Buffer is not passed");
		#endif
		// Выходим из функции
		return;
	}
	// Если буфер данных передан
	if((buffer != nullptr) && (size > 0)){
		// Если размер входного буфера выбранному движку не по разрядности
		if(!compressor::fits(size, method)){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				awh::log::debug("Compressor: %s", __PRETTY_FUNCTION__, {buffer, size, static_cast <uint16_t> (method)}, awh::log::flag_t::WARNING, "Input buffer is too large for the selected method");
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				awh::log::print("Compressor: %s", awh::log::flag_t::WARNING, "Input buffer is too large for the selected method");
			#endif
			// Выходим из функции
			return;
		}
		/**
		 * Предел, переданный вызывающей стороной, сужает общий, но не расширяет его:
		 * ноль означает, что своего предела у вызывающей стороны нет. Сторона, знающая
		 * размер распакованных данных наперёд, передаёт его - и испорченный либо
		 * подделанный кадр отвергается, не забрав памяти сверх этого размера
		 */
		const size_t ceiling = (((limit > 0) && (static_cast <uint64_t> (limit) < static_cast <uint64_t> (AWH_COMPRESSOR_MAX_OUTPUT))) ? limit : static_cast <size_t> (AWH_COMPRESSOR_MAX_OUTPUT));
		/**
		 * Определяем метод декомпрессии данных
		 */
		switch(static_cast <uint8_t> (method)){
			// Если метод декомпрессии установлен LZ4
			case static_cast <uint8_t> (method_t::LZ4): {
				// Выполняем декомпрессию данных методом LZ4
				driver::lz4(buffer, size, this->_level[0], event_t::DECODE, result, ceiling);
				// Если результат операции пустой - значит произошла ошибка
				if(result.empty()){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						awh::log::debug("LZ4: %s", __PRETTY_FUNCTION__, {buffer, size, static_cast <uint16_t> (method)}, awh::log::flag_t::WARNING, "Decompress failed");
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						awh::log::print("LZ4: %s", awh::log::flag_t::WARNING, "Decompress failed");
					#endif
				}
			} break;
			// Если метод декомпрессии установлен LZMA
			case static_cast <uint8_t> (method_t::LZMA): {
				// Выполняем декомпрессию данных методом LZMA
				driver::lzma(buffer, size, this->_level[6], event_t::DECODE, result, ceiling);
				// Если результат операции пустой - значит произошла ошибка
				if(result.empty()){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						awh::log::debug("LZMA: %s", __PRETTY_FUNCTION__, {buffer, size, static_cast <uint16_t> (method)}, awh::log::flag_t::WARNING, "Decompress failed");
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						awh::log::print("LZMA: %s", awh::log::flag_t::WARNING, "Decompress failed");
					#endif
				}
			} break;
			// Если метод декомпрессии установлен Zstandard
			case static_cast <uint8_t> (method_t::ZSTD): {
				// Выполняем декомпрессию данных методом Zstandard
				driver::zstd(buffer, size, this->_level[2], event_t::DECODE, result, ceiling);
				// Если результат операции пустой - значит произошла ошибка
				if(result.empty()){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						awh::log::debug("Zstandard: %s", __PRETTY_FUNCTION__, {buffer, size, static_cast <uint16_t> (method)}, awh::log::flag_t::WARNING, "Decompress failed");
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						awh::log::print("Zstandard: %s", awh::log::flag_t::WARNING, "Decompress failed");
					#endif
				}
			} break;
			// Если метод декомпрессии установлен GZip
			case static_cast <uint8_t> (method_t::GZIP): {
				// Выполняем декомпрессию данных методом GZip
				driver::gzip(buffer, size, this->_level[1], this->_gzip.wbits, event_t::DECODE, result, ceiling);
				// Если результат операции пустой - значит произошла ошибка
				if(result.empty()){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						awh::log::debug("GZip: %s", __PRETTY_FUNCTION__, {buffer, size, static_cast <uint16_t> (method)}, awh::log::flag_t::WARNING, "Decompress failed");
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						awh::log::print("GZip: %s", awh::log::flag_t::WARNING, "Decompress failed");
					#endif
				}
			} break;
			// Если метод декомпрессии установлен Bzip2
			case static_cast <uint8_t> (method_t::BZIP2): {
				// Выполняем декомпрессию данных методом Bzip2
				driver::bzip2(buffer, size, this->_level[7], event_t::DECODE, result, ceiling);
				// Если результат операции пустой - значит произошла ошибка
				if(result.empty()){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						awh::log::debug("Bzip2: %s", __PRETTY_FUNCTION__, {buffer, size, static_cast <uint16_t> (method)}, awh::log::flag_t::WARNING, "Decompress failed");
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						awh::log::print("Bzip2: %s", awh::log::flag_t::WARNING, "Decompress failed");
					#endif
				}
			} break;
			// Если метод декомпрессии установлен Lizard
			case static_cast <uint8_t> (method_t::LIZARD): {
				// Выполняем декомпрессию данных методом Lizard
				driver::lizard(buffer, size, this->_level[3], event_t::DECODE, result, ceiling);
				// Если результат операции пустой - значит произошла ошибка
				if(result.empty()){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						awh::log::debug("Lizard: %s", __PRETTY_FUNCTION__, {buffer, size, static_cast <uint16_t> (method)}, awh::log::flag_t::WARNING, "Decompress failed");
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						awh::log::print("Lizard: %s", awh::log::flag_t::WARNING, "Decompress failed");
					#endif
				}
			} break;
			// Если метод декомпрессии установлен Snappy
			case static_cast <uint8_t> (method_t::SNAPPY): {
				// Выполняем декомпрессию данных методом Snappy
				driver::snappy(buffer, size, event_t::DECODE, result, ceiling);
				// Если результат операции пустой - значит произошла ошибка
				if(result.empty()){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						awh::log::debug("Snappy: %s", __PRETTY_FUNCTION__, {buffer, size, static_cast <uint16_t> (method)}, awh::log::flag_t::WARNING, "Decompress failed");
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						awh::log::print("Snappy: %s", awh::log::flag_t::WARNING, "Decompress failed");
					#endif
				}
			} break;
			// Если метод декомпрессии установлен Density
			case static_cast <uint8_t> (method_t::DENSITY): {
				// Выполняем декомпрессию данных методом Density
				driver::density(buffer, size, this->_level[4], event_t::DECODE, result, ceiling);
				// Если результат операции пустой - значит произошла ошибка
				if(result.empty()){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						awh::log::debug("Density: %s", __PRETTY_FUNCTION__, {buffer, size, static_cast <uint16_t> (method)}, awh::log::flag_t::WARNING, "Decompress failed");
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						awh::log::print("Density: %s", awh::log::flag_t::WARNING, "Decompress failed");
					#endif
				}
			} break;
			// Если метод декомпрессии установлен Brotli
			case static_cast <uint8_t> (method_t::BROTLI): {
				// Выполняем декомпрессию данных методом Brotli
				driver::brotli(buffer, size, this->_level[5], event_t::DECODE, result, ceiling);
				// Если результат операции пустой - значит произошла ошибка
				if(result.empty()){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						awh::log::debug("Brotli: %s", __PRETTY_FUNCTION__, {buffer, size, static_cast <uint16_t> (method)}, awh::log::flag_t::WARNING, "Decompress failed");
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						awh::log::print("Brotli: %s", awh::log::flag_t::WARNING, "Decompress failed");
					#endif
				}
			} break;
			// Если метод декомпрессии установлен Deflate
			case static_cast <uint8_t> (method_t::DEFLATE): {
				// Выполняем декомпрессию данных методом Deflate
				driver::deflate(buffer, size, this->_level[1], this->_deflate.wbits, this->_deflate.takeover.decompress.load(std::memory_order_acquire), this->_deflate.buffer.decompress->stream, event_t::DECODE, result, ceiling);
				// Если результат операции пустой - значит произошла ошибка
				if(result.empty()){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						awh::log::debug("Deflate: %s", __PRETTY_FUNCTION__, {buffer, size, static_cast <uint16_t> (method)}, awh::log::flag_t::WARNING, "Decompress failed");
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						awh::log::print("Deflate: %s", awh::log::flag_t::WARNING, "Decompress failed");
					#endif
				}
			} break;
			// Если метод декомпрессии установлен Zlib (RFC 1950)
			case static_cast <uint8_t> (method_t::ZLIB): {
				// Выполняем декомпрессию данных методом Zlib
				driver::zlib(buffer, size, this->_level[1], this->_zlib.wbits, event_t::DECODE, result, ceiling);
				// Если результат операции пустой - значит произошла ошибка
				if(result.empty()){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						awh::log::debug("Zlib: %s", __PRETTY_FUNCTION__, {buffer, size, static_cast <uint16_t> (method)}, awh::log::flag_t::WARNING, "Decompress failed");
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						awh::log::print("Zlib: %s", awh::log::flag_t::WARNING, "Decompress failed");
					#endif
				}
			} break;
			// Если метод декомпрессии не установлен
			case static_cast <uint8_t> (method_t::NONE): {
				/**
				 * Предел договор распаковки, а не движков: несжатые данные сверх него
				 * отвергаются так же, как сжатые, иначе выбор метода обходил бы предел
				 */
				if(static_cast <uint64_t> (size) > static_cast <uint64_t> (ceiling)){
					// Записываем ошибку в лог
					awh::log::print("%s: %s", awh::log::flag_t::WARNING, "Compressor", "Decompressed data exceeds the allowed limit");
					// Выходим из функции
					return;
				}
				// Возвращаем переданный буфер данных
				result.assign(reinterpret_cast <const char *> (buffer), reinterpret_cast <const char *> (buffer) + size);
			} break;
			/**
			 * Значение вне перечисления методов получить можно только приведением,
			 * и сквозным проходом оно быть не должно: результат остаётся пустым
			 */
			default: {
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					awh::log::debug("Compressor: %s", __PRETTY_FUNCTION__, {buffer, size, static_cast <uint16_t> (method)}, awh::log::flag_t::WARNING, "Unknown compression method");
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог
					awh::log::print("Compressor: %s", awh::log::flag_t::WARNING, "Unknown compression method");
				#endif
			}
		}
	}
}
/**
 * @brief Явный специализированный шаблон метода декомпрессии данных с выводом результата в строку
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ void awh::compressor::Block::decompress(const void *, const size_t, const method_t, string &, const size_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода декомпрессии данных с выводом результата в буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ void awh::compressor::Block::decompress(const void *, const size_t, const method_t, vector <char> &, const size_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода декомпрессии данных с выводом результата в бинарный буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ void awh::compressor::Block::decompress(const void *, const size_t, const method_t, vector <uint8_t> &, const size_t) const noexcept;
/**
 * @brief Конструктор класса "Block"
 *
 */
awh::compressor::Block::Block() noexcept :
 _level{
	0,
	Z_DEFAULT_COMPRESSION,
	ZSTD_CLEVEL_DEFAULT,
	LIZARD_DEFAULT_CLEVEL,
	DENSITY_ALGORITHM_CHEETAH,
	5,
	LZMA_PRESET_DEFAULT,
	5
} {
	// Выделяем память под переиспользуемый контекст компрессии Deflate
	this->_deflate.buffer.compress = new deflate_stream_t();
	// Выделяем память под переиспользуемый контекст декомпрессии Deflate
	this->_deflate.buffer.decompress = new deflate_stream_t();
	// Устанавливаем размер скользящего окна GZip по умолчанию
	this->_gzip.wbits = static_cast <int16_t> (MAX_WBITS);
	// Устанавливаем размер скользящего окна Deflate по умолчанию
	this->_deflate.wbits = static_cast <int16_t> (MAX_WBITS);
	// Устанавливаем размер скользящего окна Zlib по умолчанию
	this->_zlib.wbits = static_cast <int16_t> (MAX_WBITS);
}
/**
 * @brief Деструктор класса "Block"
 *
 */
awh::compressor::Block::~Block() noexcept {
	// Если выделена память для компрессора
	if(this->_deflate.takeover.compress.load(std::memory_order_acquire))
		// Завершаем работу компрессора Deflate
		::deflateEnd(&this->_deflate.buffer.compress->stream);
	// Если выделена память для декомпрессора
	if(this->_deflate.takeover.decompress.load(std::memory_order_acquire))
		// Завершаем работу декомпрессора Deflate
		::inflateEnd(&this->_deflate.buffer.decompress->stream);
	// Освобождаем память переиспользуемого контекста компрессии Deflate
	delete this->_deflate.buffer.compress;
	// Освобождаем память переиспользуемого контекста декомпрессии Deflate
	delete this->_deflate.buffer.decompress;
}

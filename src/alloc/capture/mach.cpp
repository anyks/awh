/**
 * @file mach.cpp
 * @date 2026-08-20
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
 * @brief Реализация захвата выделения памяти зоной macOS
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Подключаем заголовочный файл
 */
#include "../../../include/alloc/zone.hpp"

/**
 * Подключаем заголовочный файл распределителя памяти
 *
 * Нужен он ради опроса расхода: сведения о зоне система читает средствами разбора
 * памяти, а величины эти знает распределитель. Зависимость идёт в ОДНУ сторону -
 * захват знает о распределителе, распределитель о захвате не знает вовсе
 */
#include "../../../include/alloc/alloc.hpp"

/**
 * Если операционной системой является macOS
 */
#if defined(__APPLE__)

/**
 * Стандартные заголовочные файлы
 */
#include <cstdlib>
#include <cstring>
#include <unistd.h>
#include <malloc/malloc.h>

/**
 * @brief Пространство имён вспомогательных средств
 *
 */
namespace {
	// Наши функции выделения памяти, отданные захвату
	static awh::alloc::functions_t __awh_zone_hooks__;
	/**
	 * Прежняя основная зона процесса
	 *
	 * Объявлена здесь, а не рядом с нашей зоной: к ней обращается выравнивающая выдача,
	 * а та стоит выше по файлу - объявления в безымянном пространстве видны лишь ниже себя
	 */
	static ::malloc_zone_t * __awh_zone_previous__ = nullptr;
	// Отклик перед ветвлением процесса
	static void (* __awh_zone_before__)() = nullptr;
	// Отклик у родителя после ветвления процесса
	static void (* __awh_zone_after__)() = nullptr;
	// Отклик у потомка после ветвления процесса
	static void (* __awh_zone_child__)() = nullptr;
	/**
	 * @brief Функция определения размера блока зоны
	 *
	 * @param zone зона, у которой спрашивают
	 * @param ptr  разбираемый указатель
	 * @return     размер блока, либо нуль если блок не наш
	 *
	 */
	static size_t __awh_zone_measure__(::malloc_zone_t * zone, const void * ptr) noexcept {
		// Зона нам известна, а спрашивают о чужом указателе
		(void) zone;
		// Если измерять нечем либо нечего
		if((__awh_zone_hooks__.msize == nullptr) || (ptr == nullptr))
			// Блок не наш
			return 0;
		/**
		 * Отвечаем нулём у чужого блока
		 *
		 * Именно так система и разбирает, какой зоне отдать освобождение: она обходит
		 * зоны и спрашивает размер, покуда одна из них не ответит ненулём. Ответь мы
		 * ненулём на чужой блок - и чужая память пошла бы в наше освобождение
		 */
		return (* __awh_zone_hooks__.msize)(ptr);
	}
	/**
	 * @brief Функция выделения памяти зоной
	 *
	 * @param zone зона, у которой просят
	 * @param size требуемый размер в байтах
	 * @return     адрес выданной памяти либо nullptr
	 *
	 */
	static void * __awh_zone_reserve__(::malloc_zone_t * zone, size_t size) noexcept {
		// Зона нам известна
		(void) zone;
		// Выводим выданную нашим распределителем память
		return (* __awh_zone_hooks__.malloc)(size);
	}
	/**
	 * @brief Функция выделения обнулённой памяти зоной
	 *
	 * @param zone  зона, у которой просят
	 * @param count число элементов
	 * @param size  размер элемента в байтах
	 * @return      адрес выданной памяти либо nullptr
	 *
	 */
	static void * __awh_zone_reserve_zeroed__(::malloc_zone_t * zone, size_t count, size_t size) noexcept {
		// Зона нам известна
		(void) zone;
		// Выводим выданную нашим распределителем память
		return (* __awh_zone_hooks__.calloc)(count, size);
	}
	/**
	 * @brief Функция выделения памяти зоной с выравниванием по заданной границе
	 *
	 * @param zone      зона, у которой просят
	 * @param alignment граница выравнивания
	 * @param size      требуемый размер в байтах
	 * @return          адрес выданной памяти либо nullptr
	 *
	 */
	static void * __awh_zone_reserve_aligned__(::malloc_zone_t * zone, size_t alignment, size_t size) noexcept {
		// Зона нам известна
		(void) zone;
		/**
		 * Выдаём с требуемым выравниванием
		 *
		 * Отклик этот обязателен у зоны пятого выпуска и выше: библиотека времени
		 * исполнения зовёт `zone->memalign` БЕЗ проверки на пустоту, и пустое поле
		 * валит процесс обращением по нулевому адресу. Найдено съёмом стека:
		 * `xpc_atfork_child` у потомка ветвления шёл в `posix_memalign`, а тот - в наше
		 * пустое поле
		 */
		if(__awh_zone_hooks__.memalign != nullptr){
			// Выдаём память с требуемым выравниванием
			void * result = (* __awh_zone_hooks__.memalign)(alignment, size);
			// Если память выдана
			if(result != nullptr)
				// Выводим выданную память
				return result;
		}
		/**
		 * Отдаём выдачу прежней зоне
		 *
		 * Выравнивание сверх нашей страницы нам не по силам, и отказ здесь означал бы
		 * отказ выдачи всему процессу. Освобождение выданного прежней зоной уйдёт к
		 * ней же: наш `free` чужого указателя не узнаёт и отдаёт его прежнему
		 * распределителю
		 */
		if(::__awh_zone_previous__ != nullptr)
			// Выводим память, выданную прежней зоной
			return ::malloc_zone_memalign(::__awh_zone_previous__, alignment, size);
		// Выдавать нечего
		return nullptr;
	}
	/**
	 * @brief Функция выделения памяти зоной с выравниванием по странице
	 *
	 * @param zone зона, у которой просят
	 * @param size требуемый размер в байтах
	 * @return     адрес выданной памяти либо nullptr
	 *
	 */
	static void * __awh_zone_reserve_paged__(::malloc_zone_t * zone, size_t size) noexcept {
		/**
		 * Выдаём страничным выравниванием
		 *
		 * Выравнивание берём у системы, а не у своей страницы: `valloc` обещает
		 * выравнивание по странице СИСТЕМЫ, и обещание это проверяемо снаружи
		 */
		return ::__awh_zone_reserve_aligned__(zone, static_cast <size_t> (::getpagesize()), size);
	}
	/**
	 * @brief Функция выделения памяти зоной пачкой
	 *
	 * @param zone   зона, у которой просят
	 * @param size   требуемый размер блока в байтах
	 * @param blocks массив под адреса выданных блоков
	 * @param count  требуемое число блоков
	 * @return       число выданных блоков
	 *
	 */
	static unsigned __awh_zone_reserve_batch__(::malloc_zone_t * zone, size_t size, void ** blocks, unsigned count) noexcept {
		// Зона нам известна
		(void) zone;
		// Число выданных блоков
		unsigned result = 0;
		/**
		 * Выдаём блоки поодиночке
		 *
		 * Выгода пачки у нашего распределителя невелика: горячий путь и без того идёт
		 * без замка, кэшем потока. Отклик же обязан быть непустым - зона третьего
		 * выпуска и выше несёт его в договоре
		 */
		while(result < count){
			// Выдаём очередной блок
			void * block = (* __awh_zone_hooks__.malloc)(size);
			// Если блок не выдан
			if(block == nullptr)
				// Выдавать больше нечего
				break;
			// Записываем выданный блок
			blocks[result++] = block;
		}
		// Выводим число выданных блоков
		return result;
	}
	/**
	 * @brief Функция освобождения памяти зоной пачкой
	 *
	 * @param zone   зона, у которой просят
	 * @param blocks массив адресов освобождаемых блоков
	 * @param count  число освобождаемых блоков
	 *
	 */
	static void __awh_zone_discard_batch__(::malloc_zone_t * zone, void ** blocks, unsigned count) noexcept {
		// Зона нам известна
		(void) zone;
		/**
		 * Освобождаем блоки поодиночке
		 */
		for(unsigned i = 0; i < count; i++){
			// Если блок задан
			if(blocks[i] != nullptr)
				// Освобождаем блок
				(* __awh_zone_hooks__.free)(blocks[i]);
		}
	}
	/**
	 * @brief Функция освобождения памяти зоной
	 *
	 * @param zone зона, у которой просят
	 * @param ptr  адрес освобождаемой памяти
	 *
	 */
	static void __awh_zone_discard__(::malloc_zone_t * zone, void * ptr) noexcept {
		// Зона нам известна
		(void) zone;
		// Освобождаем память нашим распределителем
		(* __awh_zone_hooks__.free)(ptr);
	}
	/**
	 * @brief Функция освобождения памяти зоной с известным размером
	 *
	 * @param zone зона, у которой просят
	 * @param ptr  адрес освобождаемой памяти
	 * @param size размер освобождаемого блока
	 *
	 */
	static void __awh_zone_discard_sized__(::malloc_zone_t * zone, void * ptr, size_t size) noexcept {
		// Размер нам известен и без подсказки
		(void) zone; (void) size;
		// Освобождаем память нашим распределителем
		(* __awh_zone_hooks__.free)(ptr);
	}
	/**
	 * @brief Функция изменения размера памяти зоной
	 *
	 * @param zone зона, у которой просят
	 * @param ptr  адрес изменяемой памяти
	 * @param size требуемый размер в байтах
	 * @return     адрес выданной памяти либо nullptr
	 *
	 */
	static void * __awh_zone_resize__(::malloc_zone_t * zone, void * ptr, size_t size) noexcept {
		// Зона нам известна
		(void) zone;
		// Выводим выданную нашим распределителем память
		return (* __awh_zone_hooks__.realloc)(ptr, size);
	}
	/**
	 * @brief Функция разрушения зоны
	 *
	 * @param zone разрушаемая зона
	 *
	 */
	static void __awh_zone_demolish__(::malloc_zone_t * zone) noexcept {
		/**
		 * Разрушать нечего
		 *
		 * Зона наша живёт столько же, сколько процесс: разрушить её значило бы
		 * обесценить всю выданную ею память, а та живёт до конца процесса
		 */
		(void) zone;
	}
	/**
	 * @brief Функция отдачи системе свободной памяти зоны
	 *
	 * @param zone зона, у которой просят
	 * @param goal требуемый объём в байтах
	 * @return     объём отданного в байтах
	 *
	 */
	static size_t __awh_zone_relieve__(::malloc_zone_t * zone, size_t goal) noexcept {
		// Отдача памяти системе ведётся самим распределителем по его настройке
		(void) zone; (void) goal;
		// Отдавать по требованию системы нечего
		return 0;
	}
	/**
	 * @brief Функция опознания принадлежности адреса зоне
	 *
	 * @param zone зона, у которой спрашивают
	 * @param ptr  разбираемый адрес
	 * @return     признак принадлежности адреса зоне
	 *
	 */
	static boolean_t __awh_zone_claimed__(::malloc_zone_t * zone, void * ptr) noexcept {
		// Выводим признак принадлежности адреса нашей зоне
		return static_cast <boolean_t> (::__awh_zone_measure__(zone, ptr) != 0);
	}
	/**
	 * @brief Функция перечисления блоков зоны для средств разбора памяти
	 *
	 * @param task     задача, чья память перечисляется
	 * @param context  контекст средства разбора
	 * @param type     вид перечисляемой памяти
	 * @param base     начало перечисляемой области
	 * @param reader   средство чтения памяти задачи
	 * @param recorder отклик, куда складывать перечисленные диапазоны
	 * @return         признак успеха перечисления
	 *
	 */
	static kern_return_t __awh_zone_enumerate__(::task_t task, void * context, unsigned type, ::vm_address_t base,
	 ::memory_reader_t reader, ::vm_range_recorder_t recorder) noexcept {
		/**
		 * Перечислять блоки мы не умеем
		 *
		 * Перечисление нужно средствам разбора памяти чужого процесса (`leaks`,
		 * `heap`), и отвечать им ложью нельзя. Свой съём утечек у распределителя
		 * будет свой, а этот путь остаётся честно неподдержанным
		 */
		(void) task; (void) context; (void) type; (void) base; (void) reader; (void) recorder;
		// Отвечаем отказом
		return KERN_FAILURE;
	}
	/**
	 * @brief Функция определения хорошего размера блока
	 *
	 * @param zone зона, у которой спрашивают
	 * @param size требуемый размер в байтах
	 * @return     размер, выдаваемый зоной на такой запрос
	 *
	 */
	static size_t __awh_zone_rounded__(::malloc_zone_t * zone, size_t size) noexcept {
		// Зона нам известна
		(void) zone;
		// Отвечаем запрошенным: округление разрядами - дело самого распределителя
		return size;
	}
	/**
	 * @brief Функция проверки целостности зоны
	 *
	 * @param zone проверяемая зона
	 * @return     признак целостности
	 *
	 */
	static boolean_t __awh_zone_sound__(::malloc_zone_t * zone) noexcept {
		// Зона нам известна
		(void) zone;
		// Отвечаем целостностью
		return 1;
	}
	/**
	 * @brief Функция печати состояния зоны
	 *
	 * @param zone    зона, чьё состояние просят напечатать
	 * @param verbose признак подробной печати
	 *
	 */
	static void __awh_zone_describe__(::malloc_zone_t * zone, boolean_t verbose) noexcept {
		// Печатать нечего: состояние распределителя опрашивается его же средствами
		(void) zone; (void) verbose;
	}
	/**
	 * @brief Функция захвата замков зоны перед ветвлением процесса
	 *
	 * @param zone зона, чьи замки захватывают перед ветвлением
	 *
	 */
	static void __awh_zone_freeze__(::malloc_zone_t * zone) noexcept {
		// Зона нам известна
		(void) zone;
		// Если отклик перед ветвлением задан
		if(::__awh_zone_before__ != nullptr)
			// Захватываем замки распределителя
			(* ::__awh_zone_before__)();
	}
	/**
	 * @brief Функция освобождения замков зоны после ветвления процесса
	 *
	 * @param zone зона, чьи замки освобождают после ветвления
	 *
	 */
	static void __awh_zone_thaw__(::malloc_zone_t * zone) noexcept {
		// Зона нам известна
		(void) zone;
		// Если отклик у родителя задан
		if(::__awh_zone_after__ != nullptr)
			// Освобождаем замки распределителя
			(* ::__awh_zone_after__)();
	}
	/**
	 * @brief Функция сбора статистики зоны
	 *
	 * @param zone  зона, чью статистику собирают
	 * @param stats место, куда складывать статистику
	 *
	 */
	static void __awh_zone_collect__(::malloc_zone_t * zone, ::malloc_statistics_t * stats) noexcept {
		// Зона нам известна
		(void) zone;
		// Если собирать некуда
		if(stats == nullptr)
			// Собирать нечего
			return;
		// Обнуляем сведения о зоне
		::memset(stats, 0, sizeof(::malloc_statistics_t));
		/**
		 * @brief Задаём занятое прикладным кодом прямо сейчас
		 *
		 * @note Отвечаем настоящими величинами, а не нулями
		 *
		 * @details Нулями отвечать нельзя: сведения эти читают средства разбора памяти системы -
		 *          `leaks`, `heap`, Instruments, - и зона, отчитавшаяся пустотой, для них пуста.
		 *          Утечка в ней остаётся невидимой, а весь расход процесса выглядит вдвое меньше
		 *          настоящего.
		 *
		 * @note Опрос идёт СЧЁТЧИКАМИ, без замка кучи: средства разбора зовут сведения и
		 *       у остановленного процесса, где замок вправе оказаться захваченным чужим
		 *       потоком, - обращение к замку повесило бы разбор намертво
		 *
		 * @note Число блоков остаётся нулевым: посчитать его можно лишь обходом
		 *       удерживаемого, а тот ведётся только при включённом съёме мест выдачи.
		 *       Средства разбора числом этим лишь украшают печать, тогда как объём
		 *       читают всерьёз
		 *
		 */
		stats->size_in_use = awh::alloc::allocator::property(awh::alloc::property_t::ALLOCATED);
		// Задаём наибольшее занятое за время работы
		stats->max_size_in_use = awh::alloc::allocator::property(awh::alloc::property_t::PEAK);
		// Задаём взятое у системы под кучу
		stats->size_allocated = awh::alloc::allocator::property(awh::alloc::property_t::HEAP);
	}
	/**
	 * @brief Функция определения занятости зоны
	 *
	 * @param zone зона, чью занятость определяют
	 * @return     признак занятости зоны
	 *
	 */
	static boolean_t __awh_zone_busy__(::malloc_zone_t * zone) noexcept {
		// Зона нам известна
		(void) zone;
		// Отвечаем незанятостью
		return 0;
	}
	/**
	 * @brief Функция включения записи обращений к адресу
	 *
	 * @param zone    зона, для какой просят запись обращений
	 * @param address адрес, чьи обращения записывать
	 *
	 */
	static void __awh_zone_trace__(::malloc_zone_t * zone, void * address) noexcept {
		// Записи обращений мы не ведём: съём у распределителя будет свой
		(void) zone; (void) address;
	}
	/**
	 * @brief Функция перезаведения замков зоны у потомка ветвления
	 *
	 * @param zone зона, чьи замки перезаводят у потомка
	 *
	 */
	static void __awh_zone_relock__(::malloc_zone_t * zone) noexcept {
		// Зона нам известна
		(void) zone;
		// Если отклик у потомка задан
		if(::__awh_zone_child__ != nullptr)
			// Приводим распределитель в порядок у потомка
			(* ::__awh_zone_child__)();
	}
	/**
	 * Средства разбора нашей зоны
	 *
	 * Заполняются поимённо в захвате, а не записью по порядку: состав их у разных
	 * выпусков системы разный, и запись по порядку разъехалась бы при первом же
	 * добавленном поле - причём молча, сдвинув отклики на соседние места
	 */
	static ::malloc_introspection_t __awh_zone_introspect__;
	/**
	 * @brief Функция получения зоны, обслуживающей выделение памяти процесса
	 *
	 * @return обслуживающая зона либо nullptr
	 *
	 */
	static ::malloc_zone_t * __awh_zone_default_zone__() noexcept {
		// Перечень зон процесса
		::vm_address_t * zones = nullptr;
		// Число зон в перечне
		unsigned count = 0;
		/**
		 * Берём ПЕРВУЮ зону перечня, а не ответ `malloc_default_zone`
		 *
		 * Проверено опытом на Darwin 25.5 (macOS 26): `malloc_default_zone` отвечает
		 * не той зоной, что обслуживает выдачу, а неизменной обёрткой из общего
		 * образа системы, - и сверка с её ответом не сходится НИКОГДА, отчего захват
		 * отказывал при вполне удавшейся перестановке. Выдачу же обслуживает именно
		 * первая зона перечня
		 */
		if((::malloc_get_all_zones(0, nullptr, &zones, &count) == KERN_SUCCESS) && (count > 0))
			// Выводим первую зону перечня
			return reinterpret_cast <::malloc_zone_t *> (zones[0]);
		// Выводим ответ системы: иного пути не осталось
		return ::malloc_default_zone();
	}
	// Наша зона выделения памяти
	static ::malloc_zone_t __awh_zone__;
	/**
	 * @brief Функция выделения памяти прежним распределителем
	 *
	 * @param size требуемый размер в байтах
	 * @return     адрес выданной памяти либо nullptr
	 *
	 */
	static void * __awh_zone_prior_malloc__(size_t size) noexcept {
		// Если прежней зоны нет
		if(::__awh_zone_previous__ == nullptr)
			// Выдавать нечего
			return nullptr;
		// Выводим память, выданную прежней зоной
		return ::malloc_zone_malloc(::__awh_zone_previous__, size);
	}
	/**
	 * @brief Функция выделения обнулённой памяти прежним распределителем
	 *
	 * @param count число элементов
	 * @param size  размер элемента в байтах
	 * @return      адрес выданной памяти либо nullptr
	 *
	 */
	static void * __awh_zone_prior_calloc__(size_t count, size_t size) noexcept {
		// Если прежней зоны нет
		if(::__awh_zone_previous__ == nullptr)
			// Выдавать нечего
			return nullptr;
		// Выводим память, выданную прежней зоной
		return ::malloc_zone_calloc(::__awh_zone_previous__, count, size);
	}
	/**
	 * @brief Функция изменения размера памяти прежним распределителем
	 *
	 * @param ptr  адрес изменяемой памяти
	 * @param size требуемый размер в байтах
	 * @return     адрес выданной памяти либо nullptr
	 *
	 */
	static void * __awh_zone_prior_realloc__(void * ptr, size_t size) noexcept {
		// Если прежней зоны нет
		if(::__awh_zone_previous__ == nullptr)
			// Выдавать нечего
			return nullptr;
		// Выводим память, выданную прежней зоной
		return ::malloc_zone_realloc(::__awh_zone_previous__, ptr, size);
	}
	/**
	 * @brief Функция измерения блока прежним распределителем
	 *
	 * @warning Спрашивать `malloc_size` здесь НЕЛЬЗЯ: имя это обходит ВСЕ зоны процесса,
	 *          нашу в том числе, а наша зона отвечает на вопрос о размере нашим же
	 *          `msize`, - и тот, не узнав чужой блок, вновь зовёт `malloc_size`.
	 *          Возвратность эта срывала стек потомка после ветвления: падение выходило
	 *          в `Pages::discover` - самой глубокой точке пути, - и на слой страниц
	 *          указывало ложно
	 *
	 * @note Блок, выданный ТРЕТЬЕЙ зоной, здесь остаётся неопознанным: спросить о нём
	 *       можно лишь обходом зон, то есть той же возвратностью. Ответ нулём для него
	 *       совпадает с тем, что отвечала система до захвата
	 *
	 * @param ptr разбираемый адрес
	 * @return    размер блока, либо нуль если блок не прежней зоны
	 *
	 */
	static size_t __awh_zone_prior_measure__(const void * ptr) noexcept {
		// Если измерять нечего либо нечем
		if((ptr == nullptr) || (::__awh_zone_previous__ == nullptr) || (::__awh_zone_previous__->size == nullptr))
			// Измерять нечего
			return 0;
		// Выводим размер блока, спрошенный у САМОЙ прежней зоны, а не у обхода зон
		return (* ::__awh_zone_previous__->size)(::__awh_zone_previous__, ptr);
	}
	/**
	 * @brief Функция освобождения памяти прежним распределителем
	 *
	 * @param ptr адрес освобождаемой памяти
	 *
	 */
	static __AWH_INLINE__ void __awh_zone_prior_free__(void * ptr) noexcept {
		// Если освобождать нечего
		if(ptr == nullptr)
			// Освобождать нечего
			return;
		/**
		 * @brief Отдаём блок прежней основной зоне, если она его узнаёт
		 *
		 * @details Спрашиваем зону НАПРЯМУЮ, а не обходом: обход зон идёт и через нашу, а нам тут
		 *          делать нечего - блок сюда попал именно потому, что нашим не оказался.
		 *
		 * @warning Звать здесь `::free` НЕЛЬЗЯ - это бесконечная возвратность
		 *
		 *          Прежде здесь стояло именно оно, и довод был верен ровно до тех пор, пока
		 *          захват у macOS шёл ОДНОЙ зоной: имя `free` принадлежало тогда системе, та
		 *          разбирала блок по зонам и отдавала его владельцу. Двойной захват отдал это
		 *          имя НАМ - подмена имён связыванием идёт теперь и у macOS, - и круг замкнулся:
		 *          наш `free` не узнаёт чужого блока, зовёт прежнее освобождение, а прежнее зовёт
		 *          `::free`, то есть снова нас. Щупом поймано срывом стека на первом же
		 *          освобождении блока чужой зоны
		 *
		 * @note Тот же круг и по той же причине разорван у измерения блока - см. предупреждение
		 *       при `__awh_zone_prior_measure__`. Разница одна: там он вскрылся сразу, у ветвления процесса,
		 *       а здесь пролежал незамеченным - блоки, выданные мимо нас, в наборе проверок
		 *       не освобождаются
		 *
		 */
		if((::__awh_zone_previous__ != nullptr) && (::__awh_zone_previous__->size != nullptr) &&
		   ((* ::__awh_zone_previous__->size)(::__awh_zone_previous__, ptr) != 0)){
			// Отдаём блок прежней основной зоне
			::malloc_zone_free(::__awh_zone_previous__, ptr);
			// Освобождать больше нечего
			return;
		}
		/**
		 * Ищем зону блока разбором адреса
		 *
		 * Указатель мог быть выдан и ТРЕТЬЕЙ зоной - скажем, заведённой кем-то ещё, - и
		 * отдать его прежней означало бы порчу чужого учёта. Свою зону здесь отвергаем:
		 * ответь разбор ею, и мы вернулись бы к тому же кругу
		 */
		::malloc_zone_t * zone = ::malloc_zone_from_ptr(ptr);
		// Если зона блока найдена и она не наша
		if((zone != nullptr) && (zone != &::__awh_zone__)){
			// Отдаём блок выдавшей его зоне
			::malloc_zone_free(zone, ptr);
			// Освобождать больше нечего
			return;
		}
		/**
		 * Отдаём блок прежней основной зоне
		 *
		 * Владельца не нашлось: ни прежняя зона, ни разбор адреса блока не признали. До
		 * захвата такой указатель ушёл бы в ту же самую зону и получил бы от неё тот же
		 * ответ - оттого поведение здесь и не меняется ни на волос
		 */
		if(::__awh_zone_previous__ != nullptr)
			// Отдаём блок прежней основной зоне
			::malloc_zone_free(::__awh_zone_previous__, ptr);
	}
};

/**
 * @brief Метод захвата выделения памяти процесса
 *
 * @param hooks     наши функции, ставимые на место прежних
 * @param originals прежние функции, отдаваемые захватом
 * @return          признак состоявшегося захвата
 *
 */
bool awh::alloc::ZoneCapture::acquire(const functions_t & hooks, functions_t & originals) noexcept {
	// Если захват уже состоялся
	if(this->_acquired){
		// Отдаём прежде добытые функции
		originals = this->_originals;
		// Прежние функции отданы
		return true;
	}
	// Если наши функции заданы не полностью
	if((hooks.malloc == nullptr) || (hooks.free == nullptr) ||
	   (hooks.calloc == nullptr) || (hooks.realloc == nullptr) || (hooks.msize == nullptr))
		/**
		 * Отвечаем отказом
		 *
		 * Измерение блока здесь обязательно, в отличие от систем ELF: им система
		 * разбирает, какой зоне отдать освобождение, и без него зона негодна вовсе
		 */
		return false;
	// Запоминаем наши функции для откликов зоны
	::__awh_zone_hooks__ = hooks;
	/**
	 * Понуждаем зону сбрасываемой памяти завестись прежде нашей
	 *
	 * Заводится она лениво, и заведись она ПОСЛЕ нашей - оказалась бы в перечне
	 * впереди и перехватила бы выдачу на себя
	 */
	::malloc_default_purgeable_zone();
	// Получаем прежнюю основную зону процесса
	::malloc_zone_t * previous = ::__awh_zone_default_zone__();
	// Если прежней основной зоны нет
	if(previous == nullptr)
		// Отвечаем отказом
		return false;
	/**
	 * Запоминаем прежнюю зону ДО перестановки
	 *
	 * Прежние функции зовут её прямо, и запиши мы её после - они успели бы получить
	 * пустоту, если перестановка отказала бы посередине
	 */
	::__awh_zone_previous__ = previous;
	// Запоминаем прежнее выделение памяти
	this->_originals.malloc = &::__awh_zone_prior_malloc__;
	// Запоминаем прежнее освобождение памяти
	this->_originals.free = &::__awh_zone_prior_free__;
	// Запоминаем прежнее выделение обнулённой памяти
	this->_originals.calloc = &::__awh_zone_prior_calloc__;
	// Запоминаем прежнее изменение размера выделенной памяти
	this->_originals.realloc = &::__awh_zone_prior_realloc__;
	// Запоминаем прежнее измерение блока
	this->_originals.msize = &::__awh_zone_prior_measure__;
	// Обнуляем средства разбора нашей зоны
	::memset(&::__awh_zone_introspect__, 0, sizeof(::__awh_zone_introspect__));
	// Задаём метод перечисления блоков зоны
	::__awh_zone_introspect__.enumerator = &::__awh_zone_enumerate__;
	// Задаём метод определения хорошего размера блока
	::__awh_zone_introspect__.good_size = &::__awh_zone_rounded__;
	// Задаём метод проверки целостности зоны
	::__awh_zone_introspect__.check = &::__awh_zone_sound__;
	// Задаём метод печати состояния зоны
	::__awh_zone_introspect__.print = &::__awh_zone_describe__;
	// Задаём метод включения записи обращений к адресу
	::__awh_zone_introspect__.log = &::__awh_zone_trace__;
	// Задаём метод захвата замков зоны перед ветвлением процесса
	::__awh_zone_introspect__.force_lock = &::__awh_zone_freeze__;
	// Задаём метод освобождения замков зоны после ветвления процесса
	::__awh_zone_introspect__.force_unlock = &::__awh_zone_thaw__;
	// Задаём метод сбора статистики зоны
	::__awh_zone_introspect__.statistics = &::__awh_zone_collect__;
	// Задаём метод определения занятости зоны
	::__awh_zone_introspect__.zone_locked = &::__awh_zone_busy__;
	// Задаём метод перезаведения замков зоны у потомка ветвления
	::__awh_zone_introspect__.reinit_lock = &::__awh_zone_relock__;
	// Обнуляем нашу зону
	::memset(&::__awh_zone__, 0, sizeof(::__awh_zone__));
	// Задаём зоне метод определения размера блока
	::__awh_zone__.size = &::__awh_zone_measure__;
	// Задаём зоне метод выделения памяти
	::__awh_zone__.malloc = &::__awh_zone_reserve__;
	// Задаём зоне метод выделения обнулённой памяти
	::__awh_zone__.calloc = &::__awh_zone_reserve_zeroed__;
	// Задаём зоне метод выделения памяти с выравниванием по странице
	::__awh_zone__.valloc = &::__awh_zone_reserve_paged__;
	// Задаём зоне метод освобождения памяти
	::__awh_zone__.free = &::__awh_zone_discard__;
	// Задаём зоне метод изменения размера памяти
	::__awh_zone__.realloc = &::__awh_zone_resize__;
	// Задаём зоне метод разрушения
	::__awh_zone__.destroy = &::__awh_zone_demolish__;
	// Задаём зоне метод выделения памяти пачкой
	::__awh_zone__.batch_malloc = &::__awh_zone_reserve_batch__;
	// Задаём зоне метод освобождения памяти пачкой
	::__awh_zone__.batch_free = &::__awh_zone_discard_batch__;
	// Задаём зоне название, видимое средствами разбора памяти
	::__awh_zone__.zone_name = TITLE;
	// Задаём зоне средства разбора
	::__awh_zone__.introspect = &::__awh_zone_introspect__;
	/**
	 * Задаём выпуск зоны
	 *
	 * Выпуск девятый: он несёт освобождение с известным размером и отдачу памяти по
	 * требованию системы, но ещё не требует полей, каких мы не заполняем
	 */
	::__awh_zone__.version = 9;
	/**
	 * Задаём зоне метод выделения памяти с требуемым выравниванием
	 *
	 * Поле обязательное, а не по желанию: библиотека времени исполнения зовёт его без
	 * проверки на пустоту, и незаполненное валит процесс при первом же
	 * `posix_memalign`. Пустым оно и было, пока не вскрылось съёмом стека упавшего
	 * потомка ветвления
	 */
	::__awh_zone__.memalign = &::__awh_zone_reserve_aligned__;
	// Задаём зоне метод освобождения памяти с известным размером
	::__awh_zone__.free_definite_size = &::__awh_zone_discard_sized__;
	// Задаём зоне метод отдачи системе свободной памяти
	::__awh_zone__.pressure_relief = &::__awh_zone_relieve__;
	// Задаём зоне метод опознания принадлежности адреса
	::__awh_zone__.claimed_address = &::__awh_zone_claimed__;
	// Вносим нашу зону в перечень зон процесса
	::malloc_zone_register(&::__awh_zone__);
	/**
	 * Изымаем прежнюю основную зону и вносим её заново
	 *
	 * Признака «эта зона теперь основная» система не даёт: основной зовётся первая в
	 * перечне. Изъятие с повторным внесением уводит прежнюю основную в конец перечня,
	 * отчего первой оказывается наша
	 */
	if(previous != &::__awh_zone__){
		// Изымаем прежнюю основную зону
		::malloc_zone_unregister(previous);
		// Вносим прежнюю основную зону заново
		::malloc_zone_register(previous);
	}
	/**
	 * Сверяем, что первой в перечне стала наша зона
	 *
	 * Сверяем, а не полагаемся: перестановка может и не удаться. Отчитаться успехом,
	 * не сверив, значило бы обещать захват там, где его нет
	 */
	if(::__awh_zone_default_zone__() != &::__awh_zone__){
		// Изымаем нашу зону из перечня
		::malloc_zone_unregister(&::__awh_zone__);
		/**
		 * Возвращаем прежнюю основную зону на её место
		 *
		 * Возвращаем тем же приёмом: изъятие с повторным внесением ставит её первой
		 */
		if(::__awh_zone_default_zone__() != previous){
			// Изымаем прежнюю основную зону
			::malloc_zone_unregister(previous);
			// Вносим прежнюю основную зону заново
			::malloc_zone_register(previous);
		}
		// Обнуляем прежние функции
		this->_originals = functions_t();
		// Обнуляем прежнюю основную зону
		::__awh_zone_previous__ = nullptr;
		// Отвечаем отказом
		return false;
	}
	// Отмечаем захват состоявшимся
	this->_acquired = true;
	// Отдаём прежние функции
	originals = this->_originals;
	// Прежние функции отданы
	return true;
}
/**
 * @brief Метод снятия захвата
 *
 */
void awh::alloc::ZoneCapture::release() noexcept {
	// Если захват не состоялся
	if(!this->_acquired)
		// Снимать нечего
		return;
	// Изымаем нашу зону из перечня зон процесса
	::malloc_zone_unregister(&::__awh_zone__);
	/**
	 * Возвращаем прежнюю основную зону в начало перечня
	 */
	if((::__awh_zone_previous__ != nullptr) && (::__awh_zone_default_zone__() != ::__awh_zone_previous__)){
		// Изымаем прежнюю основную зону
		::malloc_zone_unregister(::__awh_zone_previous__);
		// Вносим прежнюю основную зону заново
		::malloc_zone_register(::__awh_zone_previous__);
	}
	/**
	 * Вносим нашу зону ОБРАТНО, за прежней основной
	 *
	 * Снятие захвата означает «не обслуживать НОВЫЕ выдачи», а не «забыть выданное».
	 * Память, розданную прикладному коду до снятия, освобождать по-прежнему обязаны мы:
	 * договор захвата так и записан - распределитель обязан пережить снятие.
	 *
	 * Изъятая же зона делает выданные ею блоки НИЧЬИМИ. Освобождение таких блоков идёт
	 * обходом зон, ни одна из них блока не признаёт, и библиотека времени исполнения
	 * валит процесс: `pointer being freed was not allocated`. Доказано образцом
	 * `sample/alloc/debug.cpp`: он снимал захват, а следом разрушался объект журнала,
	 * заведённый переменной `main`, - его `FileSink` выдан нами, а освобождается через
	 * `operator delete` из `libc++.dylib`, и тот идёт прямо к распределителю системы.
	 * Образец доходил до конца, печатал всё и валился уже ПОСЛЕ `main` кодом 134
	 *
	 * Внесённая обратно, зона основной НЕ становится - основная теперь прежняя, и новые
	 * выдачи идут мимо нас, - но обход зон её находит, и выданное нами освобождается
	 * нами же. Чужой блок с нею не спутается: `size` нашей зоны отвечает о нём нулём,
	 * и обход идёт дальше
	 */
	::malloc_zone_register(&::__awh_zone__);
	// Отмечаем захват снятым
	this->_acquired = false;
}
/**
 * @brief Метод определения состоявшегося захвата
 *
 * @return признак захвата
 *
 */
bool awh::alloc::ZoneCapture::acquired() const noexcept {
	// Выводим признак состоявшегося захвата
	return this->_acquired;
}
/**
 * @brief Метод опознания указателя, выданного прежним распределителем
 *
 * @param ptr разбираемый указатель
 * @return    признак принадлежности прежнему распределителю
 *
 */
bool awh::alloc::ZoneCapture::foreign(const void * ptr) const noexcept {
	// Если указатель не задан
	if(ptr == nullptr)
		// Опознавать нечего
		return false;
	/**
	 * Спрашиваем СНАЧАЛА себя
	 *
	 * `malloc_zone_from_ptr` для того негоден: проверено опытом на Darwin 25.5, он
	 * отвечает одной и той же обёрткой из общего образа системы на всякий блок -
	 * и на выданный нами, и на выданный прежним распределителем. Опознай мы по его
	 * ответу, свой блок числился бы чужим и уходил бы в чужое освобождение
	 */
	if((::__awh_zone__.size != nullptr) && ((* ::__awh_zone__.size)(&::__awh_zone__, ptr) != 0))
		// Указатель выдан нами
		return false;
	// Если прежней зоны нет
	if((::__awh_zone_previous__ == nullptr) || (::__awh_zone_previous__->size == nullptr))
		// Опознавать нечем
		return false;
	/**
	 * Спрашиваем прежнюю зону прямо
	 *
	 * Прямо, а не через перечень: зона отвечает размером своего блока и нулём у
	 * чужого, и ответ этот - единственный годный признак принадлежности
	 */
	return ((* ::__awh_zone_previous__->size)(::__awh_zone_previous__, ptr) != 0);
}
/**
 * @brief Метод определения владельца чужого блока
 *
 * @details Владелец здесь один на всю систему: зона не держит нескольких
 *          библиотек времени исполнения, и разбирать владельца нечего - звавший
 *          разбирается прежним общим набором
 *
 * @param ptr разбираемый указатель
 * @return    nullptr: владельцев несколько не бывает
 *
 */
const awh::alloc::functions_t * awh::alloc::ZoneCapture::owner(const void * ptr) const noexcept {
	// Отмечаем неиспользуемый параметр
	static_cast <void> (ptr);
	// Владельцев несколько не бывает
	return nullptr;
}
/**
 * @brief Метод получения названия способа захвата
 *
 * @return название способа захвата
 *
 */
const char * awh::alloc::ZoneCapture::name() const noexcept {
	// Выводим название способа захвата
	return "macOS malloc zone";
}
/**
 * @brief Метод задания откликов ветвления процесса
 *
 * @param before отклик перед ветвлением
 * @param after  отклик у родителя после ветвления
 * @param child  отклик у потомка после ветвления
 *
 */
void awh::alloc::ZoneCapture::fork(void (* before)(), void (* after)(), void (* child)()) noexcept {
	// Запоминаем отклик перед ветвлением
	::__awh_zone_before__ = before;
	// Запоминаем отклик у родителя после ветвления
	::__awh_zone_after__ = after;
	// Запоминаем отклик у потомка после ветвления
	::__awh_zone_child__ = child;
}
/**
 * @brief Метод получения прежних функций выделения памяти
 *
 * @return прежние функции
 *
 */
const awh::alloc::functions_t & awh::alloc::ZoneCapture::originals() const noexcept {
	// Выводим прежние функции выделения памяти
	return this->_originals;
}
/**
 * @brief Конструктор класса "ZoneCapture"
 *
 * @details Захват здесь НЕ снимается намеренно. Память, выданная нами, живёт дольше
 *          самого захвата: разрушители статических объектов чужих единиц трансляции
 *          освобождают её уже после нас, и снятие захвата обращает такое освобождение
 *          в осиротевшее. У macOS это видно сразу - система отвечает «pointer being
 *          freed was not allocated» и валит процесс на выходе; у прочих систем беда
 *          тише, но того же рода. Порядок разрушения статических объектов задаётся
 *          порядком связывания, оттого беда эта то видна, то нет: отдельный стенд
 *          проверок валился, а тот же набор в дереве проходил.
 *
 *          Снять захват можно лишь ЯВНО, вызовом `allocator::surrender`, - и звавший
 *          берёт на себя обязанность не освобождать выданное нами после этого.
 *          Распределители третьей стороны поступают так же: память при выходе процесса
 *          намеренно не возвращается вовсе.
 *
 */
awh::alloc::ZoneCapture::ZoneCapture() noexcept : _originals(), _acquired(false) {}
/**
 * @brief Деструктор класса "ZoneCapture"
 *
 * @note Память при выходе процесса намеренно не возвращается вовсе, как и у
 *       распределителей третьей стороны
 *
 */
awh::alloc::ZoneCapture::~ZoneCapture() noexcept {}

#endif

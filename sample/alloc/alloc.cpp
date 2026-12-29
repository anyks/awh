/**
 * @file alloc.cpp
 * @date 2026-08-23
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
 * @brief Пример работы с распределителем памяти — опрос расхода, настройка порядка отдачи памяти системе,
 *        отдача по просьбе, разбор адреса обращения, заслоны выданных блоков, учёт мест выдачи с обходом
 *        удерживаемого, доклады о крупной выдаче и об упоре в потолок, засев содержимого
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартные заголовочные файлы
 */
#include <vector>
#include <cstdio>
#include <cstring>

/**
 * Подключаем заголовочные файлы проекта
 */
#include "../../include/sys/macro/lib.hpp"
#include "../../include/alloc/alloc.hpp"
#include "../../include/sys/log.hpp"
#include "../../include/sys/fmk.hpp"

/**
 * Используем пространство имён AWH
 */
using namespace awh;

/**
 * @brief Метод печати расхода памяти
 *
 * @param title заголовок печатаемого свода
 *
 */
static void consumption(const char * title) noexcept {
	// Печатаем заголовок свода
	::printf("\n%s\n", title);
	/**
	 * Опрашиваем все шесть величин расхода
	 *
	 * Занятое прикладным кодом и взятое у системы - величины РАЗНЫЕ: первое считает то,
	 * что запросило приложение, второе - то, что распределитель взял у системы под кучу
	 */
	::printf("  used by application: %zu bytes\n", alloc::allocator::property(alloc::property_t::ALLOCATED));
	::printf("  peak during runtime: %zu bytes\n", alloc::allocator::property(alloc::property_t::PEAK));
	::printf("  taken from system for heap: %zu bytes\n", alloc::allocator::property(alloc::property_t::HEAP));
	::printf("  free in thread caches: %zu bytes\n", alloc::allocator::property(alloc::property_t::CACHED));
	::printf("  free in heap: %zu bytes\n", alloc::allocator::property(alloc::property_t::PAGEFREE));
	::printf("  returned to system: %zu bytes\n", alloc::allocator::property(alloc::property_t::UNMAPPED));
}
/**
 * @brief Метод печати разбора адреса обращения
 *
 * @param title заголовок разбора
 * @param addr  разбираемый адрес
 *
 */
static void diagnose(const char * title, const void * addr) noexcept {
	// Разбираем адрес обращения
	const alloc::region_t region = alloc::allocator::resolve(addr);
	// Название происхождения адреса
	const char * origin = "failed to parse";
	/**
	 * Переводим происхождение адреса в понятное человеку
	 */
	switch(static_cast <uint8_t> (region.origin)){
		// Память нам не принадлежит вовсе
		case static_cast <uint8_t> (alloc::origin_t::FOREIGN): origin = "foreign memory"; break;
		// Разыменование нулевого указателя
		case static_cast <uint8_t> (alloc::origin_t::NULLPAGE): origin = "zero page"; break;
		// Живой выданный блок
		case static_cast <uint8_t> (alloc::origin_t::LIVE): origin = "live allocated block"; break;
		// Блок освобождён, но ещё под карантином
		case static_cast <uint8_t> (alloc::origin_t::FREED): origin = "freed block in quarantine"; break;
		// Адрес за концом блока
		case static_cast <uint8_t> (alloc::origin_t::OVERRUN): origin = "access PAST THE END of block"; break;
		// Адрес перед началом блока
		case static_cast <uint8_t> (alloc::origin_t::UNDERRUN): origin = "access BEFORE block start"; break;
	}
	// Печатаем разбор адреса
	::printf("  %-34s -> %s", title, origin);
	// Если блок опознан
	if(region.begin != nullptr)
		// Печатаем границы и смещение внутри блока
		::printf(" (start %p, size %zu, offset %ld)",
		 region.begin, region.size, static_cast <long> (region.offset));
	// Переводим строку
	::printf("\n");
}
/**
 * @brief Главная функция приложения
 *
 * @return код выхода из приложения
 *
 */
int32_t main() noexcept {
	/**
	 * Выполняем заведение модуля ядра первым делом
	 *
	 * @note Заведение захватывает выдачу памяти процесса и обязано идти
	 *       ДО всякой выдачи и ДО порождения потоков
	 */
	fmk::initialize();
	/**
	 * Заводим фреймворк
	 *
	 * Захват выдачи памяти процесса делает САМ конструктор фреймворка, единожды за
	 * процесс. Отдельно звать `capture` приложению незачем
	 */
	// Печатаем расход сразу за заведением
	::consumption("Memory usage right after framework initialization");
	/**
	 * Задаём порядок работы распределителя
	 *
	 * Настройки задаются ВЫЗОВОМ, а не переменной окружения: управление памятью
	 * принадлежит приложению, а не окружению, в каком его запустили
	 */
	{
		// Берём действующие настройки, чтобы не затереть заданное прежде
		alloc::options_t options = alloc::allocator::options();
		/**
		 * Отдаём память системе лишь по просьбе
		 *
		 * Сервер, отдающий страницы посреди наплыва запросов, платит за это задержкой:
		 * когда отдавать - решает приложение
		 */
		options.purgeMode = alloc::purge_t::MANUAL;
		// Просим засевать освобождаемое заметным образом
		options.fill = alloc::fill_t::JUNK;
		// Берём под заслоны каждую двадцатую выдачу
		options.guardRate = 20;
		// Берём под учёт места выдачи каждую пятую выдачу
		options.profileRate = 5;
		// Докладываем о всякой выдаче свыше мегабайта
		options.reportLarge = (1024 * 1024);
		/**
		 * Удерживаем освобождённое карантином
		 *
		 * Без карантина освобождённый блок тут же уходит в списки свободных, и обращение
		 * по висячему указателю неотличимо от обращения к живому: разбор ответит «живой
		 * блок», потому что блок этот уже принадлежит новому владельцу
		 */
		options.quarantine = (1024 * 1024);
		// Задаём требуемые настройки
		alloc::allocator::options(options);
	}
	/**
	 * Ставим отклик доклада о крупной выдаче
	 *
	 * Ищет того, кто просит помногу: адрес и размер выдачи приходят сюда
	 */
	alloc::allocator::onLarge([](const void * addr, const size_t size) noexcept -> void {
		// Записываем доклад о крупной выдаче в журнал
		log::print("Large allocation: %zu bytes at %p", log::flag_t::INFO, size, addr);
	});
	/**
	 * Ставим отклик упора в потолок кучи
	 *
	 * Зовётся, когда куче запрещено брать у системы сверх заданного
	 */
	alloc::allocator::onLimit([](const size_t taken) noexcept -> void {
		// Записываем доклад об упоре в потолок в журнал
		log::print("Heap hit the ceiling: %zu bytes allocated", log::flag_t::WARNING, taken);
	});
	/**
	 * Занимаем память и смотрим, как меняется расход
	 */
	std::vector <void *> blocks;
	// Отводим место под перечень блоков заранее
	blocks.reserve(4096);
	/**
	 * Перебираем занимаемые блоки
	 */
	for(size_t i = 0; i < 4096; i++)
		// Занимаем очередной блок
		blocks.push_back(::malloc(64 + (i % 512)));
	/**
	 * Занимаем крупный блок
	 *
	 * Размер взят выше порога крупной выдачи (кусок кучи 4 МБ) и НЕ кратен странице:
	 * такой блок обслуживает отдельный слой, и затребованный размер он помнит - оттого
	 * хвост до границы страницы опознаётся переполнением, а не живой памятью
	 */
	const size_t enormous = ((5 * 1024 * 1024) + 100);
	// Занимаем крупный блок: он вызовет и доклад о крупной выдаче
	void * huge = ::malloc(enormous);
	// Печатаем расход под нагрузкой
	::consumption("Memory usage under load");
	/**
	 * Разбираем адреса обращения
	 *
	 * Это и есть разбор сбоя: получив адрес из обработчика сбоя, приложение узнаёт,
	 * что именно случилось, - а не гадает по снимку памяти
	 */
	::printf("\nParsing access addresses\n");
	// Разбираем нулевой указатель со смещением
	::diagnose("null dereference with offset", reinterpret_cast <const void *> (0x20));
	// Разбираем адрес на стеке
	::diagnose("stack address", &blocks);
	// Разбираем живой блок
	::diagnose("live allocated block", blocks[100]);
	/**
	 * Разбираем адрес за концом крупной выдачи
	 *
	 * Берём крупный блок, а не блок разряда: разряд округляет размер вверх, и запас
	 * внутри разряда принадлежит тому же блоку - обращение туда числится живым, а не
	 * переполнением. У крупной же выдачи область приведена к границе страницы, и хвост
	 * за концом затребованного - наш, оттого переполнение там видно
	 */
	::diagnose("address past the end of the large allocation",
	 reinterpret_cast <const uint8_t *> (huge) + enormous + 8);
	/**
	 * Разбираем освобождённый блок, удерживаемый карантином
	 *
	 * Карантин удерживает освобождённое, чтобы обращение по висячему указателю
	 * опозналось, а не досталось новому владельцу
	 */
	{
		// Запоминаем адрес возвращаемого блока
		void * dangling = blocks[200];
		// Освобождаем блок
		::free(dangling);
		// Снимаем блок с учёта: он уже возвращён
		blocks[200] = nullptr;
		// Разбираем адрес освобождённого блока
		::diagnose("dangling pointer", dangling);
	}
	/**
	 * Обходим удерживаемое, взятое под учёт мест выдачи
	 *
	 * Учёт выборочный: под него попадает каждая пятая выдача, как задано выше. Обход
	 * прекращается ответом `false`
	 */
	::printf("\nRetained allocation sites\n");
	// Число напечатанных записей
	size_t printed = 0;
	/**
	 * Обходим удерживаемое ЦЕЛИКОМ, печатая лишь первые записи
	 *
	 * Обход прекращается ответом `false`, но тогда и ответ метода - число ПРОЙДЕННЫХ
	 * записей, а не всех удерживаемых. Прекрати мы обход после третьей печати - метод
	 * ответил бы «четыре», и подпись под сводом лгала бы
	 */
	const size_t held = alloc::allocator::holdings([&printed](const alloc::holding_t & holding) noexcept -> bool {
		// Если печатать больше не нужно
		if(printed < 3){
			// Считаем напечатанную запись
			printed++;
			// Печатаем запись об удерживаемом блоке
			::printf("  block %p, requested %zu bytes, stack depth %zu\n",
			 holding.block, holding.size, holding.depth);
		}
		// Продолжаем обход
		return true;
	});
	// Печатаем число удерживаемых блоков
	::printf("  total tracked: %zu blocks out of 4096 allocated\n", held);
	/**
	 * Освобождаем занятое и отдаём память системе
	 */
	for(void * block : blocks){
		// Если блок уже возвращён
		if(block == nullptr)
			// Возвращать нечего
			continue;
		// Освобождаем очередной блок
		::free(block);
	}
	// Освобождаем крупный блок
	::free(huge);
	// Печатаем расход до отдачи системе
	::consumption("Memory usage after freeing but BEFORE returning to system");
	/**
	 * Просим отдать память системе
	 *
	 * Способ отдачи задан выше как `MANUAL`: без этой просьбы освобождённое осталось бы
	 * лежать в куче нашим
	 */
	const size_t given = alloc::allocator::purge();
	// Печатаем объём отданного системе
	::printf("\nReturned to the system on request: %zu bytes\n", given);
	// Печатаем расход после отдачи
	::consumption("Memory usage AFTER returning to system");
	// Выводим успешный код выхода
	return EXIT_SUCCESS;
}

/**
 * @file keeper.cpp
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
 * @brief Пример работы с укрытой памятью — прямая выдача через `secure`, опрос состоявшейся защиты,
 *        хранилища языка на распределителе `Keeper`, возврат через `release`
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартные заголовочные файлы
 */
#include <map>
#include <string>
#include <vector>
#include <cstdio>
#include <cstring>

/**
 * Подключаем заголовочные файлы проекта
 */
#include "../../include/sys/macro/lib.hpp"
#include "../../include/alloc/alloc.hpp"
#include "../../include/alloc/keeper.hpp"
#include "../../include/sys/log.hpp"
#include "../../include/sys/fmk.hpp"

/**
 * Используем пространство имён AWH
 */
using namespace awh;

/**
 * @brief Метод печати состоявшейся защиты блока
 *
 * @param title   заголовок печатаемого свода
 * @param shelter сведения о защите выданного блока
 *
 */
static void protection(const char * title, const alloc::shelter_t & shelter) noexcept {
	/**
	 * Печатаем то, что состоялось НА ДЕЛЕ, а не то, о чём просили
	 *
	 * Укрытия от снимка памяти нет у Linux, macOS и NetBSD, а запрет подкачки требует
	 * прав у illumos и ограничен пределом у всех систем. Молчаливое понижение защиты
	 * хуже честного отказа: годится ли она, решает звавший, а не распределитель
	 */
	::printf("%s\n", title);
	::printf("  protected from memory snapshot: %s\n", (shelter.hidden ? "yes" : "NO"));
	::printf("  swapping disabled: %s\n", (shelter.wired ? "yes" : "NO"));
}
/**
 * @brief Метод, показывающий прямую выдачу укрытой памяти
 *
 */
static void direct() noexcept {
	// Сведения о состоявшейся защите
	alloc::shelter_t shelter;
	/**
	 * Просим укрытую память под опознаватель сеанса
	 *
	 * Выдача идёт СТРАНИЦАМИ: укрытие и запрет подкачки система выдаёт не мельче
	 * страницы, оттого сорок восемь байт обойдутся в целую страницу. Держать здесь
	 * мелочь россыпью расточительно - место это заведено под ключи и пароли
	 */
	void * secret = alloc::allocator::secure(48, &shelter);
	// Если выдать укрытую память не вышло
	if(secret == nullptr){
		// Сообщаем о неудаче
		::printf("Failed to allocate concealed memory\n");
		// Выходим из метода
		return;
	}
	// Заполняем выданное содержимым
	::memcpy(secret, "0123456789abcdef0123456789abcdef0123456789abcde", 48);
	// Печатаем состоявшуюся защиту
	::protection("\nDirect allocation of concealed memory for a session id", shelter);
	/**
	 * Спрашиваем распределитель, чем он считает выданный адрес
	 *
	 * Укрытая выдача - такой же наш блок, как и обычный: разбор адреса узнаёт её
	 */
	const alloc::region_t region = alloc::allocator::resolve(secret);
	// Печатаем то, чем распределитель считает выданный адрес
	::printf("  address parse: %s, size %zu bytes\n",
	 ((region.origin == alloc::origin_t::LIVE) ? "live allocated block" : "NOT a live block"), region.size);
	/**
	 * Возвращаем укрытую память через `release`, а НЕ через `free`
	 *
	 * Совпадают они лишь там, где захват выдачи памяти процесса состоялся: у macOS и
	 * MS Windows без захвата `free` принадлежит системе и нашу область не узнаёт - она
	 * валит программу отказом «pointer being freed was not allocated»
	 *
	 * Затирать содержимое перед возвратом не нужно: затирание обещано самой укрытой
	 * выдачей - распределитель обнуляет область прежде, чем вернуть её системе
	 */
	alloc::allocator::release(secret);
	// Сообщаем о возврате
	::printf("  memory returned via release, contents wiped by allocator\n");
}
/**
 * @brief Метод, показывающий хранилища языка на укрытой памяти
 *
 */
static void containers() noexcept {
	// Тип строки, содержимое которой лежит в укрытой памяти
	typedef std::basic_string <char, std::char_traits <char>, alloc::Keeper <char>> secret_t;
	// Тип перечня байтов, лежащего в укрытой памяти
	typedef std::vector <uint8_t, alloc::Keeper <uint8_t>> key_t;
	/**
	 * Тип отображения имени на ключ
	 *
	 * Распределитель здесь задан для пары, а на узлы дерева его переносит `rebind`:
	 * хранилищу узлов не видно, чем выдаётся память самой пары
	 */
	typedef std::map <secret_t, key_t, std::less <secret_t>,
	 alloc::Keeper <std::pair <const secret_t, key_t>>> store_t;
	/**
	 * Строка берётся ДЛИННАЯ намеренно
	 *
	 * Короткая строка живёт внутри самого объекта - хранилище языка держит запас на
	 * месте и к распределителю не обращается вовсе. Пароль на десяток знаков, положенный
	 * в такую строку, укрытым НЕ станет, и это свойство языка, а не наш пробел
	 */
	secret_t password("password longer than the internal string reserve and therefore stored in concealed memory");
	// Заводим ключ на укрытой памяти
	key_t key(64, 0xA5);
	// Заводим хранилище ключей на укрытой памяти
	store_t store;
	// Кладём ключ в хранилище
	store.emplace(password, key);
	// Печатаем свод по хранилищам
	::printf("\nLanguage storages in concealed memory\n");
	::printf("  password length: %zu characters\n", password.size());
	::printf("  key length: %zu bytes\n", key.size());
	::printf("  records in storage: %zu\n", store.size());
	/**
	 * Спрашиваем распределитель, чем он считает содержимое строки
	 *
	 * Адрес этот выдан `Keeper`-ом, стало быть укрытой выдачей: разбор обязан узнать в
	 * нём живой блок. Если бы строка оказалась короткой, разбор ответил бы «чужая
	 * память» - содержимое лежало бы на стеке внутри самого объекта
	 */
	const alloc::region_t region = alloc::allocator::resolve(password.data());
	// Печатаем то, чем распределитель считает содержимое строки
	::printf("  line content: %s\n",
	 ((region.origin == alloc::origin_t::LIVE) ? "lies in concealed memory" : "lies INSIDE the object (string reserve)"));
	/**
	 * Хранилища освобождать вручную не нужно
	 *
	 * Уходя, они зовут `deallocate` распределителя, а тот - `release`. Затирание
	 * содержимого обещано самой укрытой выдачей
	 */
}
/**
 * @brief Метод, показывающий цену страничной выдачи
 *
 */
static void expense() noexcept {
	// Число выдач, на которых показываем цену
	const size_t count = 16;
	// Перечень выданных блоков
	void * blocks[count];
	// Запоминаем расход до выдачи
	const size_t before = alloc::allocator::property(alloc::property_t::HEAP);
	// Выполняем перебор выдач
	for(size_t i = 0; i < count; i++)
		// Просим по шестнадцать байт укрытой памяти
		blocks[i] = alloc::allocator::secure(16, nullptr);
	// Запоминаем расход после выдачи
	const size_t after = alloc::allocator::property(alloc::property_t::HEAP);
	/**
	 * Печатаем цену выдачи россыпью
	 *
	 * Просили 256 байт, а взято у системы кратно странице на КАЖДУЮ выдачу: мельче
	 * страницы система укрытие не выдаёт
	 */
	::printf("\nPage allocation cost\n");
	::printf("  requested: %zu bytes (%zu allocations of 16)\n", (count * 16), count);
	::printf("  taken from system: %zu bytes\n", ((after > before) ? (after - before) : 0));
	// Выполняем перебор выданных блоков
	for(size_t i = 0; i < count; i++){
		// Если блок выдан
		if(blocks[i] != nullptr)
			// Возвращаем блок распределителю
			alloc::allocator::release(blocks[i]);
	}
}
/**
 * @brief Функция входа в приложение
 *
 * @param argc длина массива параметров
 * @param argv массив параметров
 * @return     код выхода из приложения
 *
 */
int32_t main(int32_t argc, char * argv[]) noexcept {
	/**
	 * Выполняем заведение модуля ядра первым делом
	 *
	 * @note Заведение захватывает выдачу памяти процесса и обязано идти
	 *       ДО всякой выдачи и ДО порождения потоков
	 */
	fmk::initialize();
	// Параметры приложения здесь не нужны
	static_cast <void> (argc);
	static_cast <void> (argv);
	// Устанавливаем название приложения журналу
	log::name(AWH_SHORT_NAME);
	// Показываем прямую выдачу укрытой памяти
	::direct();
	// Показываем хранилища языка на укрытой памяти
	::containers();
	// Показываем цену страничной выдачи
	::expense();
	// Выводим успешный код выхода
	return EXIT_SUCCESS;
}

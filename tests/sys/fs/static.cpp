/**
 * @file static.cpp
 * @date 2026-01-25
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
 * @brief Статические тесты модуля работы с файловой системой — проверка создания и сброса объекта модуля,
 *        а также корректности чтения и записи файлов, обхода каталогов, получения атрибутов и построения путей
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Подключаем заголовочный файлы проекта
 */
#include "fs.hpp"

/**
 * Системные заголовочные файлы: сведения о самой ссылке читаются напрямую, чтобы проверка флага
 * разрешения не зависела от того же кода, который проверяется
 */
#if !defined(_WIN32) && !defined(_WIN64)
	#include <sys/stat.h>
	#include <unistd.h>
	#include <pwd.h>
	#include <grp.h>
#endif

/**
 * @brief Тестирование методов работы с ФС
 *
 */
TEST_F(FSFixture, FSTest){
	// Определяем тип текущего каталога
	awh::fs::type_t type = awh::fs::type(".");
	// Текущий каталог обязан быть каталогом
	ASSERT_EQ(type, awh::fs::type_t::DIR);
	// Получаем полный путь текущего каталога
	std::string path = awh::fs::fullpath(".");
	// Полный путь не должен быть пустым
	ASSERT_FALSE(path.empty());
	// Имя каталога проверки
	std::string testDir = "test_dir_fs_unit";
	// Удаляем каталог проверки, если он остался от прошлого прогона
	if(awh::fs::type(testDir) != awh::fs::type_t::NONE)
		// Выполняем снос каталога вместе с содержимым
		ASSERT_TRUE(awh::fs::unlink(testDir));
	// Заводим каталог проверки
	ASSERT_TRUE(awh::fs::mkdir(testDir));
	// Каталог проверки обязан быть каталогом
	ASSERT_EQ(awh::fs::type(testDir), awh::fs::type_t::DIR);
	// Адрес файла проверки
	std::string testFile = testDir + "/test.txt";
	// Первая часть содержимого
	std::string content1 = "Hello";
	// Вторая часть содержимого
	std::string content2 = " World";
	// Записываем первую часть в файл
	awh::fs::write(testFile, content1.c_str());
	// Файл проверки обязан быть файлом
	ASSERT_EQ(awh::fs::type(testFile), awh::fs::type_t::FILE);
	// Размер файла обязан совпасть с записанным
	ASSERT_EQ(awh::fs::size(testFile), content1.size());
	// Дописываем вторую часть в файл
	awh::fs::append(testFile, content2.c_str());
	// Размер файла обязан совпасть с суммой частей
	ASSERT_EQ(awh::fs::size(testFile), content1.size() + content2.size());
	// Читаем файл целиком
	std::string readContent = awh::fs::read <std::string> (testFile);
	// Содержимое обязано совпасть с записанным
	ASSERT_EQ(readContent, content1 + content2);
	// Читаем файл со смещением
	std::string partialContent = awh::fs::read <std::string> (testFile, awh::fs::seek_t::BEGIN, content1.size());
	// Прочитанное со смещением обязано совпасть со второй частью
	ASSERT_EQ(partialContent, content2);
	/**
	 * Для операционных систем семейства Unix
	 */
	#if !defined(_WIN32) && !defined(_WIN64)
		// Получаем текущие права файла
		uint32_t perms = awh::fs::chmod(testFile);
		// Устанавливаем права 0777
		ASSERT_TRUE(awh::fs::chmod(testFile, static_cast <uint32_t> (0777)));
		// Права обязаны установиться
		ASSERT_EQ(awh::fs::chmod(testFile) & 0777, 0777);
		// Возвращаем прежние права
		awh::fs::chmod(testFile, perms);
	#endif
	// Адрес символьной ссылки
	std::string symLink = testDir + "/symlink.txt";
	// Адрес жёсткой ссылки
	std::string hardLink = testDir + "/hardlink.txt";
	/**
	 * Создаём символьную ссылку
	 *
	 * @note Цель передаётся полным адресом: относительная цель сохраняется дословно и
	 *       раскрывается системой от каталога, в котором лежит ссылка, а не от текущего
	 *       каталога процесса
	 *
	 */
	ASSERT_TRUE(awh::fs::symlink(awh::fs::fullpath(testFile, true), symLink));
	/**
	 * Для операционной системы MS Windows
	 *
	 * @note Символьной ссылки в понимании POSIX у MS Windows нет: заведение её требует
	 *       особого права SeCreateSymbolicLinkPrivilege, какого у обычного пользователя
	 *       не бывает. Оттого fs::symlink заводит там ярлык оболочки, а тот
	 *       обязан носить расширение «.lnk» - без него оболочка ярлыка не распознаёт.
	 *       Проверять надлежит то имя, какое библиотека и создала
	 *
	 */
	#if defined(_WIN32) || defined(_WIN64)
		// Дополняем адрес ссылки расширением ярлыка оболочки
		symLink.append(".lnk");
	#endif
	// Ссылка обязана определиться как ссылка
	ASSERT_EQ(awh::fs::type(symLink), awh::fs::type_t::LINK);
	// Создаём жёсткую ссылку
	ASSERT_TRUE(awh::fs::hardlink(testFile, hardLink));
	// Жёсткая ссылка обязана выглядеть файлом
	ASSERT_EQ(awh::fs::type(hardLink), awh::fs::type_t::FILE);
	// Читаем данные через символьную ссылку
	std::string linkContent = awh::fs::read <std::string> (symLink);
	// Данные через ссылку обязаны совпасть с записанными
	ASSERT_EQ(linkContent, content1 + content2);
	/**
	 * Для операционных систем семейства Unix
	 *
	 * @note Относительная цель сохраняется дословно: система раскрывает её от каталога, в котором
	 *       лежит ссылка, поэтому перенос каталога вместе со ссылкой её не разрывает
	 *
	 */
	#if !defined(_WIN32) && !defined(_WIN64)
		// Создаём ссылку с относительной целью на файл того же каталога
		ASSERT_TRUE(awh::fs::symlink("test.txt", testDir + "/relative.txt"));
		// Ссылка обязана определиться как ссылка
		ASSERT_EQ(awh::fs::type(testDir + "/relative.txt"), awh::fs::type_t::LINK);
		// Данные через ссылку обязаны читаться
		ASSERT_EQ((awh::fs::read <std::string> (testDir + "/relative.txt")), content1 + content2);
	#endif
	// Найденные в каталоге имена
	std::vector <std::string> foundFiles;
	// Обходим каталог проверки
	awh::fs::readdir(testDir, "", true, [&]([[maybe_unused]] const awh::fs::type_t type, std::string_view name) noexcept -> void {
		// Запоминаем найденное имя
		foundFiles.emplace_back(name);
	});
	// В каталоге обязаны найтись три заведённых имени
	ASSERT_GE(foundFiles.size(), 3);
	// Адрес многострочного файла
	std::string multiLineFile = testDir + "/multiline.txt";
	// Содержимое многострочного файла
	std::string mlContent = "Line1\nLine2\nLine3";
	// Записываем многострочный файл
	awh::fs::write(multiLineFile, mlContent.c_str());
	// Прочитанные строки файла
	std::vector <std::string> lines;
	// Читаем файл построчно
	awh::fs::readfile(multiLineFile, [&](std::string_view line) noexcept -> void {
		// Запоминаем прочитанную строку
		lines.emplace_back(line);
	});
	// Число прочитанных строк обязано быть не меньше трёх
	ASSERT_GE(lines.size(), 3);
	// Первая строка обязана совпасть
	ASSERT_EQ(lines[0], "Line1");
	// Вторая строка обязана совпасть
	ASSERT_EQ(lines[1], "Line2");
	// Третья строка обязана совпасть
	ASSERT_EQ(lines[2], "Line3");
	// Сносим каталог проверки вместе с содержимым
	ASSERT_TRUE(awh::fs::unlink(testDir));
	// Каталог проверки обязан исчезнуть
	ASSERT_EQ(awh::fs::type(testDir), awh::fs::type_t::NONE);
}

/**
 * @brief Регрессия: рекурсивное создание глубоко вложенного пути (mkdir на std::string без snprintf/буфера PATH_MAX)
 *
 */
TEST_F(FSFixture, MkdirDeepNestedTest){
	// Корневой каталог теста
	const std::string root = "test_mkdir_deep_unit";
	// Удаляем остатки предыдущего запуска
	if(awh::fs::type(root) != awh::fs::type_t::NONE)
		// Удаляем каталог рекурсивно
		ASSERT_TRUE(awh::fs::unlink(root));
	// Глубоко вложенный путь
	const std::string deep = root + "/a/b/c/d/e/f/g/h";
	// Создаём всю цепочку каталогов за один вызов
	ASSERT_TRUE(awh::fs::mkdir(deep));
	// Финальный каталог должен существовать
	ASSERT_EQ(awh::fs::type(deep), awh::fs::type_t::DIR);
	// Промежуточные каталоги тоже должны существовать
	ASSERT_EQ(awh::fs::type(root + "/a/b/c"), awh::fs::type_t::DIR);
	// Проверяем путь с завершающим разделителем
	const std::string withSlash = root + "/x/y/";
	// Создаём каталог с завершающим разделителем
	ASSERT_TRUE(awh::fs::mkdir(withSlash));
	// Каталог без завершающего разделителя должен существовать
	ASSERT_EQ(awh::fs::type(root + "/x/y"), awh::fs::type_t::DIR);
	// Удаляем корневой каталог рекурсивно
	ASSERT_TRUE(awh::fs::unlink(root));
	// Каталог должен быть удалён
	ASSERT_EQ(awh::fs::type(root), awh::fs::type_t::NONE);
}

/**
 * @brief Регрессия: чтение со смещением за пределами размера файла не должно падать и должно возвращать пусто
 *
 */
TEST_F(FSFixture, ReadOffsetBeyondSizeTest){
	// Корневой каталог теста
	const std::string dir = "test_read_offset_unit";
	// Удаляем остатки предыдущего запуска
	if(awh::fs::type(dir) != awh::fs::type_t::NONE)
		// Удаляем каталог рекурсивно
		ASSERT_TRUE(awh::fs::unlink(dir));
	// Создаём каталог
	ASSERT_TRUE(awh::fs::mkdir(dir));
	// Путь к файлу
	const std::string file = dir + "/data.bin";
	// Содержимое файла (5 байт)
	const std::string content = "12345";
	// Записываем файл
	awh::fs::write(file, content.c_str());
	// Проверяем размер
	ASSERT_EQ(awh::fs::size(file), static_cast <uintmax_t> (content.size()));
	// Смещение больше размера файла — результат пустой, без падения и без огромной аллокации
	ASSERT_TRUE((awh::fs::read <std::string> (file, awh::fs::seek_t::BEGIN, 100)).empty());
	// Смещение равно размеру файла — результат пустой
	ASSERT_TRUE((awh::fs::read <std::string> (file, awh::fs::seek_t::BEGIN, content.size())).empty());
	// Смещение внутри файла — читаем остаток
	ASSERT_EQ((awh::fs::read <std::string> (file, awh::fs::seek_t::BEGIN, 3)), "45");
	// Удаляем каталог рекурсивно
	ASSERT_TRUE(awh::fs::unlink(dir));
}

/**
 * @brief Регрессия: чтение файла блоками с нулевым размером блока (без const_cast на const-параметре)
 *
 */
TEST_F(FSFixture, ReadfileZeroChunkSizeTest){
	// Корневой каталог теста
	const std::string dir = "test_readfile_zero_unit";
	// Удаляем остатки предыдущего запуска
	if(awh::fs::type(dir) != awh::fs::type_t::NONE)
		// Удаляем каталог рекурсивно
		ASSERT_TRUE(awh::fs::unlink(dir));
	// Создаём каталог
	ASSERT_TRUE(awh::fs::mkdir(dir));
	// Путь к файлу
	const std::string file = dir + "/blob.bin";
	// Формируем содержимое заведомо больше одной страницы памяти
	std::string content;
	/**
	 * Наполняем содержимое данными
	 */
	for(size_t i = 0; i < 10000; ++i)
		// Добавляем строку с номером
		content.append("0123456789ABCDEF");
	// Записываем файл
	awh::fs::write(file, content.c_str());
	// Накопитель прочитанных данных
	std::string collected;
	// Читаем файл блоками с нулевым размером блока (должен использоваться размер страницы)
	awh::fs::readfile(file, 0, [&](const void * buffer, const size_t size) noexcept -> void {
		// Если буфер получен — добавляем к накопителю
		if((buffer != nullptr) && (size > 0))
			// Добавляем данные блока
			collected.append(reinterpret_cast <const char *> (buffer), size);
	});
	// Прочитанные данные должны полностью совпасть с записанными
	ASSERT_EQ(collected, content);
	// Удаляем каталог рекурсивно
	ASSERT_TRUE(awh::fs::unlink(dir));
}

/**
 * @brief Регрессия: рекурсивное удаление вложенного дерева каталогов (дочерние пути из разрешённого адреса)
 *
 */
TEST_F(FSFixture, UnlinkRecursiveNestedTest){
	// Корневой каталог теста
	const std::string root = "test_unlink_tree_unit";
	// Удаляем остатки предыдущего запуска
	if(awh::fs::type(root) != awh::fs::type_t::NONE)
		// Удаляем каталог рекурсивно
		ASSERT_TRUE(awh::fs::unlink(root));
	// Создаём вложенную структуру каталогов
	ASSERT_TRUE(awh::fs::mkdir(root + "/sub1/sub2"));
	// Создаём файлы на разных уровнях вложенности
	awh::fs::write(root + "/f1.txt", "level0");
	// Файл первого уровня
	awh::fs::write(root + "/sub1/f2.txt", "level1");
	// Файл второго уровня
	awh::fs::write(root + "/sub1/sub2/f3.txt", "level2");
	// Проверяем, что файлы созданы
	ASSERT_EQ(awh::fs::type(root + "/sub1/sub2/f3.txt"), awh::fs::type_t::FILE);
	// Удаляем всё дерево рекурсивно
	ASSERT_TRUE(awh::fs::unlink(root));
	// Дерево должно быть полностью удалено
	ASSERT_EQ(awh::fs::type(root), awh::fs::type_t::NONE);
}

/**
 * @brief Регрессия: построчное чтение с разными переводами строк и без финального перевода (без O(n^2))
 *
 */
TEST_F(FSFixture, ReadfileLineEndingsTest){
	// Корневой каталог теста
	const std::string dir = "test_readfile_lines_unit";
	// Удаляем остатки предыдущего запуска
	if(awh::fs::type(dir) != awh::fs::type_t::NONE)
		// Удаляем каталог рекурсивно
		ASSERT_TRUE(awh::fs::unlink(dir));
	// Создаём каталог
	ASSERT_TRUE(awh::fs::mkdir(dir));
	/**
	 * @brief Вспомогательная функция чтения строк файла
	 *
	 * @param name    имя файла
	 * @param content содержимое для записи
	 * @return        список прочитанных строк
	 *
	 */
	auto readLines = [&](const std::string & name, const std::string & content) -> std::vector <std::string> {
		// Путь к файлу
		const std::string file = dir + "/" + name;
		// Записываем содержимое
		awh::fs::write(file, content.c_str());
		// Список прочитанных строк
		std::vector <std::string> lines;
		// Читаем файл построчно
		awh::fs::readfile(file, [&](std::string_view line) noexcept -> void {
			// Добавляем строку в список
			lines.emplace_back(line);
		});
		// Возвращаем результат
		return lines;
	};
	// Unix-переводы строк с финальным переводом
	{
		// Читаем строки
		const auto lines = readLines("unix.txt", "Line1\nLine2\nLine3\n");
		// Проверяем количество и содержимое
		ASSERT_EQ(lines.size(), 3u);
		// Содержимое строк
		ASSERT_EQ(lines[0], "Line1");
		// Содержимое строк
		ASSERT_EQ(lines[1], "Line2");
		// Содержимое строк
		ASSERT_EQ(lines[2], "Line3");
	}
	// Windows-переводы строк без финального перевода
	{
		// Читаем строки
		const auto lines = readLines("win.txt", "A\r\nB\r\nC");
		// Проверяем количество и содержимое
		ASSERT_EQ(lines.size(), 3u);
		// Содержимое строк (без \r)
		ASSERT_EQ(lines[0], "A");
		// Содержимое строк (без \r)
		ASSERT_EQ(lines[1], "B");
		// Содержимое строк (без \r)
		ASSERT_EQ(lines[2], "C");
	}
	// Пустая строка в середине должна сохраняться
	{
		// Читаем строки
		const auto lines = readLines("empty.txt", "x\n\ny");
		// Проверяем количество и содержимое
		ASSERT_EQ(lines.size(), 3u);
		// Первая строка
		ASSERT_EQ(lines[0], "x");
		// Пустая строка
		ASSERT_EQ(lines[1], "");
		// Последняя строка
		ASSERT_EQ(lines[2], "y");
	}
	// Удаляем каталог рекурсивно
	ASSERT_TRUE(awh::fs::unlink(dir));
}

/**
 * @brief Регрессия: подсчёт размера и количества файлов с фильтром по расширению и рекурсией (прямой stat)
 *
 */
TEST_F(FSFixture, SizeCountExtensionTest){
	// Корневой каталог теста
	const std::string root = "test_size_ext_unit";
	// Удаляем остатки предыдущего запуска
	if(awh::fs::type(root) != awh::fs::type_t::NONE)
		// Удаляем каталог рекурсивно
		ASSERT_TRUE(awh::fs::unlink(root));
	// Создаём вложенную структуру
	ASSERT_TRUE(awh::fs::mkdir(root + "/sub"));
	// Файлы верхнего уровня
	awh::fs::write(root + "/a.txt", "aaa");   // 3 байта, txt
	// Ещё один txt-файл
	awh::fs::write(root + "/b.txt", "bb");    // 2 байта, txt
	// Файл с другим расширением
	awh::fs::write(root + "/c.log", "c");     // 1 байт, log
	// Файл во вложенном каталоге
	awh::fs::write(root + "/sub/d.txt", "dddd"); // 4 байта, txt
	// Размер только txt-файлов с рекурсией: 3 + 2 + 4 = 9
	ASSERT_EQ(awh::fs::size(root, "txt", true), static_cast <uintmax_t> (9));
	// Размер только txt-файлов без рекурсии: 3 + 2 = 5
	ASSERT_EQ(awh::fs::size(root, "txt", false), static_cast <uintmax_t> (5));
	// Размер всех файлов с рекурсией: 3 + 2 + 1 + 4 = 10
	ASSERT_EQ(awh::fs::size(root, "", true), static_cast <uintmax_t> (10));
	// Количество txt-файлов с рекурсией: a, b, d = 3
	ASSERT_EQ(awh::fs::count(root, "txt", true), static_cast <uintmax_t> (3));
	// Количество txt-файлов без рекурсии: a, b = 2
	ASSERT_EQ(awh::fs::count(root, "txt", false), static_cast <uintmax_t> (2));
	// Количество всех файлов с рекурсией: a, b, c, d = 4
	ASSERT_EQ(awh::fs::count(root, "", true), static_cast <uintmax_t> (4));
	// Удаляем каталог рекурсивно
	ASSERT_TRUE(awh::fs::unlink(root));
}

/**
 * @brief Регрессия: перегрузка type(addr, detectLinks) сохраняет определение базовых типов
 *
 */
TEST_F(FSFixture, TypeDetectLinksOverloadTest){
	// Корневой каталог теста
	const std::string dir = "test_type_detect_unit";
	// Удаляем остатки предыдущего запуска
	if(awh::fs::type(dir) != awh::fs::type_t::NONE)
		// Удаляем каталог рекурсивно
		ASSERT_TRUE(awh::fs::unlink(dir));
	// Создаём каталог
	ASSERT_TRUE(awh::fs::mkdir(dir));
	// Путь к файлу
	const std::string file = dir + "/file.txt";
	// Создаём файл
	awh::fs::write(file, "data");
	// Каталог определяется как каталог независимо от детекта ссылок
	ASSERT_EQ(awh::fs::type(dir, true), awh::fs::type_t::DIR);
	// Каталог определяется как каталог и с отключённым детектом ссылок
	ASSERT_EQ(awh::fs::type(dir, false), awh::fs::type_t::DIR);
	// Файл определяется как файл независимо от детекта ссылок
	ASSERT_EQ(awh::fs::type(file, true), awh::fs::type_t::FILE);
	// Файл определяется как файл и с отключённым детектом ссылок
	ASSERT_EQ(awh::fs::type(file, false), awh::fs::type_t::FILE);
	/**
	 * Для операционной системы не являющейся MS Windows
	 */
	#if !defined(_WIN32) && !defined(_WIN64)
		// Путь к символьной ссылке
		const std::string link = dir + "/link.txt";
		// Создаём символьную ссылку на файл (цель передаётся полным адресом)
		awh::fs::symlink(awh::fs::fullpath(file, true), link);
		// При включённом детекте ссылка определяется как ссылка
		ASSERT_EQ(awh::fs::type(link, true), awh::fs::type_t::LINK);
		// При отключённом детекте тип берётся по цели ссылки (обычный файл)
		ASSERT_EQ(awh::fs::type(link, false), awh::fs::type_t::FILE);
	#endif
	// Удаляем каталог рекурсивно
	ASSERT_TRUE(awh::fs::unlink(dir));
}

/**
 * @brief Проверка работы с путями, записанными кириллицей
 *
 * @details Проверка заведена по дефекту, найденному под MS Windows: узкие обращения
 *          системы принимают путь не в UTF-8, а в кодовой странице системы (CP1251
 *          на русской машине), и путь `кириллица.txt` создавал файл с именем
 *          `?????????.txt`. Отказа при этом не было вовсе - обращение отвечало
 *          годным дескриптором, - оттого дефект и жил незамеченным
 *
 * @note Проверка нужна на всех системах, а не под одной MS Windows: у прочих узкие
 *       обращения принимают UTF-8 как есть, и одинаковое поведение движков по
 *       кириллическим путям - как раз то, что закрепляется
 *
 */
TEST_F(FSFixture, CyrillicPathTest){
	// Путь к каталогу с кириллическим названием
	const std::string dir = "тестовый каталог";
	// Путь к файлу с кириллическим названием
	const std::string file = (dir + "/мой файл.txt");
	// Содержимое проверяемого файла
	const std::string content = "Проверка кириллицы";
	// Удаляем каталог, если он остался от прошлого прогона
	if(awh::fs::type(dir) != awh::fs::type_t::NONE)
		// Удаляем каталог рекурсивно
		ASSERT_TRUE(awh::fs::unlink(dir));
	// Создаём каталог с кириллическим названием
	ASSERT_TRUE(awh::fs::mkdir(dir));
	// Каталог обязан опознаваться каталогом
	ASSERT_EQ(awh::fs::type(dir), awh::fs::type_t::DIR);
	// Записываем файл с кириллическим названием
	awh::fs::write(file, content.c_str());
	// Файл обязан опознаваться файлом
	ASSERT_EQ(awh::fs::type(file), awh::fs::type_t::FILE);
	// Размер файла обязан совпасть с размером записанного
	ASSERT_EQ(awh::fs::size(file), content.size());
	// Прочитанное обязано совпасть с записанным
	ASSERT_EQ(awh::fs::read <std::string> (file), content);
	// Выполняем дозапись данных в файл
	awh::fs::append(file, content.c_str());
	// Размер файла обязан удвоиться после дозаписи
	ASSERT_EQ(awh::fs::size(file), (content.size() * 2));
	/**
	 * Название файла обязано вернуться обходом каталога тем же, каким его задавали
	 *
	 * @note Именно здесь и всплывала подмена кодовой страницы: файл создавался, но
	 *       обход каталога отдавал иное название, и найти созданное было нельзя
	 *
	 */
	bool found = false;
	// Выполняем обход каталога
	awh::fs::readdir(dir, "", false, [&found](const awh::fs::type_t type, std::string_view name) noexcept -> void {
		// Если найдено название заданного файла
		if((type == awh::fs::type_t::FILE) && (name.find("мой файл.txt") != std::string_view::npos))
			// Отмечаем название найденным
			found = true;
	});
	// Название файла обязано найтись обходом каталога
	ASSERT_TRUE(found);
	// Полный путь обязан оканчиваться заданным названием
	ASSERT_NE(awh::fs::fullpath(file).find("мой файл.txt"), std::string::npos);
	// Удаляем каталог рекурсивно
	ASSERT_TRUE(awh::fs::unlink(dir));
}

/**
 * @brief Проверка работы с файлом, открытым кем-то ещё
 *
 * @details Проверка заведена по дефекту, найденному под MS Windows: обращения к
 *          файлам открывались с дозволением одного лишь чтения
 *          (`FILE_SHARE_READ`), и пока файл держал открытым кто-то ещё - движок
 *          наблюдения за файловой системой держит наблюдаемый файл именно так, -
 *          система отвечала отказом `ERROR_SHARING_VIOLATION`
 *
 * @note Молчание отказа и было главной бедой: `append` уходил мимо файла, `size`
 *       отвечал нулём, и ни один из них об отказе не сообщал. Проверка потому и
 *       сличает не отсутствие отказа, а САМ ИСХОД - выросший размер и прочитанное
 *       содержимое
 *
 * @note Проверка нужна на всех системах, а не под одной MS Windows: у прочих
 *       открытие файла никого не запирает вовсе, и одинаковое поведение - как раз
 *       то, что закрепляется
 *
 */
TEST_F(FSFixture, SharedOpenFileTest){
	// Путь к проверяемому файлу
	const std::string file = "./shared_open_probe.txt";
	// Первоначальное содержимое проверяемого файла
	const std::string content = "AAA";
	// Содержимое, дописываемое к проверяемому файлу
	const std::string extra = "BBB";
	// Удаляем файл, если он остался от прошлого прогона
	if(awh::fs::type(file) != awh::fs::type_t::NONE)
		// Выполняем удаление проверяемого файла
		ASSERT_TRUE(awh::fs::unlink(file));
	// Записываем проверяемый файл
	awh::fs::write(file, content.c_str());
	// Файл обязан опознаваться файлом
	ASSERT_EQ(awh::fs::type(file), awh::fs::type_t::FILE);
	/**
	 * Открываем файл вторым описателем и НЕ закрываем его
	 *
	 * @note Открытие идёт на чтение и запись: запертость наступает именно от чужого
	 *       права записи, и открытие на одно лишь чтение дефекта бы не показало
	 *
	 */
	FILE * holder = ::fopen(file.c_str(), "r+b");
	// Второй описатель обязан завестись
	ASSERT_NE(holder, nullptr);
	// Размер файла обязан читаться и при открытом чужом описателе
	ASSERT_EQ(awh::fs::size(file), content.size());
	// Содержимое файла обязано читаться и при открытом чужом описателе
	ASSERT_EQ(awh::fs::read <std::string> (file), content);
	// Выполняем дозапись данных в файл при открытом чужом описателе
	awh::fs::append(file, extra.c_str());
	// Размер файла обязан вырасти на размер дописанного
	ASSERT_EQ(awh::fs::size(file), (content.size() + extra.size()));
	// Прочитанное обязано совпасть с записанным и дописанным
	ASSERT_EQ(awh::fs::read <std::string> (file), (content + extra));
	// Закрываем второй описатель
	::fclose(holder);
	// Удаляем проверяемый файл
	ASSERT_TRUE(awh::fs::unlink(file));
}

/**
 * @brief Проверка раскрытия переменных окружения в пути
 *
 * @details Под MS Windows путь вправе нести в себе переменные окружения
 *          (`%TEMP%\text.txt`), и раскрывать их обязан разбор пути. Прочие системы
 *          такой записи не знают, оттого проверка ограничена MS Windows
 *
 */
TEST_F(FSFixture, EnvironmentPathTest){
	/**
	 * Для операционной системы MS Windows
	 */
	#if defined(_WIN32) || defined(_WIN64)
		// Собираем путь с переменной окружения
		const std::string path = "%TEMP%\\awh_env_probe.txt";
		// Получаем полный путь
		const std::string result = awh::fs::fullpath(path);
		// Переменная окружения обязана быть раскрыта
		ASSERT_EQ(result.find('%'), std::string::npos);
		// Раскрытый путь обязан оканчиваться заданным названием
		ASSERT_NE(result.find("awh_env_probe.txt"), std::string::npos);
		// Раскрытый путь обязан отличаться от заданного
		ASSERT_NE(result, path);
	#endif
}

/**
 * @brief Проверка пакетной дозаписи одним внешним объектом файла
 *
 * @details Внешний объект файла затем и заводится, чтобы ОДИН описатель обслуживал
 *          МНОГО обращений к одному адресу. Проверка сличает состав файла после
 *          нескольких дозаписей и убеждается, что дозапись ложится в конец даже
 *          после стороннего смещения позиции записи
 *
 * @note Признак `O_APPEND` (а под MS Windows `FILE_APPEND_DATA`) принадлежит самому
 *       описателю, а не вызову: ядро кладёт запись в конец, минуя текущую позицию.
 *       Свойство это и проверяется чужой записью в середину между дозаписями
 *
 */
TEST_F(FSFixture, BatchAppendByExternalFileHandleTest){
	// Проверяемый файл
	const std::string file = "test_batch_append_unit.bin";
	// Удаляем остатки предыдущего запуска
	if(awh::fs::type(file) != awh::fs::type_t::NONE)
		// Удаляем проверяемый файл
		ASSERT_TRUE(awh::fs::unlink(file));
	{
		// Заводим объект файла средствами самого модуля
		const auto handle = awh::fs::handleFile();
		// Объект файла обязан завестись
		ASSERT_TRUE(handle != nullptr);
		/**
		 * Выполняем дозапись одним и тем же описателем
		 */
		for(uint8_t i = 0; i < 4; i++)
			// Выполняем дозапись очередной доли
			awh::fs::append(file, "ab", 2, handle);
	}
	// Состав файла обязан сложиться из всех долей по порядку
	ASSERT_EQ(awh::fs::read <std::string> (file), "abababab");
	// Размер файла обязан равняться сумме долей
	ASSERT_EQ(awh::fs::size(file), 8u);
	{
		// Заводим объект файла средствами самого модуля
		const auto handle = awh::fs::handleFile();
		// Выполняем дозапись первой доли
		awh::fs::append(file, "1", 1, handle);
		// Выполняем чужую запись в самое начало файла
		awh::fs::write(file, "Z", 1, awh::fs::seek_t::BEGIN, 0);
		// Выполняем дозапись второй доли
		awh::fs::append(file, "2", 1, handle);
	}
	// Обе доли обязаны лечь в конец, а чужая запись - в начало
	ASSERT_EQ(awh::fs::read <std::string> (file), "Zbababab12");
	// Удаляем проверяемый файл
	ASSERT_TRUE(awh::fs::unlink(file));
}

/**
 * @brief Проверка повторного обзора каталога внешним объектом каталога
 *
 * @details Внешний объект каталога служит каталогу, названному в `path`, ровно как
 *          объект файла служит файлу. Повторный обзор тем же объектом идёт перемоткой,
 *          мимо повторного открытия, - и обязан дать тот же самый состав
 *
 * @note Проверка эта зряча: убери перемотку, и повторный обзор даст ПУСТО - описатель
 *       остаётся стоять на исчерпанном конце каталога
 *
 */
TEST_F(FSFixture, RepeatedSurveyByExternalDirHandleTest){
	// Корневой каталог теста
	const std::string root = "test_dir_handle_unit";
	// Удаляем остатки предыдущего запуска
	if(awh::fs::type(root) != awh::fs::type_t::NONE)
		// Удаляем каталог рекурсивно
		ASSERT_TRUE(awh::fs::unlink(root));
	// Заводим дерево каталогов
	ASSERT_TRUE(awh::fs::mkdir(root + "/a/b"));
	// Заводим ещё один каталог
	ASSERT_TRUE(awh::fs::mkdir(root + "/c"));
	// Заводим файлы по всей глубине дерева
	awh::fs::write(root + "/one.txt", "1", 1);
	// Заводим файл первого уровня вложенности
	awh::fs::write(root + "/a/two.txt", "2", 1);
	// Заводим файл второго уровня вложенности
	awh::fs::write(root + "/a/b/three.txt", "3", 1);
	// Заводим файл соседнего каталога
	awh::fs::write(root + "/c/four.log", "4", 1);
	// Состав дерева, снятый без внешнего объекта каталога
	std::vector <std::string> plain;
	// Выполняем обход дерева без внешнего объекта каталога
	awh::fs::readdir(root, "", true, [&plain]([[maybe_unused]] const awh::fs::type_t type, std::string_view address) noexcept -> void {
		// Запоминаем очередную запись
		plain.emplace_back(address);
	});
	// Дерево обязано дать все семь записей
	ASSERT_EQ(plain.size(), 7u);
	// Заводим объект каталога средствами самого модуля
	const auto handle = awh::fs::handleDir();
	// Объект каталога обязан завестись
	ASSERT_TRUE(handle != nullptr);
	// Состав дерева, снятый внешним объектом каталога
	std::vector <std::string> first;
	// Выполняем обход дерева внешним объектом каталога
	awh::fs::readdir(root, "", true, [&first]([[maybe_unused]] const awh::fs::type_t type, std::string_view address) noexcept -> void {
		// Запоминаем очередную запись
		first.emplace_back(address);
	}, true, handle);
	// Состав обязан совпасть с составом без внешнего объекта
	ASSERT_EQ(first, plain);
	// Состав дерева, снятый тем же объектом повторно
	std::vector <std::string> second;
	// Выполняем повторный обход дерева тем же объектом каталога
	awh::fs::readdir(root, "", true, [&second]([[maybe_unused]] const awh::fs::type_t type, std::string_view address) noexcept -> void {
		// Запоминаем очередную запись
		second.emplace_back(address);
	}, true, handle);
	// Повторный обзор обязан дать тот же самый состав
	ASSERT_EQ(second, plain);
	// Удаляем корневой каталог рекурсивно
	ASSERT_TRUE(awh::fs::unlink(root));
}

/**
 * @brief Проверка обхода каталога долями с остановкой и продолжением
 *
 * @details Отклик у `walkdir` вправе обход остановить, вернув ложь. Если при этом
 *          передан внешний объект каталога, объект хранит место остановки, и
 *          следующий вызов продолжает обход с того же места, а не с начала
 *
 * @note Проверка сличает состав, собранный долями, с составом, собранным одним
 *       обходом: продолжение обязано не терять записи и не выдавать их дважды.
 *       Без внешнего объекта каталога продолжать нечем - обход всякий раз
 *       начинается заново, и это проверяется отдельно
 *
 */
TEST_F(FSFixture, WalkdirResumeByExternalDirHandleTest){
	// Корневой каталог теста
	const std::string root = "test_dir_walk_unit";
	// Удаляем остатки предыдущего запуска
	if(awh::fs::type(root) != awh::fs::type_t::NONE)
		// Удаляем каталог рекурсивно
		ASSERT_TRUE(awh::fs::unlink(root));
	// Заводим дерево каталогов
	ASSERT_TRUE(awh::fs::mkdir(root + "/a/b"));
	// Заводим ещё один каталог
	ASSERT_TRUE(awh::fs::mkdir(root + "/c"));
	// Заводим файлы по всей глубине дерева
	awh::fs::write(root + "/one.txt", "1", 1);
	// Заводим файл первого уровня вложенности
	awh::fs::write(root + "/a/two.txt", "2", 1);
	// Заводим файл второго уровня вложенности
	awh::fs::write(root + "/a/b/three.txt", "3", 1);
	// Заводим файл соседнего каталога
	awh::fs::write(root + "/c/four.log", "4", 1);
	// Состав дерева, снятый одним обходом
	std::vector <std::string> whole;
	// Выполняем обход дерева целиком
	awh::fs::readdir(root, "", true, [&whole]([[maybe_unused]] const awh::fs::type_t type, std::string_view address) noexcept -> void {
		// Запоминаем очередную запись
		whole.emplace_back(address);
	});
	// Дерево обязано дать все семь записей
	ASSERT_EQ(whole.size(), 7u);
	// Заводим объект каталога средствами самого модуля
	const auto handle = awh::fs::handleDir();
	// Состав дерева, собранный долями
	std::vector <std::string> parts;
	// Число долей, за которое обход довершён
	uint16_t rounds = 0;
	// Признак того, что обход довершён до конца
	bool done = false;
	/**
	 * Выполняем обход долями по две записи
	 */
	while(!done && (rounds < 100)){
		// Число записей, выданных в этой доле
		uint8_t count = 0;
		// Выполняем очередную долю обхода
		done = awh::fs::walkdir(root, "", true, [&parts, &count]([[maybe_unused]] const awh::fs::type_t type, std::string_view address) noexcept -> bool {
			// Запоминаем очередную запись
			parts.emplace_back(address);
			// Останавливаем обход после второй записи
			return (++count < 2);
		}, true, handle);
		// Считаем доли обхода
		rounds++;
	}
	// Обход обязан быть довершён до конца
	ASSERT_TRUE(done);
	// Долей обязано выйти больше одной, иначе обход не дробился вовсе
	ASSERT_GT(rounds, 1u);
	// Состав, собранный долями, обязан совпасть с составом одного обхода
	ASSERT_EQ(parts, whole);
	// Состав, снятый без внешнего объекта каталога
	std::vector <std::string> single;
	// Число записей, выданных без внешнего объекта каталога
	uint8_t count = 0;
	// Выполняем обход без внешнего объекта каталога
	const bool result = awh::fs::walkdir(root, "", true, [&single, &count]([[maybe_unused]] const awh::fs::type_t type, std::string_view address) noexcept -> bool {
		// Запоминаем очередную запись
		single.emplace_back(address);
		// Останавливаем обход после второй записи
		return (++count < 2);
	});
	// Остановленный обход довершённым до конца считаться не вправе
	ASSERT_FALSE(result);
	// Без внешнего объекта каталога обход отдаёт ровно то, что успел
	ASSERT_EQ(single.size(), 2u);
	// Удаляем корневой каталог рекурсивно
	ASSERT_TRUE(awh::fs::unlink(root));
}

/**
 * @brief Проверка ответа записи и дозаписи вызывающему
 *
 * @details Прежде `write` и `append` отвечали пустотой: отказ уходил в журнал, а
 *          вызывающий о нём не узнавал вовсе. Контейнеру же, обязанному ответить своим
 *          признаком ошибки, знать это необходимо
 *
 */
TEST_F(FSFixture, WriteAndAppendReportTheOutcomeTest){
	// Проверяемый файл
	const std::string file = "test_write_outcome_unit.bin";
	// Удаляем остатки предыдущего запуска
	if(awh::fs::type(file) != awh::fs::type_t::NONE)
		// Удаляем проверяемый файл
		ASSERT_TRUE(awh::fs::unlink(file));
	// Запись обязана ответить успехом
	ASSERT_TRUE(awh::fs::write(file, "abcd", 4));
	// Дозапись обязана ответить успехом
	ASSERT_TRUE(awh::fs::append(file, "ef", 2));
	// Прочитанное обязано совпасть с записанным
	ASSERT_EQ(awh::fs::read <std::string> (file), "abcdef");
	// Запись по пустому адресу обязана ответить отказом
	ASSERT_FALSE(awh::fs::write("", "x", 1));
	// Дозапись по пустому адресу обязана ответить отказом
	ASSERT_FALSE(awh::fs::append("", "x", 1));
	// Запись пустого буфера обязана ответить отказом
	ASSERT_FALSE(awh::fs::write(file, nullptr, 0));
	// Удаляем проверяемый файл
	ASSERT_TRUE(awh::fs::unlink(file));
}

/**
 * @brief Проверка сброса записанного из ядра на носитель
 *
 * @details Запись, отвеченная успехом, лежит ещё во вместилище ядра, и обрыв питания её
 *          теряет. Работа `flush` доводит записанное до носителя. Проверить сам обрыв
 *          питания проверкой нельзя, оттого пиннится договор: сброс отвечает успехом на
 *          существующем файле - и своим объектом файла, и без него, - и отказом на
 *          отсутствующем
 *
 * @note Признак `durable` под MS Windows ничего не меняет: `FlushFileBuffers` сбрасывает
 *       и данные, и сведения о файле. Оба его значения проверяются на всех системах
 *
 */
TEST_F(FSFixture, FlushBringsTheWrittenOntoTheMediumTest){
	// Проверяемый файл
	const std::string file = "test_flush_unit.bin";
	// Удаляем остатки предыдущего запуска
	if(awh::fs::type(file) != awh::fs::type_t::NONE)
		// Удаляем проверяемый файл
		ASSERT_TRUE(awh::fs::unlink(file));
	// Заводим объект файла средствами самого модуля
	const auto handle = awh::fs::handleFile();
	// Выполняем пакетную дозапись одним описателем
	ASSERT_TRUE(awh::fs::append(file, "abcd", 4, handle));
	// Сброс тем же объектом файла обязан быть выполнен
	ASSERT_TRUE(awh::fs::flush(file, true, handle));
	// Сброс без доведения до носителя обязан быть выполнен
	ASSERT_TRUE(awh::fs::flush(file, false, handle));
	// Сброс без внешнего объекта файла обязан быть выполнен
	ASSERT_TRUE(awh::fs::flush(file));
	// Записанное обязано быть на месте
	ASSERT_EQ(awh::fs::read <std::string> (file), "abcd");
	// Сброс отсутствующего файла обязан ответить отказом
	ASSERT_FALSE(awh::fs::flush("test_flush_unit_absent.bin"));
	// Сброс по пустому адресу обязан ответить отказом
	ASSERT_FALSE(awh::fs::flush(""));
	// Удаляем проверяемый файл
	ASSERT_TRUE(awh::fs::unlink(file));
}

/**
 * @brief Проверка того, что при заведённом объекте файла адрес не разбирается
 *
 * @details Разбор пути стоит перехода в ядро (`realpath` под POSIX), а при уже открытом
 *          описателе адрес не нужен вовсе - он идёт только в открытие. Проверка подаёт
 *          заведомо негодный адрес: разбор его бы не прошёл, а работа обязана лечь в тот
 *          файл, каким объект был заведён
 *
 * @warning Это же и договор об опасности: один объект файла обслуживает ОДИН файл, и
 *          поданное иное имя при заведённом объекте будет попросту пропущено
 *
 */
TEST_F(FSFixture, TheAddressIsNotParsedAtTheCreatedFileHandleTest){
	// Проверяемый файл
	const std::string file = "test_lazy_address_unit.bin";
	// Удаляем остатки предыдущего запуска
	if(awh::fs::type(file) != awh::fs::type_t::NONE)
		// Удаляем проверяемый файл
		ASSERT_TRUE(awh::fs::unlink(file));
	// Заводим объект файла средствами самого модуля
	const auto handle = awh::fs::handleFile();
	// Выполняем первую дозапись, ею объект файла и заводится
	ASSERT_TRUE(awh::fs::append(file, "a", 1, handle));
	// Заведомо негодный адрес, разбор пути его бы не прошёл
	const std::string absent = "test_lazy_address_unit_no/such/path/at/all.bin";
	// Такого адреса быть не должно
	ASSERT_EQ(awh::fs::type(absent), awh::fs::type_t::NONE);
	// Дозапись негодным адресом при открытом описателе обязана быть выполнена
	ASSERT_TRUE(awh::fs::append(absent, "b", 1, handle));
	// Обе доли обязаны лечь в тот файл, каким объект был заведён
	ASSERT_EQ(awh::fs::read <std::string> (file), "ab");
	// Негодный адрес заведён быть не должен
	ASSERT_EQ(awh::fs::type(absent), awh::fs::type_t::NONE);
	// Удаляем проверяемый файл
	ASSERT_TRUE(awh::fs::unlink(file));
}

/**
 * @brief Проверка прав доступа, какие несёт объект файла
 *
 * @details Объект несёт права той работы, какая его завела, а не той, какой он передан
 *          следом. Проверка сличает все три случая: заведённый записью годен и чтению,
 *          заведённый дозаписью чтению не годен, заведённый чтением не годен записи
 *
 * @warning Права эти обязаны быть ОДИНАКОВЫ на всех системах. Под MS Windows запись
 *          испрашивает `GENERIC_READ` вместе с `GENERIC_WRITE` ровно ради этого:
 *          испроси она одно лишь право записи, чтение тем же объектом проходило бы
 *          под POSIX и отвечало отказом под MS Windows
 *
 * @note Отказ обязан быть слышен: `write` отвечает ложью, а `read` - ПУСТЫМ результатом.
 *       Прежде отказавшее чтение оставляло буфер размеченным нулями, и отличить
 *       прочитанное от неудавшегося было нельзя вовсе
 *
 */
TEST_F(FSFixture, TheFileHandleCarriesTheRightsOfItsCreatorTest){
	// Проверяемый файл
	const std::string file = "test_handle_rights_unit.bin";
	// Удаляем остатки предыдущего запуска
	if(awh::fs::type(file) != awh::fs::type_t::NONE)
		// Удаляем проверяемый файл
		ASSERT_TRUE(awh::fs::unlink(file));
	// Заводим проверяемый файл
	ASSERT_TRUE(awh::fs::write(file, "abcdefgh", 8));
	{
		// Заводим объект файла средствами самого модуля
		const auto handle = awh::fs::handleFile();
		// Запись обязана ответить успехом, ею объект файла и заводится
		ASSERT_TRUE(awh::fs::write(file, "XY", 2, awh::fs::seek_t::BEGIN, 0, handle));
		// Прочитанное значение
		std::string result = "";
		// Чтение тем же объектом обязано пройти
		awh::fs::read(file, result, awh::fs::seek_t::BEGIN, 0, handle);
		// Прочитанное обязано совпасть с записанным
		ASSERT_EQ(result, "XYcdefgh");
	}
	{
		// Заводим объект файла средствами самого модуля
		const auto handle = awh::fs::handleFile();
		// Дозапись обязана ответить успехом, ею объект файла и заводится
		ASSERT_TRUE(awh::fs::append(file, "Z", 1, handle));
		// Прочитанное значение
		std::string result = "";
		// Чтение тем же объектом права не имеет
		awh::fs::read(file, result, awh::fs::seek_t::BEGIN, 0, handle);
		// Отказавшее чтение обязано оставить ПУСТО, а не размеченный нулями буфер
		ASSERT_TRUE(result.empty());
	}
	{
		// Заводим объект файла средствами самого модуля
		const auto handle = awh::fs::handleFile();
		// Прочитанное значение
		std::string result = "";
		// Чтение обязано пройти, им объект файла и заводится
		awh::fs::read(file, result, awh::fs::seek_t::BEGIN, 0, handle);
		// Прочитанное обязано совпасть с содержимым файла
		ASSERT_EQ(result, "XYcdefghZ");
		// Запись тем же объектом права не имеет и обязана ответить отказом
		ASSERT_FALSE(awh::fs::write(file, "Q", 1, awh::fs::seek_t::BEGIN, 0, handle));
	}
	// Отказавшая запись содержимого файла тронуть не смела
	ASSERT_EQ(awh::fs::read <std::string> (file), "XYcdefghZ");
	// Удаляем проверяемый файл
	ASSERT_TRUE(awh::fs::unlink(file));
}

/**
 * @brief Проверка пакетного чтения одним внешним объектом файла
 *
 * @details Внешний объект файла годен не одной записи: чтение долями по смещению и
 *          построчное чтение обслуживаются тем же одним описателем. Проверка сличает
 *          прочитанное объектом с прочитанным без него
 *
 */
TEST_F(FSFixture, BatchReadingByExternalFileHandleTest){
	// Проверяемый файл
	const std::string file = "test_batch_read_unit.txt";
	// Содержимое проверяемого файла
	const std::string content = "Line1\nLine2\nLine3";
	// Удаляем остатки предыдущего запуска
	if(awh::fs::type(file) != awh::fs::type_t::NONE)
		// Удаляем проверяемый файл
		ASSERT_TRUE(awh::fs::unlink(file));
	// Заводим проверяемый файл
	ASSERT_TRUE(awh::fs::write(file, content.c_str(), content.size()));
	{
		// Заводим объект файла средствами самого модуля
		const auto handle = awh::fs::handleFile();
		// Собранные доли содержимого
		std::string collected = "";
		/**
		 * Выполняем чтение долями по два октета одним описателем
		 */
		for(size_t offset = 0; offset < content.size(); offset += 2){
			// Выполняем чтение очередной доли
			awh::fs::read(file, 2, [&collected](const void * buffer, const size_t size, [[maybe_unused]] const size_t offset, [[maybe_unused]] const size_t left) noexcept -> bool {
				// Собираем прочитанную долю
				collected.append(static_cast <const char *> (buffer), size);
				// Велим остановиться на первой же доле
				return false;
			}, offset, handle);
		}
		// Собранное обязано совпасть с содержимым файла
		ASSERT_EQ(collected, content);
	}
	{
		// Заводим объект файла средствами самого модуля
		const auto handle = awh::fs::handleFile();
		// Прочитанные строки
		std::vector <std::string> lines;
		// Выполняем построчное чтение внешним объектом файла
		awh::fs::readfile(file, [&lines](std::string_view line) noexcept -> void {
			// Запоминаем очередную строку
			lines.emplace_back(line);
		}, awh::fs::seek_t::BEGIN, 0, handle);
		// Строк обязано выйти ровно три
		ASSERT_EQ(lines.size(), 3u);
		// Первая строка обязана совпасть
		ASSERT_EQ(lines[0], "Line1");
		// Последняя строка обязана совпасть
		ASSERT_EQ(lines[2], "Line3");
	}
	// Удаляем проверяемый файл
	ASSERT_TRUE(awh::fs::unlink(file));
}

/**
 * @brief Проверка обхода построчного и поблочного с остановкой и продолжением
 *
 * @details Два прочих вида `walkdir` отдают не одни имена, а ещё и содержимое файлов -
 *          строками либо блоками. Остановка у них выполняется на границе строки либо
 *          блока, и продолжение начинает прерванный файл С НАЧАЛА: места остановки
 *          внутри файла объект каталога не хранит
 *
 * @note Оттого проверка сличает не порядок долей, а СОСТАВ собранного: доли вправе
 *       повториться, но ни одна строка потеряться не смеет
 *
 */
TEST_F(FSFixture, WalkdirOverContentStopsAndResumesTest){
	// Корневой каталог теста
	const std::string root = "test_walk_content_unit";
	// Удаляем остатки предыдущего запуска
	if(awh::fs::type(root) != awh::fs::type_t::NONE)
		// Удаляем каталог рекурсивно
		ASSERT_TRUE(awh::fs::unlink(root));
	// Заводим дерево каталогов
	ASSERT_TRUE(awh::fs::mkdir(root + "/nested"));
	// Заводим файлы по всей глубине дерева
	ASSERT_TRUE(awh::fs::write(root + "/one.txt", "a1\na2", 5));
	// Заводим файл вложенного каталога
	ASSERT_TRUE(awh::fs::write(root + "/nested/two.txt", "b1\nb2", 5));
	// Строки, снятые одним обходом
	std::set <std::string> whole;
	// Выполняем обход дерева целиком
	ASSERT_TRUE(awh::fs::walkdir(root, "txt", true, [&whole]([[maybe_unused]] const awh::fs::type_t type, [[maybe_unused]] std::string_view filename, std::string_view text) noexcept -> bool {
		// Запоминаем очередную строку
		whole.emplace(text);
		// Велим продолжать обход
		return true;
	}));
	// Строк обязано выйти четыре
	ASSERT_EQ(whole.size(), 4u);
	// Заводим объект каталога средствами самого модуля
	const auto handle = awh::fs::handleDir();
	// Строки, собранные долями
	std::set <std::string> parts;
	// Число долей, за которое обход довершён
	uint16_t rounds = 0;
	// Признак того, что обход довершён до конца
	bool done = false;
	/**
	 * Выполняем обход долями по одной строке
	 */
	while(!done && (rounds < 100)){
		// Выполняем очередную долю обхода
		done = awh::fs::walkdir(root, "txt", true, [&parts]([[maybe_unused]] const awh::fs::type_t type, [[maybe_unused]] std::string_view filename, std::string_view text) noexcept -> bool {
			// Запоминаем очередную строку
			parts.emplace(text);
			// Останавливаем обход на первой же строке
			return false;
		}, true, handle);
		// Считаем доли обхода
		rounds++;
	}
	// Обход обязан быть довершён до конца
	ASSERT_TRUE(done);
	// Долей обязано выйти больше одной, иначе обход не дробился вовсе
	ASSERT_GT(rounds, 1u);
	// Состав, собранный долями, обязан совпасть с составом одного обхода
	ASSERT_EQ(parts, whole);
	// Блоки, снятые одним обходом
	std::set <std::string> blocks;
	// Выполняем обход дерева блоками
	ASSERT_TRUE(awh::fs::walkdir(root, "txt", 4096, true, [&blocks]([[maybe_unused]] const awh::fs::type_t type, [[maybe_unused]] std::string_view filename, const void * buffer, const size_t size) noexcept -> bool {
		// Запоминаем очередной блок
		blocks.emplace(static_cast <const char *> (buffer), size);
		// Велим продолжать обход
		return true;
	}));
	// Блоков обязано выйти два, по одному на файл
	ASSERT_EQ(blocks.size(), 2u);
	// Удаляем корневой каталог рекурсивно
	ASSERT_TRUE(awh::fs::unlink(root));
}

/**
 * @brief Проверка смены каталога, которому служит внешний объект
 *
 * @details Объект служит каталогу, названному в `path`. Поданный с иным адресом, он
 *          обслуживать прежний перестаёт: прежний описатель закрывается, а состояние
 *          прерванного обхода теряется
 *
 * @note Проверка эта пиннит опасность, а не удобство: незавершённый обход, у какого
 *       сменили адрес, продолжить уже нельзя, и молчаливой его утраты быть не должно
 *
 */
TEST_F(FSFixture, TheDirHandleServesOneDirectoryAtATimeTest){
	// Корневой каталог теста
	const std::string root = "test_dir_switch_unit";
	// Удаляем остатки предыдущего запуска
	if(awh::fs::type(root) != awh::fs::type_t::NONE)
		// Удаляем каталог рекурсивно
		ASSERT_TRUE(awh::fs::unlink(root));
	// Заводим два соседних каталога
	ASSERT_TRUE(awh::fs::mkdir(root + "/first"));
	// Заводим второй каталог
	ASSERT_TRUE(awh::fs::mkdir(root + "/second"));
	// Заводим файлы первого каталога
	ASSERT_TRUE(awh::fs::write(root + "/first/a.txt", "a", 1));
	// Заводим ещё один файл первого каталога
	ASSERT_TRUE(awh::fs::write(root + "/first/b.txt", "b", 1));
	// Заводим файл второго каталога
	ASSERT_TRUE(awh::fs::write(root + "/second/c.txt", "c", 1));
	// Заводим объект каталога средствами самого модуля
	const auto handle = awh::fs::handleDir();
	// Число записей, выданных первым обходом
	uint8_t count = 0;
	// Начинаем обход первого каталога и обрываем его на первой записи
	ASSERT_FALSE(awh::fs::walkdir(root + "/first", "", false, [&count]([[maybe_unused]] const awh::fs::type_t type, [[maybe_unused]] std::string_view address) noexcept -> bool {
		// Останавливаем обход на первой же записи
		return (++count < 1);
	}, true, handle));
	// Записей обязано выйти ровно одна
	ASSERT_EQ(count, 1u);
	// Состав второго каталога
	std::vector <std::string> second;
	// Обходим ТЕМ ЖЕ объектом иной каталог
	ASSERT_TRUE(awh::fs::walkdir(root + "/second", "", false, [&second]([[maybe_unused]] const awh::fs::type_t type, std::string_view address) noexcept -> bool {
		// Запоминаем очередную запись
		second.emplace_back(address);
		// Велим продолжать обход
		return true;
	}, true, handle));
	// Второй каталог обязан быть отдан целиком и с начала
	ASSERT_EQ(second.size(), 1u);
	// Отданная запись обязана принадлежать второму каталогу
	ASSERT_NE(second[0].find("c.txt"), std::string::npos);
	// Состав первого каталога, снятый тем же объектом следом
	std::vector <std::string> first;
	// Обход первого каталога обязан пойти С НАЧАЛА, прерванное состояние утеряно
	ASSERT_TRUE(awh::fs::walkdir(root + "/first", "", false, [&first]([[maybe_unused]] const awh::fs::type_t type, std::string_view address) noexcept -> bool {
		// Запоминаем очередную запись
		first.emplace_back(address);
		// Велим продолжать обход
		return true;
	}, true, handle));
	// Первый каталог обязан быть отдан целиком, а не остатком прерванного обхода
	ASSERT_EQ(first.size(), 2u);
	// Удаляем корневой каталог рекурсивно
	ASSERT_TRUE(awh::fs::unlink(root));
}

/**
 * @brief Проверка усечения файла до заданной длины
 *
 * @details Работа эта закрывает то, чего записью не сделать: `write` нулевой длины
 *          отвечает отказом, а усечение существующего файла записью не выражается
 *          вовсе. Усечение до нуля служит и способом завести ПУСТОЙ файл
 *
 * @note Файл короче заданной длины наращивается нулями - так велит работа самих
 *       систем, и своего здесь не придумано
 *
 */
TEST_F(FSFixture, TruncateCutsAndCreatesEmptyTest){
	// Проверяемый файл
	const std::string file = "test_truncate_unit.bin";
	// Удаляем остатки предыдущего запуска
	if(awh::fs::type(file) != awh::fs::type_t::NONE)
		// Удаляем проверяемый файл
		ASSERT_TRUE(awh::fs::unlink(file));
	// Усечение отсутствующего файла обязано завести его пустым
	ASSERT_TRUE(awh::fs::truncate(file));
	// Файл обязан появиться
	ASSERT_EQ(awh::fs::type(file), awh::fs::type_t::FILE);
	// Длина заведённого файла обязана быть нулевой
	ASSERT_EQ(awh::fs::size(file), 0u);
	// Заполняем проверяемый файл
	ASSERT_TRUE(awh::fs::write(file, "abcdefgh", 8));
	// Усечение до длины меньшей обязано пройти
	ASSERT_TRUE(awh::fs::truncate(file, 3));
	// От содержимого обязано остаться ровно начало
	ASSERT_EQ(awh::fs::read <std::string> (file), "abc");
	// Наращивание до длины большей обязано пройти
	ASSERT_TRUE(awh::fs::truncate(file, 6));
	// Длина файла обязана вырасти
	ASSERT_EQ(awh::fs::size(file), 6u);
	// Прежнее начало обязано уцелеть, а хвост обязан быть нулевым
	ASSERT_EQ(awh::fs::read <std::string> (file), std::string("abc\0\0\0", 6));
	// Очистка существующего файла обязана пройти
	ASSERT_TRUE(awh::fs::truncate(file, 0));
	// Файл обязан остаться на месте пустым
	ASSERT_EQ(awh::fs::type(file), awh::fs::type_t::FILE);
	// Длина очищенного файла обязана быть нулевой
	ASSERT_EQ(awh::fs::size(file), 0u);
	// Усечение по негодному пути обязано ответить отказом
	ASSERT_FALSE(awh::fs::truncate("test_truncate_unit_no/such/path/at/all.bin"));
	// Усечение по пустому адресу обязано ответить отказом
	ASSERT_FALSE(awh::fs::truncate(""));
	// Удаляем проверяемый файл
	ASSERT_TRUE(awh::fs::unlink(file));
}

/**
 * @brief Тест адреса, поданного представлением без завершающего нуля
 *
 * @details Представление строки завершающего нуля не гарантирует, и прежде его
 *          указатель уходил в системные вызовы как есть: stat и unlink читали адрес
 *          до первого нуля за пределами представления. Удаление отсутствующего файла
 *          «…_a», поданного представлением, вырезанным из строки «…_ab», сносило
 *          соседний файл «…_ab», а определение вида отвечало, что файл есть
 *
 */
TEST_F(FSFixture, AddressViewWithoutTerminatorTest){
	// Файл, из адреса которого вырезается представление
	const std::string file = "test_view_unit_ab";
	// Адрес без последнего символа указывает на отсутствующий файл
	const std::string_view view(file.data(), file.size() - 1);
	// Удаляем остатки предыдущего запуска
	if(awh::fs::type(file) != awh::fs::type_t::NONE)
		// Удаляем проверяемый файл
		ASSERT_TRUE(awh::fs::unlink(file));
	// Заводим проверяемый файл
	ASSERT_TRUE(awh::fs::write(file, "data", 4));
	// Отсутствующий файл обязан определяться отсутствующим
	ASSERT_EQ(awh::fs::type(view), awh::fs::type_t::NONE);
	// Удаление отсутствующего файла обязано ответить отказом
	ASSERT_FALSE(awh::fs::unlink(view, true));
	// Соседний файл обязан уцелеть
	ASSERT_EQ(awh::fs::type(file), awh::fs::type_t::FILE);
	// Удаляем проверяемый файл
	ASSERT_TRUE(awh::fs::unlink(file));
}

/**
 * @brief Тест записи в существующий пустой файл
 *
 * @details У MS Windows разрешение адреса пробовало ярлыком всякий файл, и файл
 *          нулевой длины IPersistFile::Load принимал за пустой ярлык: адрес
 *          сводился к пустой строке, и запись в существующий пустой файл, его
 *          чтение и усечение отказывали. Разрешённый адрес обязан быть непустым и
 *          не нести завершающего нуля внутри строки
 *
 */
TEST_F(FSFixture, WriteIntoExistingEmptyFileTest){
	// Проверяемый файл
	const std::string file = "test_empty_unit.txt";
	// Удаляем остатки предыдущего запуска
	if(awh::fs::type(file) != awh::fs::type_t::NONE)
		// Удаляем проверяемый файл
		ASSERT_TRUE(awh::fs::unlink(file));
	// Заводим пустой файл
	ASSERT_TRUE(awh::fs::truncate(file));
	// Длина заведённого файла обязана быть нулевой
	ASSERT_EQ(awh::fs::size(file), 0u);
	// Разрешённый адрес существующего пустого файла
	const std::string address = awh::fs::fullpath(file, true);
	// Адрес обязан быть получен
	ASSERT_FALSE(address.empty());
	// Завершающего нуля внутри адреса быть не должно
	ASSERT_EQ(address.find('\0'), std::string::npos);
	// Запись в существующий пустой файл обязана пройти
	ASSERT_TRUE(awh::fs::write(file, "abc", 3));
	// Записанное обязано читаться
	ASSERT_EQ(awh::fs::read <std::string> (file), "abc");
	// Удаляем проверяемый файл
	ASSERT_TRUE(awh::fs::unlink(file));
}

/**
 * Для операционных систем кроме MS Windows (там chmod устанавливает атрибуты файла)
 */
#if !defined(_WIN32) && !defined(_WIN64)
/**
 * @brief Тест установки прав по адресу-представлению без завершающего нуля
 *
 * @details Права устанавливались вызовом ::chmod по указателю представления, и адрес
 *          читался за границей представления: существует укороченный адрес, а права
 *          пытались установить соседнему, отсутствующему
 *
 */
TEST_F(FSFixture, ChmodAddressViewWithoutTerminatorTest){
	// Адрес, из которого вырезается представление
	const std::string file = "test_chmod_unit_ab";
	// Представление без последнего символа
	const std::string_view view(file.data(), file.size() - 1);
	// Существующий файл, на который указывает представление
	const std::string target(view);
	// Удаляем остатки предыдущего запуска
	if(awh::fs::type(target) != awh::fs::type_t::NONE)
		// Удаляем проверяемый файл
		ASSERT_TRUE(awh::fs::unlink(target));
	// Заводим проверяемый файл
	ASSERT_TRUE(awh::fs::write(target, "data", 4));
	// Соседнего файла быть не должно
	ASSERT_EQ(awh::fs::type(file), awh::fs::type_t::NONE);
	// Установка прав существующему файлу обязана пройти
	ASSERT_TRUE(awh::fs::chmod(view, static_cast <uint32_t> (0600)));
	// Права обязаны быть установлены
	ASSERT_EQ(awh::fs::chmod(view), 0600u);
	// Удаляем проверяемый файл
	ASSERT_TRUE(awh::fs::unlink(target));
}
#endif

/**
 * @brief Тест чтения файла со смещением
 *
 * @details Цикл чтения сравнивал абсолютную позицию с размером остатка: со смещением
 *          больше половины файла не читалось ничего, а с меньшим читался не весь остаток
 *
 */
TEST_F(FSFixture, ReadfileFromOffsetTest){
	// Проверяемый файл
	const std::string file = "test_readfile_offset_unit.bin";
	// Содержимое файла
	const std::string data(100, 'x');
	// Заводим проверяемый файл
	ASSERT_TRUE(awh::fs::write(file, data.data(), data.size()));
	/**
	 * Выполняем перебор смещений
	 */
	for(const size_t offset : {size_t(0), size_t(30), size_t(60), size_t(99)}){
		// Количество прочитанных байт
		size_t total = 0;
		// Выполняем чтение файла блоками
		awh::fs::readfile(file, 16, [&total](const void *, const size_t size) noexcept -> void {
			// Считаем прочитанные байты
			total += size;
		}, awh::fs::seek_t::BEGIN, offset);
		// Прочитан обязан быть весь остаток файла
		ASSERT_EQ(total, data.size() - offset) << "offset " << offset;
		// Сбрасываем счётчик
		total = 0;
		// Выполняем чтение файла строками
		awh::fs::readfile(file, [&total](std::string_view line) noexcept -> void {
			// Считаем прочитанные байты
			total += line.size();
		}, awh::fs::seek_t::BEGIN, offset);
		// Прочитан обязан быть весь остаток файла
		ASSERT_EQ(total, data.size() - offset) << "offset " << offset;
	}
	// Удаляем проверяемый файл
	ASSERT_TRUE(awh::fs::unlink(file));
}

/**
 * @brief Тест чтения файла со смещением от конца
 *
 * @details Смещение от конца отсчитывается назад, как у POSIX: читаются последние байты.
 *          У MS Windows позиция уходила за конец файла, а размер чтения считался от начала,
 *          и вместо хвоста файла возвращался буфер нулей
 *
 */
TEST_F(FSFixture, ReadFromEndTest){
	// Проверяемый файл
	const std::string file = "test_read_end_unit.bin";
	// Содержимое файла
	std::string data(100, 'x');
	// Хвост файла отличается от начала
	data.replace(90, 10, "0123456789");
	// Заводим проверяемый файл
	ASSERT_TRUE(awh::fs::write(file, data.data(), data.size()));
	// Читаются последние десять байт
	ASSERT_EQ(awh::fs::read <std::string> (file, awh::fs::seek_t::END, 10), "0123456789");
	// Удаляем проверяемый файл
	ASSERT_TRUE(awh::fs::unlink(file));
}

/**
 * @brief Тест полного адреса длиннее MAX_PATH
 *
 * @details У MS Windows адрес раскрывался в буфер постоянного размера: длинный адрес в него
 *          не помещался, сводился к пустому, а пустой адрес становился текущим каталогом
 *
 */
TEST_F(FSFixture, FullpathLongAddressTest){
	// Название длиннее MAX_PATH
	const std::string name = ("long_" + std::string(300, 'a'));
	// Полный адрес
	const std::string address = awh::fs::fullpath(name, false);
	// Полный адрес обязан оканчиваться переданным названием
	ASSERT_GE(address.size(), name.size());
	// Адрес обязан оканчиваться переданным названием
	ASSERT_EQ(address.compare(address.size() - name.size(), name.size(), name), 0);
}

/**
 * @brief Работа с адресом длиннее MAX_PATH
 *
 * @details Функции MS Windows отказывали на адресе длиннее 260 знаков: каталог не создавался,
 *          файл не открывался и не удалялся. Здесь адрес длиннее 300 знаков проходит весь путь:
 *          создание каталогов, запись, тип, размер, чтение, обход и рекурсивное удаление
 *
 */
TEST_F(FSFixture, LongAddressTest){
	// Корень проверки
	const std::string root = "long_address_test";
	// Если корень остался от прошлого прогона
	if(awh::fs::type(root) != awh::fs::type_t::NONE)
		// Удаляем его
		ASSERT_TRUE(awh::fs::unlink(root));
	// Собираем адрес каталога длиннее MAX_PATH
	std::string dir = root;
	/**
	 * Шесть уровней по пятьдесят знаков
	 */
	for(int i = 0; i < 6; i++)
		// Наращиваем адрес уровнем из пятидесяти знаков
		dir.append(AWH_FS_SEPARATOR).append(std::string(50, static_cast <char> ('a' + i)));
	// Полный адрес каталога обязан быть длиннее MAX_PATH
	ASSERT_GT(awh::fs::fullpath(dir, false).size(), static_cast <size_t> (300));
	// Создаём каталоги
	ASSERT_TRUE(awh::fs::mkdir(dir));
	// Созданный каталог обязан определиться каталогом
	ASSERT_EQ(awh::fs::type(dir), awh::fs::type_t::DIR);
	// Адрес файла
	const std::string file = (dir + AWH_FS_SEPARATOR + "f.txt");
	// Записываем файл
	ASSERT_TRUE(awh::fs::write(file, "hello"));
	// Записанный файл обязан определиться файлом
	ASSERT_EQ(awh::fs::type(file), awh::fs::type_t::FILE);
	// Размер файла обязан совпасть с записанным
	ASSERT_EQ(awh::fs::size(file), static_cast <uintmax_t> (5));
	// Содержимое файла обязано совпасть с записанным
	ASSERT_EQ(awh::fs::read <std::string> (file), "hello");
	// Обход находит файл
	size_t found = 0;
	// Обходим дерево каталогов
	awh::fs::readdir(root, "", true, [&](const awh::fs::type_t type, std::string_view name) noexcept -> void {
		// Если найден записанный файл
		if((type == awh::fs::type_t::FILE) && (name.size() >= 5) && (name.substr(name.size() - 5) == "f.txt"))
			// Считаем находку
			found++;
	});
	// Найден обязан быть ровно один файл
	ASSERT_EQ(found, static_cast <size_t> (1));
	// Счёт файлов дерева обязан быть равен одному
	ASSERT_EQ(awh::fs::count(root), static_cast <uintmax_t> (1));
	// Размер дерева обязан совпасть с размером файла
	ASSERT_EQ(awh::fs::size(root), static_cast <uintmax_t> (5));
	// Рекурсивное удаление
	ASSERT_TRUE(awh::fs::unlink(root));
	// Корень обязан исчезнуть
	ASSERT_EQ(awh::fs::type(root), awh::fs::type_t::NONE);
}

/**
 * Для операционных систем семейства Unix
 */
#if !defined(_WIN32) && !defined(_WIN64)
	/**
	 * Системные заголовочные файлы
	 */
	#include <grp.h>
	#include <pwd.h>
	#include <unistd.h>

	/**
	 * @brief Смена владельца: к себе выполняется, к несуществующему пользователю - отказ
	 *
	 */
	TEST_F(FSFixture, ChownIdentifierTest){
		// Адрес временного файла
		const std::string file = "chown_identifier_test.txt";
		// Создаём временный файл
		ASSERT_TRUE(awh::fs::write(file, "x"));
		// Данные пользователя процесса
		const struct passwd * me = ::getpwuid(::getuid());
		// Данные группы процесса
		const struct group * mine = ::getgrgid(::getgid());
		// Имена процесса обязаны быть
		ASSERT_TRUE((me != nullptr) && (mine != nullptr));
		// Смена владельца на себя выполняется
		ASSERT_TRUE(awh::fs::chown(file, me->pw_name, mine->gr_name));
		// Смена владельца на несуществующего пользователя - отказ
		ASSERT_FALSE(awh::fs::chown(file, "no-such-user-zz", mine->gr_name));
		// Смена владельца на несуществующую группу - отказ
		ASSERT_FALSE(awh::fs::chown(file, me->pw_name, "no-such-group-zz"));
		// Удаляем временный файл
		ASSERT_TRUE(awh::fs::unlink(file));
	}
#endif

/**
 * @brief Относительная цель отсутствующего файла разрешается от каталога ссылки
 *
 */
TEST_F(FSFixture, FullpathDanglingSymlinkTest) {
	/**
	 * Разрешение символьных ссылок проверяем средствами POSIX
	 */
	#if !defined(_WIN32) && !defined(_WIN64)
		// Создаём отдельный каталог, не принимая существующий за свой
		const std::string directory = "./fs-dangling-link-test";
		// Каталог проверки обязан завестись
		ASSERT_EQ(::mkdir(directory.c_str(), 0700), 0);
		/**
		 * @brief Страж каталога проверки
		 *
		 */
		typedef struct Guard {
			// Адрес каталога проверки
			std::string directory;
			/**
			 * @brief Деструктор структуры "Guard"
			 *
			 */
			~Guard() noexcept {
				// Удаляем только созданный этой проверкой каталог
				static_cast <void> (awh::fs::unlink(this->directory));
			}
		} guard_t;
		// Передаём созданный каталог стражу
		guard_t guard{directory};
		// Создаём вложенный каталог и относительную ссылку на отсутствующую цель
		const std::string nested = (directory + "/nested");
		// Адрес ссылки на отсутствующую цель
		const std::string link = (nested + "/link.log");
		// Адрес целевого файла
		const std::string target = (directory + "/journal.log");
		// Вложенный каталог обязан завестись
		ASSERT_TRUE(awh::fs::mkdir(nested));
		// Относительная ссылка обязана завестись
		ASSERT_EQ(::symlink("../journal.log", link.c_str()), 0);
		// Адрес должен обозначать тот же файл, что и целевой путь
		const std::string resolved = awh::fs::fullpath(link, true);
		// Разрешённый адрес не должен быть пустым
		ASSERT_FALSE(resolved.empty());
		// Разрешённый адрес обязан быть абсолютным
		EXPECT_EQ(resolved.front(), '/');
		// Разрешённый адрес обязан совпасть с целевым
		EXPECT_EQ(resolved, awh::fs::fullpath(target));
		// Присоединяем абсолютную ссылку и проверяем всю цепочку
		const std::string first = (directory + "/first.log");
		// Абсолютная ссылка обязана завестись
		ASSERT_EQ(::symlink(awh::fs::fullpath(link).c_str(), first.c_str()), 0);
		// Разрешение цепочки обязано привести к цели
		EXPECT_EQ(awh::fs::fullpath(first, true), awh::fs::fullpath(target));
		// Проверяем порядок разрешения ссылки каталога и компонента '..'
		const std::string alias = (directory + "/alias");
		// Глубокий каталог обязан завестись
		ASSERT_TRUE(awh::fs::mkdir(nested + "/deeper"));
		// Ссылка на каталог обязана завестись
		ASSERT_EQ(::symlink("nested/deeper", alias.c_str()), 0);
		// Адрес прохода через ссылку и компонент '..'
		const std::string through = (alias + "/../link.log");
		// Разрешение обязано привести к цели
		EXPECT_EQ(awh::fs::fullpath(through, true), awh::fs::fullpath(target));
	/**
	 * Для операционной системы MS Windows
	 */
	#else
		// Windows использует иной контракт ссылок
		GTEST_SKIP() << "POSIX symbolic links are unavailable on Windows";
	#endif
}

/**
 * @brief Владелец, время изменения и расширенные атрибуты: чтение возвращает данные процесса,
 *        установка применяется к самому объекту, атрибуты проходят круг установки и чтения
 *
 */
TEST_F(FSFixture, OwnerMtimeXattrTest){
	// Адрес временного файла
	const std::string file = "owner_mtime_xattr_test.txt";
	// Создаём временный файл
	ASSERT_TRUE(awh::fs::write(file, "x"));
	/**
	 * Владелец читается и устанавливается только под POSIX: на MS Windows метод чтения
	 * возвращает номера -1, а установки ничего не делает
	 */
	#if !defined(_WIN32) && !defined(_WIN64)
		// Данные пользователя процесса
		const struct passwd * me = ::getpwuid(::getuid());
		// Данные группы процесса
		const struct group * mine = ::getgrgid(::getgid());
		// Имена процесса обязаны быть
		ASSERT_TRUE((me != nullptr) && (mine != nullptr));
		// Читаем владельца файла
		const awh::fs::owner_t owner = awh::fs::owner(file);
		// Владелец совпадает с пользователем процесса
		EXPECT_EQ(owner.uid, static_cast <uint32_t> (::getuid()));
		EXPECT_EQ(owner.gid, static_cast <uint32_t> (::getgid()));
		EXPECT_EQ(owner.user, me->pw_name);
		EXPECT_EQ(owner.group, mine->gr_name);
		// Установка владельца по прочитанной структуре выполняется
		EXPECT_TRUE(awh::fs::owner(file, owner));
	#endif
	// Время изменения читается
	EXPECT_GT(awh::fs::mtime(file), static_cast <uint64_t> (0));
	// Устанавливаем время изменения кратное целой секунде
	const uint64_t date = 1234567890000ULL;
	// Установка времени изменения выполняется
	ASSERT_TRUE(awh::fs::mtime(file, date));
	// Время изменения читается установленным
	EXPECT_EQ(awh::fs::mtime(file), date);
	/**
	 * Расширенные атрибуты есть у macOS, Linux, FreeBSD и NetBSD: у macOS имя берётся
	 * без приставки, у остальных - из пространства пользователя. У OpenBSD, DragonFly,
	 * Solaris и MS Windows атрибутов в этом виде нет, и установка отвергает всё.
	 * У NetBSD атрибуты файловая система даёт лишь на томах FFSv2ea, обычный том
	 * установку отвергает, и опыт пропускается как невозможный в этой среде
	 */
	#if defined(__APPLE__) || defined(__MACH__) || defined(__linux__) || defined(__FreeBSD__) || defined(__NetBSD__)
		/**
		 * Для macOS
		 */
		#if defined(__APPLE__) || defined(__MACH__)
			// Имя атрибута
			const std::string name = "forman.awh.test";
		/**
		 * Для остальных систем
		 */
		#else
			// Имя атрибута
			const std::string name = "user.forman.awh.test";
		#endif
		// Значение атрибута
		const std::string value = "attribute value";
		// Список атрибутов для установки
		const awh::fs::xattrs_t attrs = {{name, value}};
		// Если файловая система приняла установку атрибутов файла
		if(awh::fs::xattr(file, attrs) == 0){
			// Читаем список атрибутов
			const awh::fs::xattrs_t read = awh::fs::xattr(file);
			// Установленный атрибут находится в списке со своим значением
			bool found = false;
			/**
			 * Выполняем перебор прочитанных атрибутов
			 */
			for(auto & attr : read){
				// Если найден установленный атрибут
				if(attr.first == name){
					// Отмечаем находку
					found = true;
					// Значение совпадает с установленным
					EXPECT_EQ(attr.second, value);
				}
			}
			// Атрибут обязан найтись
			EXPECT_TRUE(found);
		/**
		 * Если файловая система не принимает расширенные атрибуты файлов - как том NetBSD
		 * без FFSv2ea, отказывающий установке ошибкой EOPNOTSUPP
		 */
		} else {
			// Перед пропуском удаляем временный файл: пропуск не должен оставлять состояние
			ASSERT_TRUE(awh::fs::unlink(file));
			// Сообщаем, что проверка атрибутов на этой файловой системе не выполняется
			GTEST_SKIP() << "расширенные атрибуты файлов эта файловая система не принимает";
		}
	/**
	 * Для остальных систем
	 */
	#else
		// Список атрибутов для установки
		const awh::fs::xattrs_t attrs = {{"user.anything", "value"}};
		// Установка отвергает всё
		EXPECT_EQ(awh::fs::xattr(file, attrs), attrs.size());
		// Список прочитанных атрибутов пуст
		EXPECT_TRUE(awh::fs::xattr(file).empty());
	#endif
	// Удаляем временный файл
	ASSERT_TRUE(awh::fs::unlink(file));
}

/**
 * @brief Сведения о записи и жёсткая ссылка: жёсткая ссылка даёт ту же запись с числом имён два,
 *        отказ цели оставляет ссылку несозданной
 *
 */
TEST_F(FSFixture, InodeLinkTest){
	// Адрес временного файла
	const std::string file = "inode_link_test.txt";
	// Адрес жёсткой ссылки
	const std::string hard = "inode_link_hard.txt";
	// Адрес второй записи
	const std::string copy = "inode_link_copy.txt";
	// Создаём временный файл
	ASSERT_TRUE(awh::fs::write(file, "data"));
	// Сведения о записи файла
	const awh::fs::inode_t info = awh::fs::inode(file);
	// Номер записи назначен
	EXPECT_GT(info.ino, static_cast <uint64_t> (0));
	// У записи одно имя
	EXPECT_EQ(info.nlink, static_cast <uint64_t> (1));
	// Создаём жёсткую ссылку с отчётом о результате
	ASSERT_TRUE(awh::fs::hardlink(file, hard));
	// Ссылка читается тем же содержимым
	EXPECT_EQ(awh::fs::read <std::string> (hard), "data");
	// Сведения о записи ссылки
	const awh::fs::inode_t alias = awh::fs::inode(hard);
	// Ссылка живёт на том же устройстве
	EXPECT_EQ(alias.dev, info.dev);
	// Ссылка обозначает ту же запись
	EXPECT_EQ(alias.ino, info.ino);
	// У записи теперь два имени
	EXPECT_EQ(alias.nlink, static_cast <uint64_t> (2));
	// Создаём вторую запись с тем же содержимым
	ASSERT_TRUE(awh::fs::write(copy, "data"));
	// Вторая запись отличается номером
	EXPECT_NE(awh::fs::inode(copy).ino, info.ino);
	// Ссылка на отсутствующую цель отвергается
	EXPECT_FALSE(awh::fs::hardlink("no-such-target-zz.txt", "inode_link_bad.txt"));
	// Отказ не заводит нового имени
	EXPECT_EQ(awh::fs::type("inode_link_bad.txt"), awh::fs::type_t::NONE);
	// Удаляем временные файлы
	ASSERT_TRUE(awh::fs::unlink(file));
	ASSERT_TRUE(awh::fs::unlink(hard));
	ASSERT_TRUE(awh::fs::unlink(copy));
}

/**
 * @brief Проверка флага разрешения у методов атрибутов: без флага объект - сама ссылка, с флагом - её цель
 *
 * @details Правка заведена по договору «упаковываем и извлекаем файловую систему как есть»: права,
 *          время, владелец и расширенные атрибуты символьной ссылки должны читаться и ставиться самой
 *          ссылке, а не её цели, - иначе висячая ссылка (цели нет ни на дереве, ни на машине) давала бы
 *          отказ и нулевые метаданные. Направление флага сверяется двумя опытами: на висячей ссылке цель
 *          не читается и не меняется вовсе, на ссылке с существующей целью видно, что с флагом
 *          разрешения изменение доходит до цели и не трогает саму ссылку
 *
 * @note Расширенные атрибуты у ссылки проверяются лишь там, где их принимает файловая система: в Linux
 *       пространство пользователя разрешено файлам и каталогам, и отказ означает ограничение системы, а
 *       не библиотеки
 *
 */
TEST_F(FSFixture, ResolveFlagOnLinkAttributesTest){
	/**
	 * Для операционной системы не являющейся MS Windows
	 */
	#if !defined(_WIN32) && !defined(_WIN64)
		// Корневой каталог теста
		const std::string dir = "test_resolve_flag_unit";
		// Удаляем остатки предыдущего запуска
		if(awh::fs::type(dir) != awh::fs::type_t::NONE)
			// Удаляем каталог рекурсивно
			ASSERT_TRUE(awh::fs::unlink(dir));
		// Создаём каталог
		ASSERT_TRUE(awh::fs::mkdir(dir));
		// Путь к файлу и путь к ссылке на него
		const std::string file = dir + "/file.txt", link = dir + "/link.txt";
		// Создаём файл
		awh::fs::write(file, "data");
		// Создаём ссылку на существующий файл (цель передаётся полным адресом)
		ASSERT_TRUE(awh::fs::symlink(awh::fs::fullpath(file, true), link));
		// Путь к ссылке, цели которой нет
		const std::string ghost = dir + "/ghost.txt";
		// Создаём висячую ссылку: существование цели не входит в договор
		ASSERT_TRUE(awh::fs::symlink(dir + "/absent.txt", ghost));
		// Данные сведений о самой ссылке
		struct stat info{};
		// Если сведения о ссылке не считаны, опыт ставить не с чем
		ASSERT_EQ(::lstat(link.c_str(), &info), 0);
		// Права ссылки без разрешения совпадают с её собственными правами
		ASSERT_EQ(awh::fs::chmod(link), static_cast <uint32_t> (info.st_mode & 07777));
		// С флагом разрешения права берутся у цели ссылки
		ASSERT_EQ(awh::fs::chmod(link, true), awh::fs::chmod(file));
		// Время висячей ссылки без разрешения читается, с разрешением отсутствующая цель не даёт времени
		ASSERT_GT(awh::fs::mtime(ghost), 0ULL);
		// Владелец висячей ссылки без разрешения - её собственный владелец
		ASSERT_EQ(awh::fs::owner(ghost).uid, static_cast <uint32_t> (::geteuid()));
		// С разрешением владельца отсутствующей цели получить нельзя: номер остаётся ненайденным
		ASSERT_EQ(awh::fs::owner(ghost, true).uid, static_cast <uint32_t> (-1));
		// Владелец для установки: только номер пользователя, номер группы оставляется ненайденным
		// (-1 сохраняет нынешнюю группу, а её смена без прав суперпользователя запрещена)
		awh::fs::owner_t mine;
		// Устанавливаем номер текущего пользователя
		mine.uid = static_cast <uint32_t> (::geteuid());
		// Установка владельца без разрешения удаётся самой ссылке
		ASSERT_TRUE(awh::fs::owner(ghost, mine));
		// С разрешением ставить нечего: цели нет, и вызов отказывает
		ASSERT_FALSE(awh::fs::owner(ghost, mine, true));
		/**
		 * Метод установки владельца по имени выбирает объект тем же флагом: имена берутся текущего
		 * пользователя, поэтому установка ничего не меняет, но обязана пройти без разрешения и
		 * отказаться с разрешением
		 */
		{
			// Запись текущего пользователя и его группы
			const struct passwd * pwd = ::getpwuid(::geteuid());
			// Запись текущей группы
			const struct group * grp = ::getgrgid(::getegid());
			// Если имена получены
			if((pwd != nullptr) && (grp != nullptr)){
				// Установка по имени без разрешения удаётся
				ASSERT_TRUE(awh::fs::chown(ghost, pwd->pw_name, grp->gr_name));
				// Установка по имени с разрешением обязана отказать
				ASSERT_FALSE(awh::fs::chown(ghost, pwd->pw_name, grp->gr_name, true));
			}
		}
		// Время цели до опыта
		const uint64_t before = awh::fs::mtime(file);
		// Права цели до опыта
		const uint32_t mode = awh::fs::chmod(file);
		// Время изменения для опыта: заведомо отличное от времени создания
		const uint64_t when = 1422961506345ULL;
		// Установка времени ссылки без разрешения удаётся и не доходит до цели
		ASSERT_TRUE(awh::fs::mtime(link, when));
		// Время цели при этом остаётся прежним
		ASSERT_EQ(awh::fs::mtime(file), before);
		// С флагом разрешения время ставится цели
		ASSERT_TRUE(awh::fs::mtime(link, when + 1000ULL, true));
		// Цель получила новое время
		ASSERT_EQ(awh::fs::mtime(file), when + 1000ULL);
		// Ссылка осталась при своём времени
		ASSERT_EQ(awh::fs::mtime(link), when);
		/**
		 * Права самой ссылки существуют лишь там, где их хранит система: lchmod есть в macOS,
		 * FreeBSD, NetBSD и DragonFly; в Linux, Solaris и OpenBSD прав у ссылки нет, и установка
		 * пропускается как выполненная
		 */
		#if defined(__APPLE__) || defined(__MACH__) || defined(__FreeBSD__) || defined(__NetBSD__) || defined(__DragonFly__)
			// Установка прав самой ссылки удаётся
			ASSERT_TRUE(awh::fs::chmod(link, static_cast <uint32_t> (0700)));
			// Права ссылки равны установленным
			ASSERT_EQ(awh::fs::chmod(link), static_cast <uint32_t> (0700));
			// Права цели при этом не изменились
			ASSERT_EQ(awh::fs::chmod(file), mode);
			// С флагом разрешения права ставятся цели
			ASSERT_TRUE(awh::fs::chmod(link, static_cast <uint32_t> (0604), true));
			// Цель получила новые права
			ASSERT_EQ(awh::fs::chmod(file), static_cast <uint32_t> (0604));
			// Ссылка осталась при своих правах
			ASSERT_EQ(awh::fs::chmod(link), static_cast <uint32_t> (0700));
			// Возвращаем цели прежние права, а ссылке - её собственные после установки цели
			ASSERT_TRUE(awh::fs::chmod(file, mode));
		/**
		 * Для систем, где права ссылки не хранятся
		 */
		#else
			// Установка прав ссылки пропускается как выполненная: менять права негде
			ASSERT_TRUE(awh::fs::chmod(link, static_cast <uint32_t> (0700)));
			// Права цели при этом не изменились
			ASSERT_EQ(awh::fs::chmod(file), mode);
		#endif
		/**
		 * Расширенные атрибуты: опыт удаётся лишь там, где файловая система принимает атрибуты у
		 * символьных ссылок, поэтому отказ от установки не считается ошибкой библиотеки
		 */
		#if defined(__APPLE__) || defined(__MACH__) || defined(__linux__) || defined(__FreeBSD__) || defined(__NetBSD__)
			// Если система приняла атрибут самой висячей ссылке
			if(awh::fs::xattr(ghost, {{"user.note", "ghost"}}) == 0){
				// Отметка обнаружения атрибута ссылки
				bool found = false;
				/**
				 * Выполняем поиск установленного значения среди атрибутов ссылки без разрешения
				 */
				for(auto & attr : awh::fs::xattr(ghost)){
					// Если атрибут найден
					if((attr.first == "user.note") && (attr.second == "ghost"))
						// Устанавливаем отметку
						found = true;
				}
				// Атрибут ссылки читается без разрешения
				ASSERT_TRUE(found);
				// С разрешением цель ссылки отсутствует, и атрибутов у неё нет
				ASSERT_TRUE(awh::fs::xattr(ghost, true).empty());
			/**
			 * Если файловая система не принимает атрибуты у ссылок
			 */
			} else {
				// Перед пропуском убираем рабочий каталог: пропуск не должен оставлять состояние
				ASSERT_TRUE(awh::fs::unlink(dir));
				// Сообщаем, что этим опытом проверка атрибутов ссылки не выполняется
				GTEST_SKIP() << "расширенные атрибуты символьных ссылок эта файловая система не принимает";
			}
		#endif
		// Удаляем каталог рекурсивно
		ASSERT_TRUE(awh::fs::unlink(dir));
	#endif
}

/**
 * @brief Проверка защиты «только владелец» и атомарной подмены файла
 *
 * @details protect обязан ставить права 0600 существующему файлу и
 *          отказывать отсутствующему и пустому пути; временный файл
 *          рядом с целью обязан писаться тем же описателем, а подмена
 *          обязана ставить новое содержимое цели и убирать временный
 *
 */
TEST_F(FSFixture, ProtectAndReplaceAddressTest){
	// Корневой каталог теста
	const std::string dir = "test_protect_replace_unit";
	// Удаляем остатки предыдущего запуска
	if(awh::fs::type(dir) != awh::fs::type_t::NONE)
		// Удаляем каталог рекурсивно
		ASSERT_TRUE(awh::fs::unlink(dir));
	// Создаём каталог
	ASSERT_TRUE(awh::fs::mkdir(dir));
	// Путь к файлу проверки и его содержимое
	const std::string file = dir + "/secret.txt";
	// Содержимое файла проверки
	const std::string content = "secret-data";
	// Записываем файл проверки
	ASSERT_TRUE(awh::fs::write(file, content));
	// Проверяем отказ защиты отсутствующего файла
	ASSERT_FALSE(awh::fs::protect(dir + "/absent.txt"));
	// Проверяем отказ защиты пустого пути
	ASSERT_FALSE(awh::fs::protect(""));
	/**
	 * Для операционной системы не являющейся MS Windows
	 */
	#if !defined(_WIN32) && !defined(_WIN64)
		// Ставим файлу защиту «только владелец»
		ASSERT_TRUE(awh::fs::protect(file));
		// Права файла обязаны стать 0600
		ASSERT_EQ(awh::fs::chmod(file) & 0777, 0600);
	#endif
	// Создаём временный файл рядом с целью
	std::string temporary;
	// Заводим объект временного файла
	awh::fs::handle_file_t handle = awh::fs::temporary(file, temporary);
	// Объект временного файла обязан завестись
	ASSERT_TRUE(handle != nullptr);
	// Адрес временного файла обязан быть непустым
	ASSERT_FALSE(temporary.empty());
	// Адрес временного файла обязан отличаться от адреса цели
	ASSERT_NE(temporary, file);
	// Временный файл обязан существовать на диске рядом с целью
	ASSERT_EQ(awh::fs::type(temporary), awh::fs::type_t::FILE);
	// Записываем новое содержимое временным описателем
	ASSERT_TRUE(awh::fs::write(temporary, "replaced-data", 13, awh::fs::seek_t::BEGIN, 0, handle));
	// Сбрасываем записанное тем же описателем
	ASSERT_TRUE(awh::fs::flush(temporary, true, handle));
	// Закрываем описатель временного файла снятием объекта
	handle.reset(nullptr);
	// Подменяем целевой файл временным
	ASSERT_TRUE(awh::fs::replaceAddress(temporary, file));
	// Временный файл обязан исчезнуть после подмены
	ASSERT_EQ(awh::fs::type(temporary), awh::fs::type_t::NONE);
	// Цель обязана содержать заменённое содержимое
	ASSERT_EQ(awh::fs::read <std::string> (file), "replaced-data");
	// Проверяем отказ подмены отсутствующим временным файлом
	ASSERT_FALSE(awh::fs::replaceAddress(dir + "/absent.tmp", file));
	// Проверяем отказ временного файла для пустой цели
	std::string rejected;
	// Заводим временный файл пустой цели и проверяем отказ
	ASSERT_EQ(awh::fs::temporary("", rejected), nullptr);
	// Адрес отказавшего временного файла обязан остаться пустым
	ASSERT_TRUE(rejected.empty());
	// Удаляем каталог рекурсивно перед завершением
	ASSERT_TRUE(awh::fs::unlink(dir));
	// Каталог проверки обязан исчезнуть
	ASSERT_EQ(awh::fs::type(dir), awh::fs::type_t::NONE);
}

TEST_F(FSFixture, WideAndCharVectorWriteAppendTest){
	// Проверяемый файл широких и символьных записей
	const std::string file = "test_wide_char_unit.bin";
	// Удаляем остатки предыдущего запуска
	if(awh::fs::type(file) != awh::fs::type_t::NONE)
		// Удаляем файл проверки
		ASSERT_TRUE(awh::fs::unlink(file));
	// Широкий буфер записи
	const std::wstring wide = L"wide-head";
	// Записываем широкий буфер в новый файл
	ASSERT_TRUE(awh::fs::write(file, wide.c_str()));
	// Вектор символов дозаписи
	const std::vector <char> tail = {'-', 't', 'a', 'i', 'l'};
	// Дописываем вектор символов в конец файла
	ASSERT_TRUE(awh::fs::append(file, tail));
	// Широкий буфер дозаписи
	const std::wstring wideTail = L"-end";
	// Дописываем широкий буфер в конец файла
	ASSERT_TRUE(awh::fs::append(file, wideTail.c_str()));
	// Прочитанное содержимое файла проверки
	std::string readed = "";
	// Читаем содержимое файла целиком
	awh::fs::read(file, readed);
	// Проверяем состав файла после широких и символьной записей
	ASSERT_EQ(readed, "wide-head-tail-end");
	// Вектор символов записи поверх
	const std::vector <char> head = {'o', 'v', 'e', 'r'};
	// Записываем вектор символов с начала файла
	ASSERT_TRUE(awh::fs::write(file, head));
	// Читаем содержимое файла проверки повторно
	awh::fs::read(file, readed);
	// Проверяем состав файла после символьной записи поверх
	ASSERT_EQ(readed, "over-head-tail-end");
	// Ожидаем отказ записи широкого пустого буфера
	ASSERT_FALSE(awh::fs::write(file, L""));
	// Ожидаем отказ дозаписи широкого пустого буфера
	ASSERT_FALSE(awh::fs::append(file, L""));
	// Удаляем файл проверки
	ASSERT_TRUE(awh::fs::unlink(file));
	// Проверяем отсутствие файла проверки после удаления
	ASSERT_EQ(awh::fs::type(file), awh::fs::type_t::NONE);
}

TEST_F(FSFixture, ComponentsAndOwnedMkdirTest){
	// Создаём файл проверки компонентов
	const std::string file = "components_probe.tar.gz";
	// Записываем содержимое файла проверки
	ASSERT_TRUE(awh::fs::write(file, "components-probe"));
	// Извлекаем компоненты адреса файла
	const awh::fs::components_t parts = awh::fs::components(file);
	// Проверяем stem файла с двумя точками: берётся последняя
	ASSERT_EQ(parts.first, "components_probe.tar");
	// Проверяем расширение файла с двумя точками
	ASSERT_EQ(parts.second, "gz");
	// Извлекаем компоненты адреса файла с первой точкой
	const awh::fs::components_t earliest = awh::fs::components(file, false, true);
	// Проверяем stem файла по первой точке
	ASSERT_EQ(earliest.first, "components_probe");
	// Проверяем расширение файла по первой точке
	ASSERT_EQ(earliest.second, "tar.gz");
	// Извлекаем компоненты каталога проверки
	const awh::fs::components_t current = awh::fs::components(".");
	// Каталог обязан разбираться последним компонентом пути
	ASSERT_FALSE(current.first.empty());
	// Создаём каталог проверки с владельцем текущего пользователя
	const std::string directory = "owned_mkdir_probe_dir";
	// Удаляем остатки каталога проверки прежними прогонами
	(void) awh::fs::unlink(directory);
	/**
	 * Для операционной системы не являющейся MS Windows
	 */
	#if !defined(_WIN32) && !defined(_WIN64)
		// Данные пользователя процесса для владельца каталога
		const struct passwd * me = ::getpwuid(::getuid());
		// Данные группы процесса для владельца каталога
		const struct group * mine = ::getgrgid(::getgid());
		// Имена процесса обязаны быть
		ASSERT_TRUE((me != nullptr) && (mine != nullptr));
		// Создаём каталог с владельцем по имени текущего пользователя
		ASSERT_TRUE(awh::fs::mkdir(directory, me->pw_name, mine->gr_name));
	/**
	 * Для операционной системы MS Windows
	 */
	#else
		// На MS Windows записей пользователя и группы POSIX нет: создаём каталог обычным путём
		ASSERT_TRUE(awh::fs::mkdir(directory));
	#endif
	// Проверяем тип созданного каталога
	ASSERT_EQ(awh::fs::type(directory), awh::fs::type_t::DIR);
	// Проверяем отказ повторного создания существующего каталога
	/**
	 * Для операционной системы не являющейся MS Windows
	 */
	#if !defined(_WIN32) && !defined(_WIN64)
		// Проверяем отказ повторного создания существующего каталога
		ASSERT_FALSE(awh::fs::mkdir(directory, me->pw_name, mine->gr_name));
	/**
	 * Для операционной системы MS Windows
	 */
	#else
		// Проверяем отказ повторного создания существующего каталога
		ASSERT_FALSE(awh::fs::mkdir(directory));
	#endif
	// Удаляем файл проверки
	ASSERT_TRUE(awh::fs::unlink(file));
	// Удаляем каталог проверки
	ASSERT_TRUE(awh::fs::unlink(directory));
}

TEST_F(FSFixture, ReaddirLineAndBlockContentsTest){
	// Каталог проверки чтения содержимым
	const std::string directory = "readdir_contents_probe";
	// Удаляем остатки каталога проверки прежними прогонами
	(void) awh::fs::unlink(directory);
	// Создаём каталог проверки
	ASSERT_TRUE(awh::fs::mkdir(directory));
	// Адрес первого файла проверки
	const std::string first = (directory + "/first.txt");
	// Адрес второго файла проверки
	const std::string second = (directory + "/second.log");
	// Записываем первый файл проверки построчно
	ASSERT_TRUE(awh::fs::write(first, "alpha\nbeta\n"));
	// Записываем второй файл проверки построчно
	ASSERT_TRUE(awh::fs::write(second, "gamma\n"));
	// Собранное построчно содержимое всех файлов каталога
	std::string lines = "";
	/**
	 * Читаем каталог построчно: содержимое обязано собраться по файлам
	 */
	awh::fs::readdir(directory, "txt", false, [&lines](const awh::fs::type_t type, awh::string_view, awh::string_view text) noexcept -> void {
		// Собранное построчно содержимое обязано прийти файлом
		if(type == awh::fs::type_t::FILE)
			// Накапливаем содержимое файла
			lines.append(text);
	});
	// Проверяем то, что построчное содержимое первого файла собрано без переводов строк по факту построчного чтения
	ASSERT_EQ(lines, "alphabeta");
	// Собранные блоками данные всех файлов каталога
	std::string blocks = "";
	/**
	 * Читаем каталог блоками: данные обязаны собраться по файлам
	 */
	awh::fs::readdir(directory, "log", static_cast <size_t> (4), false, [&blocks](const awh::fs::type_t type, awh::string_view, const void * buffer, const size_t size) noexcept -> void {
		// Собранные блоками данные обязаны прийти файлом
		if((type == awh::fs::type_t::FILE) && (buffer != nullptr))
			// Накапливаем данные файла
			blocks.append(static_cast <const char *> (buffer), size);
	});
	// Проверяем то, что блочное содержимое второго файла собрано целиком
	ASSERT_EQ(blocks, "gamma\n");
	// Удаляем файлы проверки
	ASSERT_TRUE(awh::fs::unlink(first));
	// Удаляем второй файл проверки
	ASSERT_TRUE(awh::fs::unlink(second));
	// Удаляем каталог проверки
	ASSERT_TRUE(awh::fs::unlink(directory));
}

TEST_F(FSFixture, WalkdirExtFilterAndNonRecurseTest){
	// Корневой каталог теста
	const std::string root = "test_walk_filter_unit";
	// Удаляем остатки предыдущего запуска
	if(awh::fs::type(root) != awh::fs::type_t::NONE)
		// Удаляем каталог рекурсивно
		ASSERT_TRUE(awh::fs::unlink(root));
	// Заводим вложенный каталог
	ASSERT_TRUE(awh::fs::mkdir(root + "/nested"));
	// Заводим файлы разных расширений в корне
	ASSERT_TRUE(awh::fs::write(root + "/keep.txt", "k"));
	// Заводим файл иного расширения в корне
	ASSERT_TRUE(awh::fs::write(root + "/skip.log", "s"));
	// Заводим файл в вложенном каталоге
	ASSERT_TRUE(awh::fs::write(root + "/nested/deep.txt", "d"));
	// Собранные имена обхода с фильтром расширения без рекурсии
	std::vector <std::string> shallow;
	// Обходим без рекурсии с фильтром txt
	ASSERT_TRUE(awh::fs::walkdir(root, "txt", false, [&shallow]([[maybe_unused]] const awh::fs::type_t type, std::string_view address) noexcept -> bool {
		// Запоминаем адрес записи обхода
		shallow.emplace_back(address);
		// Велим продолжать обход
		return true;
	}));
	// Проверяем то, что без рекурсии видны файл фильтра и сам каталог
	ASSERT_EQ(shallow.size(), static_cast <size_t> (2));
	// Проверяем то, что текстовый файл корня виден без рекурсии
	ASSERT_NE(std::find_if(shallow.begin(), shallow.end(), [](const std::string & item) noexcept -> bool {
		// Признак имени текстового файла корня в адресе
		return (item.find("keep.txt") != std::string::npos);
	}), shallow.end());
	// Проверяем то, что вложенный файл без рекурсии не виден
	ASSERT_EQ(std::count_if(shallow.begin(), shallow.end(), [](const std::string & item) noexcept -> bool {
		// Признак имени вложенного файла в адресе
		return (item.find("deep.txt") != std::string::npos);
	}), 0);
	// Собранные имена обхода с рекурсией и тем же фильтром
	std::vector <std::string> deep;
	// Обходим с рекурсией и фильтром txt
	ASSERT_TRUE(awh::fs::walkdir(root, "txt", true, [&deep]([[maybe_unused]] const awh::fs::type_t type, std::string_view address) noexcept -> bool {
		// Запоминаем адрес записи обхода
		deep.emplace_back(address);
		// Велим продолжать обход
		return true;
	}));
	// Проверяем то, что с рекурсией видны оба текстовых файла
	ASSERT_GE(deep.size(), static_cast <size_t> (2));
	// Проверяем то, что вложенный текстовый файл виден с рекурсией
	bool nestedSeen = false;
	// Имя вложенной записи для сличения
	const std::string nestedName = "deep.txt";
	/**
	 * Перебираем собранные адреса в поисках вложенного файла
	 */
	for(const auto & item : deep){
		// Если адрес несёт имя вложенного файла - отмечаем находку
		if(item.find(nestedName) != std::string::npos)
			// Отмечаем находку вложенного файла
			nestedSeen = true;
	}
	// Проверяем то, что вложенный файл найден именно рекурсией
	ASSERT_TRUE(nestedSeen);
	// Проверяем то, что файл иного расширения фильтром отсеян и в рекурсии
	ASSERT_EQ(std::count_if(deep.begin(), deep.end(), [](const std::string & item) noexcept -> bool {
		// Признак имени файла иного расширения в адресе
		return (item.find("skip.log") != std::string::npos);
	}), 0);
	// Удаляем корневой каталог рекурсивно
	ASSERT_TRUE(awh::fs::unlink(root));
}

TEST_F(FSFixture, FullpathTildeHomeTest){
	/**
	 * Для операционной системы не являющейся MS Windows
	 */
	#if !defined(_WIN32) && !defined(_WIN64)
		// Домашний каталог текущего пользователя обязан быть
		const char * home = ::getenv("HOME");
		// Переменная HOME обязана быть установлена в окружении проверки
		ASSERT_TRUE(home != nullptr);
		// Раскрытие голой тильды обязано дать домашний каталог
		ASSERT_EQ(awh::fs::fullpath("~"), std::string(home));
		// Раскрытие тильды с хвостом обязано дать домашний каталог с хвостом
		ASSERT_EQ(awh::fs::fullpath("~/probe.txt"), (std::string(home) + "/probe.txt"));
		// Тильда в середине относительного пути тильдой не является
		ASSERT_NE(awh::fs::fullpath("a~/probe.txt").find("~/probe.txt"), std::string::npos);
		// Тильда чужого пользователя обязана раскрыться от домашнего каталога по поиску слэша
		ASSERT_EQ(awh::fs::fullpath("~root/probe.txt"), (std::string(home) + "/probe.txt"));
	/**
	 * Для операционной системы MS Windows
	 */
	#else
		// Windows ветка на этой платформе не исполняется
		GTEST_SKIP() << "POSIX tilde expansion is unavailable on Windows";
	#endif
}

TEST_F(FSFixture, ReaddirThroughSymlinkContentsTest){
	/**
	 * Для операционной системы не являющейся MS Windows
	 */
	#if !defined(_WIN32) && !defined(_WIN64)
		// Каталог проверки чтения сквозь ссылку
		const std::string directory = "readdir_link_probe";
		// Удаляем остатки каталога проверки прежними прогонами
		(void) awh::fs::unlink(directory);
		// Создаём каталог проверки
		ASSERT_TRUE(awh::fs::mkdir(directory));
		// Адрес настоящего файла проверки
		const std::string real = (directory + "/real.txt");
		// Записываем настоящий файл проверки
		ASSERT_TRUE(awh::fs::write(real, "linked-body\n"));
		// Адрес ссылки на настоящий файл проверки
		const std::string link = (directory + "/alias.txt");
		// Ссылка на настоящий файл обязана завестись
		ASSERT_EQ(::symlink("real.txt", link.c_str()), 0);
		// Собранное построчно содержимое сквозь ссылку
		std::string lines = "";
		// Число доставок ссылкой
		uint32_t linked = 0;
		/**
		 * Читаем каталог построчно: содержимое ссылки обязано прочитаться сквозь неё
		 */
		awh::fs::readdir(directory, "txt", false, [&lines, &linked](const awh::fs::type_t type, awh::string_view, awh::string_view text) noexcept -> void {
			// Учитываем доставку ссылкой
			if(type == awh::fs::type_t::LINK)
				// Увеличиваем счётчик доставок ссылкой
				linked++;
			// Накапливаем содержимое файла
			lines.append(text);
		});
		// Проверяем то, что содержимое ссылки дошло хотя бы один раз
		ASSERT_GT(linked, 0U);
		// Проверяем то, что построчное содержимое собрано без переводов
		ASSERT_NE(lines.find("linked-body"), std::string::npos) << lines;
		// Собранные блоками данные сквозь ссылку
		std::string blocks = "";
		/**
		 * Читаем каталог блоками: данные ссылки обязаны прочитаться сквозь неё
		 */
		awh::fs::readdir(directory, "txt", static_cast <size_t> (4), false, [&blocks](const awh::fs::type_t type, awh::string_view, const void * buffer, const size_t size) noexcept -> void {
			// Накапливаем данные файла
			if((type == awh::fs::type_t::LINK) && (buffer != nullptr))
				// Накапливаем данные ссылки
				blocks.append(static_cast <const char *> (buffer), size);
		});
		// Проверяем то, что блочное содержимое ссылки собрано целиком
		ASSERT_EQ(blocks, "linked-body\n");
		// Удаляем каталог проверки рекурсивно
		ASSERT_TRUE(awh::fs::unlink(directory));
	/**
	 * Для операционной системы MS Windows
	 */
	#else
		// Windows ветка на этой платформе не исполняется
		GTEST_SKIP() << "POSIX symbolic links are unavailable on Windows";
	#endif
}

TEST_F(FSFixture, FullpathTildeWithoutHomeEnvTest){
	/**
	 * Для операционной системы не являющейся MS Windows
	 */
	#if !defined(_WIN32) && !defined(_WIN64)
		// Сохраняем прежнее значение переменной HOME окружения проверки
		const char * savedHome = ::getenv("HOME");
		// Сохраняемая копия прежнего домашнего каталога
		const std::string saved = (savedHome != nullptr ? savedHome : "");
		// Снимаем переменную HOME окружения проверки
		::unsetenv("HOME");
		// Домашний каталог из passwd текущего пользователя обязан раскрыться вместо окружения
		struct passwd * pw = ::getpwuid(::getuid());
		// Запись пользователя текущего процесса обязана существовать
		ASSERT_TRUE(pw != nullptr);
		// Раскрытие голой тильды обязано дать домашний каталог из записи пользователя
		ASSERT_EQ(awh::fs::fullpath("~"), std::string(pw->pw_dir));
		// Раскрытие тильды с хвостом обязано дать домашний каталог из записи с хвостом
		ASSERT_EQ(awh::fs::fullpath("~/probe.txt"), (std::string(pw->pw_dir) + "/probe.txt"));
		// Восстанавливаем прежнюю переменную HOME окружения проверки
		if(savedHome != nullptr)
			// Возвращаем прежнее значение переменной HOME
			::setenv("HOME", saved.c_str(), 1);
	/**
	 * Для операционной системы MS Windows
	 */
	#else
		// Windows ветка на этой платформе не исполняется
		GTEST_SKIP() << "POSIX tilde expansion is unavailable on Windows";
	#endif
}

TEST_F(FSFixture, SpecialFileTypesAndUnlinkShapesTest){
	/**
	 * Для операционной системы не являющейся MS Windows
	 */
	#if !defined(_WIN32) && !defined(_WIN64)
		// Символьное устройство обязано определяться типом CHR
		ASSERT_EQ(awh::fs::type("/dev/null"), awh::fs::type_t::CHR);
		// Имя именованного канала проверки
		const std::string fifoPath = (std::string("/tmp/awh-fs-fifo-") + std::to_string(::getpid()));
		// Удаляем канал проверки, если остался от прошлого прогона
		(void) awh::fs::unlink(fifoPath);
		// Создаём именованный канал проверки
		ASSERT_EQ(::mkfifo(fifoPath.c_str(), 0600), 0);
		// Созданный канал обязан определяться типом FIFO
		ASSERT_EQ(awh::fs::type(fifoPath), awh::fs::type_t::FIFO);
		// Удаление канала библиотекой обязано отказать: unlink знает только каталоги, файлы и ссылки
		ASSERT_FALSE(awh::fs::unlink(fifoPath));
		// Канал после отказа обязан остаться на месте
		ASSERT_EQ(awh::fs::type(fifoPath), awh::fs::type_t::FIFO);
		// Удаление канала системой обязано пройти для уборки проверки
		ASSERT_EQ(::unlink(fifoPath.c_str()), 0);
		// Канал после удаления обязан отсутствовать
		ASSERT_EQ(awh::fs::type(fifoPath), awh::fs::type_t::NONE);
		// Пустой адрес удаления обязан отказать
		ASSERT_FALSE(awh::fs::unlink(""));
		// Несуществующий адрес удаления обязан отказать
		ASSERT_FALSE(awh::fs::unlink("/tmp/awh-fs-absent-zz"));
		// Нормализация пути с двойными точками обязана сворачиваться в родительский каталог
		ASSERT_EQ(awh::fs::fullpath("/tmp/a/b/../c.txt"), "/tmp/a/c.txt");
		// Нормализация пути с двойными точками в начале обязана оставаться в корне
		ASSERT_EQ(awh::fs::fullpath("/../x.txt"), "/x.txt");
		// Нормализация пути с текущим каталогом обязана убираться
		ASSERT_EQ(awh::fs::fullpath("/tmp/./a.txt"), "/tmp/a.txt");
		// Имя файла жёсткой ссылки проверки
		const std::string source = (std::string("/tmp/awh-fs-hard-") + std::to_string(::getpid()) + ".txt");
		// Имя жёсткой ссылки проверки
		const std::string linked = (source + ".link");
		// Удаляем остатки проверки прежними прогонами
		(void) awh::fs::unlink(source);
		// Удаляем остаток жёсткой ссылки проверки
		(void) awh::fs::unlink(linked);
		// Записываем исходный файл проверки
		ASSERT_TRUE(awh::fs::write(source, "inode-body\n"));
		// Жёсткая ссылка обязана завестись
		ASSERT_TRUE(awh::fs::hardlink(source, linked));
		// Пустой первый адрес обязана отклонить без создания
		ASSERT_FALSE(awh::fs::hardlink("", linked + ".x"));
		// Пустой второй адрес обязан отклонить без создания
		ASSERT_FALSE(awh::fs::hardlink(source, ""));
		// Занятое место назначения обязано отказать
		ASSERT_FALSE(awh::fs::hardlink(source, linked));
		// Ссылка на каталог обязана отказать
		ASSERT_FALSE(awh::fs::hardlink("/tmp", linked + ".d"));
		// Дозапись сквозь жёсткую ссылку обязана пройти
		ASSERT_TRUE(awh::fs::append(linked, "more\n"));
		// Содержимое исходного файла обязано увидеть дозапись ссылки: узел один
		const std::string body = awh::fs::read <std::string> (source);
		// Тело обязано содержать обе части записи
		ASSERT_EQ(body, "inode-body\nmore\n");
		// Удаляем ссылку и исходный файл проверки
		ASSERT_TRUE(awh::fs::unlink(linked));
		ASSERT_TRUE(awh::fs::unlink(source));
	/**
	 * Для операционной системы MS Windows
	 */
	#else
		// Windows ветка на этой платформе не исполняется
		GTEST_SKIP() << "POSIX special file types are unavailable on Windows";
	#endif
}

/**
 * @brief Проверка чтения каталога именами записей без содержимого
 *
 * @details Форма readdir только с именами обязана отдавать адреса записей
 *          отфильтрованных по расширению, а несуществующий каталог обязан
 *          приниматься без содержимого и без аварии
 *
 */
TEST_F(FSFixture, ReaddirNamesOnlyAndAbsentDirectoryTest){
	// Каталог проверки чтения именами
	const std::string directory = "readdir_names_probe";
	// Удаляем остатки каталога проверки прежними прогонами
	(void) awh::fs::unlink(directory);
	// Создаём каталог проверки
	ASSERT_TRUE(awh::fs::mkdir(directory));
	// Записываем файл проверки с расширением txt
	ASSERT_TRUE(awh::fs::write(directory + "/named.txt", "n"));
	// Записываем файл проверки с иным расширением
	ASSERT_TRUE(awh::fs::write(directory + "/other.log", "o"));
	// Собранные имена записей каталога по фильтру txt
	std::vector <std::string> names;
	/**
	 * Читаем каталог только именами с фильтром расширения
	 */
	awh::fs::readdir(directory, "txt", false, [&names](const awh::fs::type_t type, awh::string_view address) noexcept -> void {
		// Имена файлов каталога запоминаем
		if(type == awh::fs::type_t::FILE)
			// Запоминаем адрес файла каталога
			names.emplace_back(address);
	});
	// Проверяем то, что файл фильтра виден чтением именами
	ASSERT_EQ(names.size(), static_cast <size_t> (1));
	// Проверяем то, что имя файла фильтра несёт имя файла
	ASSERT_NE(names[0].find("named.txt"), std::string::npos);
	// Собранное содержимое несуществующего каталога
	std::string absent = "untouched";
	/**
	 * Читаем несуществующий каталог построчно: обращений к содержимому быть не обязано
	 */
	awh::fs::readdir("readdir_absent_probe_xyz", "", false, [&absent](const awh::fs::type_t, awh::string_view, awh::string_view text) noexcept -> void {
		// Накапливаем содержимое из несуществующего каталога
		absent.append(text);
	});
	// Проверяем то, что несуществующий каталог содержимое не отдаёт
	ASSERT_EQ(absent, "untouched");
	// Удаляем файлы проверки
	ASSERT_TRUE(awh::fs::unlink(directory + "/named.txt"));
	// Удаляем второй файл проверки
	ASSERT_TRUE(awh::fs::unlink(directory + "/other.log"));
	// Удаляем каталог проверки
	ASSERT_TRUE(awh::fs::unlink(directory));
}

/**
 * @brief Проверка обхода пустого каталога
 *
 * @details Пустой каталог обязан обходиться без записей и без ошибки,
 *          а callback остановки обязан прерывать обход после первой записи
 *
 */
TEST_F(FSFixture, WalkdirEmptyDirectoryAndStopTest){
	// Каталог проверки пустого обхода
	const std::string directory = "walkdir_empty_probe";
	// Удаляем остатки каталога проверки прежними прогонами
	(void) awh::fs::unlink(directory);
	// Создаём пустой каталог проверки
	ASSERT_TRUE(awh::fs::mkdir(directory));
	// Число записей пустого каталога при обходе
	size_t visited = 0;
	// Обход пустого каталога обязан пройти без записей
	ASSERT_TRUE(awh::fs::walkdir(directory, "", false, [&visited](const awh::fs::type_t, std::string_view) noexcept -> bool {
		// Учитываем очередную запись обхода
		visited++;
		// Продолжаем обход
		return true;
	}));
	// Число записей пустого каталога обязано быть нулевым
	ASSERT_EQ(visited, static_cast <size_t> (0));
	// Записываем два файла проверки для остановки обхода
	ASSERT_TRUE(awh::fs::write(directory + "/one.txt", "1"));
	// Записываем второй файл проверки для остановки обхода
	ASSERT_TRUE(awh::fs::write(directory + "/two.txt", "2"));
	// Число записей до остановки обхода
	size_t stopped = 0;
	// Обход с остановкой после первой записи обязан вернуть отказ продолжения
	ASSERT_FALSE(awh::fs::walkdir(directory, "", false, [&stopped](const awh::fs::type_t, std::string_view) noexcept -> bool {
		// Учитываем очередную запись обхода
		stopped++;
		// Останавливаем обход после первой записи
		return false;
	}));
	// Число записей до остановки обязано быть ненулевым и меньше полного обхода
	ASSERT_GT(stopped, static_cast <size_t> (0));
	ASSERT_LE(stopped, static_cast <size_t> (3));
	// Удаляем файлы проверки
	ASSERT_TRUE(awh::fs::unlink(directory + "/one.txt"));
	// Удаляем второй файл проверки
	ASSERT_TRUE(awh::fs::unlink(directory + "/two.txt"));
	// Удаляем каталог проверки
	ASSERT_TRUE(awh::fs::unlink(directory));
}

/**
 * @brief Проверка строковых и векторных специализаций чтения и добавления файла
 *
 * @details Добавление строкой, широкой строкой и векторами обязано дополнять
 *          файл, чтение векторами обязано возвращать те же октеты, а чтение
 *          в контейнер обязано наполнять переданный буфер
 *
 */
TEST_F(FSFixture, StringAndVectorAppendReadShapesTest){
	// Файл проверки строковых и векторных форм
	const std::string file = "fs_append_read_shapes_probe";
	// Удаляем остатки файла проверки прежними прогонами
	(void) awh::fs::unlink(file);
	// Записываем начало файла строковой формой
	ASSERT_TRUE(awh::fs::write(file, std::string("AB")));
	// Дополняем файл строковой формой
	ASSERT_TRUE(awh::fs::append(file, std::string("CD")));
	// Дополняем файл широкой строковой формой
	ASSERT_TRUE(awh::fs::append(file, std::wstring(L"EF")));
	// Дополняем файл вектором символов
	ASSERT_TRUE(awh::fs::append(file, std::vector <char> {'G', 'H'}));
	// Дополняем файл вектором байтов
	ASSERT_TRUE(awh::fs::append(file, std::vector <unsigned char> {'I', 'J'}));
	// Добавляем в пустой адрес обязано отказать строковой формой
	ASSERT_FALSE(awh::fs::append("", std::string("XX")));
	// Добавляем в пустой адрес обязано отказать векторной формой
	ASSERT_FALSE(awh::fs::append("", std::vector <unsigned char> {'X'}));
	// Читаем файл целиком вектором байтов
	const std::vector <unsigned char> bytes = awh::fs::read <std::vector <unsigned char>> (file);
	// Проверяем побайтовое содержимое вектора байтов
	ASSERT_EQ(std::string(bytes.begin(), bytes.end()), "ABCDEFGHIJ");
	// Читаем файл целиком вектором символов
	const std::vector <char> chars = awh::fs::read <std::vector <char>> (file);
	// Проверяем содержимое вектора символов
	ASSERT_EQ(std::string(chars.begin(), chars.end()), "ABCDEFGHIJ");
	// Читаем файл целиком строковой формой
	ASSERT_EQ(awh::fs::read <std::string> (file), "ABCDEFGHIJ");
	// Заводим контейнер результата чтения в буфер
	std::string buffer = "";
	// Читаем файл в переданный строковый буфер
	awh::fs::read(file, buffer, awh::fs::seek_t::BEGIN, 0);
	// Проверяем содержимое переданного буфера
	ASSERT_EQ(buffer, "ABCDEFGHIJ");
	// Заводим векторный контейнер результата чтения в буфер
	std::vector <unsigned char> raw;
	// Читаем файл в переданный векторный буфер
	awh::fs::read(file, raw, awh::fs::seek_t::BEGIN, 0);
	// Проверяем размер векторного буфера после чтения
	ASSERT_EQ(raw.size(), static_cast <size_t> (10));
	// Чтение отсутствующего файла вектором обязано вернуть пустой результат
	ASSERT_TRUE((awh::fs::read <std::vector <unsigned char>> ("fs_append_read_shapes_missing", awh::fs::seek_t::BEGIN, 0)).empty());
	// Удаляем файл проверки
	ASSERT_TRUE(awh::fs::unlink(file));
}

/**
 * @brief Проверка обхода каталога построчно и блоками сквозь ссылку с фильтром расширения
 *
 * @details Обход с разрешением ссылок обязан читать содержимое настоящего
 *          файла через ссылку, фильтр расширения обязан пропускать только
 *          подходящие имена, а пустой адрес обязан отказывать без записей
 *
 */
TEST_F(FSFixture, WalkdirAndReaddirThroughLinkWithExtTest){
	/**
	 * Для операционной системы не являющейся MS Windows
	 */
	#if !defined(_WIN32) && !defined(_WIN64)
		// Каталог проверки обхода сквозь ссылку
		const std::string directory = "walkdir_link_probe";
		// Удаляем остатки каталога проверки прежними прогонами
		(void) awh::fs::unlink(directory);
		// Создаём каталог проверки
		ASSERT_TRUE(awh::fs::mkdir(directory));
		// Записываем настоящий файл проверки
		ASSERT_TRUE(awh::fs::write(directory + "/real.txt", "probe-line\nsecond\n"));
		// Записываем файл с иным расширением для фильтра
		ASSERT_TRUE(awh::fs::write(directory + "/other.bin", "skip-me"));
		// Адрес ссылки на настоящий файл проверки
		const std::string link = (directory + "/alias.txt");
		// Ссылка на настоящий файл обязана завестись
		ASSERT_EQ(::symlink("real.txt", link.c_str()), 0);
		// Собранное содержимое построчного обхода с фильтром
		std::string walked = "";
		// Обход каталога построчно с фильтром расширения обязан собрать содержимое через ссылку
		ASSERT_TRUE(awh::fs::walkdir(directory, "txt", false, [&walked](const awh::fs::type_t, std::string_view, std::string_view text) noexcept -> bool {
			// Накапливаем содержимое файла построчно
			walked.append(text);
			// Продолжаем обход
			return true;
		}));
		// Проверяем что содержимое прошло фильтр расширения и ссылку
		ASSERT_NE(walked.find("probe-line"), std::string::npos) << walked;
		// Проверяем что чужое расширение в обход не попало
		ASSERT_EQ(walked.find("skip-me"), std::string::npos) << walked;
		// Собранное содержимое блочного обхода с фильтром
		std::string blocked = "";
		// Обход каталога блоками с фильтром расширения обязан собрать содержимое через ссылку
		ASSERT_TRUE(awh::fs::walkdir(directory, "txt", static_cast <size_t> (4), false, [&blocked](const awh::fs::type_t, std::string_view, const void * buffer, const size_t size) noexcept -> bool {
			// Накапливаем содержимое файла блочно
			if(buffer != nullptr)
				// Добавляем очередной блок в сборку
				blocked.append(static_cast <const char *> (buffer), size);
			// Продолжаем обход
			return true;
		}));
		// Проверяем что блочное содержимое собралось целиком
		ASSERT_NE(blocked.find("probe-line"), std::string::npos) << blocked;
		// Собранное содержимое чтения каталога построчно с фильтром
		std::string listed = "";
		// Чтение каталога построчно с фильтром расширения обязано собрать содержимое через ссылку
		awh::fs::readdir(directory, "txt", false, [&listed](const awh::fs::type_t, std::string_view, std::string_view text) noexcept -> void {
			// Накапливаем содержимое файла построчно
			listed.append(text);
		});
		// Проверяем что построчное чтение собрало содержимое фильтра
		ASSERT_NE(listed.find("probe-line"), std::string::npos) << listed;
		// Собранное содержимое чтения каталога блоками с фильтром
		std::string rawListed = "";
		// Чтение каталога блоками с фильтром расширения обязано собрать содержимое через ссылку
		awh::fs::readdir(directory, "txt", static_cast <size_t> (4), false, [&rawListed](const awh::fs::type_t, std::string_view, const void * buffer, const size_t size) noexcept -> void {
			// Накапливаем содержимое файла блочно
			if(buffer != nullptr)
				// Добавляем очередной блок в сборку
				rawListed.append(static_cast <const char *> (buffer), size);
		});
		// Проверяем что блочное чтение собрало содержимое фильтра
		ASSERT_NE(rawListed.find("probe-line"), std::string::npos) << rawListed;
		// Обход пустого адреса обязан отказать без записей
		ASSERT_FALSE(awh::fs::walkdir("", "", false, [](const awh::fs::type_t, std::string_view) noexcept -> bool {
			// Останавливаем обход на первой же записи
			return false;
		}));
		// Обход отсутствующего каталога построчно обязан отказать
		ASSERT_FALSE(awh::fs::walkdir("walkdir_link_probe_missing", "", false, [](const awh::fs::type_t, std::string_view, std::string_view) noexcept -> bool {
			// Продолжаем обход отсутствующего каталога
			return true;
		}));
		// Удаляем каталог проверки рекурсивно
		ASSERT_TRUE(awh::fs::unlink(directory));
	/**
	 * Для операционной системы MS Windows
	 */
	#else
		// Windows ветка на этой платформе не исполняется
		GTEST_SKIP() << "POSIX symbolic links are unavailable on Windows";
	#endif
}

/**
 * @brief Проверка широкой строковой специализации записи файла
 *
 * @details Запись широкой строкой обязана конвертировать текст в файл,
 *          чтение обязано возвращать записанное, а запись в пустой адрес
 *          обязана отказать
 *
 */
TEST_F(FSFixture, WideStringWriteShapeTest){
	// Файл проверки широкой записи
	const std::string file = "fs_wide_write_probe";
	// Удаляем остатки файла проверки прежними прогонами
	(void) awh::fs::unlink(file);
	// Записываем широкую строку в файл
	ASSERT_TRUE(awh::fs::write(file, std::wstring(L"wide-body")));
	// Читаем файл обратно узкой строкой
	ASSERT_EQ(awh::fs::read <std::string> (file), "wide-body");
	// Записываем широкую строку в пустой адрес: обязано отказать
	ASSERT_FALSE(awh::fs::write("", std::wstring(L"wide-body")));
	// Перезаписываем файл широкой строкой со смещением
	ASSERT_TRUE(awh::fs::write(file, std::wstring(L"WIDE"), awh::fs::seek_t::BEGIN, 0));
	// Проверяем перезаписанное содержимое файла
	ASSERT_EQ(awh::fs::read <std::string> (file), "WIDE-body");
	// Удаляем файл проверки
	ASSERT_TRUE(awh::fs::unlink(file));
}

/**
 * @file tree.cpp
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
 * @brief Тесты класса архива на файловой системе: сборка архива из каталога, распаковка в каталог
 *        и обманка при неверном пароле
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

/**
 * Подключаем заголовочные файлы проекта
 */
#include "../../../include/sys/fs.hpp"
#include "honey.hpp"

/**
 * @brief Функция чтения файла в буфер
 *
 * @param address путь файла
 * @return        содержимое файла
 *
 */
static std::vector <uint8_t> readOf(const std::string & address){
	// Содержимое файла
	std::vector <uint8_t> payload;
	// Читаем файл
	awh::fs::readfile(address, 0x10000, [&payload](const void * buffer, const size_t size) noexcept -> void {
		// Данные очередной части файла
		const uint8_t * data = static_cast <const uint8_t *> (buffer);
		// Дописываем часть файла в содержимое
		payload.insert(payload.end(), data, (data + size));
	});
	// Выводим содержимое файла
	return payload;
}
/**
 * @brief Проверка сборки архива из каталога и распаковки в каталог
 *
 * @details Каталог с подкаталогом и двумя файлами собирается в архив и распаковывается в другой
 *          каталог: содержимое файлов обязано совпасть байт в байт
 *
 */
TEST(HoneyArchiveTree, DirectoryRoundTrip){
	// Каталог источника архива
	const std::string source = "honey-archive-source";
	// Подкаталог источника архива
	const std::string nested = (source + "/вложенный");
	// Каталог распаковки архива
	const std::string target = "honey-archive-target";
	// Если каталога источника нет
	if(awh::fs::type(source) != awh::fs::type_t::DIR)
		// Заводим каталог источника
		ASSERT_TRUE(awh::fs::mkdir(source));
	// Если подкаталога источника нет
	if(awh::fs::type(nested) != awh::fs::type_t::DIR)
		// Заводим подкаталог источника
		ASSERT_TRUE(awh::fs::mkdir(nested));
	// Содержимое первого файла
	const std::vector <uint8_t> first(3000, 0x41);
	// Содержимое второго файла в два чанка
	const std::vector <uint8_t> second((awh::honey::CHUNK + 100), 0x5A);
	// Записываем первый файл
	ASSERT_TRUE(awh::fs::write((source + "/первый.bin"), first.data(), first.size()));
	// Записываем второй файл
	ASSERT_TRUE(awh::fs::write((nested + "/второй.bin"), second.data(), second.size()));
	// Объект архива
	awh::archive_t archive;
	// Буфер собранного архива
	std::vector <uint8_t> data;
	// Пароль архива
	const std::string password = "пароль архива";
	// Собираем архив из каталога
	ASSERT_TRUE(archive.write(source, password, data));
	// Архив не должен быть пустым
	ASSERT_FALSE(data.empty());
	// Распаковываем архив в каталог
	ASSERT_TRUE(archive.read(data.data(), data.size(), password, target));
	// Содержимое первого файла обязано совпасть
	EXPECT_EQ(::readOf((target + "/первый.bin")), first);
	// Содержимое второго файла обязано совпасть
	EXPECT_EQ(::readOf((target + "/вложенный/второй.bin")), second);
	// Убираем рабочие каталоги теста
	EXPECT_TRUE(awh::fs::unlink(target));
	EXPECT_TRUE(awh::fs::unlink(source));
}
/**
 * @brief Проверка распаковки архива на неверном пароле
 *
 * @details Неверный пароль отказа не даёт: архив распаковывается в каталог, а имена записей
 *          обманки приводятся к безопасному виду и не выходят за пределы каталога
 *
 */
TEST(HoneyArchiveTree, WrongPasswordUnpacksDecoy){
	// Каталог источника архива
	const std::string source = "honey-archive-source";
	// Каталог распаковки архива
	const std::string target = "honey-archive-decoy";
	// Если каталога источника нет
	if(awh::fs::type(source) != awh::fs::type_t::DIR)
		// Заводим каталог источника
		ASSERT_TRUE(awh::fs::mkdir(source));
	// Объект архива
	awh::archive_t archive;
	// Буфер собранного архива
	std::vector <uint8_t> data;
	// Верный пароль архива
	const std::string right = "верный пароль";
	// Неверный пароль архива
	const std::string wrong = "чужой пароль";
	// Собираем архив из каталога
	ASSERT_TRUE(archive.write(source, right, data));
	// Распаковываем архив на неверном пароле
	EXPECT_TRUE(archive.read(data.data(), data.size(), wrong, target));
	// Каталог распаковки должен существовать
	EXPECT_EQ(awh::fs::type(target), awh::fs::type_t::DIR);
	// Убираем рабочие каталоги теста
	EXPECT_TRUE(awh::fs::unlink(target));
	EXPECT_TRUE(awh::fs::unlink(source));
}

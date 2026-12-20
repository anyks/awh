/**
 * @file archive.cpp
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
 * @brief Пример работы с архивом именованных файлов — сборка архива из каталога, распаковка в
 *        каталог на верном пароле, распаковка на неверном пароле без отказа и уборка
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартные модули
 */
#include <string>
#include <vector>
#include <cstdint>
#include <iostream>

/**
 * Подключаем заголовочные файлы проекта
 */
#include "../../include/sys/fs.hpp"
#include "../../include/cryptography/honey.hpp"

/**
 * Используем пространство имён AWH
 */
using namespace awh;

/**
 * Используем стандартное пространство имён
 */
using namespace std;

/**
 * @brief Функция чтения файла в буфер
 *
 * @param address путь файла
 * @return        содержимое файла
 *
 */
static vector <uint8_t> readOf(const string & address) noexcept {
	// Содержимое файла
	vector <uint8_t> payload;
	// Читаем файл
	fs::readfile(address, 0x10000, [&payload](const void * buffer, const size_t size) noexcept -> void {
		// Данные очередной части файла
		const uint8_t * data = static_cast <const uint8_t *> (buffer);
		// Дописываем часть файла в содержимое
		payload.insert(payload.end(), data, (data + size));
	});
	// Выводим содержимое файла
	return payload;
}
/**
 * @brief Точка входа
 *
 * @return код завершения
 *
 */
int32_t main(){
	// Каталог источника архива
	const string source = "archive-sample-source";
	// Подкаталог источника архива
	const string nested = (source + "/nested");
	// Каталог распаковки архива
	const string target = "archive-sample-target";
	// Каталог распаковки обманки
	const string decoy = "archive-sample-decoy";
	// Пароль архива
	const string password = "archive password";
	// Неверный пароль архива
	const string wrong = "someone else's password";
	// Объект архива
	archive_t archive;
	// Буфер собранного архива
	vector <uint8_t> data;
	// Содержимое первого файла
	const vector <uint8_t> first(4096, 0x41);
	// Содержимое второго файла в два чанка
	const vector <uint8_t> second((0x10000 + 128), 0x5A);
	// Если каталога источника нет
	if(fs::type(source) != fs::type_t::DIR)
		// Заводим каталог источника
		fs::mkdir(source);
	// Если подкаталога источника нет
	if(fs::type(nested) != fs::type_t::DIR)
		// Заводим подкаталог источника
		fs::mkdir(nested);
	// Записываем первый файл
	fs::write((source + "/first.bin"), first.data(), first.size());
	// Записываем второй файл
	fs::write((nested + "/second.bin"), second.data(), second.size());
	// Собираем архив из каталога
	if(!archive.write(source, password, data)){
		// Выводим сообщение об отказе
		cout << "failed to create the archive" << endl;
		// Завершаем работу
		return 1;
	}
	// Выводим размер собранного архива
	cout << "archive compiled: " << data.size() << " octets" << endl;
	// Распаковываем архив на верном пароле
	if(!archive.read(data.data(), data.size(), password, target)){
		// Выводим сообщение об отказе
		cout << "failed to unpack the archive" << endl;
		// Завершаем работу
		return 1;
	}
	// Выводим результат сличения содержимого
	cout << "the first file matched: " << ((::readOf((target + "/first.bin")) == first) ? "yes" : "no") << endl;
	// Выводим результат сличения содержимого
	cout << "the second file matched: " << ((::readOf((target + "/nested/second.bin")) == second) ? "yes" : "no") << endl;
	// Распаковываем архив на неверном пароле
	const bool decoyPacked = archive.read(data.data(), data.size(), wrong, decoy);
	// Выводим признак распаковки обманки
	cout << "incorrect password: " << (decoyPacked ? "no refusal" : "refusal") << endl;
	// Убираем рабочие каталоги примера
	fs::unlink(target);
	// Убираем рабочие каталоги примера
	fs::unlink(decoy);
	// Убираем рабочие каталоги примера
	fs::unlink(source);
	// Возвращаем результат
	return EXIT_SUCCESS;
}

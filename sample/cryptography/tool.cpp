/**
 * @file tool.cpp
 * @date 2026-12-08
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
 * @brief Инструмент командной строки поверх honey-контейнера и архива именованных файлов: сборка и
 *        распаковка архива, запись и чтение контейнера с открытым каркасом
 *
 * @details Доводы запуска разбирает модуль `awh::args`: команда и пути идут позиционными доводами,
 *          пароль, каркас, корпус и файл обманки — именованными параметрами. Пароль подаётся
 *          параметром, поэтому он виден в списке процессов: в настоящем инструменте пароль читают из
 *          файла или из окружения. Неверный пароль отказа не даёт: контейнер и архив отдают обманку.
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
#include "../../include/sys/fmk.hpp"
#include "../../include/args/args.hpp"
#include "../../include/cryptography/honey.hpp"

/**
 * Подавляем системный макрос OPTIONAL заголовков MS Windows, занявший имя члена
 * перечисления Schema::value_t: обращение к нему в этом файле называет это имя
 */
#include "../../include/sys/macro/suppress.hpp"

/**
 * Используем пространство имён AWH
 */
using namespace awh;

/**
 * Используем стандартное пространство имён
 */
using namespace std;

/**
 * Используем пространство имён параметров запуска
 */
using namespace awh::args;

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
 * @brief Функция записи буфера в файл
 *
 * @details Файл пишется через временный файл рядом с целью и замену адреса, поэтому пустой груз
 *          тоже записывается, а прерванная запись не оставляет половину файла
 *
 * @param address путь файла
 * @param data    буфер записи
 * @return        признак того, что файл записан
 *
 */
static bool writeOf(const string & address, const vector <uint8_t> & data) noexcept {
	// Путь временного файла
	string temporary = "";
	// Дескриптор временного файла
	const fs::handle_file_t handle = fs::temporary(address, temporary);
	// Признак записанного временного файла
	const bool written = ((data.empty() || fs::write(temporary, data.data(), data.size(), fs::seek_t::BEGIN, 0, handle)) && fs::flush(temporary, true, handle));
	// Выводим результат записи
	return (written && fs::replaceAddress(temporary, address));
}
/**
 * @brief Функция получения разновидности каркаса по имени
 *
 * @param name  имя каркаса
 * @param frame разновидность каркаса
 * @return      признак того, что имя каркаса известно
 *
 */
static bool frameOf(const string & name, honey::frame_t & frame) noexcept {
	// Разновидность каркаса
	frame = honey::frame_t::NONE;
	// Если каркас не задан
	if(name.empty() || (name == "none"))
		// Имя каркаса известно
		return true;
	// Если это каркас JPEG
	if(name == "jpeg")
		// Задаём каркас JPEG
		frame = honey::frame_t::JPEG;
	// Иначе если это каркас MP3
	else if(name == "mp3")
		// Задаём каркас MP3
		frame = honey::frame_t::MP3;
	// Иначе если это каркас PE
	else if(name == "pe")
		// Задаём каркас PE
		frame = honey::frame_t::PE;
	// Иначе если это каркас ELF
	else if(name == "elf")
		// Задаём каркас ELF
		frame = honey::frame_t::ELF;
	// Иначе имя каркаса неизвестно
	else
		// Имя каркаса неизвестно
		return false;
	// Имя каркаса известно
	return true;
}
/**
 * @brief Функция вывода справки по командам
 *
 * @param args объект сбора параметров запуска
 *
 */
static void usageOf(const args_t & args) noexcept {
	// Справка по командам инструмента
	const string commands = "commands:\n"
		"  pack   <source> <archive>      assemble an archive from a directory or a file\n"
		"  unpack <archive> <target>      unpack an archive into a directory\n"
		"  seal   <source> <container>    write a container, optionally framed\n"
		"  open   <container> <target>    read a container into a file\n"
		"frames: none, jpeg, mp3, pe, elf\n";
	// Выводим справку по командам
	cout << commands;
	// Выводим подсказку по параметрам запуска
	cout << args.usage() << endl;
}
/**
 * @brief Точка входа
 *
 * @param argc длина массива параметров
 * @param argv массив параметров
 * @return     код завершения
 *
 */
int32_t main(int32_t argc, char * argv[]){
	/**
	 * Заводим модуль ядра первым делом
	 *
	 * @note Заведение захватывает выдачу памяти процесса и обязательно идти
	 *       ДО всякой выдачи и ДО порождения потоков
	 *
	 */
	fmk::initialize();
	// Объект сбора параметров запуска приложения
	args_t args;
	// Задаём название и назначение приложения для справки
	args.schema().application("cryptography-tool", "command-line tool for honey-containers and archives");
	// Заводим описание параметра справки
	static_cast <void> (args.schema().add("help", 'h', Schema::value_t::NONE, "display help"));
	// Заводим описание параметра корпуса обманки
	static_cast <void> (args.schema().add("corpus", 'c', Schema::value_t::OPTIONAL, "path of the dummy housing"));
	// Заводим описание параметра пароля
	static_cast <void> (args.schema().add("password", 'p', Schema::value_t::REQUIRED, "key derivation password"));
	// Заводим описание параметра каркаса
	static_cast <void> (args.schema().add("frame", 'f', Schema::value_t::OPTIONAL, "container frame: none, jpeg, mp3, pe, elf"));
	// Заводим описание параметра файла обманки
	static_cast <void> (args.schema().add("decoy", 'd', Schema::value_t::OPTIONAL, "path to the placeholder file for the framework"));
	// Разбираем доводы запуска приложения
	if(!args.parse(argc, const_cast <const char **> (argv))){
		/**
		 * Перебираем отказы разбора доводов запуска
		 */
		for(auto & error : args.errors())
			// Выводим сообщение об отказе разбора
			cout << message(error.first) << endl;
		// Выводим справку по запуску
		::usageOf(args);
		// Завершаем работу
		return EXIT_FAILURE;
	}
	// Позиционные доводы запуска
	const vector <string> & operands = args.operands();
	// Если запрошена справка либо команда не задана
	if(args.has("help") || operands.empty()){
		// Выводим справку по запуску
		::usageOf(args);
		// Завершаем работу
		return (args.has("help") ? EXIT_SUCCESS : EXIT_FAILURE);
	}
	// Если пароль не задан
	if(!args.has("password")){
		// Выводим сообщение об отказе
		cout << "password is required" << endl;
		// Выводим справку по запуску
		::usageOf(args);
		// Завершаем работу
		return EXIT_FAILURE;
	}
	// Команда инструмента
	const string command = operands[0];
	// Пароль вывода ключа
	const string password = args.get <string> ("password");
	// Путь файла обманки
	const string decoy = (args.has("decoy") ? args.get <string> ("decoy") : "");
	// Путь корпуса обманки
	const string corpus = (args.has("corpus") ? args.get <string> ("corpus") : "");
	// Если позиционных доводов не хватает
	if(operands.size() < 3){
		// Выводим сообщение об отказе
		cout << "not enough operands for the command: " << command << endl;
		// Выводим справку по запуску
		::usageOf(args);
		// Завершаем работу
		return EXIT_FAILURE;
	}
	// Путь источника
	const string source = operands[1];
	// Путь результата
	const string target = operands[2];
	// Если это сборка архива
	if(command == "pack"){
		// Объект архива
		archive_t archive;
		// Буфер собранного архива
		vector <uint8_t> data;
		// Собираем архив из источника
		if(!archive.write(source, password, data, corpus)){
			// Выводим сообщение об отказе
			cout << "failed to create the archive" << endl;
			// Завершаем работу
			return EXIT_FAILURE;
		}
		// Записываем архив в файл
		if(!::writeOf(target, data)){
			// Выводим сообщение об отказе
			cout << "failed to write the archive file" << endl;
			// Завершаем работу
			return EXIT_FAILURE;
		}
		// Выводим размер собранного архива
		cout << "archive compiled: " << data.size() << " octets" << endl;
		// Завершаем работу
		return EXIT_SUCCESS;
	// Иначе если это распаковка архива
	} else if(command == "unpack") {
		// Буфер архива
		const vector <uint8_t> data = ::readOf(source);
		// Объект архива
		archive_t archive;
		// Распаковываем архив в каталог
		if(!archive.read(data.data(), data.size(), password, target)){
			// Выводим сообщение об отказе
			cout << "failed to unpack the archive" << endl;
			// Завершаем работу
			return EXIT_FAILURE;
		}
		// Выводим результат распаковки
		cout << "archive unpacked into: " << target << endl;
		// Завершаем работу
		return EXIT_SUCCESS;
	// Иначе если это запись контейнера
	} else if(command == "seal") {
		// Имя каркаса
		const string name = (args.has("frame") ? args.get <string> ("frame") : "none");
		// Разновидность каркаса
		honey::frame_t frame = honey::frame_t::NONE;
		// Если имя каркаса неизвестно
		if(!::frameOf(name, frame)){
			// Выводим сообщение об отказе
			cout << "unknown frame: " << name << endl;
			// Завершаем работу
			return EXIT_FAILURE;
		}
		// Объект honey-контейнера
		honey_t honey;
		// Собираем корпус обманки
		if(!honey.corpus(corpus)){
			// Выводим сообщение об отказе
			cout << "failed to assemble the decoy corpus" << endl;
			// Завершаем работу
			return EXIT_FAILURE;
		}
		// Обучаем модель на корпусе обманки
		if(!honey.train()){
			// Выводим сообщение об отказе
			cout << "failed to train the model" << endl;
			// Завершаем работу
			return EXIT_FAILURE;
		}
		// Буфер контейнера
		vector <uint8_t> container;
		// Буфер груза
		const vector <uint8_t> payload = ::readOf(source);
		// Записываем контейнер
		if(!honey.write(payload.data(), payload.size(), password, container, honey::CONTAINER_LIMIT, 0, honey::params_t(), string_view(), frame, decoy)){
			// Выводим сообщение об отказе
			cout << "failed to write the container" << endl;
			// Завершаем работу
			return EXIT_FAILURE;
		}
		// Записываем контейнер в файл
		if(!::writeOf(target, container)){
			// Выводим сообщение об отказе
			cout << "failed to write the container file" << endl;
			// Завершаем работу
			return EXIT_FAILURE;
		}
		// Выводим размер записанного контейнера
		cout << "container written: " << container.size() << " octets, frame: " << name << endl;
		// Завершаем работу
		return EXIT_SUCCESS;
	// Иначе если это чтение контейнера
	} else if(command == "open") {
		// Буфер контейнера
		const vector <uint8_t> container = ::readOf(source);
		// Объект honey-контейнера
		honey_t honey;
		// Буфер груза
		vector <uint8_t> payload;
		// Читаем контейнер
		if(!honey.read(container.data(), container.size(), password, payload)){
			// Выводим сообщение об отказе
			cout << "failed to read the container" << endl;
			// Завершаем работу
			return EXIT_FAILURE;
		}
		// Записываем груз в файл
		if(!::writeOf(target, payload)){
			// Выводим сообщение об отказе
			cout << "failed to write the payload file" << endl;
			// Завершаем работу
			return EXIT_FAILURE;
		}
		// Выводим размер прочитанного груза
		cout << "payload read: " << payload.size() << " octets" << endl;
		// Завершаем работу
		return EXIT_SUCCESS;
	}
	// Выводим сообщение о неизвестной команде
	cout << "unknown command: " << command << endl;
	// Выводим справку по запуску
	::usageOf(args);
	// Завершаем работу
	return EXIT_FAILURE;
}

/**
 * Возвращаем системный макрос OPTIONAL потребителю библиотеки
 */
#include "../../include/sys/macro/restore.hpp"

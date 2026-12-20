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
 * @brief Реализация класса архива именованных файлов — обход файловой системы, сборка архива и
 *        распаковка архива в каталог с метаданными записей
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
#include <cstddef>
#include <exception>
#include <algorithm>

/**
 * Подключаем заголовочные файлы проекта
 */
#include "../../include/sys/fs.hpp"
#include "../../include/sys/log.hpp"

/**
 * Подключаем внутренний заголовочный файл модуля
 */
#include "honey/internal/honey.hpp"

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
	 * @brief Функция получения глубины имени записи
	 *
	 * @param name имя записи
	 * @return     глубина имени записи
	 *
	 */
	static __AWH_INLINE__ size_t depthOf(const string & name) noexcept {
		// Глубина имени записи
		size_t result = 0;
		/**
		 * Перебираем знаки имени записи
		 */
		for(const char sign : name){
			// Если знак является разделителем
			if(sign == '/')
				// Увеличиваем глубину имени записи
				result++;
		}
		// Выводим глубину имени записи
		return result;
	}
	/**
	 * @brief Функция получения имени записи относительно корня архива
	 *
	 * @param root    путь корня архива
	 * @param address путь записи
	 * @return        имя записи относительно корня архива
	 *
	 */
	static __AWH_INLINE__ string relative(const string & root, const string & address) noexcept {
		// Если путь записи начинается с корня архива
		if((address.size() > root.size()) && (address.compare(0, root.size(), root) == 0)){
			// Смещение начала имени записи
			size_t offset = root.size();
			/**
			 * Пропускаем разделители корня архива
			 */
			while((offset < address.size()) && (address[offset] == '/'))
				// Увеличиваем смещение начала имени записи
				offset++;
			// Выводим имя записи относительно корня
			return address.substr(offset);
		}
		// Выводим имя записи как есть
		return address;
	}

	/**
	 * @brief Метод чтения архива в файловую систему
	 *
	 * @param archive  буфер архива
	 * @param size     размер архива в октетах
	 * @param password пароль вывода ключа
	 * @param path     путь каталога, в который распаковывается архив
	 * @param verify   ключ проверки подписи Ed25519 в 32 октетах либо пустой вид
	 * @return         признак того, что архив прочитан
	 *
	 */
	bool Archive::read(const void * archive, const size_t size, const string_view password, const string_view path, const string_view verify) noexcept {
		// Результат чтения архива
		bool result = false;
		/**
		 * Выполняем перехват ошибок
		 */
		try {
			// Путь каталога распаковки
			const string root(path);
			// Записи индекса архива
			vector <honey::entry_t> entries;
			// Содержимое файлов архива
			vector <vector <uint8_t>> contents;
			// Вид ключа проверки подписи
			const nts::view_t key(reinterpret_cast <const uint8_t *> (verify.data()), verify.size());
			// Вид пароля вывода ключа
			const nts::view_t pass(reinterpret_cast <const uint8_t *> (password.data()), password.size());
			// Разбираем архив
			if(!honey::unpack(archive, size, pass, entries, contents, key))
				// Прочитать архив нельзя
				return false;
			// Если каталога распаковки нет
			if(fs::type(path) != fs::type_t::DIR)
				// Заводим каталог распаковки
				if(!fs::mkdir(path))
					// Прочитать архив нельзя
					return false;
			/**
			 * Заводим каталоги записей архива
			 */
			for(const honey::entry_t & entry : entries){
				// Если запись каталог
				if(entry.directory){
					// Путь каталога записи
					const string address = (root + "/" + entry.name);
					// Если каталога записи нет
					if(fs::type(address) != fs::type_t::DIR)
						// Заводим каталог записи
						if(!fs::mkdir(address))
							// Прочитать архив нельзя
							return false;
				}
			}
			/**
			 * Записываем содержимое файлов архива
			 */
			for(size_t i = 0; i < entries.size(); i++){
				// Если запись каталог
				if(entries[i].directory)
					// Содержимое каталога не пишется
					continue;
				// Признак записанного файла
				bool written = false;
				// Имя временного файла рядом с целью
				string temporary = "";
				// Путь файла записи
				const string address = (root + "/" + entries[i].name);
				/**
				 * Записываем содержимое через временный файл рядом с целью
				 */
				{
					// Дескриптор временного файла
					const fs::handle_file_t handle = fs::temporary(address, temporary);
					// Если временный файл заведён
					if(handle != nullptr){
						// Если содержимое записано и сброшено на носитель
						if((contents[i].empty() || fs::write(temporary, contents[i].data(), contents[i].size(), fs::seek_t::BEGIN, 0, handle)) && fs::flush(temporary, true, handle))
							// Файл записи записан
							written = true;
					}
				}
				// Если файл записать не удалось либо замена не прошла
				if(!written || !fs::replaceAddress(temporary, address))
					// Прочитать архив нельзя
					return false;
				// Восстанавливаем права доступа записи
				fs::chmod(address, entries[i].mode);
				// Восстанавливаем время изменения записи
				fs::mtime(address, entries[i].mtime);
				// Владелец записи
				fs::owner_t owner;
				// Имя владельца записи
				owner.user = entries[i].user;
				// Имя группы владельца записи
				owner.group = entries[i].group;
				// Восстанавливаем владельца записи
				fs::owner(address, owner);
				// Если расширенные атрибуты записи есть
				if(!entries[i].xattrs.empty())
					// Восстанавливаем расширенные атрибуты записи
					fs::xattr(address, entries[i].xattrs);
			}
			/**
			 * Восстанавливаем метаданные каталогов архива
			 */
			for(const honey::entry_t & entry : entries){
				// Если запись каталог
				if(entry.directory){
					// Путь каталога записи
					const string address = (root + "/" + entry.name);
					// Восстанавливаем права доступа каталога
					fs::chmod(address, entry.mode);
					// Восстанавливаем время изменения каталога
					fs::mtime(address, entry.mtime);
				}
			}
			// Чтение архива удалось
			result = true;
		/**
		 * Если возникает ошибка
		 */
		} catch(const exception & error) {
			// Снимаем признак прочитанного архива
			result = false;
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в журнал
				log::debug("%s", __PRETTY_FUNCTION__, {archive, size, password, path, verify}, log::flag_t::CRITICAL, error.what());
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в журнал
				log::print("%s", log::flag_t::CRITICAL, error.what());
			#endif
		}
		// Выводим результат
		return result;
	}
	/**
	 * @brief Метод записи архива из файловой системы
	 *
	 * @param path     путь каталога либо файла, из которого собирается архив
	 * @param password пароль вывода ключа
	 * @param archive  буфер, в который пишется архив
	 * @param corpus   путь корпуса обманки либо пустой вид
	 * @param limit    предельный размер архива в октетах
	 * @param policy   поля политики
	 * @param params   параметры вывода ключа из пароля
	 * @param secret   закрытый ключ подписи Ed25519 в 32 октетах либо пустой вид
	 * @return         признак того, что архив записан
	 *
	 */
	bool Archive::write(const string_view path, const string_view password, vector <uint8_t> & archive, const string_view corpus, const size_t limit, const uint32_t policy, const honey::params_t & params, const string_view secret) noexcept {
		// Результат записи архива
		bool result = false;
		// Очищаем буфер архива
		archive.clear();
		/**
		 * Выполняем перехват ошибок
		 */
		try {
			// Список путей записей архива
			vector <string> found;
			// Путь корня архива в абсолютном виде: обход возвращает абсолютные пути
			const string root = fs::fullpath(path);
			// Тип объекта файловой системы по указанному пути
			const fs::type_t kind = fs::type(path);
			// Если по указанному пути лежит каталог
			if(kind == fs::type_t::DIR){
				// Обходим каталог вместе со всеми подкаталогами
				fs::walkdir(path, "", true, [&found](const fs::type_t, string_view address) noexcept -> bool {
					// Добавляем путь записи в список найденных
					found.emplace_back(address);
					// Продолжаем обход дерева
					return true;
				});
			// Если по указанному пути лежит физический файл
			} else if(kind == fs::type_t::FILE)
				// Добавляем путь файла в список найденных
				found.emplace_back(path);
			// Иначе по указанному пути нет ни каталога, ни файла
			else
				// Записать архив нельзя
				return false;
			// Сортируем найденные пути: порядок обхода не воспроизводим
			::sort(found.begin(), found.end());
			// Записи индекса архива
			vector <honey::entry_t> entries;
			// Содержимое файлов архива
			vector <vector <uint8_t>> contents;
			/**
			 * Перебираем найденные пути записей
			 */
			for(const string & address : found){
				// Если число записей архива превышено
				if(entries.size() >= honey::ARCHIVE_FILES)
					// Записать архив нельзя
					return false;
				// Тип объекта файловой системы записи
				const fs::type_t type = fs::type(address);
				// Запись индекса архива
				honey::entry_t entry;
				// Порядковый номер записи
				entry.ordinal = (entries.size() + 1);
				// Признак каталога
				entry.directory = (type == fs::type_t::DIR);
				// Имя записи относительно корня архива
				entry.name = relative(root, address);
				// Если имя записи пусто либо выходит за пределы
				if(entry.name.empty() || (entry.name.size() > honey::ARCHIVE_NAME) || (depthOf(entry.name) > honey::ARCHIVE_DEPTH))
					// Записать архив нельзя
					return false;
				// Права доступа записи
				entry.mode = fs::chmod(address);
				// Время изменения записи
				entry.mtime = fs::mtime(address);
				// Владелец записи
				const fs::owner_t owner = fs::owner(address);
				// Имя владельца записи
				entry.user = owner.user;
				// Имя группы владельца записи
				entry.group = owner.group;
				// Расширенные атрибуты записи
				entry.xattrs = fs::xattr(address);
				// Содержимое очередного файла
				vector <uint8_t> payload;
				// Если запись не каталог
				if(!entry.directory){
					// Читаем содержимое файла
					fs::readfile(address, 0x10000, [&payload](const void * buffer, const size_t size) noexcept -> void {
						// Данные очередной части файла
						const uint8_t * data = static_cast <const uint8_t *> (buffer);
						// Дописываем часть файла в содержимое
						payload.insert(payload.end(), data, (data + size));
					});
				}
				// Размер содержимого записи
				entry.size = payload.size();
				// Число чанков содержимого записи
				entry.chunks = honey::chunks(payload.size());
				// Добавляем запись индекса архива
				entries.push_back(entry);
				// Добавляем содержимое файла архива
				contents.push_back(payload);
			}
			// Привязка модели к корпусу имён
			uint64_t namesBinding = 0;
			// Корпус имён
			vector <uint8_t> namesCorpus;
			// Собираем корпус имён
			if(!honey::names(corpus, namesCorpus, namesBinding))
				// Записать архив нельзя
				return false;
			// Привязка модели к корпусу содержимого
			uint64_t contentBinding = 0;
			// Корпус содержимого
			vector <uint8_t> contentCorpus;
			// Собираем корпус содержимого
			if(!honey::corpus(honey::profile_t::BINARY, corpus, contentCorpus, contentBinding))
				// Записать архив нельзя
				return false;
			// Квантованная статистика модели имён
			honey::model_t names;
			// Обучаем модель имён
			if(!honey::train(honey::profile_t::TEXT, namesCorpus, names))
				// Записать архив нельзя
				return false;
			// Квантованная статистика модели содержимого
			honey::model_t content;
			// Обучаем модель содержимого
			if(!honey::train(honey::profile_t::BINARY, contentCorpus, content))
				// Записать архив нельзя
				return false;
			// Вид закрытого ключа подписи
			const nts::view_t key(reinterpret_cast <const uint8_t *> (secret.data()), secret.size());
			// Вид пароля вывода ключа
			const nts::view_t pass(reinterpret_cast <const uint8_t *> (password.data()), password.size());
			// Собираем архив
			result = honey::pack(names, content, entries, contents, params, pass, archive, limit, policy, key);
			// Если архив собрать не удалось
			if(!result)
				// Очищаем буфер архива
				archive.clear();
		/**
		 * Если возникает ошибка
		 */
		} catch(const exception & error) {
			// Снимаем признак записанного архива
			result = false;
			// Очищаем буфер архива
			archive.clear();
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в журнал
				log::debug("%s", __PRETTY_FUNCTION__, {path, password, corpus, limit, policy, secret}, log::flag_t::CRITICAL, error.what());
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в журнал
				log::print("%s", log::flag_t::CRITICAL, error.what());
			#endif
		}
		// Выводим результат
		return result;
	}
};

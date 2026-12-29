/**
 * @file dir.cpp
 * @date 2025-11-24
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
 * @brief Пример наблюдения за каталогом средствами движка ввода-вывода — демонстрация подписки на события создания,
 *        изменения, переименования и удаления файлов внутри каталога
 *
 * @copyright Copyright © 2025
 *
 */

/**
 * Стандартные модули
 */
#include <chrono>
#include <thread>
#include <iostream>
#include <cinttypes>

/**
 * Подключаем заголовочный файл проекта
 */
#include "../../include/net/engine.hpp"
#include "../../include/sys/log.hpp"
#include "../../include/sys/fmk.hpp"

/**
 * Используем пространство имён AWH
 */
using namespace awh;

/**
 * Используем пространство имён placeholders
 */
using namespace placeholders;

/**
 * @brief Главная функция приложения
 *
 * @return код выхода из приложения
 *
 */
int32_t main(){
	/**
	 * Выполняем заведение модуля ядра первым делом
	 *
	 * @note Заведение захватывает выдачу памяти процесса и обязано идти
	 *       ДО всякой выдачи и ДО порождения потоков
	 */
	fmk::initialize();
	// Добавляем новое событие каталога
	event::id_t eid = engine::io::event(event::node_t::DIR, event::family_t::FSYS);
	// Инициализируем асинхронный движок ввода-вывода
	if(engine::io::initialize()){
		// Устанавливаем функцию обратного вызова на изменение статуса события
		engine::io::on(eid, [](const event::id_t eid, const event::status_t status) noexcept -> void {
			/**
			 * Обрабатываем статус события
			 */
			switch(static_cast <uint8_t> (status)){
				// Если статус принятия
				case static_cast <uint8_t> (event::status_t::ACCEPTED):
					// Записываем в лог сообщение о принятии события
					log::print("Event accepted: ID=%u", log::flag_t::INFO, eid);
				break;
				// Если статус уничтожения
				case static_cast <uint8_t> (event::status_t::DESTROYED):
					// Записываем в лог сообщение об уничтожении события
					log::print("Event is being destroyed: ID=%u", log::flag_t::INFO, eid);
				break;
				// Если статус инициализации
				case static_cast <uint8_t> (event::status_t::INITIAL):
					// Записываем в лог сообщение об инициализации события
					log::print("Event initialized: ID=%u", log::flag_t::INFO, eid);
				break;
				// Если статус запуска события
				case static_cast <uint8_t> (event::status_t::LAUNCHED):
					// Записываем в лог сообщение о запуске события
					log::print("Event started: ID=%u", log::flag_t::INFO, eid);
				break;
				// Если статус паузы события
				case static_cast <uint8_t> (event::status_t::PAUSED):
					// Записываем в лог сообщение о паузе события
					log::print("Event paused: ID=%u", log::flag_t::INFO, eid);
				break;
				// Если статус возобновления события
				case static_cast <uint8_t> (event::status_t::RESUMED):
					// Записываем в лог сообщение о возобновлении события
					log::print("Event resumed: ID=%u", log::flag_t::INFO, eid);
				break;
				// Если статус успешного выполнения события
				case static_cast <uint8_t> (event::status_t::SUCCESS):
					// Записываем в лог сообщение о успешном выполнении события
					log::print("Event completed successfully: ID=%u", log::flag_t::INFO, eid);
				break;
				// Если статус неудачного выполнения события
				case static_cast <uint8_t> (event::status_t::FAILURE):
					// Записываем в лог сообщение о неудачном выполнении события
					log::print("Event failed: ID=%u", log::flag_t::CRITICAL, eid);
				break;
				// Если статус выполнения события в ожидании
				case static_cast <uint8_t> (event::status_t::PENDING):
					// Записываем в лог сообщение о выполнении события в ожидании
					log::print("Event pending: ID=%u", log::flag_t::INFO, eid);
				break;
				// Если статус подключения события
				case static_cast <uint8_t> (event::status_t::CONNECTED):
					// Записываем в лог сообщение о подключении события
					log::print("Event connected: ID=%u", log::flag_t::INFO, eid);
				break;
				// Если статус отмены события
				case static_cast <uint8_t> (event::status_t::CANCELLED):
					// Записываем в лог сообщение об отмене события
					log::print("Event canceled: ID=%u", log::flag_t::INFO, eid);
				break;
				// Если статус переподключения события
				case static_cast <uint8_t> (event::status_t::RECONNECTED):
					// Записываем в лог сообщение о переподключении события
					log::print("Event reconnected: ID=%u", log::flag_t::INFO, eid);
				break;
				// Если статус прослушивания события
				case static_cast <uint8_t> (event::status_t::LISTENING):
					// Записываем в лог сообщение о прослушивании события
					log::print("Event listening: ID=%u", log::flag_t::INFO, eid);
				break;
			}
		});
		// Устанавливаем функцию обратного вызова на ошибку события
		engine::io::on(eid, [](const event::id_t eid, const event::error_t error, const string & description) noexcept -> void {
			/**
			 * Обрабатываем статус события
			 */
			switch(static_cast <uint8_t> (error)){
				// Если ошибка неизвестного события
				case static_cast <uint8_t> (event::error_t::UNKNOWN):
					// Записываем ошибку в лог неизвестного события
					log::print("Unknown event error: ID=%u, Description=%s", log::flag_t::CRITICAL, eid, description.c_str());
				break;
				// Если ошибка недопустимой операции
				case static_cast <uint8_t> (event::error_t::INVALID):
					// Записываем ошибку в лог недопустимой операции
					log::print("Invalid event operation: ID=%u, Description=%s", log::flag_t::CRITICAL, eid, description.c_str());
				break;
				// Если ошибка доступа запрещёния
				case static_cast <uint8_t> (event::error_t::ACCESS_DENIED):
					// Записываем ошибку в лог доступа запрещёния
					log::print("Event access denied: ID=%u, Description=%s", log::flag_t::CRITICAL, eid, description.c_str());
				break;
				// Если ошибка уже существующего объекта
				case static_cast <uint8_t> (event::error_t::ALREADY_EXISTS):
					// Записываем ошибку в лог уже существующего объекта
					log::print("Event object already exists: ID=%u, Description=%s", log::flag_t::CRITICAL, eid, description.c_str());
				break;
				// Если ошибка некорректного адреса
				case static_cast <uint8_t> (event::error_t::INVALID_ADDRESS):
					// Записываем ошибку в лог некорректного адреса
					log::print("Invalid event address: ID=%u, Description=%s", log::flag_t::CRITICAL, eid, description.c_str());
				break;
				// Если ошибка ошибки подключения
				case static_cast <uint8_t> (event::error_t::CONNECTION_FAIL):
					// Записываем ошибку в лог подключения
					log::print("Event connection error: ID=%u, Description=%s", log::flag_t::CRITICAL, eid, description.c_str());
				break;
				// Если ошибка недостаточно ресурсов
				case static_cast <uint8_t> (event::error_t::INSUFFICIENT_RES):
					// Записываем ошибку в лог недостаточно ресурсов
					log::print("Insufficient resources for event: ID=%u, Description=%s", log::flag_t::CRITICAL, eid, description.c_str());
				break;
				// Если ошибка события
				case static_cast <uint8_t> (event::error_t::EVENT_FAIL):
					// Записываем ошибку в лог события
					log::print("Event error: ID=%u, Description=%s", log::flag_t::CRITICAL, eid, description.c_str());
				break;
				// Если объект не найден
				case static_cast <uint8_t> (event::error_t::NOT_FOUND):
					// Записываем ошибку в лог события
					log::print("Event object not found: ID=%u, Description=%s", log::flag_t::CRITICAL, eid, description.c_str());
				break;
			}
		});
		// Устанавливаем функцию обратного вызова на изменение события
		engine::io::on(eid, []([[maybe_unused]] const event::id_t eid, const event::action_t action, const event::vnode_t vnode, const std::string & path) noexcept -> void {
			/**
			 * Обрабатываем тип узла события
			 */
			switch(static_cast <uint8_t> (vnode)){
				// Если тип узла не определён
				case static_cast <uint8_t> (event::vnode_t::NONE):
					// Записываем в лог сообщение о типе узла события
					log::print("Event node type: Undefined, Path=%s", log::flag_t::INFO, path.c_str());
				break;
				case static_cast <uint8_t> (event::vnode_t::CHR): {
					/**
					 * Обрабатываем действие события
					 */
					switch(static_cast <uint8_t> (action)){
						// Если действие является изменением
						case static_cast <uint8_t> (event::action_t::CHANGE):
							// Записываем в лог сообщение о изменении события
							log::print("Event node type: Character device node added, Path=%s", log::flag_t::INFO, path.c_str());
						break;
						// Если действие является удалением
						case static_cast <uint8_t> (event::action_t::DELETE):
							// Записываем в лог сообщение об удалении события
							log::print("Event node type: Character device node removed, Path=%s", log::flag_t::INFO, path.c_str());
						break;
					}
				} break;
				case static_cast <uint8_t> (event::vnode_t::BLK): {
					/**
					 * Обрабатываем действие события
					 */
					switch(static_cast <uint8_t> (action)){
						// Если действие является изменением
						case static_cast <uint8_t> (event::action_t::CHANGE):
							// Записываем в лог сообщение о изменении события
							log::print("Event node type: Block device node added, Path=%s", log::flag_t::INFO, path.c_str());
						break;
						// Если действие является удалением
						case static_cast <uint8_t> (event::action_t::DELETE):
							// Записываем в лог сообщение об удалении события
							log::print("Event node type: Block device node removed, Path=%s", log::flag_t::INFO, path.c_str());
						break;
					}
				} break;
				// Если тип узла является каналом FIFO
				case static_cast <uint8_t> (event::vnode_t::FIFO): {
					/**
					 * Обрабатываем действие события
					 */
					switch(static_cast <uint8_t> (action)){
						// Если действие является изменением
						case static_cast <uint8_t> (event::action_t::CHANGE):
							// Записываем в лог сообщение о изменении события
							log::print("Event node type: FIFO channel added, Path=%s", log::flag_t::INFO, path.c_str());
						break;
						// Если действие является удалением
						case static_cast <uint8_t> (event::action_t::DELETE):
							// Записываем в лог сообщение об удалении события
							log::print("Event node type: FIFO channel removed, Path=%s", log::flag_t::INFO, path.c_str());
						break;
					}
				} break;
				// Если тип узла является сокетом
				case static_cast <uint8_t> (event::vnode_t::SOCK): {
					/**
					 * Обрабатываем действие события
					 */
					switch(static_cast <uint8_t> (action)){
						// Если действие является изменением
						case static_cast <uint8_t> (event::action_t::CHANGE):
							// Записываем в лог сообщение о изменении события
							log::print("Event node type: Socket added, Path=%s", log::flag_t::INFO, path.c_str());
						break;
						// Если действие является удалением
						case static_cast <uint8_t> (event::action_t::DELETE):
							// Записываем в лог сообщение об удалении события
							log::print("Event node type: Socket removed, Path=%s", log::flag_t::INFO, path.c_str());
						break;
					}
				} break;
				// Если тип узла является файлом
				case static_cast <uint8_t> (event::vnode_t::FILE): {
					/**
					 * Обрабатываем действие события
					 */
					switch(static_cast <uint8_t> (action)){
						// Если действие является изменением
						case static_cast <uint8_t> (event::action_t::CHANGE):
							// Записываем в лог сообщение о изменении события
							log::print("Event node type: File added, Path=%s", log::flag_t::INFO, path.c_str());
						break;
						// Если действие является удалением
						case static_cast <uint8_t> (event::action_t::DELETE):
							// Записываем в лог сообщение об удалении события
							log::print("Event node type: File removed, Path=%s", log::flag_t::INFO, path.c_str());
						break;
					}
				} break;
				// Если тип узла является каталогом
				case static_cast <uint8_t> (event::vnode_t::DIR): {
					/**
					 * Обрабатываем действие события
					 */
					switch(static_cast <uint8_t> (action)){
						// Если действие является изменением
						case static_cast <uint8_t> (event::action_t::CHANGE):
							// Записываем в лог сообщение о изменении события
							log::print("Event node type: Directory added, Path=%s", log::flag_t::INFO, path.c_str());
						break;
						// Если действие является удалением
						case static_cast <uint8_t> (event::action_t::DELETE):
							// Записываем в лог сообщение о типе узла события
							log::print("Event node type: Directory removed, Path=%s", log::flag_t::INFO, path.c_str());
						break;
					}
				} break;
				// Если тип узла является символической ссылкой
				case static_cast <uint8_t> (event::vnode_t::LINK): {
					/**
					 * Обрабатываем действие события
					 */
					switch(static_cast <uint8_t> (action)){
						// Если действие является изменением
						case static_cast <uint8_t> (event::action_t::CHANGE):
							// Записываем в лог сообщение о изменении события
							log::print("Event node type: Symbolic link added, Path=%s", log::flag_t::INFO, path.c_str());
						break;
						// Если действие является удалением
						case static_cast <uint8_t> (event::action_t::DELETE):
							// Записываем в лог сообщение о типе узла события
							log::print("Event node type: Symbolic link removed, Path=%s", log::flag_t::INFO, path.c_str());
						break;
					}
				} break;
			}
		});
		// Устанавливаем функцию обратного вызова на общее событие
		engine::io::on(eid, [](const event::id_t eid, const event::action_t action) noexcept -> void {
			/**
			 * Обрабатываем действие события
			 */
			switch(static_cast <uint8_t> (action)){
				// Если действие является чтением
				case static_cast <uint8_t> (event::action_t::READ):
					// Записываем в лог сообщение о чтении события
					log::print("Event on read: ID=%u", log::flag_t::INFO, eid);
				break;
				// Если действие является записью
				case static_cast <uint8_t> (event::action_t::WRITE):
					// Записываем в лог сообщение о записи события
					log::print("Event on write: ID=%u", log::flag_t::INFO, eid);
				break;
				// Если действие является закрытием
				case static_cast <uint8_t> (event::action_t::CLOSE):
					// Записываем в лог сообщение о закрытии события
					log::print("Event on connection close: ID=%u", log::flag_t::INFO, eid);
				break;
				// Если действие является изменением
				case static_cast <uint8_t> (event::action_t::CHANGE):
					// Записываем в лог сообщение об изменении события
					log::print("Event on modify: ID=%u", log::flag_t::INFO, eid);
				break;
				// Если действие является удалением
				case static_cast <uint8_t> (event::action_t::DELETE):
					// Записываем в лог сообщение об удалении события
					log::print("Event on delete: ID=%u", log::flag_t::INFO, eid);
				break;
				// Если действие является переименованием
				case static_cast <uint8_t> (event::action_t::RENAME):
					// Записываем в лог сообщение о переименовании события
					log::print("Event on rename: ID=%u, new address: %s", log::flag_t::INFO, eid, engine::address::get(eid, event::address_t::FS).c_str());
				break;
				// Если действие является изменением атрибутов
				case static_cast <uint8_t> (event::action_t::ATTRIB):
					// Записываем в лог сообщение об изменении атрибутов события
					log::print("Event on attribute change: ID=%u", log::flag_t::INFO, eid);
				break;
				// Если действие является отзывом доступа
				case static_cast <uint8_t> (event::action_t::REVOKE):
					// Записываем в лог сообщение об отзыве доступа события
					log::print("Event on access revoke: ID=%u", log::flag_t::INFO, eid);
				break;
				// Если действие является изменением счётчика жёстких ссылок
				case static_cast <uint8_t> (event::action_t::HDLINK):
					// Записываем в лог сообщение о изменении счётчика жёстких ссылок события
					log::print("Event on hard link count change: ID=%u", log::flag_t::INFO, eid);
				break;
			}
		});
		// Устанавливаем путь к отслеживаемому каталогу
		if(engine::address::set(eid, event::address_t::FS, "../tmp")){
			// Выполняем фиксацию настроек события сервера
			if(engine::io::commit(eid)){
				// Выполняем запуск события
				if(engine::io::launch(eid)){
					// Записываем в лог сообщение об успешном запуске события
					cout << " Event started successfully!" << endl;
					/**
					 * Запускаем опрос событий
					 */
					while(engine::io::poll());
				// Записываем ошибку в лог запуска события
				} else cout << " Failed to start event!" << endl;
			}
		}
	}
	// Возвращаем результат
	return EXIT_SUCCESS;
}

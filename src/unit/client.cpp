/**
 * @file client.cpp
 * @date 2026-03-15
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
 * @brief Реализация модуля клиента — установка соединения с удалённым узлом поверх движка ввода-вывода,
 *        обмен данными, обработка разрыва связи, переподключение и уведомление подписчиков о событиях
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Подключаем заголовочные файлы проекта
 */
#include <sys/log.hpp>
#include <unit/client.hpp>

/**
 * Используем стандартное пространство имён
 */
using namespace std;

/**
 * Используем пространство имён placeholders
 */
using namespace placeholders;

/**
 * @brief Метод запуска/остановки работы клиента
 *
 * @param status статус запуска/остановки клиента
 *
 */
void awh::unit::Client::launch(const event::status_t status) noexcept {
	/**
	 * Определяем статус работы клиента
	 */
	switch(static_cast <uint8_t> (status)){
		// Если работа клиента запущена
		case static_cast <uint8_t> (event::status_t::LAUNCHED):
			// Выполняем функцию обратного вызова
			this->_callback.call <void (const event::status_t)> ("client_status", status);
		break;
		// Если работа клиента подлежит уничтожению
		case static_cast <uint8_t> (event::status_t::DESTROYED): {
			// Если в списке событий клиента есть события
			if(!this->_events.empty()){
				// Копируем список событий клиента для безопасного удаления событий клиента во время итерации
				auto events = this->_events;
				/**
				 * Выполняем удаление всех событий клиента
				 */
				for(const auto & eid : events)
					// Удаляем событие клиента
					engine::io::destroy(eid);
				// Очищаем список событий клиента
				this->_events.clear();
			}
			// Выполняем получение идентификатора функции обратного вызова
			const callback_t::id_t fid = this->_callback.id("client_status");
			// Если функция обратного вызова установлена
			if(this->_callback.is(fid)){
				// Выполняем функцию обратного вызова
				this->_callback.call <void (const event::status_t)> (fid, status);
				// Выполняем получение функции обратного вызова
				this->_callback.set(fid, this->_callback.id("status"), this->_callback);
			}
		} break;
	}
}
/**
 * @brief Метод обработки события подключения клиента к удалённому узлу
 *
 * @param eid идентификатор события
 * @param ok  результат подключения
 *
 */
void awh::unit::Client::connect(const event::id_t eid, const bool ok) noexcept {
	// Выполняем функцию обратного вызова
	this->_callback.call <void (const event::id_t, const bool)> ("connect", eid, ok);
}
/**
 * @brief Метод обработки событий записи данных клиентом
 *
 * @param eid  идентификатор события
 * @param size размер данных для записи
 *
 */
void awh::unit::Client::write(const event::id_t eid, const size_t size) noexcept {
	// Выполняем функцию обратного вызова
	this->_callback.call <void (const event::id_t, const size_t)> ("write", eid, size);
}
/**
 * @brief Метод обработки событий изменения статуса клиента
 *
 * @param eid    идентификатор события
 * @param status новый статус клиента
 *
 */
void awh::unit::Client::status(const event::id_t eid, const event::status_t status) noexcept {
	// Если событие клиента уничтожено
	if(status == event::status_t::DESTROYED){
		// Выполняем поиск идентификатора события клиента в списке событий
		auto i = this->_events.find(eid);
		// Если идентификатор события клиента найден
		if(i != this->_events.end())
			// Удаляем идентификатор события клиента
			this->_events.erase(i);
	}
	// Выполняем функцию обратного вызова
	this->_callback.call <void (const event::id_t, const event::status_t)> ("state", eid, status);
}
/**
 * @brief Метод обработки действий клиента
 *
 * @param eid    идентификатор события
 * @param action действие клиента
 *
 */
void awh::unit::Client::action(const event::id_t eid, const event::action_t action) noexcept {
	// Выполняем функцию обратного вызова
	this->_callback.call <void (const event::id_t, const event::action_t)> ("action", eid, action);
}
/**
 * @brief Метод обработки информационных метаданных о дейтаграммном пакете
 *
 * @param eid  идентификатор события
 * @param info информационные метаданные о дейтаграммном пакете
 *
 */
void awh::unit::Client::traffic(const event::id_t eid, const net::dgram_info_t & info) noexcept {
	// Выполняем функцию обратного вызова
	this->_callback.call <void (const event::id_t, const net::dgram_info_t &)> ("traffic", eid, info);
}
/**
 * @brief Метод обработки событий получения данных клиентом
 *
 * @param eid  идентификатор события
 * @param data данные события получения данных клиентом
 * @param size размер данных события получения данных клиентом
 *
 */
void awh::unit::Client::read(const event::id_t eid, const uint8_t * data, const size_t size) noexcept {
	// Выполняем функцию обратного вызова
	this->_callback.call <void (const event::id_t, const uint8_t *, const size_t)> ("read", eid, data, size);
}
/**
 * Приём сообщения SCTP с метаданными собирается лишь на системах с нативным SCTP
 */
#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)
	/**
	 * @brief Метод обработки получения сообщения SCTP вместе с метаданными
	 *
	 * @param eid  идентификатор события
	 * @param data данные принятого сообщения SCTP
	 * @param size размер данных принятого сообщения SCTP
	 * @param info метаданные принятого сообщения SCTP
	 *
	 */
	void awh::unit::Client::message(const event::id_t eid, const uint8_t * data, const size_t size, const net::sctp::rinfo_t & info) noexcept {
		// Выдаём данные вместе с метаданными сообщения SCTP
		this->_callback.call <void (const event::id_t, const uint8_t *, const size_t, const net::sctp::rinfo_t &)> ("message", eid, data, size, info);
		// Ради совместимости выдаём и прежний отклик чтения без метаданных
		this->_callback.call <void (const event::id_t, const uint8_t *, const size_t)> ("read", eid, data, size);
	}
#endif
/**
 * @brief Метод обработки события доступности/недоступности очереди исходящих данных клиента
 *
 * @param eid    идентификатор события
 * @param status статус доступности очереди
 * @param size   размер доступных данных очереди
 *
 */
void awh::unit::Client::available(const event::id_t eid, const event::status_t status, const size_t size) noexcept {
	// Выполняем функцию обратного вызова
	this->_callback.call <void (const event::id_t, const event::status_t, const size_t)> ("available", eid, status, size);
}
/**
 * @brief Метод обработки событий истечения таймаута клиента
 *
 * @param eid    идентификатор клиента
 * @param action тип действия для истекшего таймаута
 * @param delay  задержка таймаута в миллисекундах
 * @return       нужно ли завершить клиента после истечения таймаута
 *
 */
bool awh::unit::Client::timeout(const event::id_t eid, const event::action_t action, const uint32_t delay) noexcept {
	// Выполняем получение идентификатора функции обратного вызова
	const callback_t::id_t fid = this->_callback.id("timeout");
	// Если функция обратного вызова установлена
	if(this->_callback.is(fid))
		// Выполняем функцию обратного вызова
		return this->_callback.call <bool (const event::id_t, const event::action_t, const uint32_t)> (fid, eid, action, delay);
	// Возвращаем значение, указывающее на то, что клиента нужно завершить после истечения таймаута
	return true;
}
/**
 * @brief Метод обработки событий ошибок клиента
 *
 * @param eid         идентификатор события
 * @param error       тип ошибки
 * @param description описание ошибки
 *
 */
void awh::unit::Client::error(const event::id_t eid, const event::error_t error, const string & description) noexcept {
	// Выполняем функцию обратного вызова
	this->_callback.call <void (const event::id_t, const event::error_t, const string &)> ("error", eid, error, description);
}
/**
 * @brief Метод обработки события неотправленных данных клиента
 *
 * @param eid   идентификатор события
 * @param error тип ошибки отправки данных
 * @param data  данные, которые не получилось отправить
 * @param size  размер данных, которые не получилось отправить
 *
 */
void awh::unit::Client::spool(const event::id_t eid, const event::send_error_t error, const uint8_t * data, const size_t size) noexcept {
	// Выполняем функцию обратного вызова
	this->_callback.call <void (const event::id_t, const event::send_error_t, const uint8_t *, const size_t)> ("spool", eid, error, data, size);
}
/**
 * @brief Метод проверки актуальности события
 *
 * @param eid идентификатор события
 * @return    результат проверки актуальности события
 *
 */
bool awh::unit::Client::isActual(const event::id_t eid) const noexcept {
	// Проверяем есть ли событие клиента в списке событий клиента
	return this->_events.find(eid) != this->_events.end();
}
/**
 * @brief Метод фиксации настроек клиента
 *
 * @param eid идентификатор события клиента
 * @return    результат выполнения фиксации
 *
 */
bool awh::unit::Client::commit(const event::id_t eid) noexcept {
	// Переменная результата
	bool result = false;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Если событие клиента является актуальным
		if(this->isActual(eid)){
			// Выполняем фиксацию параметров события
			if(!(result = engine::io::commit(eid))){
				// Удаляем событие клиента
				engine::io::destroy(eid);
				// Если функция обратного вызова не установлена
				if(!this->_callback.is("error")){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						log::debug("Failed to commit client", __PRETTY_FUNCTION__, {eid}, log::flag_t::CRITICAL);
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						log::print("Failed to commit client", log::flag_t::CRITICAL);
					#endif
				}
			}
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
			log::debug("%s", __PRETTY_FUNCTION__, {eid}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
	// Возвращаем результат
	return result;
}
/**
 * @brief Метод запуска работы клиента
 *
 * @param eid идентификатор события клиента
 * @return    результат выполнения запуска
 *
 */
bool awh::unit::Client::launch(const event::id_t eid) noexcept {
	// Переменная результата
	bool result = false;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Если событие клиента является актуальным
		if(this->isActual(eid)){
			// Выполняем запуск работы клиента
			if(!(result = engine::io::launch(eid))){
				// Удаляем событие клиента
				engine::io::destroy(eid);
				// Если функция обратного вызова не установлена
				if(!this->_callback.is("error")){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						log::debug("Failed to launch client", __PRETTY_FUNCTION__, {eid}, log::flag_t::CRITICAL);
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						log::print("Failed to launch client", log::flag_t::CRITICAL);
					#endif
				}
			}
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
			log::debug("%s", __PRETTY_FUNCTION__, {eid}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
	// Возвращаем результат
	return result;
}
/**
 * @brief Метод приостановки работы клиента
 *
 * @param eid идентификатор события клиента
 * @return    результат выполнения приостановки работы
 *
 */
bool awh::unit::Client::pause(const event::id_t eid) noexcept {
	// Если событие клиента является актуальным
	if(this->isActual(eid))
		// Выполняем приостановку работы клиента
		return engine::io::pause(eid);
	// Возвращаем значение по умолчанию
	return false;
}
/**
 * @brief Метод возобновления работы клиента
 *
 * @param eid идентификатор события клиента
 * @return    результат выполнения возобновления работы
 *
 */
bool awh::unit::Client::resume(const event::id_t eid) noexcept {
	// Если событие клиента является актуальным
	if(this->isActual(eid))
		// Выполняем возобновление работы клиента
		return engine::io::resume(eid);
	// Возвращаем значение по умолчанию
	return false;
}
/**
 * @brief Метод отключения клиента от удалённого узла
 *
 * @param eid идентификатор события клиента
 * @return    результат выполнения отключения
 *
 */
bool awh::unit::Client::disconnect(const event::id_t eid) noexcept {
	// Если событие клиента является актуальным
	if(this->isActual(eid))
		// Выполняем отключение клиента от удалённого узла
		return engine::io::disconnect(eid);
	// Возвращаем значение по умолчанию
	return false;
}
/**
 * @brief Метод мультиподключения клиентов к удалённым хостам
 *
 * @param ids список идентификаторов событий для подключения
 * @return    результат выполнения подключения
 *
 */
bool awh::unit::Client::connect(const vector <event::id_t> & ids) noexcept {
	// Если количество идентификаторов событий для подключения больше количества событий клиента
	if(ids.size() > this->_events.size())
		// Возвращаем значение по умолчанию
		return false;
	/**
	 * Выполняем проверку каждого идентификатора события для подключения
	 */
	for(awh::event::id_t eid : ids)
		// Если событие клиента не является актуальным
		if(!this->isActual(eid))
			// Возвращаем значение по умолчанию
			return false;
	// Выполняем подключение клиента к удалённому узлу
	return engine::io::connect(ids);
}
/**
 * @brief Метод получения данных от удалённого узла
 *
 * @param eid идентификатор события клиента
 * @return    результат получения данных
 *
 */
bool awh::unit::Client::recv(const event::id_t eid) noexcept {
	// Если событие клиента является актуальным
	if(this->isActual(eid))
		// Выполняем получение данных от удалённого узла
		return engine::io::recv(eid);
	// Возвращаем значение по умолчанию
	return false;
}
/**
 * @brief Метод отправки данных удалённому узлу
 *
 * @param eid    идентификатор события клиента
 * @param buffer буфер данных для отправки
 * @param size   размер данных для отправки
 * @return       количество байт, отправленных удалённому узлу
 *
 */
size_t awh::unit::Client::send(const event::id_t eid, const void * buffer, const size_t size) noexcept {
	// Если событие клиента является актуальным
	if(this->isActual(eid))
		// Выполняем отправку данных удалённому узлу
		return engine::io::send(eid, buffer, size);
	// Возвращаем значение по умолчанию
	return 0;
}
/**
 * @brief Метод назначения источника данных для вытягивающей модели отправки
 *
 * @param eid    идентификатор события клиента
 * @param source функция обратного вызова источника данных
 *
 */
void awh::unit::Client::source(const event::id_t eid, engine::callback::source_t source) noexcept {
	// Если событие клиента является актуальным
	if(this->isActual(eid))
		// Устанавливаем функцию обратного вызова источника данных
		engine::io::on(eid, source);
}
/**
 * Потоковый SCTP API собирается лишь на системах с нативным SCTP
 */
#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)
	/**
	 * @brief Метод получения информационных метаданных сообщения SCTP
	 *
	 * @param eid идентификатор события клиента
	 * @return    информационные метаданные сообщения SCTP
	 *
	 */
	awh::net::sctp::minfo_t awh::unit::Client::messageInfo(const event::id_t eid) noexcept {
		// Если событие клиента является актуальным
		if(this->isActual(eid))
			// Получаем метаданные сообщения SCTP события
			return engine::sctp::messageInfo(eid);
		// Возвращаем пустые метаданные
		return net::sctp::minfo_t();
	}
	/**
	 * @brief Метод установки информационных метаданных сообщения SCTP
	 *
	 * @param eid  идентификатор события клиента
	 * @param info информационные метаданные сообщения SCTP
	 *
	 */
	void awh::unit::Client::messageInfo(const event::id_t eid, const net::sctp::minfo_t & info) noexcept {
		// Если событие клиента является актуальным
		if(this->isActual(eid))
			// Устанавливаем метаданные сообщения SCTP события
			engine::sctp::messageInfo(eid, info);
	}
	/**
	 * @brief Метод получения подписки на события SCTP
	 *
	 * @param eid идентификатор события клиента
	 * @return    список событий SCTP, на которые выполнена подписка
	 *
	 */
	const awh::net::sctp::event_types_t & awh::unit::Client::subscription(const event::id_t eid) noexcept {
		// Получаем подписку на события SCTP события
		return engine::sctp::subscription(eid);
	}
	/**
	 * @brief Метод установки подписки на события SCTP
	 *
	 * @param eid    идентификатор события клиента
	 * @param events список событий SCTP для подписки
	 *
	 */
	void awh::unit::Client::subscription(const event::id_t eid, const net::sctp::event_types_t & events) noexcept {
		// Если событие клиента является актуальным
		if(this->isActual(eid))
			// Устанавливаем подписку на события SCTP события
			engine::sctp::subscription(eid, events);
	}
	/**
	 * @brief Метод установки параметров инициализации SCTP
	 *
	 * @param eid     идентификатор события клиента
	 * @param initmsg параметры инициализации SCTP события
	 *
	 */
	void awh::unit::Client::initMessages(const event::id_t eid, const net::sctp::initmsg_t & initmsg) noexcept {
		// Если событие клиента является актуальным
		if(this->isActual(eid))
			// Устанавливаем параметры инициализации SCTP события
			engine::sctp::initMessages(eid, initmsg);
	}
	/**
	 * @brief Метод отправки сообщения SCTP вместе с метаданными
	 *
	 * @param eid    идентификатор события клиента
	 * @param buffer буфер данных для отправки
	 * @param size   размер данных для отправки
	 * @param info   информационные метаданные сообщения SCTP
	 * @param end    признак завершения сообщения на этом куске
	 * @return       количество октетов, принятых к отправке
	 *
	 */
	size_t awh::unit::Client::send(const event::id_t eid, const void * buffer, const size_t size, const net::sctp::minfo_t & info, const bool end) noexcept {
		// Если событие клиента является актуальным
		if(this->isActual(eid))
			// Отправляем сообщение SCTP вместе с метаданными
			return engine::sctp::send(eid, buffer, size, info, end);
		// Возвращаем значение по умолчанию
		return 0;
	}
#endif
/**
 * @brief Метод объединения потоков данных между двумя событиями
 *
 * @param eid  идентификатор события-источника
 * @param dest идентификатор события-приёмника
 * @return     результат объединения
 *
 */
bool awh::unit::Client::splice(const event::id_t eid, const event::id_t dest) noexcept {
	// Объединение возможно только когда оба события актуальны
	if(this->isActual(eid) && this->isActual(dest))
		// Выполняем объединение потоков данных между событиями
		return engine::io::splice(eid, dest);
	// Возвращаем значение по умолчанию
	return false;
}
/**
 * @brief Метод получения опций клиента
 *
 * @param eid идентификатор события клиента
 * @return    опции клиента
 *
 */
uint16_t awh::unit::Client::getOptions(const event::id_t eid) const noexcept {
	// Если событие клиента является актуальным
	if(this->isActual(eid))
		// Выполняем получение опций для события клиента
		return engine::options::get(eid);
	// Возвращаем значение по умолчанию
	return 0;
}
/**
 * @brief Метод установки опций клиента
 *
 * @param eid     идентификатор события клиента
 * @param options опции клиента для установки
 * @return        результат выполнения установки
 *
 */
bool awh::unit::Client::setOptions(const event::id_t eid, const uint16_t options) noexcept {
	// Если событие клиента является актуальным
	if(this->isActual(eid))
		// Выполняем установку опций для события клиента
		return engine::options::set(eid, options);
	// Возвращаем значение по умолчанию
	return false;
}
/**
 * @brief Метод установки опции клиента
 *
 * @param eid    идентификатор события клиента
 * @param option опция клиента для установки
 * @param mode   режим установки опции клиента
 * @return       результат выполнения установки
 *
 */
bool awh::unit::Client::setOption(const event::id_t eid, const uint16_t option, const bool mode) noexcept {
	// Если событие клиента является актуальным
	if(this->isActual(eid))
		// Выполняем установку опции для события клиента
		return engine::options::set(eid, option, mode);
	// Возвращаем значение по умолчанию
	return false;
}
/**
 * @brief Метод получения метаданных последнего принятого дейтаграммного пакета
 *
 * @param eid идентификатор события клиента
 * @return    метаданные последнего принятого дейтаграммного пакета
 *
 */
awh::net::dgram_info_t awh::unit::Client::getTrafficInfo(const event::id_t eid) const noexcept {
	// Если событие клиента является актуальным
	if(this->isActual(eid))
		// Выполняем получение метаданных последнего принятого дейтаграммного пакета для события клиента
		return engine::io::trafficInfo(eid);
	// Возвращаем значение по умолчанию
	return net::dgram_info_t();
}
/**
 * @brief Метод получения количества хопов последнего принятого пакета
 *
 * @param eid идентификатор события клиента
 * @return    количество хопов последнего принятого пакета
 *
 */
uint8_t awh::unit::Client::getCountHops(const event::id_t eid) const noexcept {
	// Если событие клиента является актуальным
	if(this->isActual(eid))
		// Выполняем получение количества хопов последнего принятого пакета для события клиента
		return engine::hops::count::get(eid);
	// Возвращаем значение по умолчанию
	return 0;
}
/**
 * @brief Метод установки количества хопов последнего принятого пакета
 *
 * @param eid  идентификатор события клиента
 * @param hops количество хопов последнего принятого пакета
 * @return     результат выполнения установки
 *
 */
bool awh::unit::Client::setCountHops(const event::id_t eid, const uint8_t hops) noexcept {
	// Если событие клиента является актуальным
	if(this->isActual(eid))
		// Выполняем установку количества хопов последнего принятого пакета для события клиента
		return engine::hops::count::set(eid, hops);
	// Возвращаем значение по умолчанию
	return false;
}
/**
 * @brief Метод получения максимального количества хопов, через которые может пройти пакет
 *
 * @param eid идентификатор события клиента
 * @return    максимальное количество хопов
 *
 */
awh::event::hops_t awh::unit::Client::getHops(const event::id_t eid) const noexcept {
	// Если событие клиента является актуальным
	if(this->isActual(eid))
		// Выполняем получение максимального количества хопов для события клиента
		return engine::hops::get(eid);
	// Возвращаем значение по умолчанию
	return event::hops_t::LOOPBACK;
}
/**
 * @brief Метод установки максимального количества хопов, через которые может пройти пакет
 *
 * @param eid  идентификатор события клиента
 * @param hops максимальное количество хопов
 * @return     результат работы функции
 *
 */
bool awh::unit::Client::setHops(const event::id_t eid, const event::hops_t hops) noexcept {
	// Если событие клиента является актуальным
	if(this->isActual(eid))
		// Выполняем установку максимального количества хопов для события клиента
		return engine::hops::set(eid, hops);
	// Возвращаем значение по умолчанию
	return false;
}
/**
 * @brief Метод получения сетевого интерфейса клиента
 *
 * @param eid идентификатор события клиента
 * @return    сетевой интерфейс клиента
 *
 */
string awh::unit::Client::getIface(const event::id_t eid) const noexcept {
	// Если событие клиента является актуальным
	if(this->isActual(eid))
		// Выполняем получение сетевого интерфейса для события клиента
		return engine::iface::get(eid);
	// Возвращаем значение по умолчанию
	return "";
}
/**
 * @brief Метод установки сетевого интерфейса клиента
 *
 * @param eid  идентификатор события клиента
 * @param name имя сетевого интерфейса для установки
 * @return     результат выполнения установки
 *
 */
bool awh::unit::Client::setIface(const event::id_t eid, string_view name) noexcept {
	// Если событие клиента является актуальным
	if(this->isActual(eid))
		// Выполняем установку сетевого интерфейса для события клиента
		return engine::iface::set(eid, name);
	// Возвращаем значение по умолчанию
	return false;
}
/**
 * @brief Метод получения внутреннего порта события
 *
 * @param eid идентификатор события
 * @return    внутренний порт события
 *
 */
uint16_t awh::unit::Client::getSourcePort(const event::id_t eid) const noexcept {
	// Если событие клиента является актуальным
	if(this->isActual(eid))
		// Выполняем получение внутреннего порта для события клиента
		return engine::source::port::get(eid);
	// Возвращаем значение по умолчанию
	return 0;
}
/**
 * @brief Метод установки внутреннего порта события
 *
 * @param eid  идентификатор события
 * @param port внутренний порт события
 * @return     результат выполнения установки
 *
 */
bool awh::unit::Client::setSourcePort(const event::id_t eid, const uint16_t port) noexcept {
	// Если событие клиента является актуальным
	if(this->isActual(eid))
		// Выполняем установку внутреннего порта для события клиента
		return engine::source::port::set(eid, port);
	// Возвращаем значение по умолчанию
	return false;
}
/**
 * @brief Метод получения порта удалённого узла
 *
 * @param eid идентификатор события клиента
 * @return    порт удалённого узла
 *
 */
uint16_t awh::unit::Client::getTargetPort(const event::id_t eid) const noexcept {
	// Если событие клиента является актуальным
	if(this->isActual(eid))
		// Выполняем получение порта удалённого узла для события клиента
		return engine::target::port::get(eid);
	// Возвращаем значение по умолчанию
	return 0;
}
/**
 * @brief Метод установки порта удалённого узла
 *
 * @param eid  идентификатор события клиента
 * @param port порт удалённого узла для установки
 * @return     результат выполнения установки
 *
 */
bool awh::unit::Client::setTargetPort(const event::id_t eid, const uint16_t port) noexcept {
	// Если событие клиента является актуальным
	if(this->isActual(eid))
		// Выполняем установку порта удалённого узла для события клиента
		return engine::target::port::set(eid, port);
	// Возвращаем значение по умолчанию
	return false;
}
/**
 * @brief Метод получения адреса хоста целевой машины
 *
 * @param eid идентификатор события клиента
 * @return    адрес хоста целевой машины
 *
 */
string awh::unit::Client::getTarget(const event::id_t eid) const noexcept {
	// Если событие клиента является актуальным
	if(this->isActual(eid))
		// Выполняем получение адреса хоста целевой машины для события клиента
		return engine::target::get(eid);
	// Возвращаем значение по умолчанию
	return "";
}
/**
 * @brief Метод установки адреса хоста целевой машины
 *
 * @param eid    идентификатор события клиента
 * @param target адрес хоста целевой машины
 * @return       результат выполнения установки
 *
 */
bool awh::unit::Client::setTarget(const event::id_t eid, string_view target) noexcept {
	// Если событие клиента является актуальным
	if(this->isActual(eid))
		// Выполняем установку адреса хоста целевой машины для события клиента
		return engine::target::set(eid, target);
	// Возвращаем значение по умолчанию
	return false;
}
/**
 * @brief Метод установки адреса хоста целевой машины
 *
 * @param eid    идентификатор события клиента
 * @param target адрес хоста целевой машины
 * @return       результат выполнения установки
 *
 */
bool awh::unit::Client::setTarget(const event::id_t eid, const net::addr_t * target) noexcept {
	// Если событие клиента является актуальным
	if(this->isActual(eid))
		// Выполняем установку адреса хоста целевой машины для события клиента
		return engine::target::set(eid, target);
	// Возвращаем значение по умолчанию
	return false;
}
/**
 * @brief Метод получения адреса хоста целевой машины
 *
 * @param eid    идентификатор события клиента
 * @param target объект для извлечения адреса хоста целевой машины
 * @return       результат выполнения извлечения адреса хоста целевой машины
 *
 */
bool awh::unit::Client::getTarget(const event::id_t eid, unique_ptr <net::addr_t> & target) const noexcept {
	// Если событие клиента является актуальным
	if(this->isActual(eid))
		// Выполняем получение адреса хоста целевой машины для события клиента
		return engine::target::get(eid, target);
	// Возвращаем значение по умолчанию
	return false;
}
/**
 * @brief Метод смены цели активного клиента с переподключением
 *
 * @param eid    идентификатор события клиента
 * @param target адрес хоста новой целевой машины
 * @param port   порт нового удалённого узла
 * @return       результат выполнения переподключения
 *
 */
bool awh::unit::Client::retarget(const event::id_t eid, string_view target, const uint16_t port) noexcept {
	// Переменная результата
	bool result = false;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Если событие клиента является актуальным
		if(this->isActual(eid)){
			// Устанавливаем новый адрес и порт удалённого узла события
			if(engine::target::set(eid, target) && engine::target::port::set(eid, port)){
				// Пересоздаём дескриптор события, сохраняя идентификатор и настройки
				if(engine::io::rebuild(eid)){
					// Поднимаем соединение к новой цели и запускаем работу клиента
					result = (engine::io::connect(eid) && engine::io::launch(eid));
					// Если переподключение к новой цели не удалось
					if(!result){
						// Если функция обратного вызова не установлена
						if(!this->_callback.is("error")){
							/**
							 * Если включён режим отладки
							 */
							#if defined(DEBUG_MODE)
								// Записываем ошибку в лог
								log::debug("Failed to retarget client", __PRETTY_FUNCTION__, {eid, target, port}, log::flag_t::CRITICAL);
							/**
							 * Если режим отладки не включён
							 */
							#else
								// Записываем ошибку в лог
								log::print("Failed to retarget client", log::flag_t::CRITICAL);
							#endif
						}
					}
				}
			}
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
			log::debug("%s", __PRETTY_FUNCTION__, {eid, target, port}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
	// Возвращаем результат
	return result;
}
/**
 * @brief Метод получения адреса клиента
 *
 * @param eid     идентификатор события клиента
 * @param address тип адреса клиента
 * @return        значение адреса клиента
 *
 */
string awh::unit::Client::getAddress(const event::id_t eid, const event::address_t address) const noexcept {
	// Если событие клиента является актуальным
	if(this->isActual(eid))
		// Выполняем получение адреса клиента для события клиента
		return engine::address::get(eid, address);
	// Возвращаем значение по умолчанию
	return "";
}
/**
 * @brief Метод установки адреса клиента
 *
 * @param eid     идентификатор события клиента
 * @param address тип адреса клиента
 * @param value   значение адреса клиента
 * @return        результат выполнения установки
 *
 */
bool awh::unit::Client::setAddress(const event::id_t eid, const event::address_t address, string_view value) noexcept {
	// Если событие клиента является актуальным
	if(this->isActual(eid))
		// Выполняем установку адреса клиента для события клиента
		return engine::address::set(eid, address, value);
	// Возвращаем значение по умолчанию
	return false;
}
/**
 * @brief Метод установки адреса клиента
 *
 * @param eid     идентификатор события клиента
 * @param address тип адреса клиента
 * @param value   значение адреса клиента
 * @return        результат выполнения установки
 *
 */
bool awh::unit::Client::setAddress(const event::id_t eid, const event::address_t address, const net::addr_t * value) noexcept {
	// Если событие клиента является актуальным
	if(this->isActual(eid))
		// Выполняем установку адреса клиента для события клиента
		return engine::address::set(eid, address, value);
	// Возвращаем значение по умолчанию
	return false;
}
/**
 * @brief Метод получения адреса клиента
 *
 * @param eid     идентификатор события клиента
 * @param address тип адреса клиента
 * @param value   объект для извлечения адреса клиента
 * @return        результат выполнения извлечения адреса клиента
 *
 */
bool awh::unit::Client::getAddress(const event::id_t eid, const event::address_t address, unique_ptr <net::addr_t> & value) const noexcept {
	// Если событие клиента является актуальным
	if(this->isActual(eid))
		// Выполняем получение адреса клиента для события клиента
		return engine::address::get(eid, address, value);
	// Возвращаем значение по умолчанию
	return false;
}
/**
 * @brief Метод получения MTU сетевого интерфейса
 *
 * @param eid идентификатор события клиента
 * @return    MTU сетевого интерфейса
 *
 */
uint16_t awh::unit::Client::getMaximumTransmissionUnit(const event::id_t eid) const noexcept {
	// Если событие клиента является актуальным
	if(this->isActual(eid))
		// Выполняем получение MTU сетевого интерфейса для события клиента
		return engine::mtu::get(eid);
	// Возвращаем значение по умолчанию
	return 0;
}
/**
 * @brief Метод установки MTU сетевого интерфейса
 *
 * @param eid идентификатор события клиента
 * @param mtu размер MTU интерфейса
 * @return    результат установки MTU сетевого интерфейса
 *
 */
bool awh::unit::Client::setMaximumTransmissionUnit(const event::id_t eid, const uint32_t mtu) const noexcept {
	// Если событие клиента является актуальным
	if(this->isActual(eid))
		// Выполняем установку MTU сетевого интерфейса для события клиента
		return engine::mtu::set(eid, mtu);
	// Возвращаем значение по умолчанию
	return false;
}
/**
 * @brief Метод получения режима трансляции пакетов клиента
 *
 * @param eid идентификатор события клиента
 * @return    режим трансляции пакетов (unicast, multicast, broadcast)
 *
 */
awh::event::delivery_mode_t awh::unit::Client::getDelivery(const event::id_t eid) const noexcept {
	// Если событие клиента является актуальным
	if(this->isActual(eid))
		// Выполняем получение режима трансляции пакетов клиента для события клиента
		return engine::delivery::get(eid);
	// Возвращаем значение по умолчанию
	return event::delivery_mode_t::NONE;
}
/**
 * @brief Метод установки режима трансляции пакетов клиента
 *
 * @param eid      идентификатор события клиента
 * @param delivery режим трансляции пакетов (unicast, multicast, broadcast)
 * @return         результат выполнения установки
 *
 */
bool awh::unit::Client::setDelivery(const event::id_t eid, const event::delivery_mode_t delivery) noexcept {
	// Если событие клиента является актуальным
	if(this->isActual(eid))
		// Выполняем установку режима трансляции пакетов клиента для события клиента
		return engine::delivery::set(eid, delivery);
	// Возвращаем значение по умолчанию
	return false;
}
/**
 * @brief Метод получения размера буфера клиента
 *
 * @param eid    идентификатор события клиента
 * @param action тип действия клиента
 * @return       размер буфера клиента
 *
 */
size_t awh::unit::Client::getBufferSize(const event::id_t eid, const event::action_t action) const noexcept {
	// Если событие клиента является актуальным
	if(this->isActual(eid))
		// Выполняем получение размера буфера клиента для события клиента
		return engine::buffer::size::get(eid, action);
	// Возвращаем значение по умолчанию
	return 0;
}
/**
 * @brief Метод установки размера буфера клиента
 *
 * @param eid    идентификатор события клиента
 * @param action тип действия клиента
 * @param size   размер буфера клиента
 * @return       результат выполнения установки
 *
 */
bool awh::unit::Client::setBufferSize(const event::id_t eid, const event::action_t action, const size_t size) noexcept {
	// Если событие клиента является актуальным
	if(this->isActual(eid))
		// Выполняем установку размера буфера клиента для события клиента
		return engine::buffer::size::set(eid, action, size);
	// Возвращаем значение по умолчанию
	return false;
}
/**
 * @brief Метод получения режима использования таймаута на чтение события
 *
 * @param eid идентификатор события
 * @return    режим использования таймаута на чтение события
 *
 */
awh::event::usage_t awh::unit::Client::getUsageReadTimeout(const event::id_t eid) const noexcept {
	// Если событие клиента является актуальным
	if(this->isActual(eid))
		// Выполняем получение режима использования таймаута на чтение события для события клиента
		return engine::timer::usage(eid);
	// Возвращаем значение по умолчанию
	return event::usage_t::NONE;
}
/**
 * @brief Метод установки режима использования таймаута на чтение события
 *
 * @param eid   идентификатор события
 * @param usage режим использования таймаута на чтение события (reusable или disposable)
 *
 */
void awh::unit::Client::setUsageReadTimeout(const event::id_t eid, const event::usage_t usage) noexcept {
	// Если событие клиента является актуальным
	if(this->isActual(eid))
		// Выполняем установку режима использования таймаута на чтение события для события клиента
		engine::timer::usage(eid, usage);
}
/**
 * @brief Метод получения таймаута клиента
 *
 * @param eid    идентификатор события клиента
 * @param action тип действия клиента
 * @return       значение таймаута в миллисекундах
 *
 */
uint32_t awh::unit::Client::getTimeout(const event::id_t eid, const event::action_t action) const noexcept {
	// Если событие клиента является актуальным
	if(this->isActual(eid))
		// Выполняем получение параметров таймаута для клиента
		return engine::timer::timeout(eid, action);
	// Возвращаем значение по умолчанию
	return 0;
}
/**
 * @brief Метод установки таймаута клиента
 *
 * @param eid     идентификатор события клиента
 * @param action  тип действия клиента
 * @param timeout значение таймаута в миллисекундах
 *
 */
void awh::unit::Client::setTimeout(const event::id_t eid, const event::action_t action, const uint32_t timeout) noexcept {
	// Если событие клиента является актуальным
	if(this->isActual(eid))
		// Выполняем установку параметров таймаута для клиента
		engine::timer::timeout(eid, action, timeout);
}
/**
 * @brief Метод установки пропускной способности клиента
 *
 * @param eid       идентификатор события клиента
 * @param limiting  режим ограничения пропускной способности клиента (egress или ingress)
 * @param bandwidth пропускная способность клиента для установки (например, "65536bps", "1280kbps", "100Mbps", "1Gbps", "10Gbps" или "auto")
 * @return          результат выполнения установки
 *
 */
bool awh::unit::Client::bandwidth(const event::id_t eid, const event::limiting_t limiting, string_view bandwidth) noexcept {
	// Если событие клиента является актуальным
	if(this->isActual(eid))
		// Выполняем установку параметров пропускной способности для клиента
		return engine::io::bandwidth(eid, limiting, bandwidth);
	// Возвращаем значение по умолчанию
	return false;
}
/**
 * @brief Метод установки параметров keep-alive для клиента
 *
 * @param eid   идентификатор события клиента
 * @param cnt   количество пакетов keep-alive
 * @param idle  время простоя перед отправкой первого пакета keep-alive в секундах
 * @param intvl интервал между пакетами keep-alive в секундах
 * @return      результат выполнения установки
 *
 */
bool awh::unit::Client::keepAlive(const event::id_t eid, const int32_t cnt, const int32_t idle, const int32_t intvl) noexcept {
	// Если событие клиента является актуальным
	if(this->isActual(eid))
		// Выполняем установку параметров keep-alive для клиента
		return engine::connection::keepalive(eid, cnt, idle, intvl);
	// Возвращаем значение по умолчанию
	return false;
}
/**
 * @brief Метод получения значения поля Differentiated Services Code Point (DSCP) в заголовке IP-пакета
 *
 * @param eid идентификатор события клиента
 * @return    значение DSCP
 *
 */
awh::event::dscp_t awh::unit::Client::getDifferentiatedServicesCodePoint(const event::id_t eid) const noexcept {
	// Если событие клиента является актуальным
	if(this->isActual(eid))
		// Выполняем получение значения поля Differentiated Services Code Point (DSCP) для клиента
		return engine::qos::dscp::get(eid, engine::io::family(eid));
	// Возвращаем значение по умолчанию
	return event::dscp_t::CS0;
}
/**
 * @brief Метод установки значения поля Differentiated Services Code Point (DSCP) в заголовке IP-пакета
 *
 * @param eid  идентификатор события клиента
 * @param dscp значение DSCP
 * @return     результат работы функции
 *
 */
bool awh::unit::Client::setDifferentiatedServicesCodePoint(const event::id_t eid, const event::dscp_t dscp) const noexcept {
	// Если событие клиента является актуальным
	if(this->isActual(eid))
		// Выполняем установку значения поля Differentiated Services Code Point (DSCP) для клиента
		return engine::qos::dscp::set(eid, engine::io::family(eid), dscp);
	// Возвращаем значение по умолчанию
	return false;
}
/**
 * @brief Метод получения режима обнаружения максимального размера пакета (MTU)
 *
 * @param eid идентификатор события клиента
 * @return    текущий режим обнаружения MTU
 *
 */
awh::event::mtu_discover_t awh::unit::Client::getMaximumTransmissionUnitDiscover(const event::id_t eid) const noexcept {
	// Если событие клиента является актуальным
	if(this->isActual(eid))
		// Выполняем получение режима обнаружения MTU для клиента
		return engine::mtu::discover::get(eid, engine::io::family(eid));
	// Возвращаем значение по умолчанию
	return event::mtu_discover_t::NONE;
}
/**
 * @brief Метод установки режима обнаружения максимального размера пакета (MTU)
 *
 * @param eid  идентификатор события клиента
 * @param mode режим обнаружения максимального размера пакета (MTU)
 * @return     результат работы функции
 *
 */
bool awh::unit::Client::setMaximumTransmissionUnitDiscover(const event::id_t eid, const event::mtu_discover_t mode) const noexcept {
	// Если событие клиента является актуальным
	if(this->isActual(eid))
		// Выполняем установку режима обнаружения MTU для клиента
		return engine::mtu::discover::set(eid, engine::io::family(eid), mode);
	// Возвращаем значение по умолчанию
	return false;
}
/**
 * @brief Метод активации/деактивации мультикаст-группы
 *
 * @param eid    идентификатор события клиента
 * @param mode   режим активации/деактивации
 * @param group  мультикаст-группа для активации/деактивации
 * @param source адрес сетевого интерфейса с которого выполняется подписка
 * @param port   порт мультикаст-группы с которого выполняется подписка
 * @return       результат выполнения установки
 *
 */
bool awh::unit::Client::membership(const event::id_t eid, const event::mode_t mode, string_view group, string_view source, const uint16_t port) noexcept {
	// Если событие клиента является актуальным
	if(this->isActual(eid))
		// Выполняем активацию/деактивацию мультикаст-группы для клиента
		return engine::multicast::membership(eid, mode, group, source, port);
	// Возвращаем значение по умолчанию
	return false;
}
/**
 * @brief Метод активации/деактивации мультикаст-группы
 *
 * @param eid    идентификатор события клиента
 * @param mode   режим активации/деактивации
 * @param group  мультикаст-группа для активации/деактивации
 * @param source адрес сетевого интерфейса с которого выполняется подписка
 * @param port   порт мультикаст-группы с которого выполняется подписка
 * @return       результат выполнения установки
 *
 */
bool awh::unit::Client::membership(const event::id_t eid, const event::mode_t mode, const net::addr_t * group, const net::addr_t * source, const uint16_t port) noexcept {
	// Если событие клиента является актуальным
	if(this->isActual(eid))
		// Выполняем активацию/деактивацию мультикаст-группы для клиента
		return engine::multicast::membership(eid, mode, group, source, port);
	// Возвращаем значение по умолчанию
	return false;
}
/**
 * @brief Метод остановки клиента
 *
 */
void awh::unit::Client::stop() noexcept {
	// Если работа юнита запущена
	if(this->working())
		// Выполняем остановку работы основного юнита
		unit_t::stop();
}
/**
 * @brief Метод запуска клиента
 *
 */
void awh::unit::Client::start() noexcept {
	// Если работа юнита ещё не запущена
	if(!this->working()){
		// Выполняем получение идентификатора функции обратного вызова
		const callback_t::id_t fid = this->_callback.id("status");
		// Если функция обратного вызова установлена
		if(this->_callback.is(fid))
			// Выполняем получение функции обратного вызова
			this->_callback.set(fid, this->_callback.id("client_status"), this->_callback);
		// Устанавливаем функцию обратного вызова на запуск системы
		this->_callback.on <void (const event::status_t)> (fid, static_cast <void (client_t::*)(const event::status_t)> (&client_t::launch), this, _1);
		// Выполняем запуск работы основного юнита
		unit_t::start();
	}
}
/**
 * @brief Метод установки функций обратного вызова
 *
 * @param callback функции обратного вызова
 *
 */
void awh::unit::Client::callback(const callback_t & callback) noexcept {
	// Устанавливаем функцию обратного вызова для родительского юнита
	unit_t::callback(callback);
	// Выполняем установку функции обратного вызова при получении данных от удалённого узла
	this->_callback.set("read", callback);
	// Выполняем установку функции обратного вызова при отправке данных удалённому узлу
	this->_callback.set("write", callback);
	// Выполняем установку функции обратного вызова при получении состояния клиента
	this->_callback.set("state", callback);
	// Выполняем установку функции обратного вызова при получении события неотправленных данных
	this->_callback.set("spool", callback);
	// Выполняем установку функции обратного вызова на событие изменения статуса клиента
	this->_callback.set("status", callback);
	// Выполняем установку функции обратного вызова при обработке действий клиента
	this->_callback.set("action", callback);
	// Выполняем установку функции обратного вызова при получении информационных метаданных о дейтаграммном пакете
	this->_callback.set("traffic", callback);
	// Выполняем установку функции обратного вызова при подключении клиента к удалённому узлу
	this->_callback.set("connect", callback);
	// Выполняем установку функции обратного вызова на событие истечения таймаута клиента
	this->_callback.set("timeout", callback);
	// Выполняем установку функции обратного вызова при получении событий доступности/недоступности очереди исходящих данных клиента
	this->_callback.set("available", callback);
}
/**
 * @brief Метод уничтожения события клиента
 *
 * @param eid идентификатор события для уничтожения
 *
 */
void awh::unit::Client::destroy(const event::id_t eid) noexcept {
	// Удаляем событие клиента
	engine::io::destroy(eid);
	// Если в списке событий клиента есть события
	if(!this->_events.empty()){
		// Выполняем поиск идентификатора события клиента в списке событий клиента
		auto i = this->_events.find(eid);
		// Если идентификатор события клиента найден в списке событий клиента
		if(i != this->_events.end())
			// Удаляем идентификатор события клиента из списка событий клиента
			this->_events.erase(i);
	}
}
/**
 * @brief Метод получения идентификатора клиента для выполнения запросов к серверу
 *
 * @param family   семейство адресов
 * @param type     тип события
 * @param protocol протокол события
 * @return         идентификатор созданного клиента
 *
 */
awh::event::id_t awh::unit::Client::issue(const event::family_t family, const event::type_t type, const event::protocol_t protocol) noexcept {
	// Переменная результата
	event::id_t result = 0;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Добавляем новое событие клиента
		result = engine::io::event(event::node_t::CLIENT, family, type, protocol);
		// Если событие клиента успешно создано
		if(result > 0){
			// Сокет клиента неблокирующий: pull шлёт синхронно из цикла событий, блокирующий сокет остановил бы цикл при полном буфере
			engine::options::set(result, event::options::NO_IO_BLOCK | event::options::NO_SIGILL | event::options::NO_SIGPIPE | event::options::CLOSE_ON_EXEC);
			// Устанавливаем функцию обратного вызова на событие записи данных
			engine::io::on(result, static_cast <engine::callback::write_t> (std::bind(&client_t::write, this, _1, _2)));
			// Устанавливаем функцию обратного вызова на событие чтения данных
			engine::io::on(result, static_cast <engine::callback::read_t> (std::bind(&client_t::read, this, _1, _2, _3)));
			/**
			 * Приём сообщений SCTP с метаданными собирается лишь на системах с нативным SCTP
			 */
			#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)
				// Если событие клиента работает по протоколу SCTP
				if(protocol == event::protocol_t::SCTP)
					// Подписываемся на приём сообщений SCTP вместе с метаданными
					engine::sctp::on(result, static_cast <engine::callback::sctp::message_t> (std::bind(&client_t::message, this, _1, _2, _3, _4)));
			#endif
			// Устанавливаем функцию обратного вызова на событие изменения действий клиента
			engine::io::on(result, static_cast <engine::callback::event_t> (std::bind(&client_t::action, this, _1, _2)));
			// Устанавливаем функцию обратного вызова на событие изменения статуса клиента
			engine::io::on(result, static_cast <engine::callback::status_t> (std::bind(&client_t::status, this, _1, _2)));
			// Устанавливаем функцию обратного вызова на событие получения информационных метаданных о дейтаграммном пакете
			engine::io::on(result, static_cast <engine::callback::traffic_t> (std::bind(&client_t::traffic, this, _1, _2)));
			// Устанавливаем функцию обратного вызова на событие получения ошибок
			engine::io::on(result, static_cast <engine::callback::error_t> (std::bind(&client_t::error, this, _1, _2, _3)));
			// Устанавливаем функцию обратного вызова на событие истечения таймаута клиента
			engine::io::on(result, static_cast <engine::callback::timeout_t> (std::bind(&client_t::timeout, this, _1, _2, _3)));
			// Устанавливаем функцию обратного вызова на событие неотправленных данных клиента
			engine::io::on(result, static_cast <engine::callback::spool_t> (std::bind(&client_t::spool, this, _1, _2, _3, _4)));
			// Устанавливаем функцию обратного вызова на событие доступности/недоступности очереди исходящих данных клиента
			engine::io::on(result, static_cast <engine::callback::available_t> (std::bind(&client_t::available, this, _1, _2, _3)));
			// Устанавливаем функцию обратного вызова на событие подключения клиента к удалённому узлу
			engine::io::on(result, static_cast <engine::callback::connect_t> (std::bind(static_cast <void (client_t::*)(const event::id_t, const bool)> (&client_t::connect), this, _1, _2)));
			// Добавляем идентификатор события клиента в список событий клиента
			this->_events.emplace(result);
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
			log::debug("%s", __PRETTY_FUNCTION__, {static_cast <uint16_t> (family), static_cast <uint16_t> (type), static_cast <uint16_t> (protocol)}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
	// Возвращаем результат
	return result;
}
/**
 * @brief Конструктор
 *
 */
awh::unit::Client::Client() noexcept : unit_t() {}
/**
 * @brief Деструктор
 *
 */
awh::unit::Client::~Client() noexcept {
	// Если в списке событий клиента есть события
	if(!this->_events.empty()){
		// Копируем список событий клиента для безопасного удаления событий клиента во время итерации
		auto events = this->_events;
		/**
		 * Выполняем удаление всех событий клиента
		 */
		for(const auto & eid : events){
			// Снимаем функцию обратного вызова на событие чтения данных
			engine::io::on(eid, static_cast <engine::callback::read_t> (nullptr));
			// Снимаем функцию обратного вызова на событие получения ошибок
			engine::io::on(eid, static_cast <engine::callback::error_t> (nullptr));
			// Снимаем функцию обратного вызова на событие неотправленных данных клиента
			engine::io::on(eid, static_cast <engine::callback::spool_t> (nullptr));
			// Снимаем функцию обратного вызова на событие изменения действий клиента
			engine::io::on(eid, static_cast <engine::callback::event_t> (nullptr));
			// Снимаем функцию обратного вызова на событие записи данных
			engine::io::on(eid, static_cast <engine::callback::write_t> (nullptr));
			// Снимаем функцию обратного вызова на событие изменения статуса клиента
			engine::io::on(eid, static_cast <engine::callback::status_t> (nullptr));
			// Снимаем функцию обратного вызова на событие получения информационных метаданных о дейтаграммном пакете
			engine::io::on(eid, static_cast <engine::callback::traffic_t> (nullptr));
			// Снимаем функцию обратного вызова на событие истечения таймаута клиента
			engine::io::on(eid, static_cast <engine::callback::timeout_t> (nullptr));
			// Снимаем функцию обратного вызова на событие подключения клиента к удалённому узлу
			engine::io::on(eid, static_cast <engine::callback::connect_t> (nullptr));
			// Снимаем функцию обратного вызова на событие доступности/недоступности очереди исходящих данных клиента
			engine::io::on(eid, static_cast <engine::callback::available_t> (nullptr));
			/**
			 * Приём сообщений SCTP с метаданными собирается лишь на системах с нативным SCTP
			 */
			#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)
				// Если событие клиента работает по протоколу SCTP
				if(engine::io::protocol(eid) == event::protocol_t::SCTP)
					// Снимаем подписку на приём сообщений SCTP: отклик указывает на этот разрушаемый клиент
					engine::sctp::on(eid, static_cast <engine::callback::sctp::message_t> (nullptr));
			#endif
			// Удаляем событие клиента
			engine::io::destroy(eid);
		}
	}
}

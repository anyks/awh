/**
 * @file dot.cpp
 * @date 2026-12-26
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
 * @brief Реализация DNS over TLS (RFC 7858) для DNS-резолвера — пул защищённых
 *        соединений, кадрирование DNS-пакетов и обработка рукопожатия TLS
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартный заголовочный файл
 */
#include <algorithm>

/**
 * Подключаем заголовочный файл проекта
 */
#include "../../../include/sys/macro/lib.hpp"

/**
 * Подключаем внутренний заголовочный файл модуля
 */
#include "internal.hpp"

/**
 * Используем стандартное пространство имён
 */
using namespace std;

/**
 * Внутренние служебные средства модуля
 */
namespace {
	/**
	 * @brief Функция поиска системного файла доверенных центров сертификации
	 *
	 * @return путь к файлу доверенных центров либо пустая строка
	 *
	 */
	static __AWH_INLINE__ string __awh_ca_bundle__() noexcept {
		// Кандидаты путей доверенных центров сертификации
		const vector <string> candidates = {AWH_TLS_CA_FILES};
		/**
		 * Перебираем пути доверенных центров
		 */
		for(const auto & path : candidates){
			// Тип файла или каталога доверенных центров с учётом символьных ссылок
			const fs::type_t type = fs::type(path, false);
			// Если файл или каталог доверенных центров существует — выводим его путь
			if((type == fs::type_t::FILE) || (type == fs::type_t::DIR))
				// Выводим найденный путь
				return path;
		}
		/**
		 * Для операционной системы MS Windows
		 */
		#if defined(_WIN32) || defined(_WIN64)
			// Значение переменной PATH для поиска поставки MSYS2
			const char * env = ::getenv("PATH");
			// Если переменная PATH задана
			if(env != nullptr){
				// Элементы переменной PATH
				vector <string> items;
				// Разделяем PATH по разделителю Windows
				fmk::split(string(env), ";", items);
				/**
				 * Перебираем элементы PATH
				 */
				for(auto & item : items){
					// Убираем пробелы по краям элемента PATH
					fmk::transform(item, fmk::transform_t::TRIM);
					// Приводим элемент PATH к нижнему регистру
					string lower(item);
					// Переводим буквы элемента PATH в нижний регистр
					fmk::transform(lower, fmk::transform_t::LOWER_CASE);
					// Префикс поставки MSYS2 из элемента PATH
					string prefix = "";
					// Если элемент указывает на каталог bin поставки mingw64
					if((lower.size() > 12) && (lower.substr(lower.size() - 12) == "\\mingw64\\bin"))
						// Вычисляем префикс поставки mingw64
						prefix = item.substr(0, (item.size() - 4));
					// Если элемент указывает на каталог bin поставки usr
					else if((lower.size() > 8) && (lower.substr(lower.size() - 8) == "\\usr\\bin"))
						// Вычисляем префикс поставки usr
						prefix = item.substr(0, (item.size() - 4));
					// Если префикс поставки определён
					if(!prefix.empty()){
						// Путь к файлу доверенных центров mingw64
						string path = (prefix + "\\etc\\ssl\\certs\\ca-bundle.crt");
						// Если файл доверенных центров существует
						if(fs::type(path, false) == fs::type_t::FILE)
							// Возвращаем найденный путь
							return path;
						// Путь к файлу доверенных центров usr
						path.assign(prefix).append("\\ssl\\certs\\ca-bundle.crt");
						// Если файл доверенных центров существует
						if(fs::type(path, false) == fs::type_t::FILE)
							// Возвращаем найденный путь
							return path;
					}
				}
			}
		#endif
		// Возвращаем пустой путь
		return "";
	}
	/**
	 * @brief Функция загрузки сертификатов доверенных центров из файла или каталога
	 *
	 * @param cts  идентификатор шаблона контекста безопасности TLS
	 * @param path путь к файлу или каталогу доверенных центров
	 *
	 */
	static __AWH_INLINE__ void __awh_ca_load__(const tls::coder::id_t cts, const string & path) noexcept {
		// Тип файла или каталога доверенных центров с учётом символьных ссылок
		const fs::type_t type = fs::type(path, false);
		// Если передан файл доверенных центров
		if(type == fs::type_t::FILE)
			// Загружаем файл доверенных центров сертификации
			tls::coder::certificate::ca(cts, path);
		// Если передан каталог доверенных центров
		else if(type == fs::type_t::DIR) {
			// Обходим файлы каталога доверенных центров
			fs::walkdir(path, "pem", false, [cts](const fs::type_t fileType, const string_view file) noexcept -> bool {
				// Если найден файл сертификата
				if(fileType == fs::type_t::FILE)
					// Загружаем сертификат доверенного центра
					tls::coder::certificate::ca(cts, file);
				// Продолжаем обход каталога
				return true;
			});
		// Иначе передаём путь в TLS как есть для диагностики отказа
		} else tls::coder::certificate::ca(cts, path);
	}
	/**
	 * @brief Функция снятия откликов и удаления события резолвера
	 *
	 * @param eid идентификатор события резолвера
	 *
	 */
	static __AWH_INLINE__ void __awh_clear_event__(const event::id_t eid) noexcept {
		// Снимаем отклик чтения данных
		engine::io::on(eid, static_cast <engine::callback::read_t> (nullptr));
		// Снимаем отклик ошибки события
		engine::io::on(eid, static_cast <engine::callback::error_t> (nullptr));
		// Снимаем отклик события закрытия соединения
		engine::io::on(eid, static_cast <engine::callback::event_t> (nullptr));
		// Снимаем отклик выдачи шифротекста
		engine::io::on(eid, static_cast <engine::callback::source_t> (nullptr));
		// Снимаем отклик таймаута события
		engine::io::on(eid, static_cast <engine::callback::timeout_t> (nullptr));
		// Снимаем отклик подключения события
		engine::io::on(eid, static_cast <engine::callback::connect_t> (nullptr));
		// Удаляем событие резолвера из движка
		engine::io::destroy(eid);
	}
};

/**
 * @brief Метод разбора расшифрованных кадров DoT
 *
 * @param slot состояние соединения
 *
 */
void awh::unit::DNS::Secure::parse(slot_t & slot) noexcept {
	/**
	 * Перебираем законченные кадры DoT
	 */
	while(slot.rx.size() >= 2){
		// Длина очередного DNS-сообщения
		const size_t length = ((static_cast <size_t> (slot.rx[0]) << 8) | slot.rx[1]);
		// Если длина кадра нулевая — отказываем
		if(length == 0){
			// Завершаем привязанный DNS-запрос отказом
			this->fail(slot.eid, event::error_t::CONNECTION_FAIL, "DNS TLS empty frame");
			// Завершаем разбор
			return;
		}
		// Если кадр ещё не принят целиком — ждём остаток
		if(slot.rx.size() < (length + 2))
			// Завершаем разбор до следующего чтения
			return;
		// Копируем DNS-сообщение из кадра
		vector <uint8_t> message(slot.rx.begin() + 2, (slot.rx.begin() + 2 + length));
		// Удаляем разобранный кадр из накопителя
		slot.rx.erase(slot.rx.begin(), (slot.rx.begin() + 2 + length));
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Выводим входящий DNS-ответ DoT в стандартный поток вывода
			this->debugDot("RESPONSE", slot.eid, message.data(), message.size());
		#endif
		// Передаём DNS-сообщение общему обработчику резолвера
		this->_dns->response(slot.eid, message.data(), message.size());
	}
}
/**
 * @brief Метод создания контекстов TLS для соединения
 *
 * @param slot состояние соединения
 * @return     результат создания контекстов TLS
 *
 */
bool awh::unit::DNS::Secure::createTLS(slot_t & slot) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Сбрасываем причину отказа конфигурации TLS
		slot.error.clear();
		// Создаём шаблон контекста безопасности клиента TCP
		const tls::coder::id_t cts = tls::coder::io::context(event::node_t::CLIENT, event::protocol_t::TCP);
		// Если шаблон контекста безопасности не создан
		if(cts == 0)
			// Возвращаем отказ
			return false;
		// Если имя сервера задано
		if(!this->_dns->_resolver.serverName.empty())
			// Устанавливаем имя сервера для SNI и проверки сертификата
			tls::coder::sni::set(cts, this->_dns->_resolver.serverName);
		// Если выбран протокол DoH — объявляем прикладной протокол HTTP/2
		if(this->_dns->_resolver.protocol == DNS::protocol_t::DOH)
			// Устанавливаем прикладной протокол HTTP/2
			tls::coder::alpn::set(cts, {tls::coder::alpn_t{0, "h2"}});
		// Путь к файлу доверенных центров сертификации
		string capath = this->_dns->_resolver.cafile;
		// Если файл доверенных центров не задан — ищем системный
		if(capath.empty())
			// Ищем системный файл доверенных центров
			capath = ::__awh_ca_bundle__();
		// Если файл доверенных центров найден
		if(!capath.empty())
			// Загружаем доверенные центры сертификации
			::__awh_ca_load__(cts, capath);
		// Если включены GREASE-значения
		if(this->_dns->_resolver.grease)
			// Включаем GREASE-значения в рукопожатие TLS
			tls::coder::grease::set(cts, event::mode_t::ENABLED);
		// Если заданы алгоритмы сжатия цепочки сертификатов
		if(!this->_dns->_resolver.compressors.empty())
			// Устанавливаем алгоритмы сжатия цепочки сертификатов
			tls::coder::compressors::set(cts, this->_dns->_resolver.compressors);
		// Если включена OCSP-сшивка
		if(this->_dns->_resolver.ocsp)
			// Включаем запрос и проверку OCSP-сшивки
			tls::coder::ocsp::enable(cts);
		// Если задан перечень конфигураций ECH
		if(!this->_dns->_resolver.ech.empty() && !tls::coder::ech::set(cts, this->_dns->_resolver.ech)){
			// Удаляем шаблон контекста безопасности
			tls::coder::io::destroy(cts);
			// Запоминаем причину отказа конфигурации ECH
			slot.error.assign("Invalid ECH configuration");
			// Возвращаем отказ
			return false;
		}
		// Создаём транспортный контекст безопасности TLS
		const tls::coder::id_t ctl = tls::coder::io::transport(cts);
		// Если транспортный контекст не создан
		if(ctl == 0){
			// Удаляем шаблон контекста безопасности
			tls::coder::io::destroy(cts);
			// Возвращаем отказ
			return false;
		}
		// Запоминаем идентификаторы контекстов TLS
		slot.cts = cts;
		// Запоминаем транспортный контекст TLS
		slot.ctl = ctl;
		// Идентификатор события соединения
		const event::id_t eid = slot.eid;
		// Регистрируем отклик состояния TLS
		tls::coder::io::on(ctl, static_cast <tls::coder::state_callback_t> ([this, eid](const tls::coder::id_t, const tls::coder::state_t state) noexcept {
			// Обрабатываем состояние TLS
			this->stateTLS(eid, state);
		}));
		// Регистрируем отклик ошибки TLS
		tls::coder::io::on(ctl, static_cast <tls::coder::error_callback_t> ([this, eid](const tls::coder::id_t, const tls::coder::error_t error, const string & message) noexcept {
			// Обрабатываем ошибку TLS
			this->errorTLS(eid, error, message);
		}));
		// Регистрируем отклик данных TLS
		tls::coder::io::on(ctl, static_cast <tls::coder::read_callback_t> ([this, eid](const tls::coder::id_t, const tls::coder::event_t event, const uint8_t * data, const size_t size) noexcept {
			// Обрабатываем данные TLS
			this->readTLS(eid, event, data, size);
		}));
		// Если выбран протокол DoH — создаём парсер HTTP/2 соединения
		if((this->_dns->_resolver.protocol == DNS::protocol_t::DOH) && !this->createHTTP2(slot)){
			// Освобождаем контексты TLS соединения
			this->destroyTLS(slot);
			// Возвращаем отказ
			return false;
		}
		// Возвращаем успешный результат
		return true;
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {slot.eid}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
	// Возвращаем отказ
	return false;
}
/**
 * @brief Метод освобождения контекстов TLS соединения
 *
 * @param slot состояние соединения
 *
 */
void awh::unit::DNS::Secure::destroyTLS(slot_t & slot) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Освобождаем парсер HTTP/2 соединения
		this->destroyHTTP2(slot);
		// Если транспортный контекст TLS установлен
		if(slot.ctl > 0){
			// Снимаем отклик данных TLS
			tls::coder::io::on(slot.ctl, static_cast <tls::coder::read_callback_t> (nullptr));
			// Снимаем отклик состояния TLS
			tls::coder::io::on(slot.ctl, static_cast <tls::coder::state_callback_t> (nullptr));
			// Снимаем отклик ошибки TLS
			tls::coder::io::on(slot.ctl, static_cast <tls::coder::error_callback_t> (nullptr));
			// Удаляем транспортный контекст TLS
			tls::coder::io::destroy(slot.ctl);
			// Сбрасываем транспортный контекст TLS
			slot.ctl = 0;
		}
		// Если шаблон контекста безопасности установлен
		if(slot.cts > 0){
			// Удаляем шаблон контекста безопасности
			tls::coder::io::destroy(slot.cts);
			// Сбрасываем шаблон контекста безопасности
			slot.cts = 0;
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
			log::debug("%s", __PRETTY_FUNCTION__, {slot.eid}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
}
/**
 * @brief Метод постановки шифротекста TLS в очередь отправки
 *
 * @param slot состояние соединения
 * @param data данные шифротекста TLS
 * @param size размер шифротекста TLS
 *
 */
void awh::unit::DNS::Secure::enqueue(slot_t & slot, const uint8_t * data, const size_t size) noexcept {
	// Если выданный сетевому движку шифротекст отправлен целиком
	if(slot.offset >= slot.tx.size()){
		// Сбрасываем позицию чтения шифротекста
		slot.offset = 0;
		// Освобождаем буфер шифротекста
		slot.tx.clear();
	// Иначе удаляем уже отправленную часть шифротекста
	} else if(slot.offset > 0) {
		// Удаляем отправленную часть шифротекста
		slot.tx.erase(slot.tx.begin(), (slot.tx.begin() + slot.offset));
		// Сбрасываем позицию чтения шифротекста
		slot.offset = 0;
	}
	// Дописываем новый шифротекст в хвост очереди отправки
	slot.tx.insert(slot.tx.end(), data, (data + size));
	// Запускаем вытягивание шифротекста сетевым движком
	engine::io::send(slot.eid, nullptr, 0);
}
/**
 * @brief Метод отложенной отправки ожидающего DNS-пакета
 *
 * @param eid идентификатор события резолвера
 *
 */
void awh::unit::DNS::Secure::deferred(const event::id_t eid) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ищем состояние соединения события
		auto slotIt = this->_slots.find(eid);
		// Если состояние соединения не найдено — выходим
		if(slotIt == this->_slots.end())
			// Завершаем обработку
			return;
		// Ссылка на состояние соединения
		slot_t & slot = slotIt->second;
		// Снимаем признак запланированной отправки
		slot.scheduled = false;
		// Если соединение готово, есть отложенный DNS-запрос и чтение завершено
		if((slot.phase == phase_t::READY) && !slot.pending.empty() && !slot.reading){
			// Если выбран протокол DoH
			if(this->_dns->_resolver.protocol == DNS::protocol_t::DOH){
				// Извлекаем отложенный DNS-запрос
				vector <uint8_t> request = ::move(slot.pending);
				// Очищаем отложенный DNS-запрос
				slot.pending.clear();
				// Отправляем DNS-запрос методом POST поверх HTTP/2
				if(!this->sendHTTP2(slot, request.data(), request.size()))
					// Планируем отказ соединения
					this->abortHTTP2(eid, "DNS DoH request failed");
			// Иначе извлекаем отложенный кадр DoT
			} else {
				// Извлекаем отложенный кадр DoT
				vector <uint8_t> frame = ::move(slot.pending);
				// Очищаем отложенный кадр
				slot.pending.clear();
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Если кадр DoT содержит DNS-сообщение
					if(frame.size() > 2)
						// Выводим исходящий DNS-запрос DoT в стандартный поток вывода
						this->debugDot("REQUEST", eid, (frame.data() + 2), (frame.size() - 2));
				#endif
				// Шифруем и отправляем отложенный кадр
				if(!tls::coder::io::encrypt(slot.ctl, frame.data(), frame.size()))
					// Завершаем привязанный DNS-запрос отказом
					this->fail(eid, event::error_t::CONNECTION_FAIL, "DNS TLS encryption failed");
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
}
/**
 * @brief Метод планирования отложенной отправки DNS-пакета
 *
 * @param eid идентификатор события резолвера
 *
 */
void awh::unit::DNS::Secure::schedule(const event::id_t eid) noexcept {
	// Ищем состояние соединения события
	auto slotIt = this->_slots.find(eid);
	// Если состояние соединения не найдено — выходим
	if(slotIt == this->_slots.end())
		// Завершаем обработку
		return;
	// Если отправка уже запланирована — выходим
	if(slotIt->second.scheduled)
		// Завершаем обработку
		return;
	// Отмечаем запланированную отправку
	slotIt->second.scheduled = true;
	// Планируем отправку кадра на следующий оборот цикла событий
	unit::post([this, eid]() noexcept {
		// Отправляем отложенный кадр после завершения оборота
		this->deferred(eid);
	});
}
/**
 * @brief Метод обработки закрытия соединения события
 *
 * @param eid идентификатор события резолвера
 *
 */
void awh::unit::DNS::Secure::closed(const event::id_t eid) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ищем состояние соединения события
		auto slotIt = this->_slots.find(eid);
		// Если состояние соединения не найдено — выходим
		if(slotIt == this->_slots.end())
			// Завершаем обработку
			return;
		// Пересоздаём соединение пула для последующих запросов
		this->restart(eid, true);
		// Завершаем привязанный DNS-запрос отказом
		this->fail(eid, event::error_t::CONNECTION_FAIL, "DNS TLS connection closed");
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
}
/**
 * @brief Метод обработки подключения TCP
 *
 * @param eid идентификатор события резолвера
 * @param ok  результат подключения
 *
 */
void awh::unit::DNS::Secure::connected(const event::id_t eid, const bool ok) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ищем состояние соединения события
		auto slotIt = this->_slots.find(eid);
		// Если состояние соединения не найдено — выходим
		if(slotIt == this->_slots.end())
			// Завершаем обработку
			return;
		// Ссылка на состояние соединения
		slot_t & slot = slotIt->second;
		// Если подключение не выполнено
		if(!ok){
			// Завершаем привязанный DNS-запрос отказом
			this->fail(eid, event::error_t::CONNECTION_FAIL, "DNS TLS connection failed");
			// Завершаем обработку
			return;
		}
		// Устанавливаем фазу рукопожатия
		slot.phase = phase_t::HANDSHAKING;
		// Запускаем рукопожатие TLS
		if(!tls::coder::io::handshake(slot.ctl))
			// Завершаем привязанный DNS-запрос отказом
			this->fail(eid, event::error_t::CONNECTION_FAIL, "DNS TLS handshake failed");
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {eid, ok}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
}
/**
 * @brief Метод выдачи шифротекста TLS сетевому движку
 *
 * @param eid  идентификатор события резолвера
 * @param data адрес указателя на буфер выдачи
 * @param size ёмкость запроса на входе и размер выдачи на выходе
 * @return     признак продолжения выдачи
 *
 */
bool awh::unit::DNS::Secure::source(const event::id_t eid, const uint8_t ** data, size_t & size) noexcept {
	// Ищем состояние соединения события
	auto slotIt = this->_slots.find(eid);
	// Если состояние соединения не найдено
	if(slotIt == this->_slots.end()){
		// Выдаваемых данных нет
		size = 0;
		// Возвращаем отказ
		return false;
	}
	// Ссылка на состояние соединения
	slot_t & slot = slotIt->second;
	// Если ожидающего отправки шифротекста больше нет
	if(slot.offset >= slot.tx.size()){
		// Выдаваемых данных нет
		size = 0;
		// Возвращаем отказ
		return false;
	}
	// Вычисляем размер очередной порции шифротекста
	const size_t actual = ((size < (slot.tx.size() - slot.offset)) ? size : (slot.tx.size() - slot.offset));
	// Выдаём буфер очередной порции шифротекста
	(* data) = (slot.tx.data() + slot.offset);
	// Выдаём размер порции шифротекста
	size = actual;
	// Сдвигаем позицию выданного шифротекста
	slot.offset += actual;
	// Возвращаем продолжение выдачи
	return true;
}
/**
 * @brief Метод обработки чтения шифротекста TLS
 *
 * @param eid  идентификатор события резолвера
 * @param data данные шифротекста TLS
 * @param size размер шифротекста TLS
 *
 */
void awh::unit::DNS::Secure::read(const event::id_t eid, const uint8_t * data, const size_t size) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ищем состояние соединения события
		auto slotIt = this->_slots.find(eid);
		// Если состояние соединения не найдено — выходим
		if(slotIt == this->_slots.end())
			// Завершаем обработку
			return;
		// Ссылка на состояние соединения
		slot_t & slot = slotIt->second;
		// Если транспортный контекст TLS отсутствует — выходим
		if(slot.ctl == 0)
			// Завершаем обработку
			return;
		// Отмечаем обработку чтения шифротекста
		slot.reading = true;
		// Расшифровываем поступивший шифротекст TLS
		const bool decrypted = tls::coder::io::decrypt(slot.ctl, data, size);
		// Снимаем признак обработки чтения шифротекста
		slot.reading = false;
		// Если расшифровка не выполнена
		if(!decrypted)
			// Завершаем привязанный DNS-запрос отказом
			this->fail(eid, event::error_t::CONNECTION_FAIL, "DNS TLS decryption failed");
		// Если расшифровка выполнена
		else {
			// Если выбран протокол DoH
			if(this->_dns->_resolver.protocol == DNS::protocol_t::DOH){
				// Отправляем накопленные исходящие кадры HTTP/2
				this->flushHTTP2(eid);
				// Ищем состояние соединения события
				auto current = this->_slots.find(eid);
				// Если соединение найдено и ожидает ответа активного потока
				if((current != this->_slots.end()) && !current->second.failing && (current->second.stream != 0))
					// Продолжаем прерванное чтением ожидание ответа
					engine::timer::rearm(eid, event::action_t::READ);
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
			log::debug("%s", __PRETTY_FUNCTION__, {eid, data, size}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
}
/**
 * @brief Метод отказа привязанного к событию DNS-запроса
 *
 * @param eid         идентификатор события резолвера
 * @param error       код ошибки
 * @param description описание ошибки
 *
 */
void awh::unit::DNS::Secure::fail(const event::id_t eid, const event::error_t error, const string & description) noexcept {
	// Ищем состояние соединения события
	auto slotIt = this->_slots.find(eid);
	// Если состояние соединения найдено
	if(slotIt != this->_slots.end()){
		// Ссылка на состояние соединения
		slot_t & slot = slotIt->second;
		// Сбрасываем состояние протокола HTTP/2
		slot.stream = 0;
		// Сбрасываем код состояния HTTP-ответа
		slot.status = 0;
		// Сбрасываем позицию выданного шифротекста
		slot.offset = 0;
		// Очищаем накопитель расшифрованных октетов
		slot.rx.clear();
		// Очищаем очередь шифротекста
		slot.tx.clear();
		// Очищаем отложенный DNS-пакет
		slot.pending.clear();
		// Очищаем очередь исходящих кадров HTTP/2
		slot.httpOut.clear();
		// Сбрасываем тип содержимого HTTP-ответа
		slot.contentType.clear();
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Очищаем накопленные заголовки ответа
			slot.debugHeaders.clear();
		#endif
		// Сбрасываем признак запланированного отказа HTTP/2
		slot.failing = false;
		// Сбрасываем признак отправленной преамбулы HTTP/2
		slot.http2Started = false;
		// Устанавливаем фазу простоя
		slot.phase = phase_t::IDLE;
	}
	// Завершаем привязанный DNS-запрос отказом в резолвере
	this->_dns->failTransfer(eid, error, description);
}
/**
 * @brief Метод обработки ошибки события резолвера
 *
 * @param eid         идентификатор события резолвера
 * @param error       код ошибки события
 * @param description описание ошибки события
 *
 */
void awh::unit::DNS::Secure::error(const event::id_t eid, const event::error_t error, const string & description) noexcept {
	// Завершаем привязанный DNS-запрос отказом
	this->fail(eid, error, description);
}
/**
 * @brief Метод обработки состояния TLS
 *
 * @param eid   идентификатор события резолвера
 * @param state новое состояние TLS
 *
 */
void awh::unit::DNS::Secure::stateTLS(const event::id_t eid, const tls::coder::state_t state) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ищем состояние соединения события
		auto slotIt = this->_slots.find(eid);
		// Если состояние соединения не найдено — выходим
		if(slotIt == this->_slots.end())
			// Завершаем обработку
			return;
		// Ссылка на состояние соединения
		slot_t & slot = slotIt->second;
		/**
		 * Определяем состояние TLS
		 */
		switch(static_cast <uint8_t> (state)){
			// Если рукопожатие TLS завершено успешно
			case static_cast <uint8_t> (tls::coder::state_t::HANDSHAKED): {
				// Устанавливаем готовность соединения к обмену
				slot.phase = phase_t::READY;
				// Если ожидается отправка отложенного DNS-пакета
				if(!slot.pending.empty())
					// Планируем отложенную отправку кадра после чтения TLS
					this->schedule(eid);
			} break;
			// Если рукопожатие TLS завершилось отказом
			case static_cast <uint8_t> (tls::coder::state_t::FAILED):
			case static_cast <uint8_t> (tls::coder::state_t::HANDSHAKE_FAILED):
				// Завершаем привязанный DNS-запрос отказом
				this->fail(eid, event::error_t::CONNECTION_FAIL, "DNS TLS handshake failed");
			break;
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
			log::debug("%s", __PRETTY_FUNCTION__, {eid, static_cast <uint16_t> (state)}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
}
/**
 * @brief Метод обработки ошибки TLS
 *
 * @param eid     идентификатор события резолвера
 * @param error   код ошибки TLS
 * @param message описание ошибки TLS
 *
 */
void awh::unit::DNS::Secure::errorTLS(const event::id_t eid, const tls::coder::error_t, const string & message) noexcept {
	// Завершаем привязанный DNS-запрос отказом
	this->fail(eid, event::error_t::CONNECTION_FAIL, message);
}
/**
 * @brief Метод обработки данных TLS
 *
 * @param eid   идентификатор события резолвера
 * @param event тип события TLS
 * @param data  буфер данных TLS
 * @param size  размер данных TLS
 *
 */
void awh::unit::DNS::Secure::readTLS(const event::id_t eid, const tls::coder::event_t event, const uint8_t * data, const size_t size) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ищем состояние соединения события
		auto slotIt = this->_slots.find(eid);
		// Если состояние соединения не найдено — выходим
		if(slotIt == this->_slots.end())
			// Завершаем обработку
			return;
		// Ссылка на состояние соединения
		slot_t & slot = slotIt->second;
		// Если данных нет — выходим
		if((data == nullptr) || (size == 0))
			// Завершаем обработку
			return;
		/**
		 * Определяем событие TLS
		 */
		switch(static_cast <uint8_t> (event)){
			// Если данные зашифрованы TLS
			case static_cast <uint8_t> (tls::coder::event_t::ENCRYPTION):
				// Ставим шифротекст в очередь отправки
				this->enqueue(slot, data, size);
			break;
			// Если данные расшифрованы TLS
			case static_cast <uint8_t> (tls::coder::event_t::DECRYPTION):
				// Если выбран протокол DoH — передаём октеты парсеру HTTP/2
				if(this->_dns->_resolver.protocol == DNS::protocol_t::DOH){
					// Разбираем ответ HTTP/2
					this->parseHTTP2(eid, data, size);
					// Завершаем обработку
					break;
				}
				// Проверяем предельный размер накопителя ответа
				if((slot.rx.size() + size) > 0x20000){
					// Завершаем привязанный DNS-запрос отказом
					this->fail(eid, event::error_t::CONNECTION_FAIL, "DNS TLS response is too large");
					// Завершаем обработку
					return;
				}
				// Дописываем расшифрованные октеты в накопитель
				slot.rx.insert(slot.rx.end(), data, (data + size));
				// Разбираем кадры DoT из накопителя
				this->parse(slot);
			break;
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
			log::debug("%s", __PRETTY_FUNCTION__, {eid, static_cast <uint16_t> (event), data, size}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
}
/**
 * @brief Метод вывода DNS-сообщения DoT в стандартный поток вывода
 *
 * @param banner заголовок направления сообщения
 * @param eid    идентификатор события резолвера
 * @param data   данные DNS-сообщения
 * @param size   размер DNS-сообщения
 *
 */
void awh::unit::DNS::Secure::debug(const string & banner, const event::id_t eid, const uint8_t * data, const size_t size) noexcept {
	// Формируем текст отладочного вывода DoT
	string text = fmk::format("DoT %s:%u (%llu bytes)\r\n", engine::target::get(eid).c_str(), static_cast <uint32_t> (this->_dns->_resolver.port), static_cast <uint64_t> (size));
	// Дописываем разобранное DNS-сообщение
	text.append(secure_t::debugMessage(data, size));
	// Выводим сообщение в стандартный поток вывода
	secure_t::debug(banner, text);
}
/**
 * @brief Метод освобождения событий семейства и TLS-контекстов
 *
 * @param family семейство IP-адресов IPv4/IPv6
 *
 */
void awh::unit::DNS::Secure::detach(const event::family_t family) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Указатель на список событий семейства
		vector <event::id_t> * ids = nullptr;
		// Для семейства IPv4 берём список событий IPv4
		if(family == event::family_t::IPV4)
			// Выбираем список событий IPv4
			ids = &this->_dns->_resolver.idv4;
		// Для семейства IPv6 берём список событий IPv6
		else if(family == event::family_t::IPV6)
			// Выбираем список событий IPv6
			ids = &this->_dns->_resolver.idv6;
		// Если список событий не определён — выходим
		if(ids == nullptr)
			// Выходим из разбора семейства
			return;
		/**
		 * Перебираем события семейства
		 */
		for(auto i = ids->begin(); i != ids->end();){
			// Запоминаем идентификатор события
			const event::id_t eid = (* i);
			// Удаляем событие из очереди свободных резолверов
			this->_dns->_resolver.queue.remove(eid);
			// Ищем состояние защищённого соединения события
			auto slotIt = this->_slots.find(eid);
			// Если защищённое соединение найдено
			if(slotIt != this->_slots.end()){
				// Освобождаем контексты TLS соединения
				this->destroyTLS(slotIt->second);
				// Удаляем состояние соединения из пула
				this->_slots.erase(slotIt);
			}
			// Снимаем отклики и удаляем событие
			::__awh_clear_event__(eid);
			// Переходим к следующему событию
			i = ids->erase(i);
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
			log::debug("%s", __PRETTY_FUNCTION__, {static_cast <uint16_t> (family)}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
}
/**
 * @brief Метод создания пула защищённых соединений семейства
 *
 * @param family семейство IP-адресов IPv4/IPv6
 * @param count  количество соединений для создания
 * @return       результат создания пула
 *
 */
bool awh::unit::DNS::Secure::open(const event::family_t family, const uint16_t count) noexcept {
	// Переменная результата
	bool result = false;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Указатель на список событий семейства
		vector <event::id_t> * ids = nullptr;
		// Для семейства IPv4 берём список событий IPv4
		if(family == event::family_t::IPV4)
			// Выбираем список событий IPv4
			ids = &this->_dns->_resolver.idv4;
		// Для семейства IPv6 берём список событий IPv6
		else if(family == event::family_t::IPV6)
			// Выбираем список событий IPv6
			ids = &this->_dns->_resolver.idv6;
		// Если список событий не определён — выходим
		if(ids == nullptr)
			// Возвращаем отказ
			return result;
		// Если количество соединений не задано
		if(count == 0)
			// Возвращаем отказ
			return result;
		// Признак семейства IPv4
		const bool ipv4 = (family == event::family_t::IPV4);
		// Размещаем список идентификаторов событий
		ids->resize(count, 0);
		/**
		 * Перебираем создаваемые защищённые соединения
		 */
		for(uint16_t i = 0; i < count; i++){
			// Создаём потоковое событие клиента TCP
			const event::id_t eid = engine::io::event(event::node_t::CLIENT, family, event::type_t::STREAM, event::protocol_t::TCP);
			// Сохраняем идентификатор события в списке семейства
			(* ids)[i] = eid;
			// Если событие не создано — переходим к следующему
			if(eid == 0)
				// Пропускаем неудачно созданное событие
				continue;
			// Устанавливаем опции потокового клиента
			if(!engine::options::set(eid, event::options::NO_SIGILL | event::options::NO_SIGPIPE | event::options::REUSE_ADDR | event::options::NO_IO_BLOCK | event::options::CLOSE_ON_EXEC | event::options::TCP_NO_DELAY)){
				// Удаляем событие резолвера
				engine::io::destroy(eid);
				// Сбрасываем идентификатор события
				(* ids)[i] = 0;
				// Переходим к следующему событию
				continue;
			}
			// Устанавливаем порт удалённого узла
			if(!engine::target::port::set(eid, this->_dns->_resolver.port)){
				// Удаляем событие резолвера
				engine::io::destroy(eid);
				// Сбрасываем идентификатор события
				(* ids)[i] = 0;
				// Переходим к следующему событию
				continue;
			}
			// Признак установленного адреса сервера
			bool targeted = false;
			// Если префикс переменных окружения установлен
			if(!this->_dns->_resolver.prefix.empty()){
				// Получаем адрес сервера из переменной окружения
				const char * env = ::getenv(fmk::format("%s_DNS_%s_SERVER", this->_dns->_resolver.prefix.c_str(), (ipv4 ? "IPV4" : "IPV6")).c_str());
				// Если адрес из переменной окружения получен
				if(env != nullptr)
					// Устанавливаем адрес сервера назначения
					targeted = engine::target::set(eid, env);
			}
			// Если адрес из переменной окружения не установлен
			if(!targeted){
				// Получаем очередной адрес сервера семейства
				const net::addr_t * server = this->_dns->_resolver.nameServers.get(family);
				// Если адрес сервера получен
				if(server != nullptr)
					// Устанавливаем адрес сервера назначения
					targeted = engine::target::set(eid, server);
			}
			// Если адрес сервера не установлен
			if(!targeted){
				// Удаляем событие резолвера
				engine::io::destroy(eid);
				// Сбрасываем идентификатор события
				(* ids)[i] = 0;
				// Переходим к следующему событию
				continue;
			}
			// Для семейства IPv4 при заданном адресе источника
			if(ipv4 && (this->_dns->_resolver.sourceIPv4 != nullptr) && (this->_dns->_resolver.sourceIPv4->size == 4))
				// Устанавливаем адрес источника IPv4
				engine::address::set(eid, event::address_t::IPV4, this->_dns->_resolver.sourceIPv4.get());
			// Для семейства IPv6 при заданном адресе источника
			else if(!ipv4 && (this->_dns->_resolver.sourceIPv6 != nullptr) && (this->_dns->_resolver.sourceIPv6->size == 16))
				// Устанавливаем адрес источника IPv6
				engine::address::set(eid, event::address_t::IPV6, this->_dns->_resolver.sourceIPv6.get());
			// Создаём состояние защищённого соединения
			auto inserted = this->_slots.emplace(eid, slot_t());
			// Если состояние соединения не создано
			if(!inserted.second){
				// Удаляем событие резолвера
				engine::io::destroy(eid);
				// Сбрасываем идентификатор события
				(* ids)[i] = 0;
				// Переходим к следующему событию
				continue;
			}
			// Ссылка на состояние соединения
			slot_t & slot = inserted.first->second;
			// Запоминаем идентификатор события соединения
			slot.eid = eid;
			// Запоминаем семейство соединения
			slot.family = family;
			// Устанавливаем фазу подключения
			slot.phase = phase_t::CONNECTING;
			// Регистрируем отклик подключения события
			engine::io::on(eid, static_cast <engine::callback::connect_t> ([this, eid](const event::id_t, const bool ok) noexcept {
				// Обрабатываем подключение TCP
				this->connected(eid, ok);
			}));
			// Регистрируем отклик события закрытия соединения
			engine::io::on(eid, static_cast <engine::callback::event_t> ([this, eid](const event::id_t, const event::action_t action) noexcept {
				// Если соединение закрыто — обрабатываем разрыв
				if(action == event::action_t::CLOSE)
					// Завершаем запрос и пересоздаём соединение пула
					this->closed(eid);
			}));
			// Регистрируем отклик чтения шифротекста
			engine::io::on(eid, static_cast <engine::callback::read_t> ([this, eid](const event::id_t, const uint8_t * data, const size_t size) noexcept {
				// Обрабатываем прочитанный шифротекст TLS
				this->read(eid, data, size);
			}));
			// Регистрируем отклик выдачи шифротекста событию
			engine::io::on(eid, static_cast <engine::callback::source_t> ([this, eid](const event::id_t, const uint8_t ** data, size_t & size) noexcept -> bool {
				// Выдаём движку очередную порцию шифротекста
				return this->source(eid, data, size);
			}));
			// Регистрируем отклик ошибки события
			engine::io::on(eid, static_cast <engine::callback::error_t> ([this, eid](const event::id_t, const event::error_t error, const string & description) noexcept {
				// Обрабатываем ошибку события резолвера
				this->error(eid, error, description);
			}));
			// Регистрируем отклик таймаута события
			engine::io::on(eid, static_cast <engine::callback::timeout_t> ([this, eid](const event::id_t, const event::action_t action, const uint32_t delay) noexcept -> bool {
				// Передаём таймаут в общий обработчик резолвера
				return this->_dns->timeout(eid, action, delay);
			}));
			// Устанавливаем таймаут чтения ответа
			engine::timer::timeout(eid, event::action_t::READ, this->_dns->_resolver.delay);
			// Устанавливаем таймаут подключения
			engine::timer::timeout(eid, event::action_t::CONNECT, this->_dns->_resolver.delay);
			// Создаём контексты безопасности TLS
			if(!this->createTLS(slot)){
				// Если причина отказа — негодная конфигурация TLS, оставляем событие для отказа запросу
				if(!slot.error.empty()){
					// Возвращаем событие в очередь свободных резолверов
					this->_dns->_resolver.queue.push(eid);
					// Отмечаем создание слота с ошибкой конфигурации
					result = true;
					// Переходим к следующему событию
					continue;
				}
				// Удаляем состояние соединения
				this->_slots.erase(eid);
				// Снимаем отклики и удаляем событие
				::__awh_clear_event__(eid);
				// Сбрасываем идентификатор события
				(* ids)[i] = 0;
				// Переходим к следующему событию
				continue;
			}
			// Фиксируем настройки, подключаемся и запускаем событие
			if(!(engine::io::commit(eid) && engine::io::connect(eid) && engine::io::launch(eid))){
				// Освобождаем контексты TLS
				this->destroyTLS(slot);
				// Удаляем состояние соединения
				this->_slots.erase(eid);
				// Снимаем отклики и удаляем событие
				::__awh_clear_event__(eid);
				// Сбрасываем идентификатор события
				(* ids)[i] = 0;
				// Переходим к следующему событию
				continue;
			}
			// Возвращаем событие в очередь свободных резолверов
			this->_dns->_resolver.queue.push(eid);
			// Отмечаем успешное создание пула
			result = true;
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
			log::debug("%s", __PRETTY_FUNCTION__, {static_cast <uint16_t> (family), count}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
	// Возвращаем результат создания пула
	return result;
}
/**
 * @brief Метод пересоздания защищённого соединения события
 *
 * @param eid    идентификатор события резолвера
 * @param revive признак пересоздания из закрытого события
 * @return       результат пересоздания
 *
 */
bool awh::unit::DNS::Secure::restart(const event::id_t eid, const bool revive) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ищем состояние соединения события
		auto slotIt = this->_slots.find(eid);
		// Если состояние соединения не найдено
		if(slotIt == this->_slots.end())
			// Возвращаем отказ
			return false;
		// Ссылка на состояние соединения
		slot_t & slot = slotIt->second;
		// Устанавливаем фазу подключения
		slot.phase = phase_t::CONNECTING;
		// Сбрасываем позицию выданного шифротекста
		slot.offset = 0;
		// Очищаем очередь шифротекста
		slot.tx.clear();
		// Очищаем накопитель расшифрованных октетов
		slot.rx.clear();
		// Очищаем отложенный DNS-пакет
		slot.pending.clear();
		// Освобождаем прежние контексты TLS
		this->destroyTLS(slot);
		// Создаём новые контексты TLS
		if(!this->createTLS(slot)){
			// Устанавливаем фазу простоя
			slot.phase = phase_t::IDLE;
			// Возвращаем отказ
			return false;
		}
		// Перестраиваем событие под новое соединение
		if(!engine::io::rebuild(eid)){
			// Устанавливаем фазу простоя
			slot.phase = phase_t::IDLE;
			// Возвращаем отказ
			return false;
		}
		// Закрепляем настройки события, снятого с закрытия: перестройка закрытого узла фиксацию не выполняет
		if(revive && !engine::io::commit(eid)){
			// Устанавливаем фазу простоя
			slot.phase = phase_t::IDLE;
			// Возвращаем отказ
			return false;
		}
		// Устанавливаем таймаут подключения
		engine::timer::timeout(eid, event::action_t::CONNECT, this->_dns->_resolver.delay);
		// Подключаемся к цели и запускаем событие
		if(!(engine::io::connect(eid) && engine::io::launch(eid))){
			// Устанавливаем фазу простоя
			slot.phase = phase_t::IDLE;
			// Возвращаем отказ
			return false;
		}
		// Возвращаем успешный результат
		return true;
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {eid, revive}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
	// Возвращаем отказ
	return false;
}
/**
 * @brief Метод отправки DNS-пакета в защищённое соединение
 *
 * @param eid  идентификатор события резолвера
 * @param data данные DNS-пакета
 * @param size размер DNS-пакета
 * @return     результат отправки
 *
 */
bool awh::unit::DNS::Secure::send(const event::id_t eid, const uint8_t * data, const size_t size) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Проверяем корректность DNS-пакета и предел длины кадра
		if((data == nullptr) || (size == 0) || (size > 0xFFFF))
			// Возвращаем отказ
			return false;
		// Ищем состояние соединения события
		auto slotIt = this->_slots.find(eid);
		// Если состояние соединения не найдено
		if(slotIt == this->_slots.end())
			// Возвращаем отказ
			return false;
		// Ссылка на состояние соединения
		slot_t & slot = slotIt->second;
		// Если соединение помечено ошибкой конфигурации TLS
		if(!slot.error.empty()){
			// Если отказ ещё не запланирован
			if(!slot.scheduled){
				// Отмечаем запланированный отказ
				slot.scheduled = true;
				// Планируем отказ запроса на следующий оборот цикла событий
				unit::post([this, eid]() noexcept {
					// Ищем состояние соединения события
					auto slotIt = this->_slots.find(eid);
					// Если состояние соединения найдено
					if(slotIt != this->_slots.end()){
						// Снимаем признак запланированного отказа
						slotIt->second.scheduled = false;
						// Завершаем привязанный DNS-запрос отказом
						this->fail(eid, event::error_t::CONNECTION_FAIL, slotIt->second.error);
					}
				});
			}
			// Возвращаем успешную постановку запроса в обработку
			return true;
		}
		// Если выбран протокол DoH
		if(this->_dns->_resolver.protocol == DNS::protocol_t::DOH){
			// Если соединение ещё не готово к обмену
			if(slot.phase != phase_t::READY){
				// Если соединение не установлено — пересоздаём его
				if(slot.phase == phase_t::IDLE){
					// Пересоздаём защищённое соединение
					if(!this->restart(eid)){
						// Планируем отказ соединения
						this->abortHTTP2(eid, "DNS DoH connection failed");
						// Возвращаем успешную постановку запроса в обработку
						return true;
					}
				}
				// Откладываем DNS-запрос до завершения рукопожатия
				slot.pending.assign(data, (data + size));
				// Возвращаем успешную постановку в ожидание
				return true;
			}
			// Если отправка выполняется внутри обработки чтения TLS
			if(slot.reading){
				// Откладываем DNS-запрос до окончания оборота событий
				slot.pending.assign(data, (data + size));
				// Планируем отложенную отправку DNS-запроса
				this->schedule(eid);
				// Возвращаем успешную постановку в ожидание
				return true;
			}
			// Отправляем DNS-запрос методом POST поверх HTTP/2
			if(!this->sendHTTP2(slot, data, size))
				// Планируем отказ соединения
				this->abortHTTP2(eid, "DNS DoH request failed");
			// Возвращаем успешную постановку запроса в обработку
			return true;
		}
		// Формируем кадр DoT: двухоктетная длина big-endian и DNS-пакет
		vector <uint8_t> frame(size + 2);
		// Записываем старший октет длины кадра
		frame[0] = static_cast <uint8_t> ((size >> 8) & 0xFF);
		// Записываем младший октет длины кадра
		frame[1] = static_cast <uint8_t> (size & 0xFF);
		// Копируем DNS-пакет в кадр DoT
		::memcpy((frame.data() + 2), data, size);
		// Если соединение ещё не готово к обмену
		if(slot.phase != phase_t::READY){
			// Если соединение не установлено — пересоздаём его
			if(slot.phase == phase_t::IDLE){
				// Пересоздаём защищённое соединение
				if(!this->restart(eid))
					// Возвращаем отказ
					return false;
			}
			// Откладываем кадр до завершения рукопожатия
			slot.pending = ::move(frame);
			// Возвращаем успешную постановку в ожидание
			return true;
		}
		// Если отправка выполняется внутри обработки чтения TLS
		if(slot.reading){
			// Откладываем кадр до окончания оборота событий
			slot.pending = ::move(frame);
			// Планируем отложенную отправку кадра
			this->schedule(eid);
			// Возвращаем успешную постановку в ожидание
			return true;
		}
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Выводим исходящий DNS-запрос DoT в стандартный поток вывода
			this->debugDot("REQUEST", eid, data, size);
		#endif
		// Шифруем и отправляем кадр по установленному соединению
		return tls::coder::io::encrypt(slot.ctl, frame.data(), frame.size());
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {eid, data, size}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
	// Возвращаем отказ
	return false;
}

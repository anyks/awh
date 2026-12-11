/**
 * @file websocket.cpp
 * @date 2026-12-09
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
 * @brief Реализация клиентского фасада протокола WebSocket — класс Websocket, выполняющий рукопожатие
 *        и обмен кадрами RFC 6455 поверх HTTP/1.1 и SCTP
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Подключаем заголовочные файлы проекта
 */
#include <sys/log.hpp>

/**
 * Подключаем внутренний заголовочный файл модуля
 */
#include "websocket/internal/front.hpp"

/**
 * Используем стандартное пространство имён
 */
using namespace std;

/**
 * @brief Конструктор
 *
 */
awh::client::Websocket::Peer::Peer() noexcept : wirefin(false), upgraded(false) {}

/**
 * @brief Метод обработки изменения статуса события клиента
 *
 * @param index  индекс события клиента
 * @param status статус состояния
 *
 */
void awh::client::Websocket::status(const uint8_t index, const event::status_t status) noexcept {
	// Для транспорта QUIC используем штатную обработку базового клиента
	if(this->_params.protocol == event::protocol_t::QUIC){
		// До запуска события инициируем подключение к серверу
		if((status == event::status_t::LAUNCHED) && !this->client_t::connect()){
			// Если функция обратного вызова установлена
			if(this->_callback.is("error"))
				// Уведомляем потребителя об отказе подключения
				this->_callback.call <void (const uint16_t)> ("error", 0);
			// Прекращаем обработку статуса
			return;
		}
		// Передаём статус события базовому клиенту
		this->client_t::status(index, status);
		// Выходим из метода
		return;
	}
	/**
	 * Определяем индекс события клиента
	 */
	switch(index){
		// Если получен статус собственного события клиента
		case 0: {
			// Если событие клиента запущено
			if(status == event::status_t::LAUNCHED){
				// Подключаем клиента к серверу
				if(this->_unit->client.connect(static_cast <event::id_t> (this->_id.eid)))
					// Поднимаем событие соединения в работу
					this->_unit->client.launch(this->_id.eid);
			}
		} break;
	}
}
/**
 * @brief Метод обработки подключения к серверу
 *
 * @param cid идентификатор события соединения
 * @param ok  результат подключения
 *
 */
void awh::client::Websocket::connect(const event::id_t cid, const bool ok) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Если подключение не выполнено
		if(!ok){
			// Если функция обратного вызова установлена
			if(this->_callback.is("error"))
				// Уведомляем потребителя об отказе подключения
				this->_callback.call <void (const uint16_t)> ("error", 0);
			// Завершаем обработку
			return;
		}
		// Если транспорт SCTP — кадры идут напрямую без рукопожатия HTTP
		if(this->_params.protocol == event::protocol_t::SCTP){
			// SEQPACKET сохраняет границы сообщений, STREAM разбирает поток байтов
			const proto::websocket_t::framing_t framing = (this->_params.type == event::type_t::SEQPACKET) ? proto::websocket_t::framing_t::MESSAGE : proto::websocket_t::framing_t::STREAM;
			// Создаём базовый протокольный фронт соединения SCTP
			this->_front = make_unique <front_t> (* this, framing);
		// Если транспорт HTTP/2 — соединение несёт мультиплексированные потоки
		} else if(this->_version == proto::http::version_t::HTTP2)
			// Создаём протокольный фронт соединения HTTP/2
			this->_front = make_unique <http2_t> (* this);
		// Если транспорт HTTP/3 — соединение несёт мультиплексированные потоки QUIC
		else if(this->_version == proto::http::version_t::HTTP3)
			// Создаём протокольный фронт соединения HTTP/3
			this->_front = make_unique <http3_t> (* this);
		// Если транспорт TCP — требуется переключение протокола Upgrade
		else
			// Создаём протокольный фронт соединения HTTP/1.1
			this->_front = make_unique <http1_t> (* this);
		// Начинаем обмен по протоколу фронта
		if(!this->_front->start()){
			// Если функция обратного вызова установлена
			if(this->_callback.is("error"))
				// Уведомляем потребителя об отказе начала обмена
				this->_callback.call <void (const uint16_t)> ("error", cid);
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
			log::debug("%s", __PRETTY_FUNCTION__, {cid, ok}, log::flag_t::CRITICAL, error.what());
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
 * @brief Метод обработки готовности потока QUIC к отправке
 *
 * @param cid идентификатор события соединения
 * @param sid идентификатор потока QUIC
 *
 */
void awh::client::Websocket::writable([[maybe_unused]] const event::id_t cid, const uint64_t sid) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Если протокольный фронт создан
		if(this->_front != nullptr)
			// Досылаем очередь недосланных октетов потока
			this->_front->writable(sid, 0);
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {cid, sid}, log::flag_t::CRITICAL, error.what());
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
 * @brief Метод обработки изменения состояния соединения
 *
 * @param cid    идентификатор события соединения
 * @param status статус состояния
 *
 */
void awh::client::Websocket::state([[maybe_unused]] const event::id_t cid, const event::status_t status) noexcept {
	// Если соединение удалено
	if(status == event::status_t::DESTROYED)
		// Освобождаем протокольный фронт соединения
		this->_front.reset();
}
/**
 * @brief Метод обработки закрытия соединения QUIC
 *
 * @param cid   идентификатор события соединения
 * @param error код ошибки закрытия
 *
 */
void awh::client::Websocket::closed([[maybe_unused]] const event::id_t cid, [[maybe_unused]] const awh::proto::quic::error_t error) noexcept {
	// Освобождаем протокольный фронт закрытого соединения
	this->_front.reset();
}
/**
 * @brief Метод обработки получения данных
 *
 * @param cid    идентификатор события соединения
 * @param buffer буфер входящих данных
 * @param size   размер буфера входящих данных
 *
 */
void awh::client::Websocket::read([[maybe_unused]] const event::id_t cid, const uint8_t * buffer, const size_t size) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Если протокольный фронт создан
		if(this->_front != nullptr)
			// Передаём входящие октеты протокольному фронту
			this->_front->read(buffer, size);
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {cid, buffer, size}, log::flag_t::CRITICAL, error.what());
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
 * @brief Метод обработки данных потока QUIC
 *
 * @param cid  идентификатор события соединения
 * @param sid  идентификатор потока QUIC
 * @param data данные потока
 * @param fin  признак завершения потока
 *
 */
void awh::client::Websocket::stream([[maybe_unused]] const event::id_t cid, const uint64_t sid, const string & data, const bool fin) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Если протокольный фронт создан
		if(this->_front != nullptr)
			// Передаём данные потока протокольному фронту
			this->_front->stream(sid, data, fin);
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {cid, sid, data, fin}, log::flag_t::CRITICAL, error.what());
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
 * @brief Метод установки пути цели запроса
 *
 * @param path путь цели запроса переключения протокола
 *
 */
void awh::client::Websocket::path(string_view path) noexcept {
	// Запоминаем путь цели запроса
	this->_path = string(path);
}
/**
 * @brief Метод установки функций обратного вызова
 *
 * @param callback функции обратного вызова
 *
 */
void awh::client::Websocket::callback(const callback_t & callback) noexcept {
	// Запоминаем функции обратного вызова потребителя
	this->_callback = callback;
}
/**
 * @brief Метод установки предлагаемых подпротоколов
 *
 * @param subprotocols список предлагаемых подпротоколов
 *
 */
void awh::client::Websocket::subprotocols(const vector <string> & subprotocols) noexcept {
	// Запоминаем список предлагаемых подпротоколов
	this->_subprotocols = subprotocols;
}
/**
 * @brief Метод установки версии HTTP транспорта
 *
 * @param version версия HTTP (HTTP1_1, HTTP2 либо HTTP3)
 *
 */
void awh::client::Websocket::version(const proto::http::version_t version) noexcept {
	// Запоминаем версию HTTP транспорта фасада
	this->_version = version;
}
/**
 * @brief Метод закрытия соединения кадром закрытия
 *
 * @param code   код закрытия соединения
 * @param reason причина закрытия соединения
 *
 */
void awh::client::Websocket::close(const uint64_t code, string_view reason) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Если протокольный фронт создан
		if(this->_front != nullptr)
			// Закрываем единственную сессию соединения кадром закрытия
			this->_front->close(0, code, reason);
		// Закрываем соединение средствами базового фасада
		this->client_t::close(code, reason);
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {code, reason}, log::flag_t::CRITICAL, error.what());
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
 * @brief Метод закрытия потока HTTP/2 и HTTP/3 кадром закрытия
 *
 * @param sid    идентификатор потока
 * @param code   код закрытия соединения
 * @param reason причина закрытия соединения
 *
 */
void awh::client::Websocket::close(const uint64_t sid, const uint64_t code, string_view reason) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Если протокольный фронт создан
		if(this->_front != nullptr)
			// Закрываем сессию потока кадром закрытия
			this->_front->close(sid, code, reason);
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {sid, code, reason}, log::flag_t::CRITICAL, error.what());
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
 * @brief Метод отправки сообщения серверу
 *
 * @param buffer буфер данных сообщения
 * @param size   размер буфера данных сообщения
 * @param text   признак текстового сообщения
 * @return       результат отправки сообщения
 *
 */
bool awh::client::Websocket::send(const void * buffer, const size_t size, const bool text) noexcept {
	// Результат работы функции
	bool result = false;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Если протокольный фронт создан
		if(this->_front != nullptr)
			// Отправляем сообщение единственной сессии соединения
			result = this->_front->send(0, buffer, size, text);
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {buffer, size, text}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
	// Выводим результат
	return result;
}
/**
 * @brief Метод отправки сообщения потоку HTTP/2 и HTTP/3
 *
 * @param sid    идентификатор потока
 * @param buffer буфер данных сообщения
 * @param size   размер буфера данных сообщения
 * @param text   признак текстового сообщения
 * @return       результат отправки сообщения
 *
 */
bool awh::client::Websocket::sendMessage(const uint64_t sid, const void * buffer, const size_t size, const bool text) noexcept {
	// Результат работы функции
	bool result = false;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Если протокольный фронт создан
		if(this->_front != nullptr)
			// Отправляем сообщение сессии потока
			result = this->_front->send(sid, buffer, size, text);
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {sid, buffer, size, text}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
	// Выводим результат
	return result;
}
/**
 * @brief Конструктор
 *
 */
awh::client::Websocket::Websocket() noexcept :
 _version(proto::http::version_t::HTTP1_1), _path("/") {}
/**
 * @brief Конструктор с контекстом безопасности TLS
 *
 * @param ctl идентификатор шаблона контекста безопасности TLS
 *
 */
awh::client::Websocket::Websocket(const tls::coder::id_t ctl) noexcept :
 client_t(ctl), _version(proto::http::version_t::HTTP1_1), _path("/") {}
/**
 * @brief Деструктор
 *
 */
awh::client::Websocket::~Websocket() noexcept = default;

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
awh::client::Websocket::Peer::Peer() noexcept :
 wirefin(false), upgraded(false), challenged(0),
 authorization(proto::http::auth_t::owner_t::CLIENT) {}

/**
 * @brief Метод обработки изменения статуса события клиента
 *
 * @param index  индекс события клиента
 * @param status статус состояния
 *
 */
void awh::client::Websocket::status(const uint8_t index, const event::status_t status) noexcept {
	// Для транспорта QUIC используем штатную обработку базового клиента
	if((this->_params.protocol == event::protocol_t::QUIC) || (index != 0)){
		// До запуска события инициируем подключение к серверу
		if((this->_params.protocol == event::protocol_t::QUIC) && (status == event::status_t::LAUNCHED) && !this->client_t::connect()){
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
				if(this->client_t::connect())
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
		// Если задан контекст безопасности TLS и рукопожатие ещё не завершено — ведём его базовой обработкой
		if((this->_id.ctl > 0) && (this->_params.protocol != event::protocol_t::QUIC) && (this->_front == nullptr) && !this->_handshaked){
			// Передаём подключение базовому клиенту для запуска рукопожатия TLS
			this->client_t::connect(cid, ok);
			// Завершаем обработку до завершения рукопожатия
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
		// Если задан контекст безопасности TLS — октеты принадлежат транспорту, расшифрование ведёт база
		if((this->_id.ctl > 0) && (this->_params.protocol != event::protocol_t::QUIC))
			// Расшифровываем октеты средствами базового клиента
			this->client_t::read(cid, buffer, size);
		// Если протокольный фронт создан
		else if(this->_front != nullptr)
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
 * @brief Метод обработки изменения состояния TLS
 *
 * @details Базовый клиент при TLS не зовёт потребительский connect до рукопожатия,
 *          а по его завершении транслирует connect(true). Здесь фасад сам создаёт
 *          фронт соединения и начинает обмен по протоколу.
 *
 * @param id    идентификатор TLS
 * @param state состояние TLS
 *
 */
void awh::client::Websocket::stateTLS([[maybe_unused]] const tls::coder::id_t id, const tls::coder::state_t state) noexcept {
	// Если рукопожатие TLS успешно завершено
	if(state == tls::coder::state_t::HANDSHAKED){
		// Запоминаем завершение рукопожатия TLS
		this->_handshaked = true;
		// Подключаемся к серверу штатным путём поверх готового TLS
		this->connect(static_cast <event::id_t> (this->_id.eid), true);
	}
	// Иначе передаём состояние TLS базовому клиенту
	else
		// Обрабатываем состояние TLS средствами базового фасада
		client_t::stateTLS(id, state);
}
/**
 * @brief Метод обработки события шифрования и дешифрования TLS
 *
 * @details События шифрования обрабатывает базовый клиент (его residue-очередь),
 *          а расшифрованные октеты после завершения рукопожатия уходят напрямую
 *          протокольному фронту минуя потребительский read.
 *
 * @param id     идентификатор TLS
 * @param event  тип события TLS
 * @param buffer буфер данных события TLS
 * @param size   размер данных события TLS
 *
 */
void awh::client::Websocket::processTLS(const tls::coder::id_t id, const tls::coder::event_t event, const uint8_t * buffer, const size_t size) noexcept {
	// Если пришло расшифрование после завершения рукопожатия и фронт создан
	if((event == tls::coder::event_t::DECRYPTION) && this->_handshaked && (this->_front != nullptr)){
		/**
		 * Выполняем перехват ошибок
		 */
		try {
			// Передаём расшифрованные октеты протокольному фронту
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
				log::debug("%s", __PRETTY_FUNCTION__, {id, static_cast <uint16_t> (event), buffer, size}, log::flag_t::CRITICAL, error.what());
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("%s", log::flag_t::CRITICAL, error.what());
			#endif
		}
		// Дальше событие не обрабатываем — октеты уже у фронта
		return;
	}
	// Иначе обрабатываем событие средствами базового фасада
	client_t::processTLS(id, event, buffer, size);
}
/**
 * @brief Метод установки секретного ключа подписи HMAC
 *
 * @param key секретный ключ подписи
 *
 */
void awh::client::Websocket::key(string_view key) noexcept {
	// Запоминаем секретный ключ подписи HMAC
	this->_key = string(key);
}
/**
 * @brief Метод установки идентификатора ключа подписи HMAC
 *
 * @param keyId идентификатор ключа подписи
 *
 */
void awh::client::Websocket::keyId(string_view keyId) noexcept {
	// Запоминаем идентификатор ключа подписи HMAC
	this->_keyId = string(keyId);
}
/**
 * @brief Метод установки логина пользователя для BASIC и DIGEST
 *
 * @param user логин пользователя
 *
 */
void awh::client::Websocket::user(string_view user) noexcept {
	// Запоминаем логин пользователя для BASIC и DIGEST
	this->_user = string(user);
}
/**
 * @brief Метод установки пароля пользователя для BASIC и DIGEST
 *
 * @param pass пароль пользователя
 *
 */
void awh::client::Websocket::pass(string_view pass) noexcept {
	// Запоминаем пароль пользователя для BASIC и DIGEST
	this->_pass = string(pass);
}
/**
 * @brief Метод установки метки подписи HMAC
 *
 * @param label метка подписи
 *
 */
void awh::client::Websocket::label(string_view label) noexcept {
	// Запоминаем метку подписи HMAC
	this->_label = string(label);
}
/**
 * @brief Метод установки токена доступа для BEARER
 *
 * @param token токен доступа
 *
 */
void awh::client::Websocket::token(string_view token) noexcept {
	// Запоминаем токен доступа для BEARER
	this->_token = string(token);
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
 * @brief Метод установки переиспользования контекста направления (RFC 7692)
 *
 * @param event    направление обработки данных
 * @param takeover признак переиспользования контекста направления
 *
 */
void awh::client::Websocket::takeover(const compressor::event_t event, const bool takeover) noexcept {
	// Если направление кодирования — запоминаем признак переиспользования контекста
	if(event == compressor::event_t::ENCODE)
		// Запоминаем переиспользование контекста кодирования фасада
		this->_encode.takeover = takeover;
	// Если направление декодирования — запоминаем признак переиспользования контекста
	else if(event == compressor::event_t::DECODE)
		// Запоминаем переиспользование контекста декодирования фасада
		this->_decode.takeover = takeover;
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
 * @brief Метод установки поддержки окна направления в предложении (RFC 7692)
 *
 * @param event   направление обработки данных
 * @param offered признак поддержки параметра max_window_bits направления в предложении
 *
 */
void awh::client::Websocket::offerWindow(const compressor::event_t event, const bool offered) noexcept {
	// Если направление кодирования — запоминаем поддержку окна кодирования в предложении
	if(event == compressor::event_t::ENCODE)
		// Запоминаем поддержку окна кодирования в предложении фасада
		this->_encode.offerWindow = offered;
	// Если направление декодирования — запоминаем поддержку окна декодирования в предложении
	else if(event == compressor::event_t::DECODE)
		// Запоминаем поддержку окна декодирования в предложении фасада
		this->_decode.offerWindow = offered;
}
/**
 * @brief Метод установки окна направления permessage-deflate (RFC 7692)
 *
 * @param event      направление обработки данных
 * @param windowBits размер окна направления (0 — умолчание)
 *
 */
void awh::client::Websocket::windowBits(const compressor::event_t event, const uint16_t windowBits) noexcept {
	// Если направление кодирования — запоминаем размер окна кодирования
	if(event == compressor::event_t::ENCODE)
		// Запоминаем размер окна кодирования permessage-deflate
		this->_encode.windowBits = windowBits;
	// Если направление декодирования — запоминаем размер окна декодирования
	else if(event == compressor::event_t::DECODE)
		// Запоминаем размер окна декодирования permessage-deflate
		this->_decode.windowBits = windowBits;
}
/**
 * @brief Метод включения расширения permessage-deflate (RFC 7692)
 *
 * @param enabled признак включения расширения
 *
 */
void awh::client::Websocket::permessageDeflate(const bool enabled) noexcept {
	// Запоминаем признак готовности к расширению permessage-deflate
	this->_permessage = enabled;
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
 * @brief Метод установки предельного размера сообщения
 *
 * @param size предельный размер сообщения в октетах (0 — предел не задан)
 *
 */
void awh::client::Websocket::maxMessage(const size_t size) noexcept {
	// Запоминаем предельный размер сообщения
	this->_maxMessage = size;
}
/**
 * @brief Метод установки количества повторов запроса после вызова авторизации
 *
 * @param attempts количество повторов запроса после вызова авторизации
 *
 */
void awh::client::Websocket::authAttempts(const uint8_t attempts) noexcept {
	// Запоминаем количество повторов запроса после вызова авторизации
	this->_authAttempts = attempts;
}
/**
 * @brief Метод установки порядка выбора подпротокола
 *
 * @param enabled признак выбора по порядку предложения клиента
 *
 */
void awh::client::Websocket::subprotocolClientFirst(const bool enabled) noexcept {
	// Запоминаем порядок выбора подпротокола
	this->_clientFirst = enabled;
}
/**
 * @brief Метод установки схемы HTTP-авторизации переключения протокола
 *
 * @param type схема авторизации (NONE отключает отправку учётных данных)
 * @param hash алгоритм хэширования для DIGEST и HMAC
 *
 */
void awh::client::Websocket::scheme(const proto::http::auth_t::type_t type, const proto::http::auth_t::hash_t hash) noexcept {
	// Запоминаем алгоритм хэширования HTTP-авторизации
	this->_hash = hash;
	// Запоминаем схему HTTP-авторизации переключения протокола
	this->_scheme = type;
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
bool awh::client::Websocket::sendMessage(const void * buffer, const size_t size, const bool text) noexcept {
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
 _handshaked(false), _permessage(false), _clientFirst(true),
 _maxMessage(0), _authAttempts(3),
 _version(proto::http::version_t::HTTP1_1),
 _hash(proto::http::auth_t::hash_t::NONE),
 _scheme(proto::http::auth_t::type_t::NONE),
 _key{""}, _keyId{""}, _path{"/"}, _user{""},
 _pass{""}, _token{""}, _label{""} {}
/**
 * @brief Конструктор с контекстом безопасности TLS
 *
 * @param ctl идентификатор шаблона контекста безопасности TLS
 *
 */
awh::client::Websocket::Websocket(const tls::coder::id_t ctl) noexcept :
 client_t(ctl),
 _handshaked(false), _permessage(false), _clientFirst(true),
 _maxMessage(0), _authAttempts(3),
 _version(proto::http::version_t::HTTP1_1),
 _hash(proto::http::auth_t::hash_t::NONE),
 _scheme(proto::http::auth_t::type_t::NONE),
 _key{""}, _keyId{""}, _path{"/"}, _user{""},
 _pass{""}, _token{""}, _label{""} {}
/**
 * @brief Конструктор с контекстом безопасности TLS и DNS-резолвером
 *
 * @param ctl идентификатор шаблона контекста безопасности TLS
 * @param dns объект DNS-резолвера
 *
 */
awh::client::Websocket::Websocket(const tls::coder::id_t ctl, unit::dns_t * dns) noexcept :
 client_t(ctl, dns),
 _handshaked(false), _permessage(false), _clientFirst(true),
 _maxMessage(0), _authAttempts(3),
 _version(proto::http::version_t::HTTP1_1),
 _hash(proto::http::auth_t::hash_t::NONE),
 _scheme(proto::http::auth_t::type_t::NONE),
 _key{""}, _keyId{""}, _path{"/"}, _user{""},
 _pass{""}, _token{""}, _label{""} {}
/**
 * @brief Деструктор
 *
 */
awh::client::Websocket::~Websocket() noexcept = default;

/**
 * @file front.cpp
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
 * @brief Реализация базового протокольного фронта соединения серверного фасада WebSocket
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Подключаем заголовочные файлы проекта
 */
#include "../../../include/sys/log.hpp"
#include "../../../include/num/lexical/lexical.hpp"

/**
 * Подключаем внутренний заголовочный файл модуля
 */
#include "internal/front.hpp"

/**
 * Используем стандартное пространство имён
 */
using namespace std;

/**
 * @brief Метод поиска состояния сессии
 *
 * @param sid идентификатор потока, ноль для единственной сессии соединения
 * @return    состояние сессии либо nullptr
 *
 */
awh::server::Websocket::peer_t * awh::server::Websocket::Front::state(const uint64_t sid) noexcept {
	// Ищем состояние сессии по идентификатору потока
	auto stream = this->_streams.find(sid);
	// Возвращаем состояние сессии либо nullptr
	return ((stream != this->_streams.end()) ? &stream->second : nullptr);
}
/**
 * @brief Метод проверки запроса рукопожатия WebSocket
 *
 * @param peer состояние сессии
 * @return     результат проверки запроса
 *
 */
bool awh::server::Websocket::Front::handshake(peer_t & peer) noexcept {
	// Извлекаем ключ клиента из заголовков запроса
	peer.handshake.key = peer.fields.has("sec-websocket-key") ? peer.fields.at("sec-websocket-key") : "";
	// Сбрасываем версию протокола перед разбором заголовка
	peer.handshake.version = 0;
	// Если заголовок версии протокола передан
	if(peer.fields.has("sec-websocket-version")){
		// Текст заголовка версии протокола
		const string & text = peer.fields.at("sec-websocket-version");
		// Разбираем версию собственным лексическим модулем
		const lexical::result_t <char> parsed = lexical::fromChars(text.data(), text.data() + text.size(), peer.handshake.version);
		// Если версия не разобрана
		if(!parsed)
			// Сбрасываем версию за некорректным заголовком
			peer.handshake.version = 0;
	}
	// Проверяем запрос рукопожатия кодеком серверной стороны
	return peer.codec.validate(peer.handshake);
}
/**
 * @brief Метод диспетчеризации разобранного кадра WebSocket
 *
 * @param sid  идентификатор потока
 * @param peer состояние сессии
 * @return     признак продолжения разбора потока
 *
 */
bool awh::server::Websocket::Front::dispatch(const uint64_t sid, peer_t & peer) noexcept {
	// Признак продолжения разбора потока
	bool result = true;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		/**
		 * Определяем код операции разобранного кадра
		 */
		switch(static_cast <uint8_t> (peer.ctx.frame.opcode)){
			// Если кадр несёт текстовые данные
			case static_cast <uint8_t> (proto::websocket_t::opcode_t::TEXT):
			// Если кадр несёт двоичные данные
			case static_cast <uint8_t> (proto::websocket_t::opcode_t::BINARY): {
				// Сообщение отдаётся потребителю только по завершающему кадру
				if(peer.ctx.frame.fin && this->_server._callback.is("message"))
					// Передаём собранное сообщение потребителю с идентификатором потока
					this->_server._callback.call <void (const event::id_t, const uint64_t, const uint8_t *, const size_t, const bool)> ("message", this->_eid, sid, peer.ctx.message.data(), peer.ctx.message.size(), peer.ctx.frame.opcode == proto::websocket_t::opcode_t::TEXT);
			} break;
			// Если кадр проверяет доступность
			case static_cast <uint8_t> (proto::websocket_t::opcode_t::PING): {
				// Отвечаем кадром PONG с той же полезной нагрузкой
				this->sendFrame(sid, proto::websocket_t::opcode_t::PONG, peer.ctx.frame.payload, true);
				// Если функция обратного вызова установлена
				if(this->_server._callback.is("ping"))
					// Уведомляем потребителя о проверке доступности
					this->_server._callback.call <void (const event::id_t, const uint64_t, const uint8_t *, const size_t)> ("ping", this->_eid, sid, peer.ctx.frame.payload.data(), peer.ctx.frame.payload.size());
			} break;
			// Если кадр отвечает на проверку доступности
			case static_cast <uint8_t> (proto::websocket_t::opcode_t::PONG): {
				// Если функция обратного вызова установлена
				if(this->_server._callback.is("pong"))
					// Уведомляем потребителя об ответе на проверку
					this->_server._callback.call <void (const event::id_t, const uint64_t, const uint8_t *, const size_t)> ("pong", this->_eid, sid, peer.ctx.frame.payload.data(), peer.ctx.frame.payload.size());
			} break;
			// Если кадр закрывает соединение
			case static_cast <uint8_t> (proto::websocket_t::opcode_t::CLOSE): {
				// Если функция обратного вызова установлена
				if(this->_server._callback.is("close"))
					// Уведомляем потребителя о закрытии сессии
					this->_server._callback.call <void (const event::id_t, const uint64_t, const uint16_t)> ("close", this->_eid, sid, static_cast <uint16_t> (peer.ctx.closeCode));
				// Завершаем сессию ответным кадром закрытия
				this->drop(sid, static_cast <uint64_t> (peer.ctx.closeCode));
				// Прерываем разбор потока за кадром закрытия
				result = false;
			} break;
			// Прочие коды операций диспетчеризации не подлежат
			default:
				// Пропускаем кадр без диспетчеризации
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
			log::debug("%s", __PRETTY_FUNCTION__, {sid}, log::flag_t::CRITICAL, error.what());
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
 * @brief Метод сборки полезной нагрузки кадра закрытия
 *
 * @param code   код закрытия соединения
 * @param reason причина закрытия соединения
 * @return       полезная нагрузка кадра закрытия
 *
 */
vector <uint8_t> awh::server::Websocket::Front::closePayload(const uint64_t code, string_view reason) noexcept {
	// Полезная нагрузка кадра закрытия
	vector <uint8_t> payload;
	// Добавляем старший октет кода закрытия
	payload.push_back(static_cast <uint8_t> ((code >> 8) & 0xFF));
	// Добавляем младший октет кода закрытия
	payload.push_back(static_cast <uint8_t> (code & 0xFF));
	// Добавляем текст причины закрытия
	payload.insert(payload.end(), reason.begin(), reason.end());
	// Возвращаем полезную нагрузку кадра закрытия
	return payload;
}
/**
 * @brief Метод разбора кадров WebSocket из октетов потока
 *
 * @param sid  идентификатор потока
 * @param peer состояние сессии
 * @param data буфер разбираемых октетов
 * @param size размер буфера разбираемых октетов
 *
 */
void awh::server::Websocket::Front::parse(const uint64_t sid, peer_t & peer, const uint8_t * data, const size_t size) noexcept {
	// Размер разбираемых октетов
	size_t left = size;
	/**
	 * Разбираем кадры WebSocket из октетов потока
	 */
	while(left > 0){
		// Сбрасываем размер поглощённых октетов
		peer.ctx.consumed = 0;
		// Разбираем очередной кадр кодеком сервера
		if(!peer.codec.parse(data, left, peer.ctx))
			// Прерываем разбор за некорректным кадром
			break;
		// Если кадр неполный
		if(peer.ctx.state == proto::websocket_t::state_t::INCOMPLETE)
			// Прерываем разбор до получения остальных октетов
			break;
		// Размер поглощённых кадром октетов
		const size_t used = peer.ctx.consumed;
		// Если кадр не поглотил октетов
		if(used == 0)
			// Прерываем разбор во избежание вечного цикла
			break;
		// Смещаем указатель за разобранный кадр
		data += used;
		// Уменьшаем остаток на размер кадра
		left -= used;
		// Кадр закрытия завершает сессию и разбор потока
		if(!this->dispatch(sid, peer))
			// Прерываем разбор за завершением сессии
			break;
	}
}
/**
 * @brief Метод открытия состояния сессии
 *
 * @param sid     идентификатор потока, ноль для единственной сессии соединения
 * @param framing способ кадрирования транспорта
 * @return        состояние сессии
 *
 */
awh::server::Websocket::peer_t & awh::server::Websocket::Front::open(const uint64_t sid, const proto::websocket_t::framing_t framing) noexcept {
	// Создаём состояние сессии по идентификатору потока
	auto stream = this->_streams.try_emplace(sid);
	// Устанавливаем кодеку сессии объект криптографии фасада
	stream.first->second.codec.crypto(&this->_server._crypto);
	// Передаём кодеку сессии поддерживаемые подпротоколы
	stream.first->second.codec.subprotocols(this->_server._subprotocols);
	// Устанавливаем способ кадрирования транспорта сессии
	stream.first->second.ctx.framing = framing;
	// Возвращаем состояние сессии
	return stream.first->second;
}
/**
 * @brief Метод завершения сессии после принятого кадра закрытия
 *
 * @param sid  идентификатор потока
 * @param code код закрытия соединения
 *
 */
void awh::server::Websocket::Front::drop([[maybe_unused]] const uint64_t sid, const uint64_t code) noexcept {
	// Соединение без мультиплексирования закрывается целиком
	this->_server.close(this->_eid, code, "");
}
/**
 * @brief Метод обработки получения данных соединения
 *
 * @param buffer буфер входящих данных
 * @param size   размер буфера входящих данных
 *
 */
void awh::server::Websocket::Front::read(const uint8_t * buffer, const size_t size) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ищем состояние единственной сессии соединения
		peer_t * peer = this->state(0);
		// Если сессия переключена и данные переданы
		if((peer != nullptr) && peer->upgraded && (buffer != nullptr) && (size > 0))
			// Разбираем кадры WebSocket из октетов соединения
			this->parse(0, *peer, buffer, size);
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {buffer, size}, log::flag_t::CRITICAL, error.what());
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
 * @brief Метод обработки готовности потока к отправке
 *
 * @param sid  идентификатор потока
 * @param room объём доступного окна потока
 *
 */
void awh::server::Websocket::Front::writable([[maybe_unused]] const uint64_t sid, [[maybe_unused]] const size_t room) noexcept {}
/**
 * @brief Метод обработки данных потока QUIC
 *
 * @param sid  идентификатор потока QUIC
 * @param data данные потока
 * @param fin  признак завершения потока
 *
 */
void awh::server::Websocket::Front::stream([[maybe_unused]] const uint64_t sid, [[maybe_unused]] const string & data, [[maybe_unused]] const bool fin) noexcept {}
/**
 * @brief Метод закрытия сессии кадром закрытия
 *
 * @param sid    идентификатор потока
 * @param code   код закрытия соединения
 * @param reason причина закрытия соединения
 *
 */
void awh::server::Websocket::Front::close(const uint64_t sid, const uint64_t code, string_view reason) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ищем состояние сессии по идентификатору потока
		peer_t * peer = this->state(sid);
		// Если сессия найдена и переключена на WebSocket
		if((peer != nullptr) && peer->upgraded)
			// Отправляем кадр закрытия сессии
			this->sendFrame(sid, proto::websocket_t::opcode_t::CLOSE, closePayload(code, reason), true);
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
 * @brief Метод отправки сообщения сессии
 *
 * @param sid    идентификатор потока
 * @param buffer буфер данных сообщения
 * @param size   размер буфера данных сообщения
 * @param text   признак текстового сообщения
 * @return       результат отправки сообщения
 *
 */
bool awh::server::Websocket::Front::send(const uint64_t sid, const void * buffer, const size_t size, const bool text) noexcept {
	// Формируем полезную нагрузку сообщения
	const vector <uint8_t> payload(static_cast <const uint8_t *> (buffer), static_cast <const uint8_t *> (buffer) + size);
	// Выбираем код операции по виду сообщения
	const proto::websocket_t::opcode_t opcode = text ? proto::websocket_t::opcode_t::TEXT : proto::websocket_t::opcode_t::BINARY;
	// Отправляем сообщение завершающим кадром
	return this->sendFrame(sid, opcode, payload, true);
}
/**
 * @brief Метод отправки кадра WebSocket сессии
 *
 * @param sid     идентификатор потока
 * @param opcode  код операции кадра
 * @param payload полезная нагрузка кадра
 * @param fin     признак завершающего кадра
 * @return        результат отправки кадра
 *
 */
bool awh::server::Websocket::Front::sendFrame(const uint64_t sid, const proto::websocket_t::opcode_t opcode, const vector <uint8_t> & payload, const bool fin) noexcept {
	// Результат работы функции
	bool result = false;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ищем состояние сессии по идентификатору потока
		peer_t * peer = this->state(sid);
		// Если сессия найдена и переключена на WebSocket
		if((peer != nullptr) && peer->upgraded){
			// Размер собранного кадра
			size_t size = 0;
			// Буфер собранного кадра
			uint8_t * data = nullptr;
			// Устанавливаем признак завершающего кадра
			peer->ctx.frame.fin = fin;
			// Устанавливаем код операции собираемого кадра
			peer->ctx.frame.opcode = opcode;
			// Передаём полезную нагрузку кадра
			peer->ctx.frame.payload = payload;
			// Собираем немаскированный кадр сервера
			if(peer->codec.buffer(&data, size, peer->ctx))
				// Отправляем кадр соединению и сверяем размер отправки
				result = (this->_server._unit->server.send(this->_eid, data, size) == size);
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
			log::debug("%s", __PRETTY_FUNCTION__, {sid, static_cast <uint16_t> (opcode), payload.size(), fin}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
		// Сообщаем о неудачной отправке кадра
		result = false;
	}
	// Выводим результат
	return result;
}
/**
 * @brief Конструктор
 *
 * @param server фасад сервера WebSocket
 * @param eid    идентификатор события соединения
 *
 */
awh::server::Websocket::Front::Front(websocket_t & server, const event::id_t eid) noexcept : _eid(eid), _server(server) {}
/**
 * @brief Деструктор
 *
 */
awh::server::Websocket::Front::~Front() noexcept = default;

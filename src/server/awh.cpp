/**
 * @file awh.cpp
 * @date 2026-12-23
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
 * @brief Реализация единого серверного фасада AWH — обслуживание HTTP и Websocket
 *        на одном слушателе, Websocket-сессии поверх HTTP-потоков
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартные заголовочные файлы
 */
#include <iostream>

/**
 * Подключаем заголовочные файлы проекта
 */
#include "../../include/sys/fmk.hpp"
#include "../../include/sys/log.hpp"
#include "../../include/server/awh.hpp"

/**
 * Подключаем общий компонент Websocket-сессии
 */
#include "internal/websocket.hpp"

/**
 * Используем стандартное пространство имён
 */
using namespace std;

/**
 * Если включён режим отладки
 */
#if defined(DEBUG_MODE)
	/**
	 * @brief Пространство имён вспомогательных функций отладочной печати
	 *
	 */
	namespace {
		/**
		 * Пространство имён библиотеки
		 */
		using namespace awh;

		/**
		 * @brief Функция вывода отладочного сообщения в стандартный поток вывода
		 *
		 * @param banner заголовок направления сообщения
		 * @param text   текст сообщения
		 *
		 */
		static __AWH_INLINE__ void __awh_awh_debug__(const string & banner, const string & text) noexcept {
			// Выводим заголовок направления сообщения
			std::cout << "\x1B[33m\x1B[1m^^^^^^^^^ " << banner << " ^^^^^^^^^\x1B[0m" << std::endl;
			// Выводим текст сообщения
			std::cout << text << std::endl << std::flush;
		}
		/**
		 * @brief Функция вывода кадра Websocket в стандартный поток вывода
		 *
		 * @param banner  заголовок направления кадра
		 * @param opcode  код операции кадра
		 * @param payload полезная нагрузка кадра
		 * @param fin     признак завершающего кадра
		 *
		 */
		static __AWH_INLINE__ void __awh_awh_debug_frame__(const string & banner, const proto::websocket_t::opcode_t opcode, const vector <uint8_t> & payload, const bool fin) noexcept {
			// Имя кода операции кадра
			string name = "";
			// Если кадр несёт текстовые данные
			if(opcode == proto::websocket_t::opcode_t::TEXT)
				// Устанавливаем имя текстового кадра
				name = "TEXT";
			// Если кадр несёт двоичные данные
			else if(opcode == proto::websocket_t::opcode_t::BINARY)
				// Устанавливаем имя двоичного кадра
				name = "BINARY";
			// Если кадр продолжает сообщение
			else if(opcode == proto::websocket_t::opcode_t::CONTINUATION)
				// Устанавливаем имя кадра продолжения
				name = "CONTINUATION";
			// Если кадр проверяет доступность
			else if(opcode == proto::websocket_t::opcode_t::PING)
				// Устанавливаем имя кадра проверки доступности
				name = "PING";
			// Если кадр отвечает на проверку доступности
			else if(opcode == proto::websocket_t::opcode_t::PONG)
				// Устанавливаем имя кадра ответа на проверку
				name = "PONG";
			// Если кадр закрывает соединение
			else if(opcode == proto::websocket_t::opcode_t::CLOSE)
				// Устанавливаем имя кадра закрытия
				name = "CLOSE";
			// Иначе имя кода операции неизвестно
			else name = "UNKNOWN";
			// Признак возможности прямого вывода полезной нагрузки
			bool printable = (!payload.empty() && (payload.size() <= 1024));
			// Текст кадра для вывода
			string text = fmk::format("opcode=%s, fin=%u, size=%llu bytes\r\n", name.c_str(), static_cast <uint32_t> (fin ? 1 : 0), static_cast <unsigned long long> (payload.size()));
			/**
			 * Проверяем полезную нагрузку на печатаемость
			 */
			if(printable){
				/**
				 * Перебираем октеты полезной нагрузки
				 */
				for(const uint8_t symbol : payload){
					// Непечатаемые символы запрещают прямой вывод кадра
					if((symbol < 0x20) && (symbol != '\r') && (symbol != '\n') && (symbol != '\t')){
						// Запрещаем прямой вывод полезной нагрузки
						printable = false;
						// Прерываем проверку
						break;
					}
				}
			}
			// Выводим полезную нагрузку либо пометку об её опущении
			if(printable)
				// Дописываем полезную нагрузку кадра
				text.append(reinterpret_cast <const char *> (payload.data()), payload.size());
			// Непечатаемую либо крупную нагрузку опускаем
			else if(!payload.empty())
				// Дописываем пометку об опущении нагрузки
				text.append((payload.size() > 1024) ? "... (payload preview omitted)\r\n" : "... (binary payload omitted)\r\n");
			// Выводим кадр в стандартный поток вывода
			::__awh_awh_debug__(banner, text);
		}
	}
#endif

/**
 * @brief Состояние Websocket-сессии потока
 *
 */
struct awh::server::Awh::Socket {
	// Признак закрытия сессии
	bool closed;
	// Идентификатор потока
	uint64_t sid;
	// Идентификатор события соединения
	event::id_t cid;
	// Общая Websocket-сессия потока
	ws_session_t websocket;
	// Версия HTTP транспорта сессии
	proto::http::version_t version;
	// Очередь недосланных октетов сессии
	vector <uint8_t> outgoing;
	/**
	 * @brief Конструктор структуры состояния одного сокета AF_XDP
	 *
	 * @param cid          идентификатор события соединения
	 * @param sid          идентификатор потока
	 * @param version      версия HTTP транспорта
	 * @param subprotocols список поддерживаемых подпротоколов
	 * @param crypto       объект криптографии для выработки ключа ответа
	 * @param permessage   признак поддержки permessage-deflate
	 * @param maxMessage   предельный размер сообщения
	 *
	 */
	explicit Socket(const event::id_t cid, const uint64_t sid, const proto::http::version_t version, const vector <string> & subprotocols, const crypto_t * crypto, const bool permessage, const size_t maxMessage) noexcept :
	 closed(false), sid(sid), cid(cid), version(version) {
		// Настраиваем общую Websocket-сессию потока
		this->websocket.configure(crypto, subprotocols, permessage, maxMessage);
		// Устанавливаем потоковый способ кадрирования
		this->websocket.ctx.framing = proto::websocket_t::framing_t::STREAM;
	}
};

/**
 * @brief Конструктор структуры активации компрессии/декомпрессии Websocket
 *
 */
awh::server::Awh::Permessage::Permessage() noexcept : encode(false), decode(false) {}

/**
 * @brief Метод досылки очереди Websocket-сессии
 *
 * @param session состояние сессии
 *
 */
void awh::server::Awh::flush(Socket & session) noexcept {
	// Досылаем очередь только для HTTP/1.1
	if((session.version == proto::http::version_t::HTTP1_1) && !session.outgoing.empty()){
		// Отправляем накопленные октеты соединению
		const size_t sent = server_t::send(session.cid, session.outgoing.data(), session.outgoing.size());
		// Если часть октетов отправлена - удаляем её из очереди
		if(sent > 0)
			// Удаляем отправленные октеты
			session.outgoing.erase(session.outgoing.begin(), session.outgoing.begin() + sent);
	}
}
/**
 * @brief Метод диспетчеризации разобранного кадра
 *
 * @param session состояние сессии
 * @return        признак продолжения разбора
 *
 */
bool awh::server::Awh::dispatch(Socket & session) noexcept {
	// Признак продолжения разбора
	bool result = true;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Выводим принятый кадр Websocket в стандартный поток вывода
			::__awh_awh_debug_frame__("RECEIVE MESSAGE", session.websocket.ctx.frame.opcode, session.websocket.ctx.frame.payload, session.websocket.ctx.frame.fin);
		#endif
		/**
		 * Определяем код операции разобранного кадра
		 */
		switch(static_cast <uint8_t> (session.websocket.ctx.frame.opcode)){
			// Кадр несёт текстовые или двоичные данные
			case static_cast <uint8_t> (proto::websocket_t::opcode_t::TEXT):
			case static_cast <uint8_t> (proto::websocket_t::opcode_t::BINARY): {
				// Сообщение отдаётся потребителю только по завершающему кадру
				if(session.websocket.ctx.frame.fin && this->_callback.is("message"))
					// Передаём собранное сообщение потребителю
					this->_callback.call <void (const event::id_t, const uint64_t, const uint8_t *, const size_t, const bool)> ("message", session.cid, session.sid, session.websocket.ctx.message.data(), session.websocket.ctx.message.size(), session.websocket.ctx.frame.opcode == proto::websocket_t::opcode_t::TEXT);
			} break;
			// Кадр проверяет доступность соединения
			case static_cast <uint8_t> (proto::websocket_t::opcode_t::PING): {
				// Отвечаем кадром PONG с той же полезной нагрузкой
				this->frame(session, proto::websocket_t::opcode_t::PONG, session.websocket.ctx.frame.payload, true);
				// Если коллбэк установлен, уведомляем потребителя
				if(this->_callback.is("ping"))
					// Передаём событие проверки доступности
					this->_callback.call <void (const event::id_t, const uint64_t, const uint8_t *, const size_t)> ("ping", session.cid, session.sid, session.websocket.ctx.frame.payload.data(), session.websocket.ctx.frame.payload.size());
			} break;
			// Кадр отвечает на проверку доступности
			case static_cast <uint8_t> (proto::websocket_t::opcode_t::PONG): {
				// Если коллбэк установлен, уведомляем потребителя
				if(this->_callback.is("pong"))
					// Передаём событие ответа на проверку
					this->_callback.call <void (const event::id_t, const uint64_t, const uint8_t *, const size_t)> ("pong", session.cid, session.sid, session.websocket.ctx.frame.payload.data(), session.websocket.ctx.frame.payload.size());
			} break;
			// Кадр закрывает сессию
			case static_cast <uint8_t> (proto::websocket_t::opcode_t::CLOSE): {
				// Уведомляем потребителя о закрытии сессии
				if(this->_callback.is("close"))
					// Передаём код закрытия сессии
					this->_callback.call <void (const event::id_t, const uint64_t, const uint16_t)> ("close", session.cid, session.sid, static_cast <uint16_t> (session.websocket.ctx.closeCode));
				// Помечаем сессию закрытой
				session.closed = true;
				// Прерываем разбор за кадром закрытия
				result = false;
			} break;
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
			log::debug("%s", __PRETTY_FUNCTION__, {}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
		// Сообщаем об отказе диспетчеризации
		result = false;
	}
	// Возвращаем результат диспетчеризации
	return result;
}
/**
 * @brief Метод поиска Websocket-сессии потока
 *
 * @param cid идентификатор события соединения
 * @param sid идентификатор потока
 * @return    состояние сессии либо nullptr
 *
 */
awh::server::Awh::Socket * awh::server::Awh::socket(const event::id_t cid, const uint64_t sid) noexcept {
	// Ищем сессию по паре идентификаторов
	auto entry = this->_sockets.find(make_pair(cid, sid));
	// Возвращаем найденную сессию либо nullptr
	return ((entry != this->_sockets.end()) ? entry->second.get() : nullptr);
}
/**
 * @brief Метод разбора и диспетчеризации кадров Websocket
 *
 * @param session состояние сессии
 * @param data    буфер входящих октетов
 * @param size    размер буфера входящих октетов
 * @return        признак продолжения разбора
 *
 */
bool awh::server::Awh::parse(Socket & session, const uint8_t * data, const size_t size) noexcept {
	// Разбираем кадры общим компонентом Websocket-сессии
	return session.websocket.parse(data, size,
		[this, &session]() noexcept {
			// Диспетчеризуем разобранный кадр
			return this->dispatch(session);
		},
		[this, &session](const proto::websocket_t::close_t code) noexcept {
			// Формируем полезную нагрузку кадра закрытия при нарушении протокола
			const vector <uint8_t> payload = {
				static_cast <uint8_t> ((static_cast <uint16_t> (code) >> 8) & 0xFF),
				static_cast <uint8_t> (static_cast <uint16_t> (code) & 0xFF)
			};
			// Отправляем кадр закрытия с кодом нарушения протокола
			this->frame(session, proto::websocket_t::opcode_t::CLOSE, payload, true);
			// Помечаем сессию закрытой при нарушении протокола
			session.closed = true;
		}
	);
}
/**
 * @brief Метод отправки октетов Websocket-сессии
 *
 * @param session состояние сессии
 * @param buffer  буфер октетов
 * @param size    размер буфера октетов
 * @return        результат отправки
 *
 */
bool awh::server::Awh::sendOctets(Socket & session, const uint8_t * buffer, const size_t size) noexcept {
	// Без октетов отправлять нечего
	if((buffer == nullptr) || (size == 0))
		// Возвращаем успешный результат
		return true;
	// Если версия HTTP/1.1 — отправляем кадры напрямую соединению
	if(session.version == proto::http::version_t::HTTP1_1){
		// Если ранее остались недосланные октеты - дописываем новые в очередь
		if(!session.outgoing.empty()){
			// Дописываем октеты в очередь
			session.outgoing.insert(session.outgoing.end(), buffer, buffer + size);
			// Возвращаем успешный результат
			return true;
		}
		// Отправляем октеты соединению
		const size_t sent = server_t::send(session.cid, buffer, size);
		// Если транспорт принял не все октеты - сохраняем остаток
		if(sent < size)
			// Сохраняем недосланный остаток
			session.outgoing.insert(session.outgoing.end(), buffer + sent, buffer + size);
		// Возвращаем успешный результат
		return true;
	}
	// Для HTTP/2 и HTTP/3 отправляем кадр потоком через очередь фронта
	web_t::sendData(session.cid, session.sid, buffer, size, false);
	// Возвращаем успешный результат
	return true;
}
/**
 * @brief Метод отправки кадра Websocket
 *
 * @param session состояние сессии
 * @param opcode  код операции кадра
 * @param payload полезная нагрузка кадра
 * @param fin     признак завершающего кадра
 * @return        результат отправки
 *
 */
bool awh::server::Awh::frame(Socket & session, const proto::websocket_t::opcode_t opcode, const vector <uint8_t> & payload, const bool fin) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Выводим отправляемый кадр Websocket в стандартный поток вывода
			::__awh_awh_debug_frame__("SEND MESSAGE", opcode, payload, fin);
		#endif
		// Собранный кадр Websocket
		vector <uint8_t> data;
		// Собираем немаскированный кадр через общую сессию
		if(session.websocket.frame(opcode, payload, fin, data))
			// Отправляем собранный кадр сессии
			return this->sendOctets(session, data.data(), data.size());
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
	// Сообщаем об отказе отправки
	return false;
}
/**
 * @brief Метод обработки прямых данных соединения
 *
 * @param cid    идентификатор события соединения
 * @param buffer буфер данных
 * @param size   размер буфера данных
 * @return       признак обработки данных
 *
 */
bool awh::server::Awh::directRead(const event::id_t cid, const uint8_t * buffer, const size_t size) noexcept {
	// Ищем Websocket-сессию прямого соединения
	Socket * session = this->socket(cid, 0);
	// Если сессия не найдена или уже закрыта, данные не наши
	if((session == nullptr) || session->closed)
		// Возвращаем отказ обработки
		return false;
	// Разбираем поступившие октеты сессии
	this->parse(* session, buffer, size);
	// Возвращаем успешную обработку
	return true;
}
/**
 * @brief Метод проверки прямого протокола соединения
 *
 * @param cid      идентификатор события соединения
 * @param type     тип сокета соединения
 * @param protocol протокол транспорта соединения
 * @return         признак перехвата соединения
 *
 */
bool awh::server::Awh::directProtocol(const event::id_t cid, const event::type_t type, [[maybe_unused]] const event::protocol_t protocol) noexcept {
	// Прямой Websocket обслуживается только при включённом режиме и разрешённом протоколе
	if(!this->_direct || (this->_mode == mode_t::HTTP) || (protocol != event::protocol_t::SCTP))
		// Возвращаем отказ перехвата
		return false;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Создаём Websocket-сессию прямого соединения
		auto item = make_unique <Socket> (cid, 0, proto::http::version_t::HTTP1_1, this->_subprotocols, & this->_crypto, (this->_permessage.encode || this->_permessage.decode), this->_maxMessage);
		// Устанавливаем способ кадрирования по типу сокета SCTP
		item->websocket.ctx.framing = ((type == event::type_t::SEQPACKET) ? proto::websocket_t::framing_t::MESSAGE : proto::websocket_t::framing_t::STREAM);
		// Сохраняем Websocket-сессию соединения
		this->_sockets.emplace(make_pair(cid, static_cast <uint64_t> (0)), ::move(item));
		// Если коллбэк открытия установлен, уведомляем потребителя
		if(this->_callback.is("open"))
			// Передаём событие открытия Websocket-сессии
			this->_callback.call <void (const event::id_t, const uint64_t)> ("open", cid, static_cast <uint64_t> (0));
		// Возвращаем успешный перехват соединения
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
			log::debug("%s", __PRETTY_FUNCTION__, {}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
	// Возвращаем отказ перехвата
	return false;
}
/**
 * @brief Метод обработки закрытия соединения с переключёнными потоками
 *
 * @param cid идентификатор события соединения
 *
 */
void awh::server::Awh::upgradeClosed(const event::id_t cid) noexcept {
	/**
	 * Удаляем все Websocket-сессии закрытого соединения
	 */
	for(auto i = this->_sockets.begin(); i != this->_sockets.end();){
		// Если сессия принадлежит закрытому соединению, удаляем её
		if(i->first.first == cid)
			// Удаляем сессию и получаем следующий элемент
			i = this->_sockets.erase(i);
		// Иначе переходим к следующей сессии
		else ++i;
	}
}
/**
 * @brief Метод обработки готовности переключённого потока к записи
 *
 * @param cid идентификатор события соединения
 * @param sid идентификатор потока
 *
 */
void awh::server::Awh::upgradeWritable(const event::id_t cid, const uint64_t sid) noexcept {
	// Ищем Websocket-сессию потока
	Socket * session = this->socket(cid, sid);
	// Если сессия найдена, досылаем её очередь
	if(session != nullptr)
		// Досылаем очередь отправки сессии
		this->flush(* session);
}
/**
 * @brief Метод обработки данных переключённого потока
 *
 * @param cid  идентификатор события соединения
 * @param sid  идентификатор потока
 * @param data буфер данных
 * @param size размер буфера данных
 * @param fin  признак завершения потока
 *
 */
void awh::server::Awh::upgradeData(const event::id_t cid, const uint64_t sid, const uint8_t * data, const size_t size, const bool fin) noexcept {
	// Ищем Websocket-сессию потока
	Socket * session = this->socket(cid, sid);
	// Если сессия не найдена или уже закрыта, обрабатывать нечего
	if((session == nullptr) || session->closed)
		// Выходим из метода
		return;
	// Разбираем поступившие октеты сессии
	this->parse(* session, data, size);
	// При завершении потока помечаем сессию закрытой
	if(fin)
		// Помечаем сессию закрытой
		session->closed = true;
}
/**
 * @brief Метод обработки запроса переключения протокола
 *
 * @param cid     идентификатор события соединения
 * @param sid     идентификатор потока
 * @param request разобранный запрос клиента
 * @param headers заголовки запроса клиента
 * @return        признак перехвата запроса
 *
 */
bool awh::server::Awh::upgradeRequest(const event::id_t cid, const uint64_t sid, const proto::http::request_t & request, const proto::http::headers_t & headers) noexcept {
	// В режиме HTTP переключение протокола не выполняется
	if(this->_mode == mode_t::HTTP)
		// Возвращаем отказ перехвата
		return false;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Признак корректного запроса переключения
		bool switchable = false;
		// Признак запроса HTTP/1.1
		const bool http1 = (request.version == proto::http::version_t::HTTP1_1);
		// Для HTTP/1.1 требуется GET с заголовком Upgrade: websocket
		if(http1)
			// Проверяем метод и заголовок переключения
			switchable = ((request.method == proto::http::method_t::GET) && headers.has("upgrade") && fmk::compare(headers.at("upgrade"), "websocket"));
		// Для HTTP/2 и HTTP/3 требуется расширенный CONNECT с протоколом websocket
		else
			// Проверяем метод и псевдозаголовок протокола
			switchable = ((request.method == proto::http::method_t::CONNECT) && headers.has(":protocol") && fmk::compare(headers.at(":protocol"), "websocket"));
		// Если запрос не является переключением на Websocket, отказываем
		if(!switchable){
			// В режиме только Websocket отклоняем обычные HTTP-запросы
			if(this->_mode == mode_t::WEBSOCKET){
				// Код состояния отказа обслуживания HTTP
				const uint16_t code = 400;
				// Заголовки ответа отказа обслуживания HTTP
				proto::http::headers_t response;
				// Отправляем ответ отказа обслуживания HTTP
				web_t::send(cid, sid, code, string(proto::http::statusMessage(code)), response);
				// Возвращаем перехват запроса
				return true;
			}
			// Возвращаем отказ перехвата
			return false;
		}
		// Создаём Websocket-сессию потока
		auto item = make_unique <Socket> (cid, sid, request.version, this->_subprotocols, & this->_crypto, (this->_permessage.encode || this->_permessage.decode), this->_maxMessage);
		// Признак отказа по неразрешённому источнику запроса
		bool forbidden = false;
		// Проверяем запрос рукопожатия общей сессией
		if(!item->websocket.handshakeRequest(headers, this->_origins, forbidden)){
			// Код состояния ответа отказа переключения протокола
			const uint16_t code = (forbidden ? 403 : 400);
			// Заголовки ответа отказа переключения протокола
			proto::http::headers_t response;
			// Отправляем HTTP-ответ отказа переключения
			web_t::send(cid, sid, code, string(proto::http::statusMessage(code)), response);
			// Возвращаем перехват запроса, чтобы он не ушёл HTTP-обработчику
			return true;
		}
		// Формируем параметры ответа на рукопожатие
		const proto::websocket_t::handshake_t answer = item->websocket.response();
		// Запоминаем согласование permessage-deflate в контексте сессии
		item->websocket.ctx.negotiated = answer.permessageDeflate;
		// Включаем кодирование при согласованном расширении и разрешённом направлении
		item->websocket.ctx.encode.enabled = answer.permessageDeflate && this->_permessage.encode;
		// Включаем декодирование при согласованном расширении и разрешённом направлении
		item->websocket.ctx.decode.enabled = answer.permessageDeflate && this->_permessage.decode;
		// Если версия HTTP/1.1 — отправляем ответ переключения напрямую
		if(http1){
			// Текст ответа переключения протокола
			string response = "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-Websocket-Accept: ";
			// Дописываем ключ ответа сервера
			response.append(answer.accept);
			// Завершаем строку заголовка
			response.append("\r\n");
			// Если подпротокол выбран, добавляем его заголовок
			if(!answer.protocol.empty())
				// Дописываем выбранный подпротокол
				response.append("Sec-Websocket-Protocol: ").append(answer.protocol).append("\r\n");
			// Если согласовано сжатие сообщений, добавляем заголовок расширения
			if(answer.permessageDeflate)
				// Дописываем согласованное расширение permessage-deflate
				response.append("Sec-Websocket-Extensions: ").append(websocketExtensionHeader(answer)).append("\r\n");
			// Завершаем заголовки ответа
			response.append("\r\n");
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Выводим ответ переключения протокола в стандартный поток вывода
				::__awh_awh_debug__("RESPONSE", response);
			#endif
			// Отправляем ответ переключения соединению
			const size_t sent = server_t::send(cid, response.data(), response.size());
			// Если транспорт принял не все октеты - сохраняем остаток
			if(sent < response.size())
				// Сохраняем недосланный остаток ответа
				item->outgoing.insert(item->outgoing.end(), reinterpret_cast <const uint8_t *> (response.data()) + sent, reinterpret_cast <const uint8_t *> (response.data()) + response.size());
		// Для HTTP/2 и HTTP/3 отправляем заголовки ответа переключения
		} else {
			// Заголовки ответа переключения протокола
			proto::http::headers_t response(make_unique <proto::http::response_t> (request.version, static_cast <uint16_t> (200), string("OK")));
			// Устанавливаем ключ ответа сервера
			response.emplace("Sec-Websocket-Accept", answer.accept, proto::http::headers_t::mode_t::REPLACE);
			// Если подпротокол выбран, добавляем его заголовок
			if(!answer.protocol.empty())
				// Устанавливаем выбранный подпротокол
				response.emplace("Sec-Websocket-Protocol", answer.protocol, proto::http::headers_t::mode_t::REPLACE);
			// Если согласовано сжатие сообщений, добавляем заголовок расширения
			if(answer.permessageDeflate)
				// Устанавливаем согласованное расширение permessage-deflate
				response.emplace("Sec-Websocket-Extensions", websocketExtensionHeader(answer), proto::http::headers_t::mode_t::REPLACE);
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Версия протокола HTTP для отладочного вывода
				const string version = ((request.version == proto::http::version_t::HTTP2) ? "HTTP/2" : "HTTP/3");
				// Текст ответа переключения протокола
				string text = version + " 200 OK\r\n";
				/**
				 * Перебираем заголовки ответа переключения
				 */
				for(const auto & field : response)
					// Дописываем строку заголовка ответа
					text.append(field.name).append(": ").append(field.value).append("\r\n");
				// Выводим ответ переключения протокола в стандартный поток вывода
				::__awh_awh_debug__("RESPONSE", text);
			#endif
			// Отправляем заголовки ответа переключения
			if(!this->upgradeHeaders(cid, sid, response))
				// Возвращаем отказ перехвата
				return false;
		}
		// Сохраняем Websocket-сессию потока
		this->_sockets.emplace(make_pair(cid, sid), ::move(item));
		// Если коллбэк открытия установлен, уведомляем потребителя
		if(this->_callback.is("open"))
			// Передаём событие открытия Websocket-сессии
			this->_callback.call <void (const event::id_t, const uint64_t)> ("open", cid, sid);
		// Возвращаем успешный перехват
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
			log::debug("%s", __PRETTY_FUNCTION__, {}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
	// Возвращаем отказ перехвата
	return false;
}
/**
 * @brief Метод установки режима обслуживаемых протоколов
 *
 * @param mode режим обслуживаемых протоколов
 *
 */
void awh::server::Awh::mode(const mode_t mode) noexcept {
	// Запоминаем режим обслуживаемых протоколов
	this->_mode = mode;
}
/**
 * @brief Метод настройки слушателя по адресу
 *
 * @param url адрес слушателя
 * @return    результат настройки
 *
 */
bool awh::server::Awh::bind(const uri_t & url) noexcept {
	// Если адрес не разобран, настройка невозможна
	if(url.empty() || (url.type() == uri_t::type_t::NONE) || url.scheme().empty() || url.host().empty())
		// Возвращаем отказ
		return false;
	// Проверяем допустимую схему слушателя
	const bool scheme = ((url.scheme() == "http") || (url.scheme() == "https") || (url.scheme() == "ws") || (url.scheme() == "wss"));
	// Если схема не поддерживается, отказываем
	if(!scheme)
		// Возвращаем отказ
		return false;
	// Для HTTP/3 используется датаграммный транспорт QUIC, для остальных версий — TCP
	if(this->_version == proto::http::version_t::HTTP3)
		// Инициализируем датаграммный слушатель QUIC
		this->init(event::family_t::IPV4, event::type_t::DATAGRAM, event::protocol_t::QUIC);
	// Для остальных версий используется потоковый TCP
	else
		// Инициализируем потоковый слушатель TCP
		this->init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
	// Включаем распознавание протоколов по преамбуле
	this->multi(true);
	// Устанавливаем адрес слушателя
	if(!this->setHost(url.host()))
		// Возвращаем отказ
		return false;
	// Устанавливаем порт слушателя
	if(!this->setPort(url.port()))
		// Возвращаем отказ
		return false;
	// Возвращаем успешную настройку
	return true;
}
/**
 * @brief Метод установки предельного размера сообщения Websocket
 *
 * @param size предельный размер сообщения в октетах (0 — предел не задан)
 *
 */
void awh::server::Awh::maxMessage(const size_t size) noexcept {
	// Запоминаем предельный размер сообщения
	this->_maxMessage = size;
}
/**
 * @brief Метод включения прямого Websocket без HTTP-рукопожатия
 *
 * @param enabled признак включения прямого режима
 *
 */
void awh::server::Awh::direct(const bool enabled) noexcept {
	// Запоминаем признак прямого режима
	this->_direct = enabled;
}
/**
 * @brief Метод включения permessage-deflate
 *
 * @param enabled признак включения сжатия сообщений
 *
 */
void awh::server::Awh::permessageDeflate(const bool enabled) noexcept {
	// Запоминаем признак сжатия исходящих сообщений
	this->_permessage.encode = enabled;
	// Запоминаем признак приёма сжатых сообщений
	this->_permessage.decode = enabled;
}
/**
 * @brief Метод включения направления permessage-deflate
 *
 * @param event   направление обработки данных
 * @param enabled признак включения сжатия направления
 *
 */
void awh::server::Awh::permessageDeflate(const compressor::event_t event, const bool enabled) noexcept {
	// Если направление кодирования — запоминаем признак сжатия исходящих сообщений
	if(event == compressor::event_t::ENCODE)
		// Запоминаем признак сжатия исходящих сообщений
		this->_permessage.encode = enabled;
	// Если направление декодирования — запоминаем признак приёма сжатых сообщений
	else if(event == compressor::event_t::DECODE)
		// Запоминаем признак приёма сжатых сообщений
		this->_permessage.decode = enabled;
}
/**
 * @brief Метод установки версии протокола HTTP
 *
 * @param version версия протокола HTTP
 *
 */
void awh::server::Awh::version(const proto::http::version_t version) noexcept {
	// Запоминаем версию протокола HTTP
	this->_version = version;
	// Устанавливаем версию протокола HTTP базового фасада
	web_t::version(version);
}
/**
 * @brief Метод установки списка разрешённых источников запроса Websocket
 *
 * @param origins список разрешённых значений заголовка Origin (пустой — проверка не ведётся)
 *
 */
void awh::server::Awh::origins(const vector <string> & origins) noexcept {
	// Запоминаем список разрешённых источников запроса
	this->_origins = origins;
}
/**
 * @brief Метод установки списка поддерживаемых подпротоколов Websocket
 *
 * @param subprotocols список поддерживаемых подпротоколов
 *
 */
void awh::server::Awh::subprotocols(const vector <string> & subprotocols) noexcept {
	// Запоминаем список поддерживаемых подпротоколов
	this->_subprotocols = subprotocols;
}
/**
 * @brief Метод закрытия Websocket-сессии потока
 *
 * @param cid    идентификатор события соединения
 * @param sid    идентификатор потока
 * @param code   код закрытия
 * @param reason причина закрытия
 *
 */
void awh::server::Awh::close(const event::id_t cid, const uint64_t sid, const uint64_t code, string_view reason) noexcept {
	// Ищем Websocket-сессию потока
	Socket * session = this->socket(cid, sid);
	// Если сессия не найдена - закрываем средствами базового фасада
	if(session == nullptr){
		// Закрываем поток средствами базового фасада
		web_t::close(cid, sid, code, reason);
		// Выходим из метода
		return;
	}
	// Если сессия уже закрыта, повторно кадр не отправляем
	if(session->closed)
		// Выходим из метода
		return;
	// Формируем полезную нагрузку кадра закрытия
	vector <uint8_t> payload;
	// Резервируем место под код и причину закрытия
	payload.reserve(2 + reason.size());
	// Записываем старший октет кода закрытия
	payload.push_back(static_cast <uint8_t> ((code >> 8) & 0xFF));
	// Записываем младший октет кода закрытия
	payload.push_back(static_cast <uint8_t> (code & 0xFF));
	// Дописываем причину закрытия
	payload.insert(payload.end(), reason.begin(), reason.end());
	// Отправляем кадр закрытия сессии
	this->frame(* session, proto::websocket_t::opcode_t::CLOSE, payload, true);
	// Помечаем сессию закрытой
	session->closed = true;
}
/**
 * @brief Метод отправки PING Websocket
 *
 * @param cid    идентификатор события соединения
 * @param sid    идентификатор потока
 * @param buffer буфер полезной нагрузки
 * @param size   размер полезной нагрузки
 * @return       результат отправки
 *
 */
bool awh::server::Awh::ping(const event::id_t cid, const uint64_t sid, const void * buffer, const size_t size) noexcept {
	// Ищем Websocket-сессию потока
	Socket * session = this->socket(cid, sid);
	// Если сессия не найдена или закрыта, отправка невозможна
	if((session == nullptr) || session->closed)
		// Возвращаем отказ
		return false;
	// Формируем полезную нагрузку кадра
	vector <uint8_t> payload;
	// Если данные переданы, копируем их
	if((buffer != nullptr) && (size > 0))
		// Копируем октеты полезной нагрузки
		payload.assign(static_cast <const uint8_t *> (buffer), static_cast <const uint8_t *> (buffer) + size);
	// Отправляем кадр проверки доступности
	return this->frame(* session, proto::websocket_t::opcode_t::PING, payload, true);
}
/**
 * @brief Метод отправки сообщения Websocket
 *
 * @param cid    идентификатор события соединения
 * @param sid    идентификатор потока
 * @param buffer буфер полезной нагрузки
 * @param size   размер полезной нагрузки
 * @param text   признак текстового сообщения
 * @return       результат отправки
 *
 */
bool awh::server::Awh::sendMessage(const event::id_t cid, const uint64_t sid, const void * buffer, const size_t size, const bool text) noexcept {
	// Ищем Websocket-сессию потока
	Socket * session = this->socket(cid, sid);
	// Если сессия не найдена или закрыта, отправка невозможна
	if((session == nullptr) || session->closed)
		// Возвращаем отказ
		return false;
	// Формируем полезную нагрузку кадра
	vector <uint8_t> payload;
	// Если данные переданы, копируем их
	if((buffer != nullptr) && (size > 0))
		// Копируем октеты полезной нагрузки
		payload.assign(static_cast <const uint8_t *> (buffer), static_cast <const uint8_t *> (buffer) + size);
	// Отправляем кадр текстового или двоичного сообщения
	return this->frame(* session, (text ? proto::websocket_t::opcode_t::TEXT : proto::websocket_t::opcode_t::BINARY), payload, true);
}
/**
 * @brief Конструктор класса единого сервера AWH
 *
 */
awh::server::Awh::Awh() noexcept :
 _direct(false), _maxMessage(0), _mode(mode_t::BOTH),
 _version(proto::http::version_t::HTTP1_1) {}
/**
 * @brief Конструктор с контекстом безопасности TLS
 *
 * @param cts идентификатор шаблона контекста безопасности TLS
 *
 */
awh::server::Awh::Awh(const tls::coder::id_t cts) noexcept :
 web_t(cts), _direct(false), _maxMessage(0), _mode(mode_t::BOTH),
 _version(proto::http::version_t::HTTP1_1) {}
/**
 * @brief Деструктор класса единого сервера AWH
 *
 */
awh::server::Awh::~Awh() noexcept = default;

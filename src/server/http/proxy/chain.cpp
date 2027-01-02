/**
 * @file chain.cpp
 * @date 2026-12-02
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
 * @brief Реализация исполнителя переговоров со звеньями цепочки вышестоящих прокси
 *
 * @copyright Copyright © 2026
 *
 */
/**
 * Подключаем внутренний заголовочный файл модуля
 */
#include "internal/chain.hpp"

/**
 * Используем стандартное пространство имён
 */
using namespace std;

/**
 * @brief Метод извлечения очередного кадра запроса из парсера SOCKS5
 *
 * @param wire буфер октетов очередного кадра запроса
 * @return     результат извлечения
 *
 */
bool awh::server::HttpProxy::Chain::emit(string & wire) noexcept {
	// Размер данных кадра запроса
	size_t size = 0;
	// Буфер данных кадра запроса
	uint8_t * buffer = nullptr;
	/**
	 * Если кадр запроса не извлечён — возвращаем отрицательный результат
	 */
	if(!this->_socks5.buffer(&buffer, size, this->_ctx))
		// Возвращаем отрицательный результат извлечения
		return false;
	// Добавляем извлечённый кадр запроса к буферу отправки
	if((buffer != nullptr) && (size > 0))
		// Копируем кадр запроса в буфер отправки
		wire.append(reinterpret_cast <const char *> (buffer), size);
	// Возвращаем положительный результат извлечения
	return true;
}
/**
 * @brief Метод формирования запроса текущему звену цепочки
 *
 * @param wire буфер октетов запроса текущему звену
 * @return     результат формирования
 *
 */
bool awh::server::HttpProxy::Chain::request(string & wire) noexcept {
	// Имя узла цели текущего звена
	string host = "";
	// Порт цели текущего звена
	uint16_t port = 0;
	// Текущее звено цепочки
	const upstream_t & hop = this->_hops[this->_index];
	// Определяем цель текущего звена цепочки
	this->endpoint(host, port);
	/**
	 * Определяем протокол текущего звена цепочки
	 */
	switch(static_cast <uint8_t> (hop.type)){
		// Если звено работает по протоколу SOCKS5
		case static_cast <uint8_t> (upstream_type_t::SOCKS5): {
			// Сбрасываем состояние переговоров для нового звена
			this->_ctx.state = proto::socks5_t::state_t::NONE;
			// Сбрасываем статус ответа предыдущего звена
			this->_ctx.status = proto::socks5_t::status_t::SUCCESS;
			// Устанавливаем команду подключения звена
			this->_ctx.command = proto::socks5_t::command_t::CONNECT;
			// Сбрасываем адрес цели предыдущего звена
			this->_ctx.host.reset(nullptr);
			// Устанавливаем учётные данные звена
			this->_socks5.setUser(hop.user, hop.pass);
			/**
			 * Если адрес цели не установлен в контекст переговоров
			 */
			if(!this->host(host, port)){
				// Запоминаем сообщение об ошибке переговоров
				this->_error = "SOCKS5 target of the upstream hop is not set";
				// Возвращаем отрицательный результат формирования
				return false;
			}
			// Извлекаем кадр приветствия звену
			return this->emit(wire);
		}
		// Если звено работает по протоколу HTTP
		case static_cast <uint8_t> (upstream_type_t::HTTP): {
			// Адрес цели в authority-form
			const string authority = this->authority(host, port);
			// Формируем запрос установки туннеля звену
			wire += ("CONNECT " + authority + " HTTP/1.1\r\nHost: " + authority + "\r\n");
			// Если звено требует авторизацию — предъявляем пару имя/пароль
			if(!hop.user.empty())
				// Добавляем заголовок авторизации Basic на звене
				wire += ("Proxy-Authorization: Basic " + this->_crypto.encrypt <string> ((hop.user + ":" + hop.pass), crypto_t::hash_t::NONE, crypto_t::cipher_t::BASE64) + "\r\n");
			// Завершаем блок заголовков запроса звена
			wire += "\r\n";
			// Возвращаем положительный результат формирования
			return true;
		}
		// Иначе тип звена не поддерживается
		default:
			// Запоминаем сообщение об ошибке переговоров
			this->_error = "invalid upstream hop type";
	}
	// Возвращаем отрицательный результат формирования
	return false;
}
/**
 * @brief Метод разбора ответов звена HTTP CONNECT
 *
 * @param wire буфер октетов очередного запроса звену
 * @return     результат продвижения переговоров
 *
 */
awh::server::HttpProxy::Chain::step_t awh::server::HttpProxy::Chain::http(string & wire) noexcept {
	// Ищем конец блока заголовков ответа звена
	const size_t end = this->_rx.find("\r\n\r\n");
	// Если блок заголовков ещё не накоплен — ждём продолжение
	if(end == string::npos)
		// Продолжаем переговоры по мере поступления данных
		return step_t::MORE;
	// Смещение конца стартовой строки ответа звена
	const size_t line = this->_rx.find("\r\n");
	/**
	 * Если стартовая строка ответа не извлечена — переговоры завершились отказом
	 */
	if(line == string::npos){
		// Запоминаем сообщение об ошибке переговоров
		this->_error = "invalid HTTP answer of the upstream hop";
		// Возвращаем отказ переговоров
		return step_t::FAIL;
	}
	// Стартовая строка ответа звена без перевода строки
	const string_view status(this->_rx.data(), line);
	// Смещение конца версии ответа звена
	const size_t first = status.find(' ');
	// Смещение конца кода состояния ответа звена
	const size_t second = ((first != string_view::npos) ? status.find(' ', first + 1) : string_view::npos);
	/**
	 * Если код состояния ответа не извлечён — переговоры завершились отказом
	 */
	if((first == string_view::npos) || (second == string_view::npos)){
		// Запоминаем сообщение об ошибке переговоров
		this->_error = "invalid HTTP answer of the upstream hop";
		// Возвращаем отказ переговоров
		return step_t::FAIL;
	}
	// Код состояния ответа звена
	uint16_t code = 0;
	// Начало кода состояния ответа звена
	const char * begin = (status.data() + first + 1);
	// Конец кода состояния ответа звена
	const char * stop = (status.data() + second);
	// Разбираем код состояния ответа звена
	const auto & parsed = lexical::fromChars(begin, stop, code);
	/**
	 * Если код состояния ответа не разобран — переговоры завершились отказом
	 */
	if(!static_cast <bool> (parsed) || (parsed.ptr != stop)){
		// Запоминаем сообщение об ошибке переговоров
		this->_error = "invalid HTTP answer of the upstream hop";
		// Возвращаем отказ переговоров
		return step_t::FAIL;
	}
	/**
	 * Если звено отказало в установке туннеля — переговоры завершились отказом
	 */
	if((code < 200) || (code >= 300)){
		// Запоминаем сообщение об ошибке переговоров
		this->_error = fmk::format("the upstream hop answered %u", code);
		// Возвращаем отказ переговоров
		return step_t::FAIL;
	}
	// Вырезаем разобранный ответ звена из накопления
	this->_rx.erase(0, end + 4);
	// Переходим к следующему звену цепочки
	return this->advance(wire);
}
/**
 * @brief Метод разбора ответов звена SOCKS5
 *
 * @param wire буфер октетов очередного запроса звену
 * @return     результат продвижения переговоров
 *
 */
awh::server::HttpProxy::Chain::step_t awh::server::HttpProxy::Chain::socks(string & wire) noexcept {
	/**
	 * Разбираем накопление, пока в нём есть полные кадры ответа звена
	 */
	while(!this->_rx.empty()){
		// Полный размер очередного кадра ответа звена
		const size_t frame = this->_socks5.frameSize(this->_ctx.state, reinterpret_cast <const uint8_t *> (this->_rx.data()), this->_rx.size());
		// Если кадр ещё не накоплен полностью — ждём продолжение
		if(frame == 0)
			// Продолжаем переговоры по мере поступления данных
			return step_t::MORE;
		/**
		 * Если кадр ответа звена некорректен — переговоры завершились отказом
		 */
		if(frame == SIZE_MAX){
			// Запоминаем сообщение об ошибке переговоров
			this->_error = "invalid SOCKS5 frame of the upstream hop";
			// Возвращаем отказ переговоров
			return step_t::FAIL;
		}
		// Если кадр ещё не накоплен целиком — ждём продолжение
		if(this->_rx.size() < frame)
			// Продолжаем переговоры по мере поступления данных
			return step_t::MORE;
		/**
		 * Если полный кадр ответа звена не разобран — переговоры завершились отказом
		 */
		if(!this->_socks5.parse(this->_rx.data(), frame, this->_ctx)){
			// Запоминаем сообщение об ошибке переговоров
			this->_error = "SOCKS5 frame parse of the upstream hop is failed";
			// Возвращаем отказ переговоров
			return step_t::FAIL;
		}
		// Вырезаем разобранный кадр из накопления
		this->_rx.erase(0, frame);
		/**
		 * Определяем состояние переговоров после разбора кадра
		 */
		switch(static_cast <uint8_t> (this->_ctx.state)){
			// Если звено отказало в обслуживании — переговоры завершились отказом
			case static_cast <uint8_t> (proto::socks5_t::state_t::BROKEN): {
				// Запоминаем сообщение об ошибке переговоров
				this->_error = proto::socks5_t::statusMessage(this->_ctx.status);
				// Возвращаем отказ переговоров
				return step_t::FAIL;
			}
			// Если труба к цели текущего звена установлена — переходим к следующему звену
			case static_cast <uint8_t> (proto::socks5_t::state_t::HANDSHAKE):
				// Переходим к следующему звену цепочки
				return this->advance(wire);
			// Если звену требуется запрос подключения либо учётные данные
			case static_cast <uint8_t> (proto::socks5_t::state_t::AUTH):
			case static_cast <uint8_t> (proto::socks5_t::state_t::CONNECT): {
				/**
				 * Если очередной кадр запроса не извлечён — переговоры завершились отказом
				 */
				if(!this->emit(wire)){
					// Запоминаем сообщение об ошибке переговоров
					this->_error = "SOCKS5 request of the upstream hop is not built";
					// Возвращаем отказ переговоров
					return step_t::FAIL;
				}
			} break;
			// Прочие состояния кадра не требуют действий
			default: break;
		}
	}
	// Продолжаем переговоры по мере поступления данных
	return step_t::MORE;
}
/**
 * @brief Метод перехода к следующему звену цепочки
 *
 * @param wire буфер октетов запроса следующему звену
 * @return     результат продвижения переговоров
 *
 */
awh::server::HttpProxy::Chain::step_t awh::server::HttpProxy::Chain::advance(string & wire) noexcept {
	// Переходим к следующему звену цепочки
	this->_index++;
	// Сбрасываем накопление ответов пройденного звена
	this->_rx.clear();
	// Если звенья цепочки исчерпаны — труба к конечной цели установлена
	if(this->_index >= this->_hops.size()){
		// Помечаем трубу к конечной цели установленной
		this->_finished = true;
		// Выводим признак установленной трубы к конечной цели
		return step_t::DONE;
	}
	/**
	 * Если запрос следующему звену не сформирован — переговоры завершились отказом
	 */
	if(!this->request(wire)){
		// Запоминаем сообщение об ошибке переговоров
		this->_error = "upstream chain request is not built";
		// Возвращаем отказ переговоров
		return step_t::FAIL;
	}
	// Продолжаем переговоры по мере поступления данных
	return step_t::MORE;
}
/**
 * @brief Метод установки адреса цели в контекст переговоров SOCKS5
 *
 * @param value имя узла цели
 * @param port  порт цели
 * @return      результат установки
 *
 */
bool awh::server::HttpProxy::Chain::host(const string & value, const uint16_t port) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		/**
		 * Если адрес цели разобран как литерал IP либо доменное имя
		 */
		if(this->_addr.parse(value)){
			/**
			 * Определяем тип полученного адреса
			 */
			switch(static_cast <uint8_t> (this->_addr.type())){
				// Для типа FQDN
				case static_cast <uint8_t> (net_addr_t::type_t::FQDN): {
					// Создаём объект параметров подключения
					this->_ctx.host = make_unique <net::attr_fqdn_t> ();
					// Устанавливаем тип параметров подключения
					this->_ctx.host->type = net::type_t::FQDN;
					// Устанавливаем порт цели
					awh_cast <net::attr_fqdn_t *> (this->_ctx.host.get())->port = port;
					// Устанавливаем доменное имя цели
					awh_cast <net::attr_fqdn_t *> (this->_ctx.host.get())->domain = value;
				} break;
				// Для типа IPv4
				case static_cast <uint8_t> (net_addr_t::type_t::IPV4): {
					// Создаём объект параметров подключения
					this->_ctx.host = make_unique <net::attr_net_t> ();
					// Устанавливаем тип параметров подключения
					this->_ctx.host->type = net::type_t::IPV4;
					// Устанавливаем порт цели
					awh_cast <net::attr_net_t *> (this->_ctx.host.get())->port = port;
					// Устанавливаем IP-адрес цели
					awh_cast <net::attr_net_t *> (this->_ctx.host.get())->ip = this->_addr.source(net_addr_t::endian_t::LITTLE);
				} break;
				// Для типа IPv6
				case static_cast <uint8_t> (net_addr_t::type_t::IPV6): {
					// Создаём объект параметров подключения
					this->_ctx.host = make_unique <net::attr_net_t> ();
					// Устанавливаем тип параметров подключения
					this->_ctx.host->type = net::type_t::IPV6;
					// Устанавливаем порт цели
					awh_cast <net::attr_net_t *> (this->_ctx.host.get())->port = port;
					// Устанавливаем IP-адрес цели
					awh_cast <net::attr_net_t *> (this->_ctx.host.get())->ip = this->_addr.source(net_addr_t::endian_t::LITTLE);
				} break;
				// Иначе тип адреса цели не поддерживается
				default:
					// Возвращаем отрицательный результат установки
					return false;
			}
			// Возвращаем положительный результат установки
			return true;
		}
		// Создаём объект параметров подключения
		this->_ctx.host = make_unique <net::attr_fqdn_t> ();
		// Устанавливаем тип параметров подключения
		this->_ctx.host->type = net::type_t::FQDN;
		// Устанавливаем порт цели
		awh_cast <net::attr_fqdn_t *> (this->_ctx.host.get())->port = port;
		// Устанавливаем доменное имя цели
		awh_cast <net::attr_fqdn_t *> (this->_ctx.host.get())->domain = value;
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		// Запоминаем сообщение об ошибке переговоров
		this->_error = error.what();
		// Возвращаем отрицательный результат установки
		return false;
	}
	// Возвращаем положительный результат установки
	return true;
}
/**
 * @brief Метод определения цели текущего звена цепочки
 *
 * @param host имя узла цели текущего звена
 * @param port порт цели текущего звена
 *
 */
void awh::server::HttpProxy::Chain::endpoint(string & host, uint16_t & port) const noexcept {
	// Если после текущего звена есть ещё звено — цель текущего звена ведёт к нему
	if((this->_index + 1) < this->_hops.size()){
		// Устанавливаем имя узла следующего звена
		host = this->_hops[this->_index + 1].host;
		// Устанавливаем порт следующего звена
		port = this->_hops[this->_index + 1].port;
	// Иначе цель текущего звена — конечная цель запроса
	} else {
		// Устанавливаем имя узла конечной цели запроса
		host = this->_originHost;
		// Устанавливаем порт конечной цели запроса
		port = this->_originPort;
	}
}
/**
 * @brief Метод формирования адреса цели в authority-form
 *
 * @param host имя узла цели
 * @param port порт цели
 * @return     адрес цели в authority-form
 *
 */
string awh::server::HttpProxy::Chain::authority(const string & host, const uint16_t port) const noexcept {
	// Если цель задана литералом IPv6 в необрамлённом виде — обрамляем адрес
	if((host.find(':') != string::npos) && (host.empty() || (host.front() != '[')))
		// Возвращаем обрамлённый адрес цели в authority-form
		return fmk::format("[%s]:%u", host.c_str(), port);
	// Возвращаем адрес цели в authority-form
	return fmk::format("%s:%u", host.c_str(), port);
}
/**
 * @brief Метод проверки начала переговоров
 *
 * @return результат проверки
 *
 */
bool awh::server::HttpProxy::Chain::started() const noexcept {
	// Выводим признак начала переговоров
	return this->_started;
}
/**
 * @brief Метод проверки установленной трубы к конечной цели
 *
 * @return результат проверки
 *
 */
bool awh::server::HttpProxy::Chain::finished() const noexcept {
	// Выводим признак установленной трубы к конечной цели
	return this->_finished;
}
/**
 * @brief Метод получения сообщения об ошибке переговоров
 *
 * @return сообщение об ошибке переговоров
 *
 */
const string & awh::server::HttpProxy::Chain::error() const noexcept {
	// Выводим сообщение об ошибке переговоров
	return this->_error;
}
/**
 * @brief Метод запуска переговоров с первым звеном цепочки
 *
 * @param wire буфер октетов запроса первому звену
 * @return     результат продвижения переговоров
 *
 */
awh::server::HttpProxy::Chain::step_t awh::server::HttpProxy::Chain::begin(string & wire) noexcept {
	// Если переговоры уже начаты — новых запросов не формируем
	if(this->_started)
		// Продолжаем переговоры без новых данных
		return step_t::MORE;
	// Помечаем переговоры начатыми
	this->_started = true;
	/**
	 * Если запрос первому звену цепочки не сформирован — переговоры завершились отказом
	 */
	if(!this->request(wire))
		// Возвращаем отказ переговоров
		return step_t::FAIL;
	// Продолжаем переговоры по мере поступления данных
	return step_t::MORE;
}
/**
 * @brief Метод продвижения переговоров данными ответа текущего звена
 *
 * @param buffer буфер данных ответа текущего звена
 * @param size   размер данных ответа текущего звена
 * @param wire   буфер октетов очередного запроса либо следующему звену, либо текущему
 * @return       результат продвижения переговоров
 *
 */
awh::server::HttpProxy::Chain::step_t awh::server::HttpProxy::Chain::feed(const uint8_t * buffer, const size_t size, string & wire) noexcept {
	// Если труба к конечной цели уже установлена — переговоры не ведутся
	if(this->_finished)
		// Выводим признак установленной трубы
		return step_t::DONE;
	// Добавляем принятые данные к накоплению ответов текущего звена
	if((buffer != nullptr) && (size > 0))
		// Накапливаем принятые данные ответа текущего звена
		this->_rx.append(reinterpret_cast <const char *> (buffer), size);
	/**
	 * Определяем протокол текущего звена цепочки
	 */
	switch(static_cast <uint8_t> (this->_hops[this->_index].type)){
		// Если звено работает по протоколу SOCKS5
		case static_cast <uint8_t> (upstream_type_t::SOCKS5):
			// Разбираем ответы звена SOCKS5
			return this->socks(wire);
		// Если звено работает по протоколу HTTP
		case static_cast <uint8_t> (upstream_type_t::HTTP):
			// Разбираем ответы звена HTTP CONNECT
			return this->http(wire);
		// Иначе тип звена не поддерживается
		default:
			// Запоминаем сообщение об ошибке переговоров
			this->_error = "invalid upstream hop type";
	}
	// Возвращаем отказ переговоров
	return step_t::FAIL;
}
/**
 * @brief Метод продвижения переговоров со звеньями цепочки вышестоящих прокси
 *
 * @param eid    идентификатор пира
 * @param peer   параметры пира
 * @param sid    идентификатор потока HTTP/2, ноль для HTTP/1.x
 * @param buffer буфер данных ответа звена (nullptr — старт переговоров)
 * @param size   размер данных ответа звена
 *
 */
void awh::server::HttpProxy::runChain(const event::id_t eid, peer_t & peer, const uint32_t sid, const uint8_t * buffer, const size_t size) noexcept {
	// Состояние выбранного запроса
	request_t & state = this->requestState(peer, sid);
	// Если исполнитель цепочки не создан — выходим из функции
	if(state.chain == nullptr)
		// Выходим из функции
		return;
	// Буфер октетов очередного запроса звеньям цепочки
	string wire = "";
	// Результат продвижения переговоров
	chain_t::step_t step = Chain::step_t::FAIL;
	// Если данные ответа звена переданы — продвигаем переговоры
	if(buffer != nullptr)
		// Продвигаем переговоры данными ответа текущего звена
		step = state.chain->feed(buffer, size, wire);
	// Данные ответа звена не переданы — запускаем либо продолжаем переговоры
	else step = state.chain->begin(wire);
	// Отправляем сформированные октеты запросов в трубу звеньев
	if(!wire.empty())
		// Отправляем октеты запроса в трубу звеньев цепочки
		state.upstream->send(wire.data(), wire.size());
	/**
	 * Определяем итог продвижения переговоров
	 */
	switch(static_cast <uint8_t> (step)){
		// Если переговоры требуют продолжения — ждём данные звена
		case static_cast <uint8_t> (Chain::step_t::MORE):
			// Выходим из функции
			return;
		// Если труба к конечной цели установлена
		case static_cast <uint8_t> (Chain::step_t::DONE): {
			// Сбрасываем исполнитель пройденной цепочки
			state.chain.reset(nullptr);
			// Продолжаем обслуживание запроса после готовности трубы к цели
			this->connectUpstream(eid, state.upstream.get(), sid, true);
			// Выходим из функции
			return;
		}
		// Если переговоры завершились отказом
		default: {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем причину отказа цепочки в лог
				log::debug("Upstream chain of the peer ID=%u is failed: %s", __PRETTY_FUNCTION__, {eid, sid, buffer, size}, log::flag_t::WARNING, state.chain->error().c_str());
			#endif
			// Помечаем ответ через вышестоящий прокси выданным
			state.response = true;
			// Собираем ответ о недоступности целевого узла
			state.module->failure(state.ctx, 502);
			// Отправляем ответ и закрываем пира
			this->sendResponse(eid, peer, true, sid);
			// Останавливаем клиента вышестоящего прокси
			if(state.upstream != nullptr)
				// Останавливаем событие клиента вышестоящего прокси
				state.upstream->stop();
		} return;
	}
}
/**
 * @brief Конструктор класса цепочки звеньев проксирования HTTP-запроса
 *
 * @param hops звенья цепочки после первого в порядке прохождения
 * @param host имя узла конечной цели запроса
 * @param port порт конечной цели запроса
 *
 */
awh::server::HttpProxy::Chain::Chain(const vector <upstream_t> & hops, const string & host, const uint16_t port) noexcept :
 _started(false), _finished(false), _index(0), _originPort(port),
 _rx{""}, _error{""}, _originHost{host}, _hops(hops) {}
 /**
 * @brief Деструктор класса цепочки звеньев проксирования HTTP-запроса
 *
 */
awh::server::HttpProxy::Chain::~Chain() noexcept = default;

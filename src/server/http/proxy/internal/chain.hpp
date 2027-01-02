/**
 * @file chain.hpp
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
 * @brief Исполнитель переговоров со звеньями цепочки вышестоящих прокси HTTP-прокси-сервера
 *
 * @copyright Copyright © 2026
 *
 */
#pragma once

/**
 * Подключаем заголовочные файлы проекта
 */
#include "../../../../../include/sys/fmk.hpp"
#include "../../../../../include/server/http/proxy.hpp"
#include "../../../../../include/proto/socks5/client.hpp"
#include "../../../../../include/cryptography/crypto.hpp"
#include "../../../../../include/num/lexical/lexical.hpp"

/**
 * Объявляем класс исполнителя цепочки
 */
namespace awh {
	/**
	 * Используем стандартное пространство имён
	 */
	using namespace std;

	/**
	 * \~russian
	 * @brief Пространство имён сервера
	 *
	 * \~english
	 * @brief Server namespace
	 *
	 * \~
	 */
	namespace server {
		/**
		 * \~russian
		 * @brief Исполнитель переговоров со звеньями цепочки вышестоящих прокси
		 *
		 * @details Первое звено цепочки обслуживает фасад клиента вышестоящего прокси
		 *          и оставляет за собой трубу к следующему звену. Исполнитель ведёт
		 *          переговоры SOCKS5 (RFC 1928/1929) либо HTTP CONNECT поверх этой
		 *          трубы для каждого следующего звена, а последним переговорам
		 *          назначает конечную цель запроса. Завершение переговоров оставляет
		 *          трубу, ведущую прямо к конечной цели.
		 *
		 * \~english
		 * @brief Executor of the negotiations with the hops of the upstream proxy chain
		 *
		 * @details The first hop is serviced by the upstream proxy client facade and
		 *          leaves behind a pipe to the next hop. The executor conducts SOCKS5
		 *          (RFC 1928/1929) or HTTP CONNECT negotiations over that pipe for
		 *          each next hop, assigning the final request target to the last
		 *          negotiations. Completion leaves a pipe leading straight to the target.
		 *
		 * \~
		 */
		typedef class http_proxy_t::Chain {
			public:
				/**
				 * \~russian
				 * @brief Результат продвижения переговоров
				 *
				 * \~english
				 * @brief Result of advancing the negotiations
				 *
				 * \~
				 */
				enum class step_t : uint8_t {
					MORE = 0x00, // Требуется продолжение переговоров
					DONE = 0x01, // Труба к конечной цели установлена
					FAIL = 0x02  // Переговоры завершились отказом
				};
			private:
				// Признак начала переговоров
				bool _started;
				// Признак установленной трубы к конечной цели
				bool _finished;
			private:
				// Индекс текущего звена цепочки
				size_t _index;
				// Порт конечной цели запроса
				uint16_t _originPort;
			private:
				// Объект криптографии для кодирования учётных данных HTTP
				crypto_t _crypto;
				// Объект адреса для разбора целей звеньев
				net_addr_t _addr;
			private:
				// Накопление ответов текущего звена
				string _rx;
				// Сообщение об ошибке переговоров
				string _error;
				// Имя узла конечной цели запроса
				string _originHost;
			private:
				// Контекст переговоров со звеном SOCKS5
				proto::socks5_t::ctx_t _ctx;
				// Парсер клиентской стороны протокола SOCKS5
				proto::socks5::client_t _socks5;
			private:
				// Звенья цепочки после первого в порядке прохождения
				vector <upstream_t> _hops;
			private:
				/**
				 * \~russian
				 * @brief Метод извлечения очередного кадра запроса из парсера SOCKS5
				 *
				 * @param wire буфер октетов очередного кадра запроса
				 * @return     результат извлечения
				 *
				 * \~english
				 * @brief Method of extracting the next request frame from the SOCKS5 parser
				 *
				 * @param wire buffer of the next request frame octets
				 * @return     extraction result
				 *
				 * \~
				 */
				bool emit(string & wire) noexcept;
				/**
				 * \~russian
				 * @brief Метод формирования запроса текущему звену цепочки
				 *
				 * @param wire буфер октетов запроса текущему звену
				 * @return     результат формирования
				 *
				 * \~english
				 * @brief Method of forming the request to the current chain hop
				 *
				 * @param wire buffer of the request octets to the current hop
				 * @return     formation result
				 *
				 * \~
				 */
				bool request(string & wire) noexcept;
			private:
				/**
				 * \~russian
				 * @brief Метод разбора ответов звена HTTP CONNECT
				 *
				 * @param wire буфер октетов очередного запроса звену
				 * @return     результат продвижения переговоров
				 *
				 * \~english
				 * @brief Method of parsing the HTTP CONNECT hop answers
				 *
				 * @param wire buffer of the next request octets to the hop
				 * @return     result of advancing the negotiations
				 *
				 * \~
				 */
				step_t http(string & wire) noexcept;
				/**
				 * \~russian
				 * @brief Метод разбора ответов звена SOCKS5
				 *
				 * @param wire буфер октетов очередного запроса звену
				 * @return     результат продвижения переговоров
				 *
				 * \~english
				 * @brief Method of parsing the SOCKS5 hop answers
				 *
				 * @param wire buffer of the next request octets to the hop
				 * @return     result of advancing the negotiations
				 *
				 * \~
				 */
				step_t socks(string & wire) noexcept;
				/**
				 * \~russian
				 * @brief Метод перехода к следующему звену цепочки
				 *
				 * @param wire буфер октетов запроса следующему звену
				 * @return     результат продвижения переговоров
				 *
				 * \~english
				 * @brief Method of passing to the next chain hop
				 *
				 * @param wire buffer of the request octets to the next hop
				 * @return     result of advancing the negotiations
				 *
				 * \~
				 */
				step_t advance(string & wire) noexcept;
			private:
				/**
				 * \~russian
				 * @brief Метод установки адреса цели в контекст переговоров SOCKS5
				 *
				 * @param host имя узла цели
				 * @param port порт цели
				 * @return     результат установки
				 *
				 * \~english
				 * @brief Method of setting the target address into the SOCKS5 negotiation context
				 *
				 * @param host target host name
				 * @param port target port
				 * @return     setting result
				 *
				 * \~
				 */
				bool host(const string & host, const uint16_t port) noexcept;
				/**
				 * \~russian
				 * @brief Метод определения цели текущего звена цепочки
				 *
				 * @param host имя узла цели текущего звена
				 * @param port порт цели текущего звена
				 *
				 * \~english
				 * @brief Method determining the target of the current chain hop
				 *
				 * @param host target host name of the current hop
				 * @param port target port of the current hop
				 *
				 * \~
				 */
				void endpoint(string & host, uint16_t & port) const noexcept;
				/**
				 * \~russian
				 * @brief Метод формирования адреса цели в authority-form
				 *
				 * @param host имя узла цели
				 * @param port порт цели
				 * @return     адрес цели в authority-form
				 *
				 * \~english
				 * @brief Method of forming the target address in the authority-form
				 *
				 * @param host target host name
				 * @param port target port
				 * @return     target address in the authority-form
				 *
				 * \~
				 */
				string authority(const string & host, const uint16_t port) const noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод проверки начала переговоров
				 *
				 * @return результат проверки
				 *
				 * \~english
				 * @brief Method checking whether the negotiations have started
				 *
				 * @return check result
				 *
				 * \~
				 */
				bool started() const noexcept;
				/**
				 * \~russian
				 * @brief Метод проверки установленной трубы к конечной цели
				 *
				 * @return результат проверки
				 *
				 * \~english
				 * @brief Method checking the established pipe to the final target
				 *
				 * @return check result
				 *
				 * \~
				 */
				bool finished() const noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод получения сообщения об ошибке переговоров
				 *
				 * @return сообщение об ошибке переговоров
				 *
				 * \~english
				 * @brief Method of getting the negotiation error message
				 *
				 * @return negotiation error message
				 *
				 * \~
				 */
				const string & error() const noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод запуска переговоров с первым звеном цепочки
				 *
				 * @param wire буфер октетов запроса первому звену
				 * @return     результат продвижения переговоров
				 *
				 * \~english
				 * @brief Method starting the negotiations with the first chain hop
				 *
				 * @param wire buffer of the request octets to the first hop
				 * @return     result of advancing the negotiations
				 *
				 * \~
				 */
				step_t begin(string & wire) noexcept;
				/**
				 * \~russian
				 * @brief Метод продвижения переговоров данными ответа текущего звена
				 *
				 * @param buffer буфер данных ответа текущего звена
				 * @param size   размер данных ответа текущего звена
				 * @param wire   буфер октетов очередного запроса либо следующему звену, либо текущему
				 * @return       результат продвижения переговоров
				 *
				 * \~english
				 * @brief Method advancing the negotiations with the answer data of the current hop
				 *
				 * @param buffer answer data buffer of the current hop
				 * @param size   size of the answer data of the current hop
				 * @param wire   buffer of the next request octets either to the next hop or to the current one
				 * @return       result of advancing the negotiations
				 *
				 * \~
				 */
				step_t feed(const uint8_t * buffer, const size_t size, string & wire) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Конструктор класса цепочки звеньев проксирования HTTP-запроса
				 *
				 * @param hops звенья цепочки после первого в порядке прохождения
				 * @param host имя узла конечной цели запроса
				 * @param port порт конечной цели запроса
				 *
				 * \~english
				 * @brief Constructor of the class HTTP request proxying chain
				 *
				 * @param hops chain hops after the first one in the order of traversal
				 * @param host final request target host name
				 * @param port final request target port
				 *
				 * \~
				 */
				explicit Chain(const vector <upstream_t> & hops, const string & host, const uint16_t port) noexcept;
				/**
				 * \~russian
				 * @brief Деструктор класса цепочки звеньев проксирования HTTP-запроса
				 *
				 * \~english
				 * @brief Destructor of the class HTTP request proxying chain
				 *
				 * \~
				 */
				~Chain() noexcept;
		} chain_t;
	};
};

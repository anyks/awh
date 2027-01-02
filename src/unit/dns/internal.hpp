/**
 * @file internal.hpp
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
 * @brief Внутреннее состояние шифрованных транспортов DNS-резолвера DoT и DoH
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Экранируем повторную инициализацию модуля
 */
#pragma once

/**
 * Стандартные заголовочные файлы
 */
#include <string>
#include <memory>
#include <vector>
#include <cstdint>
#include <cstring>
#include <string_view>
#include <unordered_map>

/**
 * Подключаем заголовочные файлы проекта
 */
#include "../../../include/sys/fs.hpp"
#include "../../../include/sys/fmk.hpp"
#include "../../../include/sys/log.hpp"
#include "../../../include/unit/dns/dns.hpp"
#include "../../../include/cryptography/tls/coder.hpp"
#include "../../../include/proto/http/parser/http2/http.hpp"

/**
 * Используем пространство имён AWH
 */
using namespace awh;

/**
 * @brief Пространство имён модулей
 *
 */
namespace awh {
	/**
	 * @brief Пространство имён модулей библиотеки
	 *
	 */
	namespace unit {
		/**
		 * @brief Состояние шифрованного транспорта DNS-резолвера
		 *
		 * @details Хранит пул потоковых TLS-соединений к серверам имён: для каждого
		 *          события резолвера — контексты TLS, фазу соединения, буферы
		 *          шифротекста и собираемого ответа, а также ожидающий отправки
		 *          DNS-пакет на период рукопожатия.
		 *
		 */
		typedef class DNS::Secure {
			public:
				/**
				 * @brief Фазы установления защищённого соединения
				 *
				 */
				enum class phase_t : uint8_t {
					IDLE        = 0x00, // Соединение не установлено
					CONNECTING  = 0x01, // Ожидается подключение TCP
					HANDSHAKING = 0x02, // Идёт рукопожатие TLS
					READY       = 0x03  // Соединение готово к обмену
				};
			public:
				/**
				 * @brief Состояние одного защищённого соединения пула
				 *
				 */
				typedef struct Slot {
					// Признак обработки чтения шифротекста TLS
					bool reading;
					// Признак запланированного отказа соединения HTTP/2
					bool failing;
					// Признак запланированной отправки отложенного кадра
					bool scheduled;
					// Признак отправки клиентской преамбулы HTTP/2
					bool http2Started;
					// Идентификатор активного потока HTTP/2
					uint32_t stream;
					// Код состояния HTTP-ответа
					uint16_t status;
					// Позиция уже выданного шифротекста TLS
					size_t offset;
					// Фаза установления защищённого соединения
					phase_t phase;
					// Идентификатор события резолвера
					event::id_t eid;
					// Семейство IP-адресов соединения
					event::family_t family;
					// Шаблон контекста безопасности TLS
					tls::coder::id_t cts;
					// Транспортный контекст безопасности TLS
					tls::coder::id_t ctl;
					// Причина отказа конфигурации TLS соединения
					string error;
					// Тип содержимого HTTP-ответа DoH
					string contentType;
					// Заголовки ответа HTTP/2 для отладочной печати
					string debugHeaders;
					// Очередь исходящего шифротекста TLS
					vector <uint8_t> tx;
					// Накопитель расшифрованных октетов DoT или тела ответа DoH
					vector <uint8_t> rx;
					// Ожидающий отправки DNS-пакет
					vector <uint8_t> pending;
					// Очередь исходящих кадров HTTP/2
					vector <uint8_t> httpOut;
					// Парсер HTTP/2 соединения DoH
					unique_ptr <proto::http::parser_http2_t> http2;
					/**
					 * @brief Конструктор структуры параметров передачи данных
					 *
					 */
					explicit Slot() noexcept :
					 reading(false), failing(false),
					 scheduled(false), http2Started(false),
					 stream(0), status(0), offset(0),
					 phase(phase_t::IDLE), eid(0),
					 family(event::family_t::NONE),
					 cts(0), ctl(0), error{""},
					 contentType{""},
					 debugHeaders{""},
					 http2(nullptr) {}
				} slot_t;
			private:
				/**
				 * @brief Пул защищённых соединений по идентификатору события
				 *
				 */
				unordered_map <event::id_t, slot_t> _slots;
			private:
				/**
				 * @brief Резолвер-владелец состояния
				 *
				 */
				dns_t * _dns;
			private:
				/**
				 * @brief Метод разбора расшифрованных кадров DoT
				 *
				 * @param slot состояние соединения
				 *
				 */
				void parse(slot_t & slot) noexcept;
			private:
				/**
				 * @brief Метод создания контекстов TLS для соединения
				 *
				 * @param slot состояние соединения
				 * @return     результат создания контекстов TLS
				 *
				 */
				bool createTLS(slot_t & slot) noexcept;
				/**
				 * @brief Метод освобождения контекстов TLS соединения
				 *
				 * @param slot состояние соединения
				 *
				 */
				void destroyTLS(slot_t & slot) noexcept;
			private:
				/**
				 * @brief Метод создания парсера HTTP/2 соединения DoH
				 *
				 * @param slot состояние соединения
				 * @return     результат создания парсера HTTP/2
				 *
				 */
				bool createHTTP2(slot_t & slot) noexcept;
				/**
				 * @brief Метод освобождения парсера HTTP/2 соединения DoH
				 *
				 * @param slot состояние соединения
				 *
				 */
				void destroyHTTP2(slot_t & slot) noexcept;
			private:
				/**
				 * @brief Метод отправки накопленных кадров HTTP/2 в TLS
				 *
				 * @param eid идентификатор события резолвера
				 * @return    результат отправки
				 *
				 */
				bool flushHTTP2(const event::id_t eid) noexcept;
				/**
				 * @brief Метод отправки DNS-запроса методом POST поверх HTTP/2
				 *
				 * @param slot состояние соединения
				 * @param data данные DNS-запроса
				 * @param size размер DNS-запроса
				 * @return     результат отправки
				 *
				 */
				bool sendHTTP2(slot_t & slot, const uint8_t * data, const size_t size) noexcept;
			private:
				/**
				 * @brief Метод приёма исходящих кадров HTTP/2 от парсера
				 *
				 * @param eid  идентификатор события резолвера
				 * @param data данные исходящих кадров HTTP/2
				 * @param size размер исходящих кадров HTTP/2
				 * @return     число принятых октетов
				 *
				 */
				size_t writeHTTP2(const event::id_t eid, const void * data, const size_t size) noexcept;
			private:
				/**
				 * @brief Метод завершения и проверки ответа HTTP/2
				 *
				 * @param eid идентификатор события резолвера
				 * @param sid идентификатор потока HTTP/2
				 *
				 */
				void finishHTTP2(const event::id_t eid, const uint32_t sid) noexcept;
				/**
				 * @brief Метод планирования отказа соединения HTTP/2
				 *
				 * @param eid         идентификатор события резолвера
				 * @param description описание ошибки
				 *
				 */
				void abortHTTP2(const event::id_t eid, const string & description) noexcept;
			private:
				/**
				 * @brief Метод разбора расшифрованных октетов HTTP/2
				 *
				 * @param eid  идентификатор события резолвера
				 * @param data данные ответа HTTP/2
				 * @param size размер данных ответа HTTP/2
				 *
				 */
				void parseHTTP2(const event::id_t eid, const uint8_t * data, const size_t size) noexcept;
			private:
				/**
				 * @brief Метод обработки закрытия потока HTTP/2
				 *
				 * @param eid   идентификатор события резолвера
				 * @param sid   идентификатор потока HTTP/2
				 * @param code  код ошибки закрытия потока
				 *
				 */
				void closeHTTP2(const event::id_t eid, const uint32_t sid, const proto::http::parser_http2_t::error_t code) noexcept;
				/**
				 * @brief Метод обработки ошибки парсера HTTP/2
				 *
				 * @param eid     идентификатор события резолвера
				 * @param error   код ошибки протокола HTTP/2
				 * @param message описание ошибки протокола HTTP/2
				 *
				 */
				void errorHTTP2(const event::id_t eid, const proto::http::parser_http2_t::error_t error, const string_view message) noexcept;
			private:
				/**
				 * @brief Метод обработки фрагмента тела ответа HTTP/2
				 *
				 * @param eid       идентификатор события резолвера
				 * @param sid       идентификатор потока HTTP/2
				 * @param data      данные фрагмента тела ответа
				 * @param size      размер фрагмента тела ответа
				 * @param endStream признак завершения потока
				 * @return          признак продолжения разбора
				 *
				 */
				bool dataHTTP2(const event::id_t eid, const uint32_t sid, const void * data, const size_t size, const bool endStream) noexcept;
				/**
				 * @brief Метод обработки провайдера заголовков ответа HTTP/2
				 *
				 * @param eid       идентификатор события резолвера
				 * @param sid       идентификатор потока HTTP/2
				 * @param provider  провайдер заголовков ответа
				 * @param endStream признак завершения потока
				 * @return          признак продолжения разбора
				 *
				 */
				bool providerHTTP2(const event::id_t eid, const uint32_t sid, const proto::http::provider_t * provider, const bool endStream) noexcept;
			private:
				/**
				 * @brief Метод обработки кадра GOAWAY HTTP/2
				 *
				 * @param eid   идентификатор события резолвера
				 * @param sid   последний обработанный идентификатор потока
				 * @param code  код ошибки завершения соединения
				 * @param debug отладочные данные кадра GOAWAY
				 *
				 */
				void goawayHTTP2(const event::id_t eid, const uint32_t sid, const proto::http::parser_http2_t::error_t code, const string_view debug) noexcept;
				/**
				 * @brief Метод обработки заголовка ответа HTTP/2
				 *
				 * @param eid   идентификатор события резолвера
				 * @param sid   идентификатор потока HTTP/2
				 * @param name  имя HTTP-заголовка
				 * @param value значение HTTP-заголовка
				 * @param part  часть HTTP-сообщения
				 * @return      признак продолжения разбора
				 *
				 */
				bool headerHTTP2(const event::id_t eid, const uint32_t sid, const string_view name, const string_view value, const proto::http::parser_t::part_t part) noexcept;
			private:
				/**
				 * @brief Метод постановки шифротекста TLS в очередь отправки
				 *
				 * @param slot состояние соединения
				 * @param data данные шифротекста TLS
				 * @param size размер шифротекста TLS
				 *
				 */
				void enqueue(slot_t & slot, const uint8_t * data, const size_t size) noexcept;
			private:
				/**
				 * @brief Метод отложенной отправки ожидающего DNS-пакета
				 *
				 * @param eid идентификатор события резолвера
				 *
				 */
				void deferred(const event::id_t eid) noexcept;
				/**
				 * @brief Метод планирования отложенной отправки DNS-пакета
				 *
				 * @param eid идентификатор события резолвера
				 *
				 */
				void schedule(const event::id_t eid) noexcept;
			private:
				/**
				 * @brief Метод обработки закрытия соединения события
				 *
				 * @param eid идентификатор события резолвера
				 *
				 */
				void closed(const event::id_t eid) noexcept;
				/**
				 * @brief Метод обработки подключения TCP
				 *
				 * @param eid идентификатор события резолвера
				 * @param ok  результат подключения
				 *
				 */
				void connected(const event::id_t eid, const bool ok) noexcept;
			private:
				/**
				 * @brief Метод выдачи шифротекста TLS сетевому движку
				 *
				 * @param eid  идентификатор события резолвера
				 * @param data адрес указателя на буфер выдачи
				 * @param size ёмкость запроса на входе и размер выдачи на выходе
				 * @return     признак продолжения выдачи
				 *
				 */
				bool source(const event::id_t eid, const uint8_t ** data, size_t & size) noexcept;
				/**
				 * @brief Метод обработки чтения шифротекста TLS
				 *
				 * @param eid  идентификатор события резолвера
				 * @param data данные шифротекста TLS
				 * @param size размер шифротекста TLS
				 *
				 */
				void read(const event::id_t eid, const uint8_t * data, const size_t size) noexcept;
			private:
				/**
				 * @brief Метод отказа привязанного к событию DNS-запроса
				 *
				 * @param eid         идентификатор события резолвера
				 * @param error       код ошибки
				 * @param description описание ошибки
				 *
				 */
				void fail(const event::id_t eid, const event::error_t error, const string & description) noexcept;
				/**
				 * @brief Метод обработки ошибки события резолвера
				 *
				 * @param eid         идентификатор события резолвера
				 * @param error       код ошибки события
				 * @param description описание ошибки события
				 *
				 */
				void error(const event::id_t eid, const event::error_t error, const string & description) noexcept;
			private:
				/**
				 * @brief Метод обработки состояния TLS
				 *
				 * @param eid   идентификатор события резолвера
				 * @param state новое состояние TLS
				 *
				 */
				void stateTLS(const event::id_t eid, const tls::coder::state_t state) noexcept;
				/**
				 * @brief Метод обработки ошибки TLS
				 *
				 * @param eid     идентификатор события резолвера
				 * @param error   код ошибки TLS
				 * @param message описание ошибки TLS
				 *
				 */
				void errorTLS(const event::id_t eid, const tls::coder::error_t error, const string & message) noexcept;
				/**
				 * @brief Метод обработки данных TLS
				 *
				 * @param eid   идентификатор события резолвера
				 * @param event тип события TLS
				 * @param data  буфер данных TLS
				 * @param size  размер данных TLS
				 *
				 */
				void readTLS(const event::id_t eid, const tls::coder::event_t event, const uint8_t * data, const size_t size) noexcept;
			private:
				/**
				 * @brief Метод вывода отладочного сообщения в стандартный поток вывода
				 *
				 * @param banner заголовок направления сообщения
				 * @param text   текст сообщения
				 *
				 */
				static void debug(const string & banner, const string & text) noexcept;
				/**
				 * @brief Метод формирования текста DNS-сообщения для отладочной печати
				 *
				 * @param data данные DNS-сообщения
				 * @param size размер DNS-сообщения
				 * @return     текст DNS-сообщения
				 *
				 */
				static string debugMessage(const uint8_t * data, const size_t size) noexcept;
			private:
				/**
				 * @brief Метод вывода DNS-сообщения DoT в стандартный поток вывода
				 *
				 * @param banner заголовок направления сообщения
				 * @param eid    идентификатор события резолвера
				 * @param data   данные DNS-сообщения
				 * @param size   размер DNS-сообщения
				 *
				 */
				void debug(const string & banner, const event::id_t eid, const uint8_t * data, const size_t size) noexcept;
			public:
				/**
				 * @brief Метод освобождения событий семейства и TLS-контекстов
				 *
				 * @param family семейство IP-адресов IPv4/IPv6
				 *
				 */
				void detach(const event::family_t family) noexcept;
				/**
				 * @brief Метод создания пула защищённых соединений семейства
				 *
				 * @param family семейство IP-адресов IPv4/IPv6
				 * @param count  количество соединений для создания
				 * @return       результат создания пула
				 *
				 */
				bool open(const event::family_t family, const uint16_t count) noexcept;
			public:
				/**
				 * @brief Метод пересоздания защищённого соединения события
				 *
				 * @param eid    идентификатор события резолвера
				 * @param revive признак пересоздания из закрытого события
				 * @return       результат пересоздания
				 *
				 */
				bool restart(const event::id_t eid, const bool revive = false) noexcept;
			public:
				/**
				 * @brief Метод отправки DNS-пакета в защищённое соединение
				 *
				 * @param eid  идентификатор события резолвера
				 * @param data данные DNS-пакета
				 * @param size размер DNS-пакета
				 * @return     результат отправки
				 *
				 */
				bool send(const event::id_t eid, const uint8_t * data, const size_t size) noexcept;
			public:
				/**
				 * @brief Конструктор класса состояния шифрованного транспорта резолвера (DoT/DoH)
				 *
				 * @param owner резолвер-владелец состояния
				 *
				 */
				explicit Secure(dns_t * owner) noexcept : _dns(owner) {}
				/**
				 * @brief Деструктор класса состояния шифрованного транспорта резолвера (DoT/DoH)
				 *
				 */
				~Secure() noexcept = default;
		} secure_t;
	};
};

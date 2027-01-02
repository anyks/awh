/**
 * @file websocket.hpp
 * @date 2026-12-08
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
 * \~russian
 * @brief Заголовочный файл базового класса протокола WebSocket (RFC 6455) — общий кодек кадров,
 *        коды операций и закрытия, состояние разбора, параметры рукопожатия и помощники
 *        выработки ключа, разделяемые клиентской и серверной реализациями
 *
 * \~english
 * @brief Header file of the base class of the WebSocket protocol (RFC 6455) — the common frame codec,
 *        the codes of the operations and of the closing, the state of the parsing, the parameters of the handshake and the helpers
 *        of the key generation, shared by the client and the server implementations
 *
 * \~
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
#include <vector>
#include <cstddef>
#include <cstdint>

/**
 * Подключаем заголовочные файлы проекта
 */
#include "../../sys/macro/global.hpp"
#include "../../compressor/block.hpp"
#include "../../cryptography/crypto.hpp"

/**
 * \~russian
 * @brief основное пространство имён
 *
 * \~english
 * @brief main namespace
 *
 * \~
 */
namespace awh {
	/**
	 * Используем стандартное пространство имён
	 */
	using namespace std;

	/**
	 * \~russian
	 * @brief Пространство имён протоколов
	 *
	 * \~english
	 * @brief Protocols namespace
	 *
	 * \~
	 */
	namespace proto {
		/**
		 * \~russian
		 * @brief Класс для работы с протоколом WebSocket
		 *
		 * \~english
		 * @brief Class for working with the WebSocket protocol
		 *
		 * \~
		 */
		typedef class __AWH_SHARED_EXPORT__ Websocket {
			public:
				/**
				 * \~russian
				 * @brief Размер ключа рукопожатия в байтах до кодирования BASE64 (RFC 6455 §4.1)
				 *
				 * \~english
				 * @brief Size of the key of the handshake in bytes before the BASE64 encoding (RFC 6455 §4.1)
				 *
				 * \~
				 */
				static constexpr size_t WS_KEY_SIZE = 16;
				/**
				 * \~russian
				 * @brief Версия протокола WebSocket (RFC 6455 §4.1)
				 *
				 * \~english
				 * @brief Version of the WebSocket protocol (RFC 6455 §4.1)
				 *
				 * \~
				 */
				static constexpr uint16_t WS_VERSION = 13;
				/**
				 * \~russian
				 * @brief Предельный размер полезной нагрузки управляющего кадра (RFC 6455 §5.5)
				 *
				 * \~english
				 * @brief Limit of the size of the payload of a control frame (RFC 6455 §5.5)
				 *
				 * \~
				 */
				static constexpr size_t WS_MAX_CONTROL_PAYLOAD = 125;
				/**
				 * \~russian
				 * @brief Магическая строка выработки ключа ответа (RFC 6455 §4.2.2)
				 *
				 * \~english
				 * @brief Magic string of the generation of the answer key (RFC 6455 §4.2.2)
				 *
				 * \~
				 */
				static constexpr char WS_GUID[] = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
			public:
				/**
				 * \~russian
				 * @brief Роль стороны обмена
				 *
				 * @details Клиент обязан маскировать исходящие кадры, серверу маскирование
				 *          запрещено (RFC 6455 §5.3); роль задаёт правило маскирования.
				 *
				 * \~english
				 * @brief Role of the side of the exchange
				 *
				 * @details The client is obliged to mask the outgoing frames, the masking is forbidden
				 *          to the server (RFC 6455 §5.3); the role sets the rule of the masking.
				 *
				 * \~
				 */
				enum class role_t : uint8_t {
					CLIENT = 0x00, // Клиентская сторона, маскирует исходящие кадры
					SERVER = 0x01  // Серверная сторона, не маскирует исходящие кадры
				};
				/**
				 * \~russian
				 * @brief Способ кадрирования транспорта
				 *
				 * @details STREAM разбирает поток байтов с досборкой частичных кадров
				 *          (TCP, SCTP SOCK_STREAM, полезная нагрузка HTTP/2 и HTTP/3);
				 *          MESSAGE принимает каждый кадр целиком по границе сообщения
				 *          транспорта (SCTP SOCK_SEQPACKET), досборка не ведётся.
				 *
				 * \~english
				 * @brief Way of the framing of the transport
				 *
				 * @details STREAM parses a stream of bytes with the reassembly of partial frames
				 *          (TCP, SCTP SOCK_STREAM, the payload of HTTP/2 and HTTP/3);
				 *          MESSAGE accepts each frame whole by the boundary of the message
				 *          of the transport (SCTP SOCK_SEQPACKET), the reassembly is not kept.
				 *
				 * \~
				 */
				enum class framing_t : uint8_t {
					STREAM  = 0x00, // Поток байтов с досборкой частичных кадров
					MESSAGE = 0x01  // Кадр выровнен по границе сообщения транспорта
				};
				/**
				 * \~russian
				 * @brief Состояния разбора кадра
				 *
				 * \~english
				 * @brief States of the parsing of a frame
				 *
				 * \~
				 */
				enum class state_t : uint8_t {
					NONE       = 0x00, // Состояние не определено
					INCOMPLETE = 0x01, // Кадр получен не полностью, нужны ещё данные
					COMPLETE   = 0x02, // Кадр разобран целиком
					BAD        = 0x03  // Кадр некорректный, обмен подлежит закрытию
				};
				/**
				 * \~russian
				 * @brief Коды операций кадра WebSocket (RFC 6455 §5.2)
				 *
				 * \~english
				 * @brief Codes of the operations of a WebSocket frame (RFC 6455 §5.2)
				 *
				 * \~
				 */
				enum class opcode_t : uint8_t {
					CONTINUATION  = 0x00, // Кадр продолжает текущее сообщение
					TEXT          = 0x01, // Кадр несёт текстовые данные
					BINARY        = 0x02, // Кадр несёт двоичные данные
					DATAUNUSED    = 0x03, // Зарезервировано для будущих кадров данных
					CLOSE         = 0x08, // Кадр закрывает соединение
					PING          = 0x09, // Кадр проверки доступности
					PONG          = 0x0A, // Кадр ответа на проверку доступности
					CONTROLUNUSED = 0x0B  // Зарезервировано для будущих управляющих кадров
				};
				/**
				 * \~russian
				 * @brief Коды закрытия соединения (RFC 6455 §7.4.1)
				 *
				 * \~english
				 * @brief Codes of the closing of a connection (RFC 6455 §7.4.1)
				 *
				 * \~
				 */
				enum class close_t : uint16_t {
					NORMAL             = 1000, // Обычное завершение работы
					GOING_AWAY         = 1001, // Узел покидает соединение
					PROTOCOL_ERROR     = 1002, // Нарушение протокола
					UNSUPPORTED_DATA   = 1003, // Неподдерживаемый вид данных
					NO_STATUS          = 1005, // Код закрытия не получен
					ABNORMAL           = 1006, // Аварийное закрытие без кадра
					INVALID_PAYLOAD    = 1007, // Некорректная полезная нагрузка
					POLICY_VIOLATION   = 1008, // Нарушение политики узла
					MESSAGE_TOO_BIG    = 1009, // Сообщение превышает допустимый размер
					EXTENSION_REQUIRED = 1010, // Требуется неподдерживаемое расширение
					INTERNAL_ERROR     = 1011  // Внутренняя ошибка узла
				};
			public:
				/**
				 * \~russian
				 * @brief Структура кадра WebSocket
				 *
				 * \~english
				 * @brief Structure of a WebSocket frame
				 *
				 * \~
				 */
				typedef struct __AWH_SHARED_EXPORT__ Frame {
					// Флаг завершающего кадра сообщения
					bool fin;
					// Зарезервированный бит расширения RSV1
					bool rsv1;
					// Зарезервированный бит расширения RSV2
					bool rsv2;
					// Зарезервированный бит расширения RSV3
					bool rsv3;
					// Флаг маскирования полезной нагрузки
					bool mask;
					// Код операции кадра
					opcode_t opcode;
					// Ключ маскирования полезной нагрузки
					uint8_t maskingKey[4];
					// Полезная нагрузка кадра
					vector <uint8_t> payload;
					/**
					 * \~russian
					 * @brief Конструктор структуры кадра WebSocket
					 *
					 * \~english
					 * @brief Constructor of the structure
					 *
					 * \~
					 */
					explicit Frame() noexcept;
				} frame_t;
				/**
				 * \~russian
				 * @brief Структура параметров одного направления permessage-deflate (RFC 7692)
				 *
				 * \~english
				 * @brief Structure of the parameters of one permessage-deflate direction (RFC 7692)
				 *
				 * \~
				 */
				typedef struct __AWH_SHARED_EXPORT__ Direction {
					// Признак включения направления
					bool enabled;
					// Признак переиспользования контекста направления
					bool takeover;
					// Признак поддержки окна направления в предложении клиента
					bool offerWindow;
					// Размер окна направления (0 — умолчание)
					uint16_t windowBits;
					/**
					 * \~russian
					 * @brief Конструктор структуры параметров одного направления permessage-deflate (RFC 7692)
					 *
					 * \~english
					 * @brief Constructor of the structure
					 *
					 * \~
					 */
					explicit Direction() noexcept;
				} direction_t;
				/**
				 * \~russian
				 * @brief Структура контекста разбора и сборки
				 *
				 * \~english
				 * @brief Structure of the context of the parsing and the assembly
				 *
				 * \~
				 */
				typedef struct __AWH_SHARED_EXPORT__ Context {
					// Признак полученного кадра закрытия
					bool closed;
					// Признак сжатия текущего входящего сообщения permessage-deflate (RFC 7692)
					bool compressed;
					// Признак согласованного расширения permessage-deflate (RFC 7692)
					bool negotiated;
					// Размер данных, поглощённых последним разбором
					size_t consumed;
					// Роль стороны обмена
					role_t role;
					// Текущее состояние разбора
					state_t state;
					// Текущий разобранный либо собираемый кадр
					frame_t frame;
					// Способ кадрирования транспорта
					framing_t framing;
					// Код завершения соединения при нарушении протокола
					close_t failCode;
					// Код закрытия соединения
					close_t closeCode;
					// Параметры направления кодирования (RFC 7692)
					direction_t encode;
					// Параметры направления декодирования (RFC 7692)
					direction_t decode;
					// Код операции собираемого сообщения
					opcode_t messageOpcode;
					// Накопитель фрагментированного сообщения
					vector <uint8_t> message;
					// Недособранный остаток потока байтов
					vector <uint8_t> pending;
					/**
					 * \~russian
					 * @brief Конструктор структуры контекста разбора и сборки
					 *
					 * \~english
					 * @brief Constructor of the structure
					 *
					 * \~
					 */
					explicit Context() noexcept;
				} ctx_t;
				/**
				 * \~russian
				 * @brief Структура статуса рукопожатия между клиентом и сервером
				 *
				 * \~english
				 * @brief Structure of the handshake status between client and server
				 *
				 * \~
				 */
				typedef struct __AWH_SHARED_EXPORT__ Status {
					// Признак запрета переиспользования контекста в согласованных параметрах
					bool noContextTakeover;
					// Окно в согласованных параметрах (0 — не задано)
					uint16_t maxWindowBits;
					/**
					 * \~russian
					 * @brief Конструктор структуры статуса рукопожатия между клиентом и сервером
					 *
					 * \~english
					 * @brief Constructor of the structure
					 *
					 * \~
					 */
					explicit Status() noexcept;
				} status_t;
				/**
				 * \~russian
				 * @brief Структура параметров рукопожатия
				 *
				 * @details Параметры передаются сборщику HTTP-сообщений (awh::proto::http::Provider);
				 *          кодек не формирует байты HTTP самостоятельно.
				 *
				 * \~english
				 * @brief Structure of the parameters of the handshake
				 *
				 * @details The parameters are passed to the assembler of the HTTP messages (awh::proto::http::Provider);
				 *          the codec does not form the bytes of HTTP on its own.
				 *
				 * \~
				 */
				typedef struct __AWH_SHARED_EXPORT__ Handshake {
					// Признак согласованного расширения permessage-deflate (RFC 7692)
					bool permessageDeflate;
					// Согласованные параметры стороны клиента (client_* параметры RFC 7692)
					direction_t client;
					// Согласованные параметры стороны сервера (server_* параметры RFC 7692)
					direction_t server;
					// Версия протокола Sec-WebSocket-Version
					uint16_t version;
					// Статус рукопожатия клиента
					status_t statusClient;
					// Статус рукопожатия сервера
					status_t statusServer;
					// Ключ клиента Sec-WebSocket-Key
					string key;
					// Ключ ответа сервера Sec-WebSocket-Accept
					string accept;
					// Выбранный подпротокол
					string protocol;
					// Список предложенных расширений
					vector <string> extensions;
					// Список предложенных подпротоколов
					vector <string> subprotocols;
					/**
					 * \~russian
					 * @brief Конструктор структуры параметров рукопожатия
					 *
					 * \~english
					 * @brief Constructor of the structure
					 *
					 * \~
					 */
					explicit Handshake() noexcept;
				} handshake_t;
			protected:
				// Признак включения расширения permessage-deflate кодеком
				bool _permessage;
				// Признак выбора подпротокола по порядку предложения клиента
				bool _clientFirst;
			protected:
				// Предельный размер собираемого сообщения (0 — предел не задан)
				size_t _maxMessage;
			protected:
				// Параметры направления кодирования кодека (RFC 7692)
				direction_t _encode;
				// Параметры направления декодирования кодека (RFC 7692)
				direction_t _decode;
			private:
				// Объект криптографии для выработки ключей рукопожатия
				const crypto_t * _crypto;
			protected:
				// Компрессор сообщений permessage-deflate (RFC 7692)
				mutable compressor::block_t _compressor;
			protected:
				/**
				 * \~russian
				 * @brief Метод сборки одного кадра в поток
				 *
				 * @param buffer указатель на буфер для извлечения данных
				 * @param size   ссылка на размер буфера для извлечения данных
				 * @param ctx    объект для установки параметров кадра
				 * @return       результат сборки кадра
				 *
				 * \~english
				 * @brief Method of the assembly of one frame into the stream
				 *
				 * @param buffer pointer to the buffer for extracting the data
				 * @param size   reference to the size of the buffer for extracting the data
				 * @param ctx    object for setting the parameters of the frame
				 * @return       result of the assembly of the frame
				 *
				 * \~
				 */
				bool encodeFrame(uint8_t ** buffer, size_t & size, ctx_t & ctx) const noexcept;
				/**
				 * \~russian
				 * @brief Метод разбора одного кадра из потока
				 *
				 * @param buffer бинарный буфер входящих данных
				 * @param size   размер бинарного буфера входящих данных
				 * @param ctx    объект для извлечения параметров кадра
				 * @return       результат разбора кадра
				 *
				 * \~english
				 * @brief Method of the parsing of one frame from the stream
				 *
				 * @param buffer binary buffer of the incoming data
				 * @param size   size of the binary buffer of the incoming data
				 * @param ctx    object for extracting the parameters of the frame
				 * @return       result of the parsing of the frame
				 *
				 * \~
				 */
				bool decodeFrame(const void * buffer, const size_t size, ctx_t & ctx) const noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод генерации ключа рукопожатия клиента
				 *
				 * @return ключ Sec-WebSocket-Key в кодировке BASE64
				 *
				 * \~english
				 * @brief Method of the generation of the key of the handshake of the client
				 *
				 * @return key Sec-WebSocket-Key in the BASE64 encoding
				 *
				 * \~
				 */
				string key() const noexcept;
				/**
				 * \~russian
				 * @brief Метод установки объекта криптографии
				 *
				 * @param crypto объект криптографии для выработки ключей
				 *
				 * \~english
				 * @brief Method of setting the object of the cryptography
				 *
				 * @param crypto object of the cryptography for the generation of the keys
				 *
				 * \~
				 */
				void crypto(const crypto_t * crypto) noexcept;
				/**
				 * \~russian
				 * @brief Метод выработки ключа ответа сервера
				 *
				 * @param key ключ клиента Sec-WebSocket-Key
				 * @return    ключ Sec-WebSocket-Accept в кодировке BASE64
				 *
				 * \~english
				 * @brief Method of the generation of the key of the answer of the server
				 *
				 * @param key key of the client Sec-WebSocket-Key
				 * @return    key Sec-WebSocket-Accept in the BASE64 encoding
				 *
				 * \~
				 */
				string accept(const string & key) const noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод установки предельного размера сообщения
				 *
				 * @param size предельный размер сообщения в октетах (0 — предел не задан)
				 *
				 * \~english
				 * @brief Method of setting the limit of the size of a message
				 *
				 * @param size limit of the size of a message in octets (0 — the limit is not set)
				 *
				 * \~
				 */
				void maxMessage(const size_t size) noexcept;
				/**
				 * \~russian
				 * @brief Метод проверки ключа рукопожатия
				 *
				 * @param key ключ рукопожатия Sec-WebSocket-Key
				 * @return    признак корректного ключа рукопожатия
				 *
				 * \~english
				 * @brief Method of checking the key of the handshake
				 *
				 * @param key key of the handshake Sec-WebSocket-Key
				 * @return    sign of a correct key of the handshake
				 *
				 * \~
				 */
				static bool keyValid(const string_view key) noexcept;
				/**
				 * \~russian
				 * @brief Метод установки порядка выбора подпротокола
				 *
				 * @param enabled признак выбора по порядку предложения клиента
				 *
				 * \~english
				 * @brief Method of setting the order of the subprotocol selection
				 *
				 * @param enabled sign of the selection by the order of the client offer
				 *
				 * \~
				 */
				void subprotocolClientFirst(const bool enabled) noexcept;
				/**
				 * \~russian
				 * @brief Метод включения расширения permessage-deflate (RFC 7692)
				 *
				 * @details Включение здесь означает готовность к переговорам: клиент
				 *          предлагает расширение в запросе, сервер согласует его при
				 *          поддержке клиентом. Фактическое сжатие ведётся только после
				 *          согласованного рукопожатия (см. permessageDeflate()).
				 *
				 * @param enabled признак включения расширения
				 *
				 * \~english
				 * @brief Method of enabling the permessage-deflate extension (RFC 7692)
				 *
				 * @details Enabling here means readiness for negotiation: the client
				 *          offers the extension in the request, the server agrees it when
				 *          the client supports it. Actual compression runs only after the
				 *          agreed handshake (see permessageDeflate()).
				 *
				 * @param enabled sign of enabling the extension
				 *
				 * \~
				 */
				void permessageDeflate(const bool enabled = true) noexcept;
				/**
				 * \~russian
				 * @brief Метод установки переиспользования контекста направления (RFC 7692)
				 *
				 * @param event    направление операции (ENCODE — кодирование, DECODE — декодирование)
				 * @param takeover признак переиспользования контекста направления
				 *
				 * \~english
				 * @brief Method of setting the direction context reuse (RFC 7692)
				 *
				 * @param event    operation direction (ENCODE — encoding, DECODE — decoding)
				 * @param takeover sign of the direction context reuse
				 *
				 * \~
				 */
				void takeover(const compressor::event_t event, const bool takeover) noexcept;
				/**
				 * \~russian
				 * @brief Метод установки поддержки окна направления в предложении (RFC 7692)
				 *
				 * @param event   направление операции (ENCODE — клиент, DECODE — сервер)
				 * @param offered признак поддержки окна направления в предложении
				 *
				 * \~english
				 * @brief Method of setting the direction window offer support (RFC 7692)
				 *
				 * @param event   operation direction (ENCODE — client, DECODE — server)
				 * @param offered sign of supporting the direction window in the offer
				 *
				 * \~
				 */
				void offerWindow(const compressor::event_t event, const bool offered) noexcept;
				/**
				 * \~russian
				 * @brief Метод установки окна направления (RFC 7692)
				 *
				 * @param event      направление операции (ENCODE — кодирование, DECODE — декодирование)
				 * @param windowBits размер окна направления (0 — умолчание)
				 *
				 * \~english
				 * @brief Method of setting the direction window size (RFC 7692)
				 *
				 * @param event      operation direction (ENCODE — encoding, DECODE — decoding)
				 * @param windowBits direction window size (0 — default)
				 *
				 * \~
				 */
				void windowBits(const compressor::event_t event, const uint16_t windowBits) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод получения текстового описания кода закрытия
				 *
				 * @param code код закрытия соединения
				 * @return     текстовое значение кода закрытия
				 *
				 * \~english
				 * @brief Method of getting the text description of the code of the closing
				 *
				 * @param code code of the closing of the connection
				 * @return     text value of the code of the closing
				 *
				 * \~
				 */
				static string closeMessage(const close_t code) noexcept;
				/**
				 * \~russian
				 * @brief Метод определения полного размера кадра WebSocket
				 *
				 * @param data буфер входящих данных
				 * @param size размер буфера входящих данных
				 * @return     0 — кадр неполный; SIZE_MAX — кадр некорректный; иначе размер кадра
				 *
				 * \~english
				 * @brief Method of determining the full size of a WebSocket frame
				 *
				 * @param data buffer of the incoming data
				 * @param size size of the buffer of the incoming data
				 * @return     0 — the frame is incomplete; SIZE_MAX — the frame is incorrect; otherwise the size of the frame
				 *
				 * \~
				 */
				static size_t frameSize(const uint8_t * data, const size_t size) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод сборки заголовка предложения permessage-deflate
				 *
				 * @return значение заголовка расширения
				 *
				 * \~english
				 * @brief Method of assembling the permessage-deflate offer header
				 *
				 * @return value of the extension header
				 *
				 * \~
				 */
				string offerDeflate() const noexcept;
				/**
				 * \~russian
				 * @brief Метод разбора заголовка расширения permessage-deflate
				 *
				 * @param header значение заголовка расширения
				 * @return       признак согласованности расширения
				 *
				 * \~english
				 * @brief Method of parsing the permessage-deflate extension header
				 *
				 * @param header value of the extension header
				 * @return       sign of the extension agreement
				 *
				 * \~
				 */
				bool parseDeflate(const string & header, const bool response, uint16_t & serverWindowBits, bool & serverNoContextTakeover, uint16_t & clientWindowBits, bool & clientNoContextTakeover, bool & clientWindowOffered, bool & invalid) const noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод разбора входящих данных
				 *
				 * @param buffer бинарный буфер входящих данных
				 * @param size   размер бинарного буфера входящих данных
				 * @param ctx    объект для извлечения параметров кадра
				 * @return       результат разбора входящих данных
				 *
				 * \~english
				 * @brief Method of the parsing of the incoming data
				 *
				 * @param buffer binary buffer of the incoming data
				 * @param size   size of the binary buffer of the incoming data
				 * @param ctx    object for extracting the parameters of the frame
				 * @return       result of the parsing of the incoming data
				 *
				 * \~
				 */
				virtual bool parse(const void * buffer, const size_t size, ctx_t & ctx) noexcept = 0;
				/**
				 * \~russian
				 * @brief Метод извлечения буфера кадра
				 *
				 * @param buffer указатель на буфер для извлечения данных
				 * @param size   ссылка на размер буфера для извлечения данных
				 * @param ctx    объект для установки параметров кадра
				 * @return       результат извлечения данных в буфер
				 *
				 * \~english
				 * @brief Method of extracting the buffer of a frame
				 *
				 * @param buffer pointer to the buffer for extracting the data
				 * @param size   reference to the size of the buffer for extracting the data
				 * @param ctx    object for setting the parameters of the frame
				 * @return       result of the extracting of the data into the buffer
				 *
				 * \~
				 */
				virtual bool buffer(uint8_t ** buffer, size_t & size, ctx_t & ctx) const noexcept = 0;
			public:
				/**
				 * \~russian
				 * @brief Конструктор класса Пространство имён протоколов
				 *
				 * \~english
				 * @brief Constructor of the class
				 *
				 * \~
				 */
				explicit Websocket() noexcept;
				/**
				 * \~russian
				 * @brief Деструктор класса Пространство имён протоколов
				 *
				 * \~english
				 * @brief Destructor of the class
				 *
				 * \~
				 */
				virtual ~Websocket() noexcept;
		} websocket_t;
	};
};

/**
 * @file coder.hpp
 * @date 2025-12-19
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
 * @brief Заголовочный файл модуля транспортного уровня безопасности — пространство имён tls::coder,
 *        управляющий контекстами TLS и DTLS, сертификатами, наборами шифров, ALPN,
 *        верификацией пиров и выполнением защищённого рукопожатия поверх A-NTS
 *
 * \~english
 * @brief Header file of the transport layer security module — the tls::coder namespace,
 *        managing the TLS and DTLS contexts, the certificates, the cipher suites, ALPN,
 *        the verification of the peers and the performance of the secured handshake on top of A-NTS
 *
 * \~
 *
 * @copyright Copyright © 2025
 *
 */

/**
 * Экранируем повторную инициализацию модуля
 */
#pragma once

/**
 * Стандартный заголовочный файл
 */
#include <functional>

/**
 * Подключаем заголовочные файлы проекта
 */
#include "tls.hpp"
#include "../fingerprint.hpp"
#include "../../net/addr.hpp"
#include "../../net/event.hpp"
#include "../../compressor/block.hpp"

/**
 * Подавляем системные макросы, занявшие имена членов перечислений ниже:
 * DELETE и ERROR у MS Windows, CS и PRIVATE у Sun Solaris, CS5 у termios.
 * Имена снимаются лишь на время объявлений - возврат в конце файла
 */
#include "../../sys/macro/suppress.hpp"

/**
 * \~russian
 * @brief Основное пространство имён
 *
 * \~english
 * @brief Main namespace
 *
 * \~
 */
namespace awh {
	/**
	 * Подписываемся на стандартное пространство имён
	 */
	using namespace std;

	/**
	 * \~russian
	 * @brief пространство имён работы с TLS
	 *
	 * \~english
	 * @brief namespace of working with TLS
	 *
	 * \~
	 */
	namespace tls {
		/**
		 * \~russian
		 * @brief Пространство имён транспортного уровня безопасности
		 *
		 * @details Ведает защищённым подключением: проводит рукопожатие,
		 *          шифрует уходящее и расшифровывает приходящее, проверяет
		 *          удостоверения собеседника.
		 *
		 *          Держится в стороне от самого обмена: данные ей передают и забирают,
		 *          а чтением и записью в сокет ведает движок. Благодаря этому одна и та
		 *          же защита ложится и на потоковый обмен, и на дейтаграммный.
		 *
		 * @note Рукопожатие не мгновенно и требует нескольких обменов. Пока
		 *       оно не завершено, подключение данных не несёт, и состояние следует
		 *       проверять, а не полагать связь готовой сразу после подключения
		 *
		 * @note Контексты TLS общие на процесс и различаются идентификаторами,
		 *       а рабочее состояние - разобранный адрес собеседника, компрессор
		 *       сертификатов и хранилище отпечатков - своё у каждого потока
		 *
		 * \~english
		 * @brief Namespace of the transport layer security
		 *
		 * @details Takes charge of the secured connection: conducts the handshake,
		 *          encrypts the outgoing and decrypts the incoming, verifies
		 *          the credentials of the interlocutor.
		 *
		 *          Keeps aside from the exchange itself: the data is passed to it and taken from it,
		 *          while the reading from and the writing into the socket is taken charge of by the engine.
		 *          Thanks to that one and the same protection lies both upon the stream exchange and upon the datagram one.
		 *
		 * @note The handshake is not instantaneous and requires several exchanges. As long as
		 *       it is not completed, the connection carries no data, and the state should
		 *       be checked rather than the link assumed ready right after the connection
		 *
		 * @note The TLS contexts are common to the process and differ by identifiers,
		 *       while the working state - the parsed address of the interlocutor, the compressor
		 *       of the certificates and the store of the fingerprints - belongs to each thread
		 *
		 * \~
		 */
		namespace coder {
			/**
			 * \~russian
			 * @brief Флаги типов файлов TLS
			 *
			 * @details Способ записи удостоверений и ключей в файле: текстовый,
			 *          узнаваемый по обрамляющим строкам, либо двоичный.
			 *
			 * @note Определить способ по имени файла нельзя - расширения тут не
			 *       показатель, и указывать его приходится явно
			 *
			 * \~english
			 * @brief Flags of the types of the TLS files
			 *
			 * @details The way of recording the credentials and the keys in a file: textual,
			 *          recognizable by the framing lines, or binary.
			 *
			 * @note The way cannot be determined by the name of the file - the extensions are no
			 *       indicator here, and it has to be stated explicitly
			 *
			 * \~
			 */
			enum class type_t : uint8_t {
				NONE = 0x00, // Тип не установлен
				PEM  = 0x01, // Формат PEM
				ASN1 = 0x02, // Формат ASN1
			};
			/**
			 * \~russian
			 * @brief Флаги поддерживаемых стандартов TLS
			 *
			 * @details Различает старое и новое поведение там, где издания
			 *          договора расходятся между собой.
			 *
			 * @note Нужно это ради совместимости: узел, знающий лишь старое
			 *       поведение, иначе не сможет подключиться вовсе
			 *
			 * \~english
			 * @brief Flags of the supported TLS standards
			 *
			 * @details Distinguishes the old and the new behaviour where the editions
			 *          of the agreement diverge from one another.
			 *
			 * @note This is needed for the sake of compatibility: a node knowing only the old
			 *       behaviour would otherwise not be able to connect at all
			 *
			 * \~
			 */
			enum class standard_t : uint8_t {
				NONE = 0x00, // Стандарт не поддерживается
				OLD  = 0x01, // Поддерживается старый стандарт
				NEW  = 0x02  // Поддерживается новый стандарт
			};
			/**
			 * \~russian
			 * @brief Режимы работы TLS
			 *
			 * @details Задаёт, одно ли удостоверение держит узел или несколько.
			 *          Несколько нужны серверу, обслуживающему разные имена: собеседник
			 *          сообщает желаемое имя в самом начале рукопожатия, и удостоверение
			 *          подбирается под него.
			 *
			 * @note Режим этот имеет смысл лишь для принимающей стороны:
			 *       подключающийся своё удостоверение выбирает не по имени
			 *
			 * \~english
			 * @brief Modes of the TLS work
			 *
			 * @details Sets whether the node holds one credential or several.
			 *          Several are needed by a server serving different names: the interlocutor
			 *          reports the desired name at the very beginning of the handshake, and the credential
			 *          is picked to match it.
			 *
			 * @note This mode makes sense only for the accepting side:
			 *       the connecting one chooses its credential not by the name
			 *
			 * \~
			 */
			enum class mode_t : uint8_t {
				NONE      = 0x00, // Режим не установлен
				UNICERT   = 0x01, // Режим единственного сертификата
				MULTICERT = 0x02  // Режим мультисертификатов
			};
			/**
			 * \~russian
			 * @brief Типы событий TLS
			 *
			 * \~english
			 * @brief Types of the TLS events
			 *
			 * \~
			 */
			enum class event_t : uint8_t {
				NONE       = 0x00, // Событие не установлено
				ENCRYPTION = 0x01, // Событие шифрования данных
				DECRYPTION = 0x02  // Событие расшифровки данных
			};
			/**
			 * \~russian
			 * @brief Состояния TLS работы
			 *
			 * @details Отмечает, на каком этапе защищённое подключение находится:
			 *          рукопожатие идёт, состоялось либо не удалось.
			 *
			 * @warning Неудача рукопожатия и неудача уже установленного
			 *          подключения различаются намеренно. Первая обычно означает
			 *          несогласие сторон - разошлись издания договора или не принято
			 *          удостоверение, - и повторять попытку без изменений бессмысленно
			 *
			 * \~english
			 * @brief States of the TLS work
			 *
			 * @details Marks at what stage the secured connection is:
			 *          the handshake is going on, has taken place or has failed.
			 *
			 * @warning A failure of the handshake and a failure of an already established
			 *          connection are distinguished deliberately. The first usually means
			 *          a disagreement of the parties - the editions of the agreement diverged or the credential was not
			 *          accepted, - and repeating the attempt without changes is pointless
			 *
			 * \~
			 */
			enum class state_t : uint8_t {
				NONE             = 0x00, // Состояние не установлено
				FAILED           = 0x01, // Состояние ошибки
				DESTROYED        = 0x02, // Состояние разрушения
				HANDSHAKED       = 0x03, // Состояние рукопожатия
				HANDSHAKE_FAILED = 0x04  // Состояние ошибки рукопожатия
			};
			/**
			 * \~russian
			 * @brief Флаги типов ошибок TLS
			 *
			 * @details Причины, по которым защищённое подключение не задалось.
			 *          Набор подробен намеренно: за общей неудачей рукопожатия стоят вещи
			 *          совершенно разные - и несогласие о шифрах, и отвергнутое
			 *          удостоверение, и отозванный ключ, - а лечатся они по-разному.
			 *
			 * @note Разбираются здесь на семейства: неполадки с удостоверениями и
			 *       их проверкой, несогласие сторон о свойствах подключения, ошибки
			 *       чтения и записи. Первые - дело настройки, вторые - несовместимости,
			 *       третьи - самой сети
			 *
			 * \~english
			 * @brief Flags of the types of the TLS errors
			 *
			 * @details The reasons why the secured connection did not work out.
			 *          The set is detailed deliberately: behind a general failure of the handshake stand things
			 *          entirely different - a disagreement about the ciphers, and a rejected
			 *          credential, and a revoked key, - and they are cured differently.
			 *
			 * @note They are sorted here into families: troubles with the credentials and
			 *       their verification, a disagreement of the parties about the properties of the connection, errors
			 *       of reading and writing. The first are a matter of configuration, the second of incompatibilities,
			 *       the third of the network itself
			 *
			 * \~
			 */
			enum class error_t : uint8_t {
				NONE                = 0x00, // Ошибка не установлена
				CA_FAILED           = 0x01, // Ошибка центра сертификации
				CTL_FAILED          = 0x02, // Ошибка использования уровня транспортной передачей данных
				CTS_FAILED          = 0x03, // Ошибка использования уровня шаблона контекста безопасности
				SNI_FAILED          = 0x04, // Ошибка проверки SNI
				CRL_FAILED          = 0x05, // Ошибка списка отзыва сертификатов
				BIO_FAILED          = 0x06, // Ошибка BIO
				CERT_FAILED         = 0x07, // Ошибка проверки сертификата
				ALPS_FAILED         = 0x08, // Ошибка ALPS-протокола
				READ_FAILED         = 0x09, // Ошибка чтения
				WRITE_FAILED        = 0x0A, // Ошибка записи
				COOKIE_FAILED       = 0x0B, // Ошибка проверки cookie
				CIPHER_FAILED       = 0x0C, // Ошибка шифра
				CURVE_FAILED        = 0x0D, // Ошибка кривой
				SIGNATURE_FAILED    = 0x0E, // Ошибка алгоритма подписи
				HANDSHAKE_FAILED    = 0x0F, // Ошибка рукопожатия
				STORE_X509_FAILED   = 0x10, // Ошибка хранилища X509
				FINGERPRINT_FAILED  = 0x11, // Ошибка цифрового отпечатка
				COMPRESSION_FAILED  = 0x12, // Ошибка компрессии
				TLS_SESSION_FAILED  = 0x13, // Ошибка TLS сессии
				PRIVATE_KEY_FAILED  = 0x14, // Ошибка приватного ключа
				HOSTNAME_BAD        = 0x15, // Ошибка имени хоста
				INVALID_LAYER       = 0x16, // Ошибка уровня TLS
				UNSUPPORTED_IP      = 0x17, // Ошибка неподдерживаемого IP-адреса
				HOSTNAME_VERIFY     = 0x18, // Ошибка проверки имени хоста
				MISMATCH_VERSION    = 0x19, // Ошибка версии TLS
				UNSUPPORTED_VERSION = 0x1A, // Ошибка неподдерживаемой версии TLS
			};

			/**
			 * \~russian
			 * @brief Структура информации о шифре
			 *
			 * @note Содержит информацию о шифре, используемом в TLS-соединении, включая его название, стандартное название и код шифра.
			 *
			 * \~english
			 * @brief Structure of the information about a cipher
			 *
			 * @note Contains the information about the cipher used in the TLS connection, including its name, standard name and cipher code.
			 *
			 * \~
			 */
			typedef struct __AWH_SHARED_EXPORT__ CipherInfo {
				// Флаг, указывающий, является ли шифр TLSv1.3
				bool tls13;
				// Название шифра, например AES_128_GCM_SHA256
				string name;
				// Стандартное название шифра, например TLS_AES_128_GCM_SHA256
				string origin;
				// Код шифра, например TLS_AES_128_GCM_SHA256
				cipher_t cipher;
				/**
				 * \~russian
				 * @brief Конструктор структуры информации о шифре
				 *
				 * \~english
				 * @brief Constructor of the structure
				 *
				 * \~
				 */
				explicit CipherInfo() noexcept;
			} cipher_info_t;
			/**
			 * \~russian
			 * @brief Структура ALPN-протокола
			 *
			 * \~english
			 * @brief Structure of the ALPN protocol
			 *
			 * \~
			 */
			typedef struct __AWH_SHARED_EXPORT__ ALPN {
				// Идентификатор ALPN-протокола
				uint8_t id;
				// Название ALPN-протокола
				string protocol;
				/**
				 * \~russian
				 * @brief Конструктор по умолчанию структуры ALPN-протокола
				 *
				 * \~english
				 * @brief Constructor by default
				 *
				 * \~
				 */
				explicit ALPN() noexcept;
				/**
				 * \~russian
				 * @brief Конструктор структуры ALPN-протокола с заданными параметрами
				 *
				 * @param id       идентификатор ALPN-протокола
				 * @param protocol название ALPN-протокола
				 *
				 * \~english
				 * @brief Constructor with the specified parameters
				 *
				 * @param id       identifier of the ALPN protocol
				 * @param protocol name of the ALPN protocol
				 *
				 * \~
				 */
				ALPN(const uint8_t id, const string & protocol) noexcept;
			} alpn_t;

			/**
			 * \~russian
			 * @brief Тип идентификатора события
			 *
			 * \~english
			 * @brief Type of the event identifier
			 *
			 * \~
			 */
			using id_t = uint64_t;
			/**
			 * \~russian
			 * @brief Функция обратного вызова срабатывающая при изменении состояния
			 *
			 * @param id    идентификатор события
			 * @param state новое состояние TLS
			 *
			 * \~english
			 * @brief Callback function triggered upon a change of the state
			 *
			 * @param id    event identifier
			 * @param state new TLS state
			 *
			 * \~
			 */
			using state_callback_t = function <void (const id_t, const state_t)>;
			/**
			 * \~russian
			 * @brief Функция обратного вызова срабатывающая при записи
			 *
			 * @param id    идентификатор события
			 * @param event тип события TLS
			 * @param size  размер данных
			 *
			 * \~english
			 * @brief Callback function triggered upon writing
			 *
			 * @param id    event identifier
			 * @param event TLS event type
			 * @param size  data size
			 *
			 * \~
			 */
			using write_callback_t = function <void (const id_t, const event_t, const size_t)>;
			/**
			 * \~russian
			 * @brief Функция обратного вызова срабатывающая при ошибке события
			 *
			 * @param id    идентификатор события
			 * @param error тип ошибки TLS
			 * @param info  дополнительная информация об ошибке
			 *
			 * \~english
			 * @brief Callback function triggered upon an error of the event
			 *
			 * @param id    event identifier
			 * @param error TLS error type
			 * @param info  additional information about the error
			 *
			 * \~
			 */
			using error_callback_t = function <void (const id_t, const error_t, const string &)>;
			/**
			 * \~russian
			 * @brief Функция обратного вызова срабатывающая при получении снимка браузера приславшего ClientHello
			 *
			 * @param id      идентификатор события
			 * @param browser объект отпечатка браузера
			 *
			 * \~english
			 * @brief Callback function triggered upon obtaining the snapshot of the browser that sent the ClientHello
			 *
			 * @param id      event identifier
			 * @param browser object of the browser fingerprint
			 *
			 * \~
			 */
			using fingerprint_callback_t = function <void (const id_t, const fingerprint::profile_t &)>;
			/**
			 * \~russian
			 * @brief Функция обратного вызова срабатывающая при чтении
			 *
			 * @note Указатель buffer действителен только до возврата из callback.
			 *       Callback обязан синхронно скопировать данные; при реентрантном
			 *       вызове внутренний thread_local буфер может быть перезаписан.
			 *
			 * @param id     идентификатор события
			 * @param event  тип события TLS
			 * @param buffer буфер данных
			 * @param size   размер данных
			 *
			 * \~english
			 * @brief Callback function triggered upon reading
			 *
			 * @note The buffer pointer is valid only until the return from the callback.
			 *       The callback is obliged to copy the data synchronously; upon a reentrant
			 *       call the internal thread_local buffer may be overwritten.
			 *
			 * @param id     event identifier
			 * @param event  TLS event type
			 * @param buffer data buffer
			 * @param size   data size
			 *
			 * \~
			 */
			using read_callback_t = function <void (const id_t, const event_t, const uint8_t *, const size_t)>;

			/**
			 * \~russian
			 * @brief Функция получения версии A-NTS
			 *
			 * @return версия A-NTS
			 *
			 * \~english
			 * @brief Function obtaining the A-NTS version
			 *
			 * @return A-NTS version
			 *
			 * \~
			 */
			__AWH_SHARED_EXPORT__ string version() noexcept;
			/**
			 * \~russian
			 * @brief Функция установки безопасности работы потоков
			 *
			 * @param mode флаг режима безопасности потоков
			 *
			 * @details Защищает только глобальный реестр TLS (ids, members, splice_map,
			 *          одноразовая инициализация TLS-модуля). Функции модуля после закрепления
			 *          id выполняются без глобального lock; синхронизацию вызовов из разных
			 *          потоков должен обеспечивать вызывающий код.
			 *
			 * \~english
			 * @brief Function setting the safety of the work of the threads
			 *
			 * @param mode flag of the mode of the safety of the threads
			 *
			 * @details Protects only the global TLS registry (ids, members, splice_map,
			 *          the one-time initialization of the TLS module). The functions of the
			 *          module after the fixing of the id are performed without a global lock;
			 *          the synchronization of the calls from different threads must be
			 *          ensured by the calling code.
			 *
			 * \~
			 */
			__AWH_SHARED_EXPORT__ void threadSafety(const bool mode) noexcept;

			/**
			 * \~russian
			 * @brief Пространство имён обмена защищённого соединения
			 *
			 * @details Основные операции над контекстами TLS: заведение шаблона и связи,
			 *          рукопожатие, шифрование и расшифровка, подписка на обратные вызовы и общие сведения о связи.
			 *
			 * \~english
			 * @brief Namespace of the exchange of the secured connection
			 *
			 * @details Core operations over the TLS contexts: the creation of the template and of the connection,
			 *          the handshake, the encryption and the decryption, the subscription to the callbacks and
			 *          the general information about the connection.
			 *
			 * \~
			 */
			namespace io {
				/**
				 * \~russian
				 * @brief Функция получения общей информации о TLS соединении
				 *
				 * @param id идентификатор события
				 * @return   общая информация о TLS соединении
				 *
				 * \~english
				 * @brief Function obtaining the general information about the TLS connection
				 *
				 * @param id event identifier
				 * @return   general information about the TLS connection
				 *
				 * \~
				 */
				__AWH_SHARED_EXPORT__ string info(const id_t id) noexcept;
				/**
				 * \~russian
				 * @brief Функция сброса связи TLS для повторного рукопожатия
				 *
				 * @details Связь клиента или сервера заменяется новой, заведённой из того же
				 *          шаблона контекста безопасности: настройки доверия, имени сервера,
				 *          ALPN, наборов шифрования и учётных данных сохраняются, а ключи
				 *          и счётчики последовательности начинаются заново. Опознаватель,
				 *          обратные вызовы и хост остаются на месте; признак выполненного
				 *          рукопожатия снимается, и io::handshake() проводит новое рукопожатие.
				 *          close_notify не отправляется: сброс предназначен для работы после
				 *          обрыва соединения. Сервер дейтаграммного транспорта, как и после
				 *          io::transport(), ждёт установки адреса собеседника работой peer::set().
				 *
				 * @param id идентификатор транспортного уровня
				 * @return   результат выполнения сброса
				 *
				 * \~english
				 * @brief Function resetting the TLS connection for a repeated handshake
				 *
				 * @details The client or the server connection is replaced by a new one
				 *          established from the same template security context: the settings
				 *          of the trust, of the server name, of the ALPN, of the cipher suites
				 *          and of the credential are preserved, while the keys and the sequence
				 *          counters start anew. The identifier, the callbacks and the host stay
				 *          in place; the sign of the performed handshake is cleared, and
				 *          io::handshake() conducts a new handshake. close_notify is not sent:
				 *          the reset is intended for the work after a connection breakdown.
				 *          The server of the datagram transport, just as after io::transport(),
				 *          waits for the setting of the address of the peer by the work peer::set().
				 *
				 * @param id identifier of the transport layer
				 * @return   result of performing the reset
				 *
				 * \~
				 */
				__AWH_SHARED_EXPORT__ bool reset(const id_t id) noexcept;
				/**
				 * \~russian
				 * @brief Функция удаления контекста TLS
				 *
				 * @note После io::destroy() id помечается GARBAGE_MODE; дальнейшие вызовы функций
				 *       с этим id недопустимы. Физическое удаление из реестра — при refs==0.
				 *
				 * @param id идентификатор транспортного уровня или шаблона контекста безопасности
				 * @return   результат выполнения удаления
				 *
				 * \~english
				 * @brief Function removing the TLS context
				 *
				 * @note After io::destroy() the id is marked GARBAGE_MODE; further calls of the functions
				 *       with this id are inadmissible. The physical removal from the registry happens at refs==0.
				 *
				 * @param id identifier of the transport layer or of the template security context
				 * @return   result of performing the removal
				 *
				 * \~
				 */
				__AWH_SHARED_EXPORT__ bool destroy(const id_t id) noexcept;
				/**
				 * \~russian
				 * @brief Функция завершения TLS соединения
				 *
				 * @param id идентификатор события
				 * @return   результат выполнения завершения
				 *
				 * \~english
				 * @brief Function terminating the TLS connection
				 *
				 * @param id event identifier
				 * @return   result of performing the termination
				 *
				 * \~
				 */
				__AWH_SHARED_EXPORT__ bool shutdown(const id_t id) noexcept;
				/**
				 * \~russian
				 * @brief Функция выполнения TLS рукопожатия
				 *
				 * @note Hot path: id — валидный CTL из io::transport(); __awh_ssl_ids__ не проверяется.
				 *       Параллельные вызовы на один id должен сериализовать вызывающий код.
				 *
				 * @warning Участник снимается НЕ ТОЛЬКО вызовом io::destroy: всякая ошибка внутри
				 *          самих работ рукопожатия, шифрования и расшифровки метит его
				 *          мусорным, и память освобождается на выходе из работы. Признаком
				 *          служит отклик состояния DESTROYED - он приходит прежде
				 *          освобождения. Получив его, вызывающая сторона обязана забыть
				 *          опознаватель немедленно: реестр здесь не проверяется, и вызов на
				 *          снятом опознавателе прочитает освобождённую память молча
				 *
				 * @param id идентификатор события
				 * @return   результат выполнения рукопожатия
				 *
				 * \~english
				 * @brief Function performing the TLS handshake
				 *
				 * @note Hot path: the id is a valid CTL from io::transport(); __awh_ssl_ids__ is not checked.
				 *       Parallel calls on one id must be serialized by the calling code.
				 *
				 * @warning The member is removed NOT ONLY by a call of io::destroy: any error inside
				 *          the works of the handshake, of the encryption and of the decryption themselves marks it
				 *          as garbage, and the memory is released upon the exit from the work. The sign of that
				 *          is the DESTROYED state callback - it comes before the release. Having received it,
				 *          the calling side must forget the identifier immediately: the registry is not checked
				 *          here, and a call on a removed identifier will read the released memory silently
				 *
				 * @param id event identifier
				 * @return   result of performing the handshake
				 *
				 * \~
				 */
				__AWH_SHARED_EXPORT__ bool handshake(const id_t id) noexcept;
				/**
				 * \~russian
				 * @brief Функция повторной передачи данных
				 *
				 * @param id идентификатор события
				 * @return   результат выполнения повторной передачи
				 *
				 * \~english
				 * @brief Function of the repeated transmission of the data
				 *
				 * @param id event identifier
				 * @return   result of performing the repeated transmission
				 *
				 * \~
				 */
				__AWH_SHARED_EXPORT__ bool retransmit(const id_t id) noexcept;
				/**
				 * \~russian
				 * @brief Функция создания идентификатора транспортного уровня
				 *
				 * @param id идентификатор шаблона контекста безопасности
				 * @return   идентификатор транспортного уровня
				 *
				 * \~english
				 * @brief Function creating the identifier of the transport layer
				 *
				 * @param id identifier of the template security context
				 * @return   identifier of the transport layer
				 *
				 * \~
				 */
				__AWH_SHARED_EXPORT__ id_t transport(const id_t id) noexcept;
				/**
				 * \~russian
				 * @brief Функция создания идентификатора шаблона контекста безопасности
				 *
				 * @param node  тип узла события
				 * @param proto тип протокола события
				 * @return      идентификатор шаблона контекста безопасности
				 *
				 * \~english
				 * @brief Function creating the identifier of the template security context
				 *
				 * @param node  type of the event node
				 * @param proto type of the event protocol
				 * @return      identifier of the template security context
				 *
				 * \~
				 */
				__AWH_SHARED_EXPORT__ id_t context(const event::node_t node, const event::protocol_t proto) noexcept;
				/**
				 * \~russian
				 * @brief Функция шифрования данных
				 *
				 * @note Hot path: id — валидный CTL из io::transport(); __awh_ssl_ids__ не проверяется.
				 *       Параллельные вызовы на один id должен сериализовать вызывающий код.
				 *
				 * @warning Участник снимается НЕ ТОЛЬКО вызовом io::destroy: всякая ошибка внутри
				 *          самих работ рукопожатия, шифрования и расшифровки метит его
				 *          мусорным, и память освобождается на выходе из работы. Признаком
				 *          служит отклик состояния DESTROYED - он приходит прежде
				 *          освобождения. Получив его, вызывающая сторона обязана забыть
				 *          опознаватель немедленно: реестр здесь не проверяется, и вызов на
				 *          снятом опознавателе прочитает освобождённую память молча
				 *
				 * @param id     идентификатор события
				 * @param buffer буфер данных для шифрования
				 * @param size   размер буфера данных для шифрования
				 * @return       результат выполнения шифрования
				 *
				 * \~english
				 * @brief Function encrypting the data
				 *
				 * @note Hot path: the id is a valid CTL from io::transport(); __awh_ssl_ids__ is not checked.
				 *       Parallel calls on one id must be serialized by the calling code.
				 *
				 * @warning The member is removed NOT ONLY by a call of io::destroy: any error inside
				 *          the works of the handshake, of the encryption and of the decryption themselves marks it
				 *          as garbage, and the memory is released upon the exit from the work. The sign of that
				 *          is the DESTROYED state callback - it comes before the release. Having received it,
				 *          the calling side must forget the identifier immediately: the registry is not checked
				 *          here, and a call on a removed identifier will read the released memory silently
				 *
				 * @param id     event identifier
				 * @param buffer data buffer for the encryption
				 * @param size   size of the data buffer for the encryption
				 * @return       result of performing the encryption
				 *
				 * \~
				 */
				__AWH_SHARED_EXPORT__ bool encrypt(const id_t id, const void * buffer, const size_t size) noexcept;
				/**
				 * \~russian
				 * @brief Функция расшифровки данных
				 *
				 * @note Hot path: id — валидный CTL из io::transport(); __awh_ssl_ids__ не проверяется.
				 *       Параллельные вызовы на один id должен сериализовать вызывающий код.
				 *
				 * @warning Участник снимается НЕ ТОЛЬКО вызовом io::destroy: всякая ошибка внутри
				 *          самих работ рукопожатия, шифрования и расшифровки метит его
				 *          мусорным, и память освобождается на выходе из работы. Признаком
				 *          служит отклик состояния DESTROYED - он приходит прежде
				 *          освобождения. Получив его, вызывающая сторона обязана забыть
				 *          опознаватель немедленно: реестр здесь не проверяется, и вызов на
				 *          снятом опознавателе прочитает освобождённую память молча
				 *
				 * @param id     идентификатор события
				 * @param buffer буфер данных для расшифровки
				 * @param size   размер буфера данных для расшифровки
				 * @return       результат выполнения расшифровки
				 *
				 * \~english
				 * @brief Function decrypting the data
				 *
				 * @note Hot path: the id is a valid CTL from io::transport(); __awh_ssl_ids__ is not checked.
				 *       Parallel calls on one id must be serialized by the calling code.
				 *
				 * @warning The member is removed NOT ONLY by a call of io::destroy: any error inside
				 *          the works of the handshake, of the encryption and of the decryption themselves marks it
				 *          as garbage, and the memory is released upon the exit from the work. The sign of that
				 *          is the DESTROYED state callback - it comes before the release. Having received it,
				 *          the calling side must forget the identifier immediately: the registry is not checked
				 *          here, and a call on a removed identifier will read the released memory silently
				 *
				 * @param id     event identifier
				 * @param buffer data buffer for the decryption
				 * @param size   size of the data buffer for the decryption
				 * @return       result of performing the decryption
				 *
				 * \~
				 */
				__AWH_SHARED_EXPORT__ bool decrypt(const id_t id, const void * buffer, const size_t size) noexcept;
				/**
				 * \~russian
				 * @brief Функция установки функции обратного вызова получения данных
				 *
				 * @param id       идентификатор транспортного уровня
				 * @param callback функция обратного вызова для установки
				 * @return         результат установки функции обратного вызова
				 *
				 * \~english
				 * @brief Function setting the callback function of the receiving of the data
				 *
				 * @param id       identifier of the transport layer
				 * @param callback callback function to set
				 * @return         result of setting the callback function
				 *
				 * \~
				 */
				__AWH_SHARED_EXPORT__ bool on(const id_t id, read_callback_t callback) noexcept;
				/**
				 * \~russian
				 * @brief Функция установки функции обратного вызова передачи данных
				 *
				 * @param id       идентификатор транспортного уровня
				 * @param callback функция обратного вызова для установки
				 * @return         результат установки функции обратного вызова
				 *
				 * \~english
				 * @brief Function setting the callback function of the transmission of the data
				 *
				 * @param id       identifier of the transport layer
				 * @param callback callback function to set
				 * @return         result of setting the callback function
				 *
				 * \~
				 */
				__AWH_SHARED_EXPORT__ bool on(const id_t id, write_callback_t callback) noexcept;
				/**
				 * \~russian
				 * @brief Функция установки функции обратного вызова изменения состояния
				 *
				 * @param id       идентификатор транспортного уровня
				 * @param callback функция обратного вызова для установки
				 * @return         результат установки функции обратного вызова
				 *
				 * \~english
				 * @brief Function setting the callback function of the change of the state
				 *
				 * @param id       identifier of the transport layer
				 * @param callback callback function to set
				 * @return         result of setting the callback function
				 *
				 * \~
				 */
				__AWH_SHARED_EXPORT__ bool on(const id_t id, state_callback_t callback) noexcept;
				/**
				 * \~russian
				 * @brief Функция установки функции обратного вызова получения ошибок
				 *
				 * @param id       идентификатор транспортного уровня
				 * @param callback функция обратного вызова для установки
				 * @return         результат установки функции обратного вызова
				 *
				 * \~english
				 * @brief Function setting the callback function of the receiving of the errors
				 *
				 * @param id       identifier of the transport layer
				 * @param callback callback function to set
				 * @return         result of setting the callback function
				 *
				 * \~
				 */
				__AWH_SHARED_EXPORT__ bool on(const id_t id, error_callback_t callback) noexcept;
				/**
				 * \~russian
				 * @brief Функция установки функции обратного вызова получения снимка браузера приславшего ClientHello
				 *
				 * @param id       идентификатор транспортного уровня
				 * @param callback функция обратного вызова для установки
				 * @return         результат установки функции обратного вызова
				 *
				 * \~english
				 * @brief Function setting the callback function of the obtaining of the snapshot of the browser that sent the ClientHello
				 *
				 * @param id       identifier of the transport layer
				 * @param callback callback function to set
				 * @return         result of setting the callback function
				 *
				 * \~
				 */
				__AWH_SHARED_EXPORT__ bool on(const id_t id, fingerprint_callback_t callback) noexcept;
			};

			/**
			 * \~russian
			 * @brief Пространство имён собеседника защищённого соединения
			 *
			 * @details Адрес собеседника для дейтаграммного транспорта и сведения о его удостоверении.
			 *
			 * \~english
			 * @brief Namespace of the interlocutor of the secured connection
			 *
			 * @details The address of the interlocutor for the datagram transport and the information about its credential.
			 *
			 * \~
			 */
			namespace peer {
				/**
				 * \~russian
				 * @brief Функция получения информации о одноразовом узле TLS
				 *
				 * @param id идентификатор события
				 * @return   информация о одноразовом узле TLS
				 *
				 * \~english
				 * @brief Function obtaining the information about the one-time TLS node
				 *
				 * @param id event identifier
				 * @return   information about the one-time TLS node
				 *
				 * \~
				 */
				__AWH_SHARED_EXPORT__ string info(const id_t id) noexcept;
				/**
				 * \~russian
				 * @brief Функция установки адреса и порта отдалённого узла
				 *
				 * @param id   идентификатор события
				 * @param ip   IP-адрес отдалённого узла
				 * @param port порт отдалённого узла
				 * @return     результат выполнения установки
				 *
				 * \~english
				 * @brief Function setting the address and the port of the remote node
				 *
				 * @param id   event identifier
				 * @param ip   IP address of the remote node
				 * @param port port of the remote node
				 * @return     result of performing the setting
				 *
				 * \~
				 */
				__AWH_SHARED_EXPORT__ bool set(const id_t id, string_view ip, const uint16_t port) noexcept;
			};

			/**
			 * \~russian
			 * @brief Пространство имён имени узла (SNI)
			 *
			 * @details Доменное имя запрашиваемого узла в расширении server_name
			 *          и проверка имени по удостоверению собеседника.
			 *
			 * \~english
			 * @brief Namespace of the name of the host (SNI)
			 *
			 * @details The domain name of the requested host in the server_name
			 *          extension and the verification of the name against the credential of the interlocutor.
			 *
			 * \~
			 */
			namespace sni {
				/**
				 * \~russian
				 * @brief Функция получения доменного имени сервера
				 *
				 * @param id идентификатор события
				 * @return   доменное имя сервера
				 *
				 * \~english
				 * @brief Function obtaining the domain name of the server
				 *
				 * @param id event identifier
				 * @return   domain name of the server
				 *
				 * \~
				 */
				__AWH_SHARED_EXPORT__ string get(const id_t id) noexcept;
				/**
				 * \~russian
				 * @brief Функция установки доменного имени сервера
				 *
				 * @param id  идентификатор события
				 * @param sni доменное имя сервера
				 *
				 * \~english
				 * @brief Function setting the domain name of the server
				 *
				 * @param id  event identifier
				 * @param sni domain name of the server
				 *
				 * \~
				 */
				__AWH_SHARED_EXPORT__ void set(const id_t id, string_view sni) noexcept;
				/**
				 * \~russian
				 * @brief Функция установки проверки доменного имени сервера
				 *
				 * @param id   идентификатор события
				 * @param mode режим проверки доменного имени сервера
				 *
				 * \~english
				 * @brief Function setting the verification of the domain name of the server
				 *
				 * @param id   event identifier
				 * @param mode mode of the verification of the domain name of the server
				 *
				 * \~
				 */
				__AWH_SHARED_EXPORT__ void validate(const id_t id, const bool mode) noexcept;
			};

			/**
			 * \~russian
			 * @brief Пространство имён режима работы TLS
			 *
			 * @details Одно удостоверение у узла либо несколько (MULTICERT)
			 *          с выбором по имени из приветствия клиента.
			 *
			 * \~english
			 * @brief Namespace of the mode of the TLS work
			 *
			 * @details One credential at a node or several (MULTICERT)
			 *          with the selection by the name from the greeting of the client.
			 *
			 * \~
			 */
			namespace mode {
				/**
				 * \~russian
				 * @brief Функция получения режима работы TLS
				 *
				 * @param id идентификатор события
				 * @return   режим работы TLS
				 *
				 * \~english
				 * @brief Function obtaining the mode of the TLS work
				 *
				 * @param id event identifier
				 * @return   mode of the TLS work
				 *
				 * \~
				 */
				__AWH_SHARED_EXPORT__ mode_t get(const id_t id) noexcept;
				/**
				 * \~russian
				 * @brief Функция установки режима работы TLS
				 *
				 * @param id   идентификатор события
				 * @param mode режим работы TLS
				 *
				 * \~english
				 * @brief Function setting the mode of the TLS work
				 *
				 * @param id   event identifier
				 * @param mode mode of the TLS work
				 *
				 * \~
				 */
				__AWH_SHARED_EXPORT__ void set(const id_t id, const mode_t mode) noexcept;
			};

			/**
			 * \~russian
			 * @brief Пространство имён согласования прикладного протокола (ALPN/ALPS)
			 *
			 * @details Списки прикладных протоколов сторон, согласованный
			 *          протокол связи и настройки протокола ALPS.
			 *
			 * \~english
			 * @brief Namespace of the agreement of the application protocol (ALPN/ALPS)
			 *
			 * @details The lists of the application protocols of the parties,
			 *          the negotiated protocol of the connection and the settings of the ALPS protocol.
			 *
			 * \~
			 */
			namespace alpn {
				/**
				 * \~russian
				 * @brief Функция извлечения активного протокола
				 *
				 * @param id идентификатор события
				 * @return   метод активного протокола
				 *
				 * \~english
				 * @brief Function extracting the active protocol
				 *
				 * @param id event identifier
				 * @return   method of the active protocol
				 *
				 * \~
				 */
				__AWH_SHARED_EXPORT__ uint8_t get(const id_t id) noexcept;
				/**
				 * \~russian
				 * @brief Функция установки поддерживаемых ALPN-протоколов
				 *
				 * @param id   идентификатор события
				 * @param alpn список поддерживаемых ALPN-протоколов
				 *
				 * \~english
				 * @brief Function setting the supported ALPN protocols
				 *
				 * @param id   event identifier
				 * @param alpn list of the supported ALPN protocols
				 *
				 * \~
				 */
				__AWH_SHARED_EXPORT__ void set(const id_t id, const vector <alpn_t> & alpn) noexcept;
				/**
				 * \~russian
				 * @brief Функция получения списка поддерживаемых ALPN-протоколов
				 *
				 * @note Выдаёт настроенный список, а не согласованный протокол:
				 *       согласованный отдаёт alpn::get() по идентификатору транспортного
				 *       уровня. Предназначен для протоколов, которые ведут собственный
				 *       обмен данными поверх настроенного контекста и применяют список
				 *       к своему объекту TLS самостоятельно
				 *
				 * @param id идентификатор транспортного уровня или шаблона контекста безопасности
				 * @return   список поддерживаемых ALPN-протоколов
				 *
				 * \~english
				 * @brief Function obtaining the list of the supported ALPN protocols
				 *
				 * @note Gives out the configured list rather than the negotiated protocol:
				 *       the negotiated one is given out by alpn::get() by the identifier of the transport
				 *       layer. Intended for the protocols that conduct their own
				 *       exchange of data on top of a configured context and apply the list
				 *       to their own TLS object themselves
				 *
				 * @param id identifier of the transport layer or of the template security context
				 * @return   list of the supported ALPN protocols
				 *
				 * \~
				 */
				__AWH_SHARED_EXPORT__ vector <alpn_t> protocols(const id_t id) noexcept;
				/**
				 * \~russian
				 * @brief Функция установки поддерживаемых ALPS-протоколов
				 *
				 * @param id   идентификатор события
				 * @param alps список поддерживаемых ALPS-протоколов
				 * @param std  флаг поддерживаемого стандарта
				 *
				 * \~english
				 * @brief Function setting the supported ALPS protocols
				 *
				 * @param id   event identifier
				 * @param alps list of the supported ALPS protocols
				 * @param std  flag of the supported standard
				 *
				 * \~
				 */
				__AWH_SHARED_EXPORT__ void alps(const id_t id, const vector <alpn_t> & alps, const standard_t std) noexcept;
			};

			/**
			 * \~russian
			 * @brief Пространство имён выработки следующего протокола (NPN)
			 *
			 * @details Активация расширения next_protocol_negotiation прежних изданий TLS.
			 *
			 * \~english
			 * @brief Namespace of the negotiation of the next protocol (NPN)
			 *
			 * @details Activation of the next_protocol_negotiation extension of the former editions of TLS.
			 *
			 * \~
			 */
			namespace npn {
				/**
				 * \~russian
				 * @brief Функция активации поддержки расширения Next Protocol Negotiation (NPN)
				 *
				 * @param id   идентификатор события
				 * @param mode режим активации/деактивации поддержки расширения
				 *
				 * \~english
				 * @brief Function activating the support of the Next Protocol Negotiation (NPN) extension
				 *
				 * @param id   event identifier
				 * @param mode mode of the activation/deactivation of the support of the extension
				 *
				 * \~
				 */
				__AWH_SHARED_EXPORT__ void set(const id_t id, const event::mode_t mode) noexcept;
			};

			/**
			 * \~russian
			 * @brief Пространство имён наборов шифрования
			 *
			 * @details Список наборов шифрования связи, доступные
			 *          наборы и сведения о выбранном наборе.
			 *
			 * \~english
			 * @brief Namespace of the cipher suites
			 *
			 * @details The list of the cipher suites of the connection,
			 *          the available suites and the information about the chosen suite.
			 *
			 * \~
			 */
			namespace ciphers {
				/**
				 * \~russian
				 * @brief Функция получения информации о шифре
				 *
				 * @param id идентификатор события
				 * @return   информация о шифре
				 *
				 * \~english
				 * @brief Function obtaining the information about the cipher
				 *
				 * @param id event identifier
				 * @return   information about the cipher
				 *
				 * \~
				 */
				__AWH_SHARED_EXPORT__ string info(const id_t id) noexcept;
				/**
				 * \~russian
				 * @brief Функция получения списка доступных шифров
				 *
				 * @param id идентификатор события
				 * @return   список доступных шифров
				 *
				 * \~english
				 * @brief Function obtaining the list of the available ciphers
				 *
				 * @param id event identifier
				 * @return   list of the available ciphers
				 *
				 * \~
				 */
				__AWH_SHARED_EXPORT__ vector <cipher_info_t> available(const id_t id) noexcept;
				/**
				 * \~russian
				 * @brief Функция установки алгоритмов шифрования
				 *
				 * @param id      идентификатор события
				 * @param ciphers список алгоритмов шифрования для установки
				 *
				 * \~english
				 * @brief Function setting the encryption algorithms
				 *
				 * @param id      event identifier
				 * @param ciphers list of the encryption algorithms to set
				 *
				 * \~
				 */
				__AWH_SHARED_EXPORT__ void set(const id_t id, const vector <cipher_t> & ciphers) noexcept;
			};

			/**
			 * \~russian
			 * @brief Пространство имён групп обмена ключами
			 *
			 * @details Группы эллиптических кривых, по которым стороны договариваются об обмене ключами.
			 *
			 * \~english
			 * @brief Namespace of the groups of the key exchange
			 *
			 * @details The groups of elliptic curves by which the parties agree on the exchange of the keys.
			 *
			 * \~
			 */
			namespace groups {
				/**
				 * \~russian
				 * @brief Функция установки поддерживаемых групп эллиптических кривых
				 *
				 * @param id     идентификатор события
				 * @param groups список поддерживаемых групп эллиптических кривых
				 *
				 * \~english
				 * @brief Function setting the supported groups of elliptic curves
				 *
				 * @param id     event identifier
				 * @param groups list of the supported groups of elliptic curves
				 *
				 * \~
				 */
				__AWH_SHARED_EXPORT__ void set(const id_t id, const vector <group_t> & groups) noexcept;
			};

			/**
			 * \~russian
			 * @brief Пространство имён долей ключа обмена
			 *
			 * @details Заранее выработанные клиентом доли ключа и их отправка серверу.
			 *
			 * \~english
			 * @brief Namespace of the shares of the key of the exchange
			 *
			 * @details The shares of the key produced in advance by the client and their sending to the server.
			 *
			 * \~
			 */
			namespace keyshare {
				/**
				 * \~russian
				 * @brief Функция генерации заранее клиентом эфемерного ключа и отправки серверу для поддерживаемых групп эллиптических кривых
				 *
				 * @param id     идентификатор события
				 * @param groups список поддерживаемых групп эллиптических кривых для ключевого обмена
				 * @param grease флаг активации/деактивации ложного ключа EncryptedClientHello (ECH)
				 *
				 * \~english
				 * @brief Function of the generation in advance by the client of an ephemeral key and of sending it to the server for the supported groups of elliptic curves
				 *
				 * @param id     event identifier
				 * @param groups list of the supported groups of elliptic curves for the key exchange
				 * @param grease flag of the activation/deactivation of a false EncryptedClientHello (ECH) key
				 *
				 * \~
				 */
				__AWH_SHARED_EXPORT__ void set(const id_t id, const vector <group_t> & groups, const event::mode_t grease) noexcept;
			};

			/**
			 * \~russian
			 * @brief Пространство имён схем подписи
			 *
			 * @details Схемы подписи, которые стороны объявляют в рукопожатии.
			 *
			 * \~english
			 * @brief Namespace of the signature schemes
			 *
			 * @details The signature schemes the parties announce in the handshake.
			 *
			 * \~
			 */
			namespace signature {
				/**
				 * \~russian
				 * @brief Функция установки поддерживаемых алгоритмов подписи
				 *
				 * @param id         идентификатор события
				 * @param signatures список поддерживаемых алгоритмов подписи
				 *
				 * \~english
				 * @brief Function setting the supported signature algorithms
				 *
				 * @param id         event identifier
				 * @param signatures list of the supported signature algorithms
				 *
				 * \~
				 */
				__AWH_SHARED_EXPORT__ void set(const id_t id, const vector <signature_t> & signatures) noexcept;
			};

			/**
			 * \~russian
			 * @brief Пространство имён сжатия сертификатов
			 *
			 * @details Алгоритмы сжатия цепочки сертификатов, которые стороны объявляют в рукопожатии.
			 *
			 * \~english
			 * @brief Namespace of the compression of the certificates
			 *
			 * @details The algorithms of the compression of the certificate chain the parties announce in the handshake.
			 *
			 * \~
			 */
			namespace compressors {
				/**
				 * \~russian
				 * @brief Функция установки поддерживаемых алгоритмов компрессии сертификата
				 *
				 * @param id      идентификатор события
				 * @param methods список поддерживаемых алгоритмов компрессии сертификата
				 *
				 * \~english
				 * @brief Function setting the supported algorithms of the certificate compression
				 *
				 * @param id      event identifier
				 * @param methods list of the supported algorithms of the certificate compression
				 *
				 * \~
				 */
				__AWH_SHARED_EXPORT__ void set(const id_t id, const vector <awh::compressor::method_t> & methods) noexcept;
			};

			/**
			 * \~russian
			 * @brief Пространство имён значений GREASE
			 *
			 * @details Вставка ложных значений (GREASE) в перечни приветствия ради помехоустойчивости стека.
			 *
			 * \~english
			 * @brief Namespace of the GREASE values
			 *
			 * @details The insertion of the junk values (GREASE) into the lists of the greeting for the robustness of the stack.
			 *
			 * \~
			 */
			namespace grease {
				/**
				 * \~russian
				 * @brief Функция активации/деактивации GREASE-значений (мусорных кодов)
				 *
				 * @param id   идентификатор события
				 * @param mode режим активации/деактивации
				 *
				 * \~english
				 * @brief Function activating/deactivating the GREASE values (the junk codes)
				 *
				 * @param id   event identifier
				 * @param mode activation/deactivation mode
				 *
				 * \~
				 */
				__AWH_SHARED_EXPORT__ void set(const id_t id, const event::mode_t mode) noexcept;
			};

			/**
			 * \~russian
			 * @brief Пространство имён расширений приветствия
			 *
			 * @details Перемешивание расширений приветствия для сходства с настоящими обозревателями.
			 *
			 * \~english
			 * @brief Namespace of the greeting extensions
			 *
			 * @details The shuffling of the extensions of the greeting to resemble real browsers.
			 *
			 * \~
			 */
			namespace extensions {
				/**
				 * \~russian
				 * @brief Функция перемешивания поддерживаемых расширений TLS для имитации поведения различных браузеров
				 *
				 * @param id   идентификатор события
				 * @param mode режим активации/деактивации перемешивания расширений
				 *
				 * \~english
				 * @brief Function shuffling the supported TLS extensions for imitating the behaviour of various browsers
				 *
				 * @param id   event identifier
				 * @param mode mode of the activation/deactivation of the shuffling of the extensions
				 *
				 * \~
				 */
				__AWH_SHARED_EXPORT__ void permute(const id_t id, const event::mode_t mode) noexcept;
			};

			/**
			 * \~russian
			 * @brief Пространство имён меток времени сертификата (SCT)
			 *
			 * @details Запрос меток времени подписанного сертификата у сервера.
			 *
			 * \~english
			 * @brief Namespace of the certificate timestamps (SCT)
			 *
			 * @details The request of the signed certificate timestamps from the server.
			 *
			 * \~
			 */
			namespace sct {
				/**
				 * \~russian
				 * @brief Функция активации поддержки SCT (Signed Certificate Timestamp)
				 *
				 * @param id идентификатор события
				 *
				 * \~english
				 * @brief Function activating the support of SCT (Signed Certificate Timestamp)
				 *
				 * @param id event identifier
				 *
				 * \~
				 */
				__AWH_SHARED_EXPORT__ void enable(const id_t id) noexcept;
				/**
				 * \~russian
				 * @brief Функция деактивации поддержки SCT (Signed Certificate Timestamp)
				 *
				 * @param id идентификатор события
				 *
				 * \~english
				 * @brief Function deactivating the support of SCT (Signed Certificate Timestamp)
				 *
				 * @param id event identifier
				 *
				 * \~
				 */
				__AWH_SHARED_EXPORT__ void disable(const id_t id) noexcept;
			};

			/**
			 * \~russian
			 * @brief Пространство имён состояния сертификата (OCSP)
			 *
			 * @details Запрос состояния сертификата собеседника и готовая метка OCSP для пришивки (stapling).
			 *
			 * \~english
			 * @brief Namespace of the status of the certificate (OCSP)
			 *
			 * @details The request of the status of the certificate of the interlocutor and the ready OCSP staple.
			 *
			 * \~
			 */
			namespace ocsp {
				/**
				 * \~russian
				 * @brief Функция активации поддержки Stapling (OCSP)
				 *
				 * @param id идентификатор события
				 *
				 * \~english
				 * @brief Function activating the support of Stapling (OCSP)
				 *
				 * @param id event identifier
				 *
				 * \~
				 */
				__AWH_SHARED_EXPORT__ void enable(const id_t id) noexcept;
				/**
				 * \~russian
				 * @brief Функция деактивации поддержки Stapling (OCSP)
				 *
				 * @param id идентификатор события
				 *
				 * \~english
				 * @brief Function deactivating the support of Stapling (OCSP)
				 *
				 * @param id event identifier
				 *
				 * \~
				 */
				__AWH_SHARED_EXPORT__ void disable(const id_t id) noexcept;
				/**
				 * \~russian
				 * @brief Функция установки готового ответа OCSP для сшивки
				 *
				 * @note Только для CTL. Ответ не разбирается кодером и сшивается
				 *       в расширение status_request записи цепочки сертификатов.
				 *
				 * @param id       идентификатор события
				 * @param response запись ответа OCSP по RFC 6960
				 * @param index    место сертификата в цепочке, ноль — лист
				 *
				 * \~english
				 * @brief Function setting the ready OCSP response for the stapling
				 *
				 * @note Only for CTL. The response is not parsed by the coder and is
				 *       stapled into the status_request extension of the certificate chain entry.
				 *
				 * @param id       event identifier
				 * @param response record of the OCSP response by RFC 6960
				 * @param index    place of the certificate in the chain, zero is the leaf
				 *
				 * \~
				 */
				__AWH_SHARED_EXPORT__ void response(const id_t id, const vector <uint8_t> & response, const size_t index = 0) noexcept;
			};

			/**
			 * \~russian
			 * @brief Пространство имён удостоверений и доверия
			 *
			 * @details Своё удостоверение и его закрытый ключ, доверенные центры,
			 *          списки отзыва, извлечение и проверка удостоверений собеседника.
			 *
			 * \~english
			 * @brief Namespace of the credentials and trust
			 *
			 * @details One's own credential and its private key, the trusted authorities,
			 *          the revocation lists, the extraction and the verification of the credentials of the interlocutor.
			 *
			 * \~
			 */
			namespace certificate {
				/**
				 * \~russian
				 * @brief Функция проверки валидности сертификата
				 *
				 * @note Только для CTL. На CLIENT проверяет сертификат пира (сервера)
				 *       по member->host.name (ожидаемое имя/SNI). На SERVER peer-сертификат —
				 *       сертификат клиента, host.name — SNI клиента; вызывающий код должен
				 *       понимать эту семантику (mTLS и т.п.).
				 *
				 * @param id идентификатор события
				 * @return   результат проверки валидности сертификата
				 *
				 * \~english
				 * @brief Function checking the validity of the certificate
				 *
				 * @note Only for CTL. On CLIENT it checks the certificate of the peer (of the server)
				 *       against member->host.name (the expected name/SNI). On SERVER the peer certificate is
				 *       the certificate of the client, host.name is the SNI of the client; the calling code must
				 *       understand this semantics (mTLS and the like).
				 *
				 * @param id event identifier
				 * @return   result of checking the validity of the certificate
				 *
				 * \~
				 */
				__AWH_SHARED_EXPORT__ bool validate(const id_t id) noexcept;
				/**
				 * \~russian
				 * @brief Функция извлечения сертификата TLS
				 *
				 * @param id идентификатор события
				 * @return   активный протокол
				 *
				 * \~english
				 * @brief Function extracting the TLS certificate
				 *
				 * @param id event identifier
				 * @return   active protocol
				 *
				 * \~
				 */
				__AWH_SHARED_EXPORT__ string extract(const id_t id) noexcept;
				/**
				 * \~russian
				 * @brief Функция получения информации о сертификате
				 *
				 * @param id идентификатор события
				 * @return   информация о сертификате
				 *
				 * \~english
				 * @brief Function obtaining the information about the certificate
				 *
				 * @param id event identifier
				 * @return   information about the certificate
				 *
				 * \~
				 */
				__AWH_SHARED_EXPORT__ string info(const id_t id) noexcept;
				/**
				 * \~russian
				 * @brief Функция получения информации о списке отзыва сертификатов
				 *
				 * @param id идентификатор события
				 * @return   информация о списке отзыва сертификатов
				 *
				 * \~english
				 * @brief Function obtaining the information about the certificate revocation list
				 *
				 * @param id event identifier
				 * @return   information about the certificate revocation list
				 *
				 * \~
				 */
				__AWH_SHARED_EXPORT__ string revocationListInfo(const id_t id) noexcept;
				/**
				 * \~russian
				 * @brief Функция установки списка отзыва сертификатов
				 *
				 * @param id       идентификатор транспортного уровня или шаблона контекста безопасности
				 * @param filename путь к файлу списка отзыва сертификатов
				 *
				 * \~english
				 * @brief Function setting the certificate revocation list
				 *
				 * @param id       identifier of the transport layer or of the template security context
				 * @param filename path to the file of the certificate revocation list
				 *
				 * \~
				 */
				__AWH_SHARED_EXPORT__ void revocationList(const id_t id, string_view filename) noexcept;
				/**
				 * \~russian
				 * @brief Функция установки сертификатов доверенных центров сертификации
				 *
				 * @param id       идентификатор транспортного уровня или шаблона контекста безопасности
				 * @param filename путь к файлу сертификата доверенных центров сертификации
				 *
				 * \~english
				 * @brief Function setting the certificates of the trusted certification authorities
				 *
				 * @param id       identifier of the transport layer or of the template security context
				 * @param filename path to the file of the certificate of the trusted certification authorities
				 *
				 * \~
				 */
				__AWH_SHARED_EXPORT__ void ca(const id_t id, string_view filename) noexcept;
				/**
				 * \~russian
				 * @brief Функция установки сертификатов доверенных центров сертификации
				 *
				 * @param id   идентификатор транспортного уровня или шаблона контекста безопасности
				 * @param dir  адрес директории с сертификатами доверенных центров сертификации
				 * @param file путь к файлу сертификата доверенного центра сертификации
				 *
				 * \~english
				 * @brief Function setting the certificates of the trusted certification authorities
				 *
				 * @param id   identifier of the transport layer or of the template security context
				 * @param dir  address of the directory with the certificates of the trusted certification authorities
				 * @param file path to the file of the certificate of a trusted certification authority
				 *
				 * \~
				 */
				__AWH_SHARED_EXPORT__ void ca(const id_t id, string_view dir, string_view file) noexcept;
				/**
				 * \~russian
				 * @brief Функция установки клиентского сертификата
				 *
				 * @param id       идентификатор транспортного уровня или шаблона контекста безопасности
				 * @param filename путь к файлу клиентского сертификата
				 * @param type     тип файла клиентского сертификата
				 *
				 * \~english
				 * @brief Function setting the client certificate
				 *
				 * @param id       identifier of the transport layer or of the template security context
				 * @param filename path to the file of the client certificate
				 * @param type     type of the file of the client certificate
				 *
				 * \~
				 */
				__AWH_SHARED_EXPORT__ void set(const id_t id, string_view filename, const type_t type = type_t::PEM) noexcept;
				/**
				 * \~russian
				 * @brief Функция установки приватного ключа клиента
				 *
				 * @param id       идентификатор транспортного уровня или шаблона контекста безопасности
				 * @param filename путь к файлу приватного ключа клиента
				 * @param type     тип файла приватного ключа клиента
				 *
				 * \~english
				 * @brief Function setting the private key of the client
				 *
				 * @param id       identifier of the transport layer or of the template security context
				 * @param filename path to the file of the private key of the client
				 * @param type     type of the file of the private key of the client
				 *
				 * \~
				 */
				__AWH_SHARED_EXPORT__ void privateKey(const id_t id, string_view filename, const type_t type = type_t::PEM) noexcept;
			};

			/**
			 * \~russian
			 * @brief Пространство имён маскировки под обозреватель
			 *
			 * @details Склад отпечатков приветствия и наложение
			 *          профиля выбранного обозревателя на приветствие клиента.
			 *
			 * \~english
			 * @brief Namespace of the masquerade as a browser
			 *
			 * @details The store of the fingerprints of the greeting and the
			 *          imposing of the profile of the chosen browser upon the greeting of the client.
			 *
			 * \~
			 */
			namespace browser {
				/**
				 * \~russian
				 * @brief Функция подключения объекта для работы с отпечатками TLS
				 *
				 * @param fgp объект для работы с отпечатками TLS
				 *
				 * @details Хранилище отпечатков своё у каждого потока: функция задаёт его
				 *          тому потоку, из которого вызвана. Поток, ведущий обмен, обязан
				 *          задать отпечатки сам.
				 *
				 * \~english
				 * @brief Function connecting the object for working with the TLS fingerprints
				 *
				 * @param fgp object for working with the TLS fingerprints
				 *
				 * @details The store of the fingerprints belongs to each thread: the function sets it
				 *          for the thread it is called from. The thread conducting the exchange is obliged
				 *          to set the fingerprints itself.
				 *
				 * \~
				 */
				__AWH_SHARED_EXPORT__ void store(const fingerprint::Store * fgp) noexcept;
				/**
				 * \~russian
				 * @brief Функция активации поддержки наложения цифрового отпечатка браузера на TLS-соединение
				 *
				 * @param id  идентификатор события
				 * @param fid идентификатор цифрового отпечатка браузера
				 *
				 * \~english
				 * @brief Function activating the support of imposing the browser digital fingerprint upon the TLS connection
				 *
				 * @param id  event identifier
				 * @param fid identifier of the browser digital fingerprint
				 *
				 * \~
				 */
				__AWH_SHARED_EXPORT__ void set(const id_t id, const uint8_t fid) noexcept;
			};

			/**
			 * \~russian
			 * @brief Пространство имён шифрования приветствия (ECH)
			 *
			 * @details Ключи Encrypted Client Hello, их снимок для
			 *          публикации в DNS и признак принятия ECH собеседником.
			 *
			 * \~english
			 * @brief Namespace of the encryption of the greeting (ECH)
			 *
			 * @details The keys of Encrypted Client Hello, their snapshot
			 *          for the publication in DNS and the flag of the acceptance of ECH by the interlocutor.
			 *
			 * \~
			 */
			namespace ech {
				/**
				 * \~russian
				 * @brief Функция проверки принятия ECH собеседником
				 *
				 * @note Только для CTL. Возвращает признак того, что рукопожатие
				 *       идёт по внутреннему приветствию (имя узла скрыто).
				 *
				 * @param id идентификатор события
				 * @return   признак принятия ECH
				 *
				 * \~english
				 * @brief Function checking the acceptance of ECH by the interlocutor
				 *
				 * @note Only for CTL. Returns the flag that the handshake goes
				 *       by the inner greeting (the host name is hidden).
				 *
				 * @param id event identifier
				 * @return   flag of the ECH acceptance
				 *
				 * \~
				 */
				__AWH_SHARED_EXPORT__ bool shrouded(const id_t id) noexcept;
				/**
				 * \~russian
				 * @brief Функция получения сериализованного ECHConfigList для публикации в DNS
				 *
				 * @details Функция возвращает ECHConfigList, сохранённый в памяти после вызова
				 *          ech::set(). Для сервера содержит публичные ECHConfig, которые
				 *          нужно опубликовать через DNS HTTPS-запись (поле eckparam), чтобы
				 *          клиенты могли найти публичный ключ и зашифровать ClientHello.
				 *
				 * @par Пример использования для сервера:
				 *
				 * @code
				 * // Шаг 1: настраиваем ECH на сервере
				 * tls::coder::sni::set(ctx, "example.com");
				 * tls::coder::ech::set(ctx, {}); // {} = автогенерация ключа
				 *
				 * // Шаг 2: получаем ECHConfigList для DNS
				 * vector <uint8_t> echDns = tls::coder::ech::get(ctx);
				 * // Опубликовать echDns через DNS HTTPS-запись
				 * @endcode
				 *
				 * @par Пример использования для клиента:
				 *
				 * @code
				 * // ECHConfigList из DNS HTTPS-записи был передан через ech::set().
				 * // ech::get() возвращает те же байты, которые были сохранены.
				 * vector <uint8_t> echDns = tls::coder::ech::get(ctx);
				 * @endcode
				 *
				 * @param id идентификатор события
				 * @return   байты ECHConfigList для DNS HTTPS-записи (для сервера)
				 *           или байты ECHConfigList полученные из DNS (для клиента).
				 *           Возвращает пустой вектор если ECH не был настроен.
				 *
				 * \~english
				 * @brief Function obtaining the serialized ECHConfigList for the publication in DNS
				 *
				 * @details The function returns the ECHConfigList stored in memory after the call of
				 *          ech::set(). For the server it contains the public ECHConfig which
				 *          needs to be published through a DNS HTTPS record (the eckparam field) so that
				 *          the clients can find the public key and encrypt the ClientHello.
				 *
				 * @par An example of the usage for the server:
				 *
				 * @code
				 * // Step 1: setting up ECH on the server
				 * tls::coder::sni::set(ctx, "example.com");
				 * tls::coder::ech::set(ctx, {}); // {} = the automatic generation of the key
				 *
				 * // Step 2: getting the ECHConfigList for DNS
				 * vector <uint8_t> echDns = tls::coder::ech::get(ctx);
				 * // To publish echDns through a DNS HTTPS record
				 * @endcode
				 *
				 * @par An example of the usage for the client:
				 *
				 * @code
				 * // The ECHConfigList from the DNS HTTPS record was passed through ech::set().
				 * // ech::get() returns the same bytes that were saved.
				 * vector <uint8_t> echDns = tls::coder::ech::get(ctx);
				 * @endcode
				 *
				 * @param id event identifier
				 * @return   bytes of the ECHConfigList for the DNS HTTPS record (for the server)
				 *           or bytes of the ECHConfigList obtained from DNS (for the client).
				 *           Returns an empty vector if ECH has not been configured.
				 *
				 * \~
				 */
				__AWH_SHARED_EXPORT__ vector <uint8_t> get(const id_t id) noexcept;
				/**
				 * \~russian
				 * @brief Функция установки ключей EncryptedClientHello (ECH)
				 *
				 * @details Поведение зависит от
				 *          типа узла (CLIENT/SERVER) и уровня (CTS/CTL).
				 *
				 *          <b>Клиент (CTS или CTL):</b> @p keys — сериализованный ECHConfigList
				 *          из DNS HTTPS-записи. Сохраняется и применяется к каждому новому
				 *          SSL-соединению при вызове io::transport().
				 *
				 *          <b>Сервер (CTS):</b> @p keys — 32-байтовый приватный X25519 ключ.
				 *          Если @p keys пустой — ключ генерируется автоматически.
				 *          После успешной установки публичная часть ECHConfigList
				 *          доступна через ech::get() для публикации в DNS.
				 *          Для сервера CTL-уровень ECH не поддерживается; настройка
				 *          должна выполняться через CTS до создания транспорта.
				 *
				 * @par Пример для клиента:
				 *
				 * @code
				 * // ECHConfigList из DNS HTTPS-записи (поле eckparam)
				 * vector <uint8_t> echFromDns = fetchEchFromDns("example.com");
				 * tls::coder::ech::set(ctx, echFromDns); // ctx = CTS клиента
				 * // Теперь каждый io::transport(ctx) будет шифровать ClientHello
				 * @endcode
				 *
				 * @par Пример для сервера:
				 *
				 * @code
				 * // {} = автогенерация ключа; либо передать 32-байтовый X25519 приватный ключ
				 * tls::coder::sni::set(ctx, "example.com");
				 * tls::coder::ech::set(ctx, {}); // ctx = CTS сервера
				 * // Получить ECHConfigList для DNS:
				 * vector <uint8_t> forDns = tls::coder::ech::get(ctx);
				 * @endcode
				 *
				 * @param id   идентификатор события
				 * @param keys ключи EncryptedClientHello (ECH)
				 * @return     результат выполнения установки
				 *
				 * \~english
				 * @brief Function setting the EncryptedClientHello (ECH) keys
				 *
				 * @details The behaviour depends on
				 *          the type of the node (CLIENT/SERVER) and on the layer (CTS/CTL).
				 *
				 *          <b>Client (CTS or CTL):</b> @p keys is the serialized ECHConfigList
				 *          from the DNS HTTPS record. It is stored and applied to every new
				 *          SSL connection upon the call of io::transport().
				 *
				 *          <b>Server (CTS):</b> @p keys is a 32-byte private X25519 key.
				 *          If @p keys is empty — the key is generated automatically.
				 *          After a successful setting the public part of the ECHConfigList
				 *          is available through ech::get() for the publication in DNS.
				 *          For the server the CTL-level ECH is not supported; the configuration
				 *          must be performed through CTS before the creation of the transport.
				 *
				 * @par An example for the client:
				 *
				 * @code
				 * // The ECHConfigList from the DNS HTTPS record (the eckparam field)
				 * vector <uint8_t> echFromDns = fetchEchFromDns("example.com");
				 * tls::coder::ech::set(ctx, echFromDns); // ctx = the CTS of the client
				 * // Now every io::transport(ctx) will encrypt the ClientHello
				 * @endcode
				 *
				 * @par An example for the server:
				 *
				 * @code
				 * // {} = the automatic generation of the key; or to pass a 32-byte X25519 private key
				 * tls::coder::sni::set(ctx, "example.com");
				 * tls::coder::ech::set(ctx, {}); // ctx = the CTS of the server
				 * // To get the ECHConfigList for DNS:
				 * vector <uint8_t> forDns = tls::coder::ech::get(ctx);
				 * @endcode
				 *
				 * @param id   event identifier
				 * @param keys EncryptedClientHello (ECH) keys
				 * @return     result of performing the setting
				 *
				 * \~
				 */
				__AWH_SHARED_EXPORT__ bool set(const id_t id, const vector <uint8_t> & keys) noexcept;
				/**
				 * \~russian
				 * @brief Функция установки ключей EncryptedClientHello (ECH)
				 *
				 * @details Перегрузка ech::set() для сырого указателя вместо vector.
				 *          Поведение идентично первой перегрузке; см. ее документацию.
				 *
				 *          Для сервера если @p keys равен nullptr или @p size равен 0 —
				 *          ключ генерируется автоматически.
				 *
				 * @param id   идентификатор события
				 * @param keys ключи EncryptedClientHello (ECH)
				 * @param size размер ключей EncryptedClientHello (ECH)
				 * @return     результат выполнения установки
				 *
				 * \~english
				 * @brief Function setting the EncryptedClientHello (ECH) keys
				 *
				 * @details An overload of ech::set() for a raw pointer instead of a vector.
				 *          The behaviour is identical to the first overload; see its documentation.
				 *
				 *          For the server, if @p keys equals nullptr or @p size equals 0 —
				 *          the key is generated automatically.
				 *
				 * @param id   event identifier
				 * @param keys EncryptedClientHello (ECH) keys
				 * @param size size of the EncryptedClientHello (ECH) keys
				 * @return     result of performing the setting
				 *
				 * \~
				 */
				__AWH_SHARED_EXPORT__ bool set(const id_t id, const uint8_t * keys, const size_t size) noexcept;
			};

			/**
			 * \~russian
			 * @brief Пространство имён возобновления связи
			 *
			 * @details Кэш билетов возобновления сеанса и выданные
			 *          сервером билеты возобновления (RFC 9001 §4.6).
			 *
			 * \~english
			 * @brief Namespace of the resumption of the connection
			 *
			 * @details The cache of the tickets of the session resumption
			 *          and the resumption tickets issued by the server (RFC 9001 §4.6).
			 *
			 * \~
			 */
			namespace session {
				/**
				 * \~russian
				 * @brief Функция извлечения кэшированного билета возобновления сессии (RFC 9001 §4.6)
				 *
				 * @note Билеты возобновления хранятся на шаблонном контексте безопасности
				 *       по ключу сервера (SNI либо адрес эндпоинта), что делает
				 *       возобновление сессии прозрачным для вызывающего кода
				 *
				 * @param id      идентификатор шаблонного контекста безопасности
				 * @param key     ключ сервера (SNI либо адрес эндпоинта)
				 * @param session объект для извлечения сериализованного билета возобновления
				 * @return        результат извлечения (билет найден)
				 *
				 * \~english
				 * @brief Function extracting the cached session resumption ticket (RFC 9001 §4.6)
				 *
				 * @note The resumption tickets are stored on the template security context
				 *       by the key of the server (the SNI or the address of the endpoint), which makes
				 *       the session resumption transparent for the calling code
				 *
				 * @param id      identifier of the template security context
				 * @param key     key of the server (the SNI or the address of the endpoint)
				 * @param session object for extracting the serialized resumption ticket
				 * @return        result of the extraction (the ticket has been found)
				 *
				 * \~
				 */
				__AWH_SHARED_EXPORT__ bool get(const id_t id, string_view key, string & session) noexcept;
				/**
				 * \~russian
				 * @brief Функция сохранения билета возобновления сессии в кэш (RFC 9001 §4.6)
				 *
				 * @param id      идентификатор шаблонного контекста безопасности
				 * @param key     ключ сервера (SNI либо адрес эндпоинта)
				 * @param session сериализованный билет возобновления для сохранения
				 *
				 * \~english
				 * @brief Function saving the session resumption ticket into the cache (RFC 9001 §4.6)
				 *
				 * @param id      identifier of the template security context
				 * @param key     key of the server (the SNI or the address of the endpoint)
				 * @param session serialized resumption ticket for the saving
				 *
				 * \~
				 */
				__AWH_SHARED_EXPORT__ void set(const id_t id, string_view key, string_view session) noexcept;
				/**
				 * \~russian
				 * @brief Функция сохранения билета возобновления, выданного сервером (RFC 9001 §4.6)
				 *
				 * @note Криптографическая библиотека признаёт предъявленный билет только сам,
				 *       и выдача запоминается на шаблонном контексте безопасности вместе
				 *       с контекстом ранних данных: под тем же контекстом билеты прежних
				 *       связей признаются новыми связями сервера
				 *
				 * @param id     идентификатор шаблонного контекста безопасности
				 * @param ticket сериализованный билет возобновления для сохранения
				 * @param early  контекст ранних данных связи, выдавшей билет
				 *
				 * \~english
				 * @brief Function saving the resumption ticket issued by the server (RFC 9001 §4.6)
				 *
				 * @note The cryptographic library recognizes a presented ticket by itself alone,
				 *       and the issue is remembered on the template security context together
				 *       with the early data context: under the same context the tickets of the
				 *       former connections are recognized by the new connections of the server
				 *
				 * @param id     identifier of the template security context
				 * @param ticket serialized resumption ticket for the saving
				 * @param early  early data context of the connection which issued the ticket
				 *
				 * \~
				 */
				__AWH_SHARED_EXPORT__ void ticket(const id_t id, string_view ticket, string_view early) noexcept;
				/**
				 * \~russian
				 * @brief Функция извлечения билетов возобновления, выданных сервером (RFC 9001 §4.6)
				 *
				 * @note Из запаса берутся лишь билеты, выданные под тем же контекстом ранних
				 *       данных: расхождение контекста делает билет неприменимым, и ранняя
				 *       данные под изменившимися лимитами не принимаются (RFC 9001 §4.6.2)
				 *
				 * @param id      идентификатор шаблонного контекста безопасности
				 * @param early   контекст ранних данных связи, признающей билеты
				 * @param tickets объект для извлечения сериализованных билетов возобновления
				 * @return        результат извлечения (найден хотя бы один билет)
				 *
				 * \~english
				 * @brief Function extracting the resumption tickets issued by the server (RFC 9001 §4.6)
				 *
				 * @note Only the tickets issued under the same early data context are taken from
				 *       the stock: a divergence of the context makes the ticket inapplicable, and
				 *       the early data under the changed limits is not accepted (RFC 9001 §4.6.2)
				 *
				 * @param id      identifier of the template security context
				 * @param early   early data context of the connection recognizing the tickets
				 * @param tickets object for extracting the serialized resumption tickets
				 * @return        result of the extraction (at least one ticket has been found)
				 *
				 * \~
				 */
				__AWH_SHARED_EXPORT__ bool tickets(const id_t id, string_view early, vector <string> & tickets) noexcept;
			};

			/**
			 * \~russian
			 * @brief Пространство имён связки с машинкой QUIC
			 *
			 * @details Заведение связи TLS для рукопожатия по уровням и
			 *          проверка цепочки удостоверений собеседника для QUIC.
			 *
			 * \~english
			 * @brief Namespace of the coupling with the QUIC machine
			 *
			 * @details The creation of the TLS connection for the handshake by levels and
			 *          the verification of the chain of the credentials of the interlocutor for QUIC.
			 *
			 * \~
			 */
			namespace quic {
				/**
				 * \~russian
				 * @brief Функция создания связи TLS с переносом рукопожатия по уровням (QUIC)
				 *
				 * @param id идентификатор шаблона контекста безопасности
				 * @return   связь TLS во владение вызывающему коду либо nullptr
				 *
				 * \~english
				 * @brief Function creating a TLS connection with the transport of the handshake by levels (QUIC)
				 *
				 * @param id identifier of the template security context
				 * @return   TLS connection into the possession of the calling code or nullptr
				 *
				 * \~
				 */
				__AWH_SHARED_EXPORT__ void * context(const id_t id) noexcept;
				/**
				 * \~russian
				 * @brief Функция проверки цепочки сертификатов собеседника запасом доверенных (QUIC)
				 *
				 * @param id    идентификатор шаблона контекста безопасности
				 * @param chain цепочка сертификатов собеседника от своего к издателю
				 * @return      результат проверки (false - доверие цепочке не сложилось)
				 *
				 * \~english
				 * @brief Function checking the chain of the certificates of the peer by the store of the trusted ones (QUIC)
				 *
				 * @param id    identifier of the template security context
				 * @param chain the chain of the certificates of the peer from one's own to the issuer
				 * @return      result of the check (false — the trust to the chain has not formed)
				 *
				 * \~
				 */
				__AWH_SHARED_EXPORT__ bool verified(const id_t id, const vector <vector <uint8_t>> & chain) noexcept;
			};
		};
	};
};

/**
 * Возвращаем системные макросы потребителю библиотеки:
 * имена, подавленные в начале файла, снова принадлежат ему
 */
#include "../../sys/macro/restore.hpp"
#include "../../sys/macro/global.hpp"

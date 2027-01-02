/**
 * @file honey.hpp
 * @date 2026-12-04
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
 * @brief Заголовочный файл модуля honey-контейнера — класс Honey, который собирает корпус обманки,
 *        обучает на нём модель порядка три и переводит груз в семя, а семя обратно в груз
 *        ровно заданной длины: символа конца в модели нет, ранних выходов нет, отказа на входе нет
 *
 * \~english
 * @brief Header file of the honey container module — the Honey class which collects the decoy corpus,
 *        trains an order three model on it and converts the payload into a seed, and the seed
 *        back into a payload of exactly the given length: there is no end symbol in the model, there are
 *        no early exits, and there is no refusal on the input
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
#include <memory>
#include <cstdint>
#include <cstddef>
#include <functional>
#include <string_view>

/**
 * Подключаем заголовочные файлы проекта
 */
#include "../sys/macro/global.hpp"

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
	 * Используем стандартное пространство имён
	 */
	using namespace std;

	/**
	 * \~russian
	 * @brief Пространство имён модуля honey-контейнера
	 *
	 * @details Пространство имён держит типы и постоянные модуля: профиль модели,
	 *          квантованную статистику и размеры, которые обязаны совпадать у записи
	 *          и у чтения, - поэтому они объявлены здесь, а не спрятаны в реализации.
	 *
	 * \~english
	 * @brief Namespace of the honey container module
	 *
	 * @details The namespace keeps the types and the constants of the module: the profile of the model,
	 *          the quantized statistics and the sizes which must coincide at the writing and at the reading -
	 *          therefore they are declared here and are not hidden in the implementation.
	 *
	 * \~
	 */
	namespace honey {
		/**
		 * \~russian
		 * @brief Профили модели
		 *
		 * @details Профиль задаёт набор допустимых символов и размер таблицы вероятностей.
		 *          Профиль BINARY не ограничивает вывод ничем, профиль TEXT ведёт модель по
		 *          состояниям автомата UTF-8, поэтому любой вывод декодера в этом профиле есть
		 *          валидный UTF-8 ровно заданной длины.
		 *
		 * \~english
		 * @brief Profiles of the model
		 *
		 * @details The profile sets the set of the admissible symbols and the size of the table of the probabilities.
		 *          The BINARY profile does not limit the output by anything, the TEXT profile leads the model by the
		 *          states of the UTF-8 automaton, therefore any output of the decoder in this profile is a valid UTF-8
		 *          of exactly the given length.
		 *
		 * \~
		 */
		enum class profile_t : uint8_t {
			TEXT   = 0x00, // Профиль текстовых данных
			BINARY = 0x01  // Профиль двоичных данных
		};
		/**
		 * \~russian
		 * @brief Разновидность открытого каркаса вокруг контейнера
		 *
		 * @details Каркас - это синтаксически верная оболочка файла известного типа, внутри которой лежит
		 *          сам контейнер. Тип файла раскрывается открыто: по магии каркаса видно, что это JPEG, MP3,
		 *          PE либо ELF, и скрыть тип каркас не берётся. Байты каркаса зависят только от размера
		 *          контейнера, сам контейнер внутри каркаса не меняется. Каркас NONE означает голый
		 *          контейнер без оболочки.
		 *
		 * \~english
		 * @brief Kind of the open frame around the container
		 *
		 * @details The frame is a syntactically valid shell of a file of a known type, inside which the container itself lies.
		 *          The type of the file is disclosed openly: by the magic of the frame it is visible that this is JPEG, MP3,
		 *          PE or ELF, and the frame does not undertake to hide the type. The bytes of the frame depend only on the size
		 *          of the container, the container itself inside the frame does not change. The frame NONE means a bare
		 *          container without a shell.
		 *
		 * \~
		 */
		enum class frame_t : uint8_t {
			NONE = 0x00, // Голый контейнер без каркаса
			JPEG = 0x01, // Каркас файла JPEG
			MP3  = 0x02, // Каркас файла MP3
			PE   = 0x03, // Каркас исполняемого файла PE
			ELF  = 0x04  // Каркас исполняемого файла ELF
		};

		/**
		 * \~russian
		 * @brief Размер случайного хвоста семени в октетах
		 *
		 * @details Хвост дописывается за кодом и декодером не читается. Он нужен затем,
		 *          чтобы семя не заканчивалось ровно там, где кончается код: каноническое
		 *          завершение запрещено, а длина семени не должна выдавать границу кода.
		 *
		 * \~english
		 * @brief Size of the random tail of the seed in octets
		 *
		 * @details The tail is appended after the code and is not read by the decoder. It is needed so that
		 *          the seed does not end exactly where the code ends: the canonical completion is prohibited,
		 *          and the length of the seed must not give away the border of the code.
		 *
		 * \~
		 */
		static constexpr size_t TAIL = 64;
		/**
		 * \~russian
		 * @brief Предельный объём корпуса обманки в октетах
		 *
		 * @details Корпус собирается в память целиком, поэтому его объём ограничен. Файлы
		 *          берутся в отсортированном порядке, и при достижении предела сбор останавливается:
		 *          один и тот же каталог всегда даёт один и тот же корпус и один и тот же хэш привязки.
		 *
		 * \~english
		 * @brief Limit volume of the decoy corpus in octets
		 *
		 * @details The corpus is collected into the memory entirely, therefore its volume is limited. The files
		 *          are taken in the sorted order, and upon reaching the limit the collection stops: the very same
		 *          directory always gives the very same corpus and the very same binding hash.
		 *
		 * \~
		 */
		static constexpr size_t CORPUS_LIMIT = 16777216;
		/**
		 * \~russian
		 * @brief Предельный размер контейнера в октетах по умолчанию
		 *
		 * @details Предел задаёт пользователь, а умолчание равно пределу корпуса обманки: статистика
		 *          обманки набирается на том же объёме, который потом кодируется. Усечения нет:
		 *          контейнер, который в предел не помещается, не пишется вовсе.
		 *
		 * \~english
		 * @brief Limit size of the container in octets by default
		 *
		 * @details The limit is set by the user, and the default is equal to the limit of the decoy corpus: the statistics
		 *          of the decoy is collected on the same volume which is encoded afterwards. There is no truncation:
		 *          a container which does not fit into the limit is not written at all.
		 *
		 * \~
		 */
		static constexpr size_t CONTAINER_LIMIT = 16777216;

		/**
		 * \~russian
		 * @brief Квантованная статистика модели
		 *
		 * @details Статистика есть таблица вероятностей нулевого бита по узлам битового дерева
		 *          каждого контекста. Вероятность хранится шестнадцатью разрядами, а обе ветви
		 *          остаются достижимыми при любом наполнении таблицы, - поэтому ни один символ
		 *          не выпадает из вывода.
		 *
		 * \~english
		 * @brief Quantized statistics of the model
		 *
		 * @details The statistics is a table of the probabilities of the zero bit by the nodes of the bit tree
		 *          of every context. The probability is kept by sixteen bits, and both branches remain reachable
		 *          at any filling of the table - therefore no symbol falls out of the output.
		 *
		 * \~
		 */
		using model_t = vector <uint16_t>;

		/**
		 * \~russian
		 * @brief Параметры вывода ключа из пароля
		 *
		 * @details Вывод ключа идёт Argon2id по RFC 9106: разновидность у модуля одна, а параметры
		 *          пишутся в открытый заголовок контейнера и читаются оттуда. Память задаётся в
		 *          кибибайтах и обязана быть не меньше 8·lanes; проходов и дорожек - не меньше одной.
		 *          Верхние границы у модуля свои: контейнер, который просит больше, отвергается
		 *          одинаково при любом пароле, иначе чтение стало бы отказом в обслуживании.
		 *
		 * \~english
		 * @brief Parameters of the derivation of a key from a password
		 *
		 * @details The key derivation goes by Argon2id according to RFC 9106: the kind of the module is one, and the parameters
		 *          are written into the open header of the container and are read from there. The memory is set in
		 *          kibibytes and must be at least 8·lanes; the passes and the lanes - at least one.
		 *          The upper bounds of the module are its own: a container which asks for more is rejected
		 *          equally at any password, otherwise the reading would become a denial of service.
		 *
		 * \~
		 */
		typedef struct __AWH_SHARED_EXPORT__ Params {
			// Число дорожек
			uint32_t lanes;
			// Память в кибибайтах
			uint32_t memory;
			// Число проходов
			uint32_t passes;
			/**
			 * \~russian
			 * @brief Конструктор: 64 МиБ, три прохода, четыре дорожки (второй набор раздела 4 RFC 9106)
			 *
			 * \~english
			 * @brief Constructor: 64 MiB, three passes, four lanes (the second set of section 4 of RFC 9106)
			 *
			 * \~
			 */
			explicit Params() noexcept;
			/**
			 * \~russian
			 * @brief Конструктор структуры Параметры вывода ключа из пароля
			 *
			 * @param memory память в кибибайтах
			 * @param passes число проходов
			 * @param lanes  число дорожек
			 *
			 * \~english
			 * @brief Constructor of the structure
			 *
			 * @param memory memory in kibibytes
			 * @param passes number of the passes
			 * @param lanes  number of the lanes
			 *
			 * \~
			 */
			Params(const uint32_t memory, const uint32_t passes, const uint32_t lanes) noexcept;
		} params_t;
		/**
		 * \~russian
		 * @brief Интерфейс якоря срока жизни
		 *
		 * @details Якорь даёт две вещи: подпись сообщения доказательства и текущее время, которому можно
		 *          верить. Реализацию якоря поставляет потребитель: аппаратный модуль TPM 2.0, токен или
		 *          сервис меток времени RFC 3161. Библиотека сама подпись не делает и время у системы не
		 *          спрашивает: без якоря доказательство не читается, а срок жизни не проверяется.
		 *
		 * \~english
		 * @brief Interface of the lifetime anchor
		 *
		 * @details The anchor gives two things: a signature of the proof message and the current time that can
		 *          be trusted. The implementation of the anchor is supplied by the consumer: a hardware TPM 2.0
		 *          module, a token or an RFC 3161 time-stamp service. The library itself neither signs nor asks
		 *          the system for the time: without an anchor a proof is not read, and the lifetime is not checked.
		 *
		 * \~
		 */
		typedef class __AWH_SHARED_EXPORT__ Anchor {
			public:
				/**
				 * \~russian
				 * @brief Метод получения текущего времени якоря
				 *
				 * @param time текущее время якоря в секундах
				 * @return     признак того, что время получено
				 *
				 * \~english
				 * @brief Method of obtaining the current time of the anchor
				 *
				 * @param time current time of the anchor in seconds
				 * @return     sign that the time is obtained
				 *
				 * \~
				 */
				virtual bool now(uint64_t & time) noexcept = 0;
			public:
				/**
				 * \~russian
				 * @brief Метод подписи сообщения доказательства
				 *
				 * @param message   сообщение доказательства
				 * @param size      размер сообщения в октетах
				 * @param signature подпись сообщения
				 * @return          признак того, что сообщение подписано
				 *
				 * \~english
				 * @brief Method of signing the proof message
				 *
				 * @param message   proof message
				 * @param size      size of the message in octets
				 * @param signature signature of the message
				 * @return          sign that the message is signed
				 *
				 * \~
				 */
				virtual bool sign(const void * message, const size_t size, vector <uint8_t> & signature) noexcept = 0;
				/**
				 * \~russian
				 * @brief Метод проверки подписи сообщения доказательства
				 *
				 * @param message   сообщение доказательства
				 * @param size      размер сообщения в октетах
				 * @param signature подпись сообщения
				 * @return          признак того, что подпись верна
				 *
				 * \~english
				 * @brief Method of checking the signature of the proof message
				 *
				 * @param message   proof message
				 * @param size      size of the message in octets
				 * @param signature signature of the message
				 * @return          sign that the signature is valid
				 *
				 * \~
				 */
				virtual bool check(const void * message, const size_t size, const vector <uint8_t> & signature) noexcept = 0;
			public:
				/**
				 * \~russian
				 * @brief Деструктор класса якоря срока жизни
				 *
				 * \~english
				 * @brief Destructor of the class
				 *
				 * \~
				 */
				virtual ~Anchor() noexcept = default;
		} anchor_t;
		/**
		 * \~russian
		 * @brief Якорь срока жизни на сервисе меток времени RFC 3161
		 *
		 * @details Обмен с сервисом времени несёт потребитель: якорь отдаёт ему DER-запрос и ждёт
		 *          DER-ответ. Склад доверия собирается из сертификатов цепочки сервиса в кодировке DER.
		 *
		 * \~english
		 * @brief Lifetime anchor on the RFC 3161 time-stamp service
		 *
		 * @details The exchange with the time service is carried by the consumer: the anchor gives it a DER
		 *          request and waits for a DER response. The store of trust is assembled from the certificates
		 *          of the chain of the service in the DER encoding.
		 *
		 * \~
		 */
		typedef class __AWH_SHARED_EXPORT__ Tsa : public anchor_t {
			private:
				/**
				 * \~russian
				 * @brief Класс тела якоря сервиса времени
				 *
				 * \~english
				 * @brief Time service anchor body class
				 *
				 * \~
				 */
				class Impl;
			public:
				/**
				 * \~russian
				 * @brief Функция обмена с сервисом времени
				 *
				 * @param request  DER-запрос сервису времени
				 * @param response DER-ответ сервиса времени
				 * @return         признак того, что обмен состоялся
				 *
				 * \~english
				 * @brief Function of the exchange with the time service
				 *
				 * @param request  DER request to the time service
				 * @param response DER response of the time service
				 * @return         sign that the exchange took place
				 *
				 * \~
				 */
				using transport_t = function <bool (const vector <uint8_t> & request, vector <uint8_t> & response)>;
			private:
				// Тело якоря сервиса времени
				unique_ptr <Impl> _impl;
			public:
				/**
				 * \~russian
				 * @brief Метод получения текущего времени якоря
				 *
				 * @param time текущее время якоря в секундах
				 * @return     признак того, что время получено
				 *
				 * \~english
				 * @brief Method of obtaining the current time of the anchor
				 *
				 * @param time current time of the anchor in seconds
				 * @return     sign that the time is obtained
				 *
				 * \~
				 */
				bool now(uint64_t & time) noexcept override;
			public:
				/**
				 * \~russian
				 * @brief Метод получения сертификата подписавшего сервиса
				 *
				 * @return сертификат подписавшего сервиса в кодировке DER, пустой до первой успешной проверки
				 *
				 * \~english
				 * @brief Method of obtaining the certificate of the signing service
				 *
				 * @return certificate of the signing service in the DER encoding, empty before the first successful check
				 *
				 * \~
				 */
				const vector <uint8_t> & certificate() const noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод подписи сообщения доказательства
				 *
				 * @param message   сообщение доказательства
				 * @param size      размер сообщения в октетах
				 * @param signature подпись сообщения
				 * @return          признак того, что сообщение подписано
				 *
				 * \~english
				 * @brief Method of signing the proof message
				 *
				 * @param message   proof message
				 * @param size      size of the message in octets
				 * @param signature signature of the message
				 * @return          sign that the message is signed
				 *
				 * \~
				 */
				bool sign(const void * message, const size_t size, vector <uint8_t> & signature) noexcept override;
				/**
				 * \~russian
				 * @brief Метод проверки подписи сообщения доказательства
				 *
				 * @param message   сообщение доказательства
				 * @param size      размер сообщения в октетах
				 * @param signature подпись сообщения
				 * @return          признак того, что подпись верна
				 *
				 * \~english
				 * @brief Method of checking the signature of the proof message
				 *
				 * @param message   proof message
				 * @param size      size of the message in octets
				 * @param signature signature of the message
				 * @return          sign that the signature is valid
				 *
				 * \~
				 */
				bool check(const void * message, const size_t size, const vector <uint8_t> & signature) noexcept override;
			public:
				/**
				 * \~russian
				 * @brief Конструктор класса Якорь срока жизни на сервисе меток времени RFC 3161
				 *
				 * @param transport функция обмена с сервисом времени
				 * @param trusted   сертификаты цепочки сервиса в кодировке DER
				 *
				 * \~english
				 * @brief Constructor of the class
				 *
				 * @param transport function of the exchange with the time service
				 * @param trusted   certificates of the chain of the service in the DER encoding
				 *
				 * \~
				 */
				explicit Tsa(const transport_t & transport, const vector <vector <uint8_t>> & trusted) noexcept;
				/**
				 * \~russian
				 * @brief Деструктор класса Якорь срока жизни на сервисе меток времени RFC 3161
				 *
				 * \~english
				 * @brief Destructor of the class
				 *
				 * \~
				 */
				~Tsa() noexcept;
		} tsa_t;
		/**
		 * \~russian
		 * @brief Якорь срока жизни на аппаратном модуле TPM 2.0
		 *
		 * @details Обмен с модулем несёт потребитель: якорь отдаёт ему команду TPM в проводной
		 *          кодировке и ждёт ответ. Ключ подписи живёт в модуле и наружу не выходит, а текущее
		 *          время берётся из подписанного ответа модуля — платформа обязана выставить часы
		 *          модуля в настенное время.
		 *
		 * \~english
		 * @brief Lifetime anchor on the hardware TPM 2.0 module
		 *
		 * @details The exchange with the module is carried by the consumer: the anchor gives it a TPM command
		 *          in the wire encoding and waits for a response. The signing key lives in the module and does
		 *          not come out, and the current time is taken from the signed answer of the module — the
		 *          platform must set the clock of the module to the wall time.
		 *
		 * \~
		 */
		typedef class __AWH_SHARED_EXPORT__ Tpm : public anchor_t {
			private:
				/**
				 * \~russian
				 * @brief Класс тела якоря модуля TPM
				 *
				 * \~english
				 * @brief TPM module anchor body class
				 *
				 * \~
				 */
				class Impl;
			public:
				/**
				 * \~russian
				 * @brief Функция обмена с модулем TPM
				 *
				 * @param command  команда TPM в проводной кодировке
				 * @param response ответ TPM в проводной кодировке
				 * @return         признак того, что обмен состоялся
				 *
				 * \~english
				 * @brief Function of the exchange with the TPM module
				 *
				 * @param command  TPM command in the wire encoding
				 * @param response TPM response in the wire encoding
				 * @return         sign that the exchange took place
				 *
				 * \~
				 */
				using transport_t = function <bool (const vector <uint8_t> & command, vector <uint8_t> & response)>;
			private:
				// Тело якоря модуля TPM
				unique_ptr <Impl> _impl;
			public:
				/**
				 * \~russian
				 * @brief Метод получения текущего времени якоря
				 *
				 * @param time текущее время якоря в секундах
				 * @return     признак того, что время получено
				 *
				 * \~english
				 * @brief Method of obtaining the current time of the anchor
				 *
				 * @param time current time of the anchor in seconds
				 * @return     sign that the time is obtained
				 *
				 * \~
				 */
				bool now(uint64_t & time) noexcept override;
			public:
				/**
				 * \~russian
				 * @brief Метод получения сертификата проверки ключа модуля
				 *
				 * @return сертификат проверки ключа модуля в кодировке DER, пустой до первой успешной проверки
				 *
				 * \~english
				 * @brief Method of obtaining the certificate of the check of the module key
				 *
				 * @return certificate of the check of the module key in the DER encoding, empty before the first successful check
				 *
				 * \~
				 */
				const vector <uint8_t> & certificate() const noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод подписи сообщения доказательства
				 *
				 * @param message   сообщение доказательства
				 * @param size      размер сообщения в октетах
				 * @param signature подпись сообщения
				 * @return          признак того, что сообщение подписано
				 *
				 * \~english
				 * @brief Method of signing the proof message
				 *
				 * @param message   proof message
				 * @param size      size of the message in octets
				 * @param signature signature of the message
				 * @return          sign that the message is signed
				 *
				 * \~
				 */
				bool sign(const void * message, const size_t size, vector <uint8_t> & signature) noexcept override;
				/**
				 * \~russian
				 * @brief Метод проверки подписи сообщения доказательства
				 *
				 * @param message   сообщение доказательства
				 * @param size      размер сообщения в октетах
				 * @param signature подпись сообщения
				 * @return          признак того, что подпись верна
				 *
				 * \~english
				 * @brief Method of checking the signature of the proof message
				 *
				 * @param message   proof message
				 * @param size      size of the message in octets
				 * @param signature signature of the message
				 * @return          sign that the signature is valid
				 *
				 * \~
				 */
				bool check(const void * message, const size_t size, const vector <uint8_t> & signature) noexcept override;
			public:
				/**
				 * \~russian
				 * @brief Конструктор класса Якорь срока жизни на аппаратном модуле TPM 2.0
				 *
				 * @param transport функция обмена с модулем TPM
				 *
				 * \~english
				 * @brief Constructor of the class
				 *
				 * @param transport function of the exchange with the TPM module
				 *
				 * \~
				 */
				explicit Tpm(const transport_t & transport) noexcept;
				/**
				 * \~russian
				 * @brief Деструктор класса Якорь срока жизни на аппаратном модуле TPM 2.0
				 *
				 * \~english
				 * @brief Destructor of the class
				 *
				 * \~
				 */
				~Tpm() noexcept;
		} tpm_t;
		/**
		 * \~russian
		 * @brief Якорь срока жизни на аппаратном токене PKCS#11
		 *
		 * @details Подпись делает ключ токена, а проверяется она по сертификату этого ключа. Часов у
		 *          токена нет, поэтому текущее время даёт другой якорь — сервис меток времени либо модуль
		 *          TPM: токен подписывает, время приходит со стороны.
		 *
		 * \~english
		 * @brief Lifetime anchor on a hardware PKCS#11 token
		 *
		 * @details The signature is made by the key of the token, and it is checked by the certificate of this
		 *          key. A token has no clock, therefore the current time is given by another anchor — the
		 *          time-stamp service or the TPM module: the token signs, the time comes from the side.
		 *
		 * \~
		 */
		typedef class __AWH_SHARED_EXPORT__ Token : public anchor_t {
			public:
				/**
				 * \~russian
				 * @brief Схема подписи ключом токена
				 *
				 * \~english
				 * @brief Scheme of the signature by the key of the token
				 *
				 * \~
				 */
				enum class scheme_t : uint8_t {
					PKCS1 = 0x00, // RSASSA-PKCS1-v1_5
					PSS   = 0x01, // RSASSA-PSS
					ECDSA = 0x02  // ECDSA
				};
			private:
				/**
				 * \~russian
				 * @brief Класс тела якоря токена
				 *
				 * \~english
				 * @brief Token anchor body class
				 *
				 * \~
				 */
				class Impl;
			private:
				// Тело якоря токена
				unique_ptr <Impl> _impl;
			public:
				/**
				 * \~russian
				 * @brief Метод проверки готовности токена
				 *
				 * @return признак того, что токен открыт и сертификат его ключа разобран
				 *
				 * \~english
				 * @brief Method of checking the readiness of the token
				 *
				 * @return sign that the token is opened and the certificate of its key is parsed
				 *
				 * \~
				 */
				bool ready() const noexcept;
				/**
				 * \~russian
				 * @brief Метод получения текущего времени якоря
				 *
				 * @param time текущее время якоря в секундах
				 * @return     признак того, что время получено
				 *
				 * \~english
				 * @brief Method of obtaining the current time of the anchor
				 *
				 * @param time current time of the anchor in seconds
				 * @return     sign that the time is obtained
				 *
				 * \~
				 */
				bool now(uint64_t & time) noexcept override;
			public:
				/**
				 * \~russian
				 * @brief Метод получения сертификата ключа токена
				 *
				 * @return сертификат ключа токена в кодировке DER, пустой без открытого токена
				 *
				 * \~english
				 * @brief Method of obtaining the certificate of the token key
				 *
				 * @return certificate of the token key in the DER encoding, empty without an opened token
				 *
				 * \~
				 */
				const vector <uint8_t> & certificate() const noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод подписи сообщения доказательства
				 *
				 * @param message   сообщение доказательства
				 * @param size      размер сообщения в октетах
				 * @param signature подпись сообщения
				 * @return          признак того, что сообщение подписано
				 *
				 * \~english
				 * @brief Method of signing the proof message
				 *
				 * @param message   proof message
				 * @param size      size of the message in octets
				 * @param signature signature of the message
				 * @return          sign that the message is signed
				 *
				 * \~
				 */
				bool sign(const void * message, const size_t size, vector <uint8_t> & signature) noexcept override;
				/**
				 * \~russian
				 * @brief Метод проверки подписи сообщения доказательства
				 *
				 * @param message   сообщение доказательства
				 * @param size      размер сообщения в октетах
				 * @param signature подпись сообщения
				 * @return          признак того, что подпись верна
				 *
				 * \~english
				 * @brief Method of checking the signature of the proof message
				 *
				 * @param message   proof message
				 * @param size      size of the message in octets
				 * @param signature signature of the message
				 * @return          sign that the signature is valid
				 *
				 * \~
				 */
				bool check(const void * message, const size_t size, const vector <uint8_t> & signature) noexcept override;
			public:
				/**
				 * \~russian
				 * @brief Конструктор класса Якорь срока жизни на аппаратном токене PKCS#11
				 *
				 * @param module путь к динамическому модулю PKCS#11
				 * @param uri    адрес токена и ключа в записи RFC 7512
				 * @param pin    PIN пользователя либо пустая строка
				 * @param scheme схема подписи ключом токена
				 * @param clock  якорь, который даёт текущее время
				 *
				 * \~english
				 * @brief Constructor of the class
				 *
				 * @param module path to the dynamic PKCS#11 module
				 * @param uri    address of the token and of the key in the RFC 7512 record
				 * @param pin    PIN of the user or an empty string
				 * @param scheme scheme of the signature by the key of the token
				 * @param clock  anchor that gives the current time
				 *
				 * \~
				 */
				explicit Token(const string & module, const string & uri, const string & pin, const scheme_t scheme, anchor_t & clock) noexcept;
				/**
				 * \~russian
				 * @brief Деструктор класса Якорь срока жизни на аппаратном токене PKCS#11
				 *
				 * \~english
				 * @brief Destructor of the class
				 *
				 * \~
				 */
				~Token() noexcept;
		} token_t;

		/**
		 * \~russian
		 * @brief Функция получения размера поля семени в октетах
		 *
		 * @details Размер поля зависит ТОЛЬКО от длины груза: иначе открытая длина семени выдавала бы,
		 *          насколько груз похож на корпус обманки. Длина кода при этом у груза разная, поэтому
		 *          остаток поля заполняется случайностью, а груз, чей код в поле не помещается,
		 *          отвергается - усечения нет. Декодер хвост поля не читает, поэтому дополнение
		 *          на вывод не влияет.
		 *
		 * @param length длина груза в октетах
		 * @return       размер поля семени в октетах либо нуль, когда длина груза слишком велика
		 *
		 * \~english
		 * @brief Function of getting the size of the seed field in octets
		 *
		 * @details The size of the field depends ONLY on the length of the payload: otherwise the open length of the seed would give away,
		 *          how much the payload resembles the decoy corpus. The length of the code at this is different for a payload, therefore
		 *          the rest of the field is filled with randomness, and a payload whose code does not fit into the field
		 *          is rejected - there is no truncation. The decoder does not read the tail of the field, therefore the padding
		 *          does not influence the output.
		 *
		 * @param length length of the payload in octets
		 * @return       size of the seed field in octets or zero, when the length of the payload is too big
		 *
		 * \~
		 */
		__AWH_SHARED_EXPORT__ size_t field(const size_t length) noexcept;
	};

	/**
	 * \~russian
	 * @brief Класс honey-контейнера
	 *
	 * @details Класс ведёт три вещи: корпус обманки, обученную на нём модель и пару кодера
	 *          с декодером. Модель обучается только на корпусе и никогда на грузе: груз в статистику
	 *          не попадает, поэтому вывод неверного пароля выглядит так же, как вывод верного.
	 *          Длина груза передаётся открыто и декодер выдаёт ровно столько символов, сколько запрошено.
	 *
	 * \~english
	 * @brief Class of the honey container
	 *
	 * @details The class keeps three things: the decoy corpus, the model trained on it and the pair of the coder
	 *          with the decoder. The model is trained only on the corpus and never on the payload: the payload does not
	 *          get into the statistics, therefore the output of a wrong password looks the same as the output of
	 *          the correct one. The length of the payload is passed openly and the decoder gives out exactly as many
	 *          symbols as requested.
	 *
	 * \~
	 */
	typedef class __AWH_SHARED_EXPORT__ Honey {
		private:
			// Признак обученной модели
			bool _ready;
		private:
			// Хэш привязки модели к корпусу
			uint64_t _binding;
		private:
			// Квантованная статистика модели
			honey::model_t _model;
			// Профиль модели
			honey::profile_t _profile;
		private:
			// Данные корпуса обманки
			vector <uint8_t> _corpus;
		public:
			/**
			 * \~russian
			 * @brief Метод обучения модели на корпусе обманки
			 *
			 * @details Обучение считает доли нулевого бита по узлам битового дерева и квантует их
			 *          в таблицу вероятностей один раз после прохода по корпусу: таблица получается
			 *          из корпуса целиком, а не из его последних наблюдений. Пустой корпус допустим:
			 *          модель остаётся равномерной.
			 *
			 * @return признак того, что модель обучена
			 *
			 * \~english
			 * @brief Method of training the model on the decoy corpus
			 *
			 * @details The training counts the shares of the zero bit by the nodes of the bit tree and quantizes them
			 *          into the table of the probabilities once after the pass over the corpus: the table turns out from
			 *          the corpus entirely, and not from its last observations. An empty corpus is admissible:
			 *          the model remains uniform.
			 *
			 * @return sign that the model is trained
			 *
			 * \~
			 */
			bool train() noexcept;
			/**
			 * \~russian
			 * @brief Метод извлечения признака обученной модели
			 *
			 * @return признак обученной модели
			 *
			 * \~english
			 * @brief Method of getting the sign of the trained model
			 *
			 * @return sign of the trained model
			 *
			 * \~
			 */
			bool ready() const noexcept;
		public:
			/**
			 * \~russian
			 * @brief Метод извлечения объёма корпуса обманки
			 *
			 * @return объём корпуса обманки в октетах
			 *
			 * \~english
			 * @brief Method of getting the volume of the decoy corpus
			 *
			 * @return volume of the decoy corpus in octets
			 *
			 * \~
			 */
			size_t volume() const noexcept;
			/**
			 * \~russian
			 * @brief Метод извлечения хэша привязки модели к корпусу
			 *
			 * @details Хэш покрывает отсортированный список путей, размеры файлов и их содержимое.
			 *          Одинаковый корпус даёт одинаковый хэш, смена корпуса меняет хэш.
			 *
			 * @return хэш привязки модели к корпусу
			 *
			 * \~english
			 * @brief Method of getting the hash of the binding of the model to the corpus
			 *
			 * @details The hash covers the sorted list of the paths, the sizes of the files and their content.
			 *          The same corpus gives the same hash, a change of the corpus changes the hash.
			 *
			 * @return hash of the binding of the model to the corpus
			 *
			 * \~
			 */
			uint64_t binding() const noexcept;
		public:
			/**
			 * \~russian
			 * @brief Метод сбора корпуса обманки
			 *
			 * @details Путь может быть каталогом с любыми файлами либо одним файлом. Пути
			 *          сортируются, жёсткие ссылки снимаются по номеру записи, а содержимое
			 *          читается блоками через модуль файловой системы. Пустой путь означает,
			 *          что корпус создаёт детерминированный генератор с фиксированным зерном.
			 *
			 * @param path путь к каталогу или файлу корпуса, пустая строка - автогенерация
			 * @return     признак того, что корпус собран
			 *
			 * \~english
			 * @brief Method of collecting the decoy corpus
			 *
			 * @details The path can be a directory with any files or a single file. The paths are sorted,
			 *          the hard links are removed by the number of the record, and the content is read by blocks
			 *          through the filesystem module. An empty path means that the corpus is created by
			 *          a deterministic generator with a fixed seed.
			 *
			 * @param path path to the directory or the file of the corpus, an empty string - autogeneration
			 * @return     sign that the corpus is collected
			 *
			 * \~
			 */
			bool corpus(string_view path) noexcept;
		public:
			/**
			 * \~russian
			 * @brief Метод извлечения профиля модели
			 *
			 * @return профиль модели
			 *
			 * \~english
			 * @brief Method of getting the profile of the model
			 *
			 * @return profile of the model
			 *
			 * \~
			 */
			honey::profile_t profile() const noexcept;
			/**
			 * \~russian
			 * @brief Метод установки профиля модели
			 *
			 * @details Смена профиля снимает признак обученной модели и очищает статистику:
			 *          таблица вероятностей одного профиля для другого не годится.
			 *
			 * @param profile профиль модели
			 *
			 * \~english
			 * @brief Method of setting the profile of the model
			 *
			 * @details A change of the profile removes the sign of the trained model and clears the statistics:
			 *          the table of the probabilities of one profile does not fit another one.
			 *
			 * @param profile profile of the model
			 *
			 * \~
			 */
			void profile(const honey::profile_t profile) noexcept;
		public:
			/**
			 * \~russian
			 * @brief Метод извлечения квантованной статистики модели
			 *
			 * @return квантованная статистика модели
			 *
			 * \~english
			 * @brief Method of getting the quantized statistics of the model
			 *
			 * @return quantized statistics of the model
			 *
			 * \~
			 */
			const honey::model_t & model() const noexcept;
			/**
			 * \~russian
			 * @brief Метод установки квантованной статистики модели
			 *
			 * @details Статистика приходит из открытого заголовка контейнера, поэтому проверяется
			 *          её пригодность для профиля, а не подгоняется: таблица чужого размера отвергается,
			 *          а у профиля TEXT отвергается ещё и таблица, в которой запрещённые ветви не нулевые
			 *          либо свободные ветви нулевые, - по такой таблице декодер выдал бы невалидный UTF-8.
			 *
			 * @param model квантованная статистика модели
			 * @return      признак того, что статистика принята
			 *
			 * \~english
			 * @brief Method of setting the quantized statistics of the model
			 *
			 * @details The statistics comes from the open header of the container, therefore its fitness for the profile
			 *          is checked and not adjusted: a table of a foreign size is rejected, and for the TEXT profile a table
			 *          is rejected as well in which the forbidden branches are not zero or the free branches are zero -
			 *          by such a table the decoder would give out an invalid UTF-8.
			 *
			 * @param model quantized statistics of the model
			 * @return      sign that the statistics is accepted
			 *
			 * \~
			 */
			bool model(const honey::model_t & model) noexcept;
		public:
			/**
			 * \~russian
			 * @brief Метод кодирования груза в семя
			 *
			 * @details Кодер сужает интервал по модели, а семенем берёт равномерную точку внутри
			 *          интервала сообщения: выбор идёт отбором с отказом, поэтому равномерность
			 *          не нарушается. За кодом дописывается случайный хвост. Если код вместе с хвостом
			 *          не помещается в предел, метод отвечает отказом и семя не пишет вовсе -
			 *          усечённого семени не бывает.
			 *
			 * @param payload буфер данных груза
			 * @param length  размер груза в октетах
			 * @param seed    семя, в которое кодируется груз
			 * @param limit   предельный размер семени в октетах
			 * @return        признак того, что семя сформировано
			 *
			 * \~english
			 * @brief Method of encoding the payload into the seed
			 *
			 * @details The coder narrows the interval by the model, and takes as the seed a uniform point
			 *          inside the interval of the message: the choice goes by the rejection sampling, therefore
			 *          the uniformity is not broken. A random tail is appended after the code. If the code
			 *          together with the tail does not fit into the limit, the method answers with a refusal
			 *          and writes no seed at all - there is no truncated seed.
			 *
			 * @param payload buffer of the payload data
			 * @param length  size of the payload in octets
			 * @param seed    seed into which the payload is encoded
			 * @param limit   limit size of the seed in octets
			 * @return        sign that the seed is formed
			 *
			 * \~
			 */
			bool encode(const void * payload, const size_t length, vector <uint8_t> & seed, const size_t limit) noexcept;
			/**
			 * \~russian
			 * @brief Метод декодирования семени в груз
			 *
			 * @details Декодер тотален: любое семя любого размера даёт груз ровно заданной длины.
			 *          За концом семени повторяется последний октет, символа конца нет, ранних выходов нет,
			 *          а работа не зависит от содержимого семени. Отказ возможен только тогда, когда
			 *          память под груз выделить не удалось.
			 *
			 * @param seed    буфер данных семени
			 * @param size    размер семени в октетах
			 * @param length  размер груза в октетах
			 * @param payload груз, в который декодируется семя
			 * @param offset  смещение начала чтения в семени
			 * @return        признак того, что груз сформирован
			 *
			 * \~english
			 * @brief Method of decoding the seed into the payload
			 *
			 * @details The decoder is total: any seed of any size gives a payload of exactly the given length.
			 *          Beyond the end of the seed the last octet is repeated, there is no end symbol, there are
			 *          no early exits, and the work does not depend on the content of the seed. A refusal is possible
			 *          only when the memory for the payload could not be allocated.
			 *
			 * @param seed    buffer of the seed data
			 * @param size    size of the seed in octets
			 * @param length  size of the payload in octets
			 * @param payload payload into which the seed is decoded
			 * @param offset  offset of the beginning of the reading in the seed
			 * @return        sign that the payload is formed
			 *
			 * \~
			 */
			bool decode(const void * seed, const size_t size, const size_t length, vector <uint8_t> & payload, const size_t offset = 0) noexcept;
		public:
			/**
			 * \~russian
			 * @brief Метод получения доказательства срока жизни
			 *
			 * @details Доказательство подписывается якорем по хэшу контейнера и сроку жизни. Оно лежит рядом
			 *          с контейнером отдельным буфером и формат контейнера не меняет. Читатель без якоря
			 *          контейнер с доказательством не читает: отказ даётся до вывода ключа и одинаков при
			 *          любом пароле.
			 *
			 * @param container буфер данных контейнера
			 * @param size      размер контейнера в октетах
			 * @param expires   срок жизни в секундах
			 * @param anchor    якорь срока жизни
			 * @param proof     доказательство срока жизни
			 * @return          признак того, что доказательство получено
			 *
			 * \~english
			 * @brief Method of obtaining the proof of the lifetime
			 *
			 * @details The proof is signed by the anchor over the hash of the container and the lifetime. It lies
			 *          beside the container in a separate buffer and does not change the format of the container.
			 *          A reader without an anchor does not read a container with a proof: the refusal is given
			 *          before the derivation of the key and is the same at any password.
			 *
			 * @param container buffer of the container data
			 * @param size      size of the container in octets
			 * @param expires   lifetime in seconds
			 * @param anchor    lifetime anchor
			 * @param proof     proof of the lifetime
			 * @return          sign that the proof is obtained
			 *
			 * \~
			 */
			bool stamp(const void * container, const size_t size, const uint64_t expires, honey::anchor_t & anchor, vector <uint8_t> & proof) noexcept;
			/**
			 * \~russian
			 * @brief Метод чтения контейнера
			 *
			 * @details Чтение разбирает открытый заголовок, проверяет подпись (если она есть) ДО вывода
			 *          ключа, выводит ключ из пароля и покрывает поле семени гаммой. Неверный пароль даёт
			 *          вывод, а не отказ: профиль и длина вывода одинаковы при любом пароле. Отказ возможен
			 *          лишь на битом заголовке, на подписи, на параметрах вывода ключа сверх границ модуля
			 *          и при нехватке памяти - и он одинаков при любом пароле. Каркас вокруг контейнера
			 *          определяется по магии файла и снимается до чтения: битый каркас даёт тот же отказ,
			 *          что и битый заголовок, и от пароля он не зависит.
			 *
			 * @param container буфер данных контейнера
			 * @param size      размер контейнера в октетах
			 * @param password  пароль вывода ключа
			 * @param payload   груз, в который декодируется контейнер
			 * @param verify    открытый ключ проверки подписи Ed25519 в 32 октета либо пустой вид
			 * @param proof     доказательство срока жизни либо пустой указатель
			 * @param proofSize размер доказательства в октетах
			 * @param anchor    якорь срока жизни либо пустой указатель
			 * @return          признак того, что груз сформирован
			 *
			 * \~english
			 * @brief Method of reading the container
			 *
			 * @details The reading parses the open header, checks the signature (if there is one) BEFORE the derivation
			 *          of the key, derives the key from the password and covers the field of the seed with the gamma. A wrong password gives
			 *          an output, and not a refusal: the profile and the length of the output are the same at any password. A refusal is possible
			 *          only on a broken header, on the signature, on the parameters of the key derivation beyond the bounds of the module
			 *          and at a lack of memory - and it is the same at any password. The frame around the container
			 *          is determined by the magic of the file and is removed before the reading: a broken frame gives the same refusal
			 *          as a broken header, and it does not depend on the password.
			 *
			 * @param container buffer of the container data
			 * @param size      size of the container in octets
			 * @param password  password of the key derivation
			 * @param payload   payload into which the container is decoded
			 * @param verify    public key of the check of the Ed25519 signature in 32 octets or an empty view
			 * @param proof     proof of the lifetime or an empty pointer
			 * @param proofSize size of the proof in octets
			 * @param anchor    lifetime anchor or an empty pointer
			 * @return          sign that the payload is formed
			 *
			 * \~
			 */
			bool read(const void * container, const size_t size, const string_view password, vector <uint8_t> & payload, const string_view verify = "", const void * proof = nullptr, const size_t proofSize = 0, honey::anchor_t * anchor = nullptr) noexcept;
			/**
			 * \~russian
			 * @brief Метод записи контейнера
			 *
			 * @details Контейнер несёт открытый заголовок (магия, версия, профиль, длина груза, параметры
			 *          вывода ключа, соль, поля политики и подпись), таблицу модели и поле семени. Соль
			 *          берётся случайной внутри записи, поэтому две записи одного груза дают разные
			 *          контейнеры. Поле семени имеет размер, зависящий только от длины груза, а остаток
			 *          заполняется случайностью. Контейнер, который не помещается в предел, не пишется
			 *          вовсе: усечённого контейнера не бывает. Предел относится к итоговому файлу вместе
			 *          с каркасом.
			 *
			 * @param payload   буфер данных груза
			 * @param length    размер груза в октетах
			 * @param password  пароль вывода ключа
			 * @param container контейнер, в который пишется груз
			 * @param limit     предельный размер контейнера в октетах
			 * @param policy    поля политики: криптографией не обеспечены и на вывод не влияют
			 * @param params    параметры вывода ключа из пароля
			 * @param secret    закрытый ключ подписи Ed25519 в 32 октета либо пустой вид
			 * @param frame     разновидность открытого каркаса вокруг контейнера
			 * @param decoy     путь файла обманки для каркаса либо пустой вид
			 * @return          признак того, что контейнер записан
			 *
			 * \~english
			 * @brief Method of writing the container
			 *
			 * @details The container carries an open header (the magic, the version, the profile, the length of the payload, the parameters
			 *          of the key derivation, the salt, the policy fields and the signature), the table of the model and the field of the seed. The salt
			 *          is taken random inside the writing, therefore two writings of one payload give different
			 *          containers. The field of the seed has a size depending only on the length of the payload, and the rest
			 *          is filled with randomness. A container which does not fit into the limit is not written
			 *          at all: there is no truncated container. The limit applies to the resulting file together with the frame.
			 *
			 * @param payload   buffer of the payload data
			 * @param length    size of the payload in octets
			 * @param password  password of the key derivation
			 * @param container container into which the payload is written
			 * @param limit     limit size of the container in octets
			 * @param policy    policy fields: not provided by the cryptography and not influencing the output
			 * @param params    parameters of the derivation of a key from a password
			 * @param secret    secret key of the Ed25519 signature in 32 octets or an empty view
			 * @param frame     kind of the open frame around the container
			 * @param decoy     path of the decoy file for the frame or an empty view
			 * @return          sign that the container is written
			 *
			 * \~
			 */
			bool write(const void * payload, const size_t length, const string_view password, vector <uint8_t> & container, const size_t limit = honey::CONTAINER_LIMIT, const uint32_t policy = 0, const honey::params_t & params = honey::params_t(), const string_view secret = "", const honey::frame_t frame = honey::frame_t::NONE, const string_view decoy = "") noexcept;
		public:
			/**
			 * \~russian
			 * @brief Конструктор класса honey-контейнера
			 *
			 * \~english
			 * @brief Constructor of the class
			 *
			 * \~
			 */
			explicit Honey() noexcept;
			/**
			 * \~russian
			 * @brief Деструктор класса honey-контейнера
			 *
			 * \~english
			 * @brief Destructor of the class
			 *
			 * \~
			 */
			~Honey() noexcept;
	} honey_t;
	/**
	 * \~russian
	 * @brief Структура архива именованных файлов
	 *
	 * @details Архив собирается обходом файловой системы через `awh::fs` и читается обратно в
	 *          каталог: имена и дерево каталогов скрыты моделью имён, содержимое файлов режется
	 *          на чанки, метаданные записей сохраняются.
	 *
	 * \~english
	 * @brief Structure of the archive of named files
	 *
	 * @details The archive is assembled by walking the file system through `awh::fs` and is read
	 *          back into a directory: the names and the tree of directories are hidden by the
	 *          model of names, the content of files is cut into chunks, the metadata of entries
	 *          is preserved.
	 *
	 * \~
	 */
	typedef struct __AWH_SHARED_EXPORT__ Archive {
		/**
		 * \~russian
		 * @brief Метод чтения архива в файловую систему
		 *
		 * @param archive  буфер архива
		 * @param size     размер архива в октетах
		 * @param password пароль вывода ключа
		 * @param path     путь каталога, в который распаковывается архив
		 * @param verify   ключ проверки подписи Ed25519 в 32 октетах либо пустой вид
		 * @return         признак того, что архив прочитан
		 *
		 * \~english
		 * @brief Method of reading the archive into the file system
		 *
		 * @param archive  buffer of the archive
		 * @param size     size of the archive in octets
		 * @param password password of the key derivation
		 * @param path     path of the directory the archive is unpacked into
		 * @param verify   key of the verification of the Ed25519 signature in 32 octets or an empty view
		 * @return         sign that the archive is read
		 *
		 * \~
		 */
		bool read(const void * archive, const size_t size, const string_view password, const string_view path, const string_view verify = "") noexcept;
		/**
		 * \~russian
		 * @brief Метод записи архива из файловой системы
		 *
		 * @param path     путь каталога либо файла, из которого собирается архив
		 * @param password пароль вывода ключа
		 * @param archive  буфер, в который пишется архив
		 * @param corpus   путь корпуса обманки либо пустой вид
		 * @param limit    предельный размер архива в октетах
		 * @param policy   поля политики: криптографией не обеспечены и на вывод не влияют
		 * @param params   параметры вывода ключа из пароля
		 * @param secret   закрытый ключ подписи Ed25519 в 32 октетах либо пустой вид
		 * @return         признак того, что архив записан
		 *
		 * \~english
		 * @brief Method of writing the archive from the file system
		 *
		 * @param path     path of the directory or the file the archive is assembled from
		 * @param password password of the key derivation
		 * @param archive  buffer the archive is written into
		 * @param corpus   path of the decoy corpus or an empty view
		 * @param limit    limit size of the archive in octets
		 * @param policy   policy fields: not provided by the cryptography and not influencing the output
		 * @param params   parameters of the derivation of a key from a password
		 * @param secret   secret key of the Ed25519 signature in 32 octets or an empty view
		 * @return         sign that the archive is written
		 *
		 * \~
		 */
		bool write(const string_view path, const string_view password, vector <uint8_t> & archive, const string_view corpus = "", const size_t limit = honey::CONTAINER_LIMIT, const uint32_t policy = 0, const honey::params_t & params = honey::params_t(), const string_view secret = "") noexcept;
	} archive_t;
};

/**
 * @file doh.cpp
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
 * @brief Проверки DNS over HTTPS (RFC 8484) — подставной HTTP/2-сервер,
 *        отправка POST-запросов, повторное использование соединения,
 *        обработка ошибок и опции маскировки TLS
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Подключаем заголовочный файл фикстуры DNS-резолвера
 */
#include "dns.hpp"

/**
 * Стандартные заголовочные файлы
 */
#include <map>
#include <string>
#include <atomic>
#include <chrono>
#include <vector>
#include <memory>
#include <thread>
#include <cstring>
#include <cstdio>
#include <cstdlib>

/**
 * Для операционной системы MS Windows
 */
#if defined(_WIN32) || defined(_WIN64)
	/**
	 * Подключаем единую точку подключения системных заголовков MS Windows
	 */
	#include "../../../include/sys/macro/win32.hpp"
/**
 * Для всех остальных операционных систем
 */
#else
	/**
	 * Системные заголовочные файлы
	 */
	#include <unistd.h>
	#include <sys/time.h>
	#include <sys/types.h>
	#include <sys/socket.h>
	#include <netinet/in.h>
	#include <arpa/inet.h>
#endif

/**
 * Подключаем восполнение средств POSIX, отсутствующих у MS Windows
 */
#include "../../posix.hpp"

/**
 * Подключаем самоподписанный сертификат тестового узла
 */
#include "../../cert.hpp"

/**
 * Подключаем заголовочный файл кодера транспортной безопасности TLS
 */
#include "../../../include/cryptography/tls/coder.hpp"

/**
 * Подключаем заголовочный файл формирования и преобразования значений
 */
#include "../../../include/sys/fmk.hpp"

/**
 * Подключаем заголовочный файл парсера протокола HTTP/2
 */
#include "../../../include/proto/http/parser/http2/http.hpp"

/**
 * Подключаем заголовочный файл узла таймера
 */
#include "../../../include/unit/timer.hpp"

/**
 * Снимаем макросы MS Windows, сталкивающиеся с именами членов перечислений AWH
 *
 * @details Проверка называет члены STRICT, TEXT и FAILED в своём коде, а заголовки
 *          AWH возвращают эти имена потребителю следом за своими объявлениями.
 *          Потому файл защищает себя той же парой, как в tests/net/io/static.cpp:
 *          снятие после всех подключений и возврат в самом конце файла
 *
 */
#include "../../../include/sys/macro/suppress.hpp"

/**
 * Используем пространство имён AWH
 */
using namespace awh;

/**
 * Внутренние вспомогательные средства проверок DoH
 */
namespace {
	/**
	 * @brief Срок ожидания ответа сервера имён в проверках в миллисекундах
	 *
	 */
	static constexpr uint32_t TEST_DELAY = 350;
	/**
	 * @brief Адрес, которым подставной сервер отвечает на всякий вопрос
	 *
	 */
	static constexpr uint8_t STUB_ADDRESS[4] = {192, 0, 2, 77};
	/**
	 * @brief Размер заголовка сообщения DNS в октетах
	 *
	 */
	static constexpr size_t DNS_HEADER_SIZE = 12;
	/**
	 * @brief Доменное имя быстрого ответа подставного сервера DoH
	 *
	 */
	static constexpr const char * POST_DOMAIN = "doh-post.test";
	/**
	 * @brief Доменное имя первого запроса проверки повторного использования соединения
	 *
	 */
	static constexpr const char * REUSE_FIRST_DOMAIN = "doh-reuse-first.test";
	/**
	 * @brief Доменное имя второго запроса проверки повторного использования соединения
	 *
	 */
	static constexpr const char * REUSE_DOMAIN = "doh-reuse.test";
	/**
	 * @brief Доменное имя проверки не-200 ответа сервера
	 *
	 */
	static constexpr const char * STATUS_DOMAIN = "doh-status.test";
	/**
	 * @brief Доменное имя проверки неверного типа содержимого ответа
	 *
	 */
	static constexpr const char * CONTENT_DOMAIN = "doh-content.test";
	/**
	 * @brief Доменное имя проверки отказа соединением по кадру GOAWAY
	 *
	 */
	static constexpr const char * GOAWAY_DOMAIN = "doh-goaway.test";
	/**
	 * @brief Доменное имя проверки сброса потока кадром RST_STREAM
	 *
	 */
	static constexpr const char * RST_DOMAIN = "doh-rst.test";
	/**
	 * @brief Доменное имя проверки повтора после таймаута
	 *
	 */
	static constexpr const char * RETRY_DOMAIN = "doh-retry.test";
	/**
	 * @brief Доменное имя проверки отказа проверки сертификата
	 *
	 */
	static constexpr const char * INVALID_DOMAIN = "doh-invalid.test";
	/**
	 * @brief Доменное имя проверки опций маскировки TLS
	 *
	 */
	static constexpr const char * MASKING_DOMAIN = "doh-masking.test";
	/**
	 * @brief Пользовательский путь HTTP-ресурса DNS over HTTPS
	 *
	 */
	static constexpr const char * CUSTOM_PATH = "/dns-query-alt";
	/**
	 * @brief Функция получения пути к временному каталогу
	 *
	 * @return путь к временному каталогу
	 *
	 */
	static std::string __awh_doh_directory__() noexcept {
		/**
		 * Для операционной системы MS Windows
		 */
		#if defined(_WIN32) || defined(_WIN64)
			// Буфер под путь к временному каталогу
			char buffer[MAX_PATH + 1]{0};
			// Получаем путь к временному каталогу у системы
			const DWORD size = ::GetTempPathA(static_cast <DWORD> (sizeof(buffer)), buffer);
			// Если путь к временному каталогу получен
			if((size > 0) && (size <= MAX_PATH)){
				// Формируем путь к временному каталогу
				std::string result(buffer, static_cast <size_t> (size));
				/**
				 * Удаляем завершающие разделители пути
				 */
				while(!result.empty() && ((result.back() == '\\') || (result.back() == '/')))
					// Убираем завершающий разделитель
					result.pop_back();
				// Возвращаем путь к временному каталогу
				return result;
			}
			// Возвращаем запасной путь к временному каталогу
			return std::string(".");
		/**
		 * Для всех остальных операционных систем
		 */
		#else
			// Получаем путь к временному каталогу из окружения
			const char * result = ::getenv("TMPDIR");
			// Возвращаем путь к временному каталогу
			return ((result != nullptr) ? std::string(result) : std::string("/tmp"));
		#endif
	}
	/**
	 * @brief Функция записи данных во временный файл
	 *
	 * @param path путь к создаваемому файлу
	 * @param data записываемые данные
	 * @return     результат записи
	 *
	 */
	static bool __awh_doh_store__(const std::string & path, const std::string & data) noexcept {
		// Открываем файл на запись
		FILE * file = ::fopen(path.c_str(), "wb");
		// Если файл не открыт
		if(file == nullptr)
			// Возвращаем отказ
			return false;
		// Записываем данные в файл
		const bool result = (::fwrite(data.data(), 1, data.size(), file) == data.size());
		// Закрываем файл
		::fclose(file);
		// Возвращаем результат записи
		return result;
	}
	/**
	 * @brief Функция построения подставного DNS-ответа
	 *
	 * @param query DNS-запрос
	 * @return      DNS-ответ
	 *
	 */
	static std::string __awh_doh_build_answer__(const std::string & query) noexcept {
		// Копируем запрос в ответ
		std::string answer(query);
		// Если запрос короче заголовка DNS — возвращаем пустой ответ
		if(answer.size() < DNS_HEADER_SIZE)
			// Возвращаем пустой ответ
			return "";
		// Выставляем признаки ответа и рекурсии
		answer[2] = static_cast <char> (0x81);
		// Выставляем разрешённую рекурсию и нулевой код итога
		answer[3] = static_cast <char> (0x80);
		// Выставляем число записей в ответе
		answer[6] = 0;
		// Выставляем число записей в ответе
		answer[7] = 1;
		// Дописываем сжатую ссылку на имя вопроса
		answer.push_back(static_cast <char> (0xC0));
		// Дописываем смещение вопроса в DNS-пакете
		answer.push_back(static_cast <char> (DNS_HEADER_SIZE));
		// Дописываем вид записи A
		answer.push_back(0);
		// Дописываем вид записи A
		answer.push_back(1);
		// Дописываем класс записи IN
		answer.push_back(0);
		// Дописываем класс записи IN
		answer.push_back(1);
		// Дописываем срок жизни записи
		answer.push_back(0);
		// Дописываем срок жизни записи
		answer.push_back(0);
		// Дописываем срок жизни записи
		answer.push_back(0);
		// Дописываем срок жизни записи
		answer.push_back(60);
		// Дописываем размер данных записи
		answer.push_back(0);
		// Дописываем размер данных записи
		answer.push_back(4);
		/**
		 * Дописываем октеты адреса записи
		 */
		for(const uint8_t octet : STUB_ADDRESS)
			// Дописываем октет адреса
			answer.push_back(static_cast <char> (octet));
		// Возвращаем построенный ответ
		return answer;
	}
};

/**
 * @brief Подставной HTTPS/HTTP-2 сервер DNS over HTTPS для проверок резолвера
 *
 * @details Принимает потоковые соединения на устройстве петли, поднимает
 *          рукопожатие TLS с ALPN h2, разбирает POST-запросы HTTP/2 и отвечает
 *          DNS-сообщениями application/dns-message. Поддерживает задержку,
 *          молчание, пропуск первых запросов, подмену статуса и типа содержимого,
 *          а также маскировку TLS (GREASE, сжатие сертификата, OCSP, ECH)
 *
 */
class DOHStubServer {
	private:
		// Дескриптор слушающего сокета
		int32_t _fd;
		// Порт прослушивания сервера
		uint16_t _port;
		// Шаблон контекста безопасности сервера
		tls::coder::id_t _cts;
		// Путь к файлу сертификата сервера
		std::string _certificate;
		// Путь к файлу приватного ключа сервера
		std::string _privateKey;
		// Публичный перечень конфигураций ECH сервера
		std::vector <uint8_t> _echConfig;
		// Алгоритмы сжатия цепочки сертификатов
		std::vector <awh::compressor::method_t> _compressors;
		// Ответ OCSP для сшивки сервером
		std::vector <uint8_t> _staple;
	private:
		// Задержка ответа на вопрос в миллисекундах
		uint32_t _delay;
		// Количество первых запросов, остающихся без ответа
		uint32_t _ignore;
		// Признак молчания сервера
		bool _silent;
		// Признак отказа сервером соединением кадром GOAWAY вместо ответа
		bool _goaway;
		// Признак сброса сервером потока кадром RST_STREAM вместо ответа
		bool _rst;
		// Признак включения ECH на сервере
		bool _withEch;
	private:
		// Код состояния HTTP-ответа
		uint16_t _status;
		// Тип содержимого HTTP-ответа
		std::string _contentType;
		// Путь последнего принятого запроса
		std::string _path;
		// Значение псевдозаголовка authority последнего принятого запроса
		std::string _authority;
		// Тип содержимого последнего принятого запроса
		std::string _requestContentType;
		// Значение заголовка accept последнего принятого запроса
		std::string _accept;
		// Метод последнего принятого запроса
		proto::http::method_t _method;
		// Тело последнего принятого запроса
		std::vector <uint8_t> _body;
	private:
		// Признак работы нити сервера
		std::atomic <bool> _running;
		// Число принятых вопросов
		std::atomic <uint32_t> _received;
		// Число принятых соединений
		std::atomic <uint32_t> _connections;
		// Признак принятия ECH сервером
		std::atomic <bool> _shrouded;
		// Признак наличия GREASE в приветствии клиента
		std::atomic <bool> _grease;
		// Признак запроса status_request в приветствии клиента
		std::atomic <bool> _statusRequest;
		// Признак предложения сжатия сертификата в приветствии клиента
		std::atomic <bool> _compressCertificate;
	private:
		// Нить приёма соединений
		std::thread _thread;
	private:
		/**
		 * @brief Метод отправки всех данных в сокет
		 *
		 * @param fd   дескриптор сокета
		 * @param data данные отправки
		 * @return     признак успешной отправки
		 *
		 */
		static bool sendAll(const int32_t fd, const std::string & data) noexcept {
			// Смещение отправленной части данных
			size_t offset = 0;
			/**
			 * Отправляем данные до исчерпания
			 */
			while(offset < data.size()){
				// Отправляем очередную часть данных
				const ssize_t sent = ::send(fd, (data.data() + offset), (data.size() - offset), 0);
				// Если отправка не удалась
				if(sent <= 0)
					// Возвращаем отказ
					return false;
				// Сдвигаем смещение отправленных данных
				offset += static_cast <size_t> (sent);
			}
			// Возвращаем успешную отправку
			return true;
		}
		/**
		 * @brief Метод обслуживания одного TLS/HTTP-2 соединения
		 *
		 * @param client дескриптор принятого сокета
		 *
		 */
		void handle(const int32_t client) noexcept {
			// Контекст безопасности сервера
			const tls::coder::id_t cts = this->_cts;
			// Если контекст безопасности не создан
			if(cts == 0)
				// Завершаем обслуживание
				return;
			// Создаём транспортный контекст безопасности сервера
			const tls::coder::id_t ctl = tls::coder::io::transport(cts);
			// Если транспортный контекст не создан
			if(ctl == 0)
				// Завершаем обслуживание
				return;
			// Если задан готовый ответ OCSP для сшивки
			if(!this->_staple.empty())
				// Устанавливаем ответ OCSP для сшивки
				tls::coder::ocsp::response(ctl, this->_staple);
			// Исходящий шифротекст TLS
			std::string outgoing;
			// Входящий расшифрованный поток TLS
			std::string incoming;
			// Признак отказа TLS
			bool failed = false;
			// Признак завершённого рукопожатия TLS
			bool handshaked = false;
			// Признак снятого признака принятия ECH
			bool shroudedCaptured = false;
			// Признак отправки серверных SETTINGS HTTP/2
			bool settingsSent = false;
			// Регистрируем отклик данных TLS
			tls::coder::io::on(ctl, static_cast <tls::coder::read_callback_t> ([&](const tls::coder::id_t, const tls::coder::event_t event, const uint8_t * data, const size_t size) noexcept {
				// Если данные зашифрованы — копим шифротекст для отправки
				if(event == tls::coder::event_t::ENCRYPTION)
					// Накапливаем исходящий шифротекст
					outgoing.append(reinterpret_cast <const char *> (data), size);
				// Иначе копим расшифрованный открытый текст
				else if(event == tls::coder::event_t::DECRYPTION)
					// Накапливаем входящий открытый текст
					incoming.append(reinterpret_cast <const char *> (data), size);
			}));
			// Регистрируем отклик состояния TLS
			tls::coder::io::on(ctl, static_cast <tls::coder::state_callback_t> ([&](const tls::coder::id_t, const tls::coder::state_t state) noexcept {
				// Если рукопожатие или работа TLS завершились отказом
				if((state == tls::coder::state_t::FAILED) || (state == tls::coder::state_t::HANDSHAKE_FAILED))
					// Отмечаем отказ TLS
					failed = true;
				// Если рукопожатие выполнено
				else if(state == tls::coder::state_t::HANDSHAKED)
					// Отмечаем завершение рукопожатия
					handshaked = true;
			}));
			// Регистрируем отклик ошибки TLS
			tls::coder::io::on(ctl, static_cast <tls::coder::error_callback_t> ([&](const tls::coder::id_t, const tls::coder::error_t, const std::string &) noexcept {
				// Отмечаем отказ TLS
				failed = true;
			}));
			// Регистрируем отклик отпечатка приветствия клиента
			tls::coder::io::on(ctl, static_cast <tls::coder::fingerprint_callback_t> ([this](const tls::coder::id_t, const fingerprint::profile_t & profile) noexcept {
				/**
				 * Выполняем перехват ошибок
				 */
				try {
					// Текстовая печать профиля приветствия
					string text;
					// Если профиль напечатан
					if(fingerprint::print(profile, text)){
						// Запоминаем наличие GREASE в приветствии
						this->_grease.store(text.find("GREASE Used    : yes") != string::npos);
						// Запоминаем наличие запроса status_request в приветствии
						this->_statusRequest.store(text.find("status_request") != string::npos);
						// Запоминаем наличие расширения compress_certificate в приветствии
						this->_compressCertificate.store(text.find("compress_certificate") != string::npos);
					}
				/**
				 * Если возникает ошибка
				 */
				} catch(const exception &) {
					// Сбрасываем признаки отпечатка приветствия
					this->_grease.store(false);
					this->_statusRequest.store(false);
					this->_compressCertificate.store(false);
				}
			}));
			// Парсер HTTP/2 серверной стороны
			std::unique_ptr <proto::http::parser_http2_t> parser = std::make_unique <proto::http::parser_http2_t> (proto::http::direct_t::REQUEST);
			// Текущий идентификатор потока запроса
			uint32_t streamId = 0;
			// Метод текущего запроса
			proto::http::method_t method = proto::http::method_t::NONE;
			// Путь текущего запроса
			string path = "";
			// Значение authority текущего запроса
			string authority = "";
			// Тип содержимого текущего запроса
			string requestContentType = "";
			// Значение заголовка accept текущего запроса
			string accept = "";
			// Тело текущего запроса
			std::vector <uint8_t> body;
			// Регистрируем отдачу исходящих кадров HTTP/2 в TLS
			parser->on(proto::http::parser_http2_t::written_callback_t([&](const void * frame, const size_t size) noexcept -> size_t {
				// Если кадр HTTP/2 не зашифрован
				if(!tls::coder::io::encrypt(ctl, frame, size)){
					// Отмечаем отказ TLS
					failed = true;
					// Возвращаем нулевое число принятых октетов
					return 0;
				}
				// Возвращаем число принятых октетов
				return size;
			}));
			// Регистрируем провайдера заголовков запроса
			parser->on(proto::http::parser_http2_t::provider_callback_t([&](const uint32_t sid, const proto::http::provider_t * provider, const bool) noexcept -> bool {
				// Если провайдер запроса получен
				if((provider != nullptr) && (provider->direct == proto::http::direct_t::REQUEST)){
					// Запоминаем идентификатор потока запроса
					streamId = sid;
					// Запоминаем метод запроса
					method = static_cast <const proto::http::request_t *> (provider)->method;
					// Запоминаем путь запроса
					path = static_cast <const proto::http::request_t *> (provider)->uri;
					// Очищаем тело текущего запроса
					body.clear();
				}
				// Продолжаем разбор
				return true;
			}));
			// Регистрируем получение заголовков запроса
			parser->on(proto::http::parser_http2_t::header_callback_t([&](const uint32_t, const string_view name, const string_view value, const proto::http::parser_t::part_t part) noexcept -> bool {
				// Если получен заголовок заголовочной части запроса
				if(part == proto::http::parser_t::part_t::HEADERS){
					// Если получен псевдозаголовок authority
					if(fmk::compare(name, string_view(":authority")))
						// Запоминаем значение authority
						authority.assign(value.data(), value.size());
					// Если получен заголовок content-type
					else if(fmk::compare(name, string_view("content-type")))
						// Запоминаем тип содержимого запроса
						requestContentType.assign(value.data(), value.size());
					// Если получен заголовок accept
					else if(fmk::compare(name, string_view("accept")))
						// Запоминаем значение заголовка accept
						accept.assign(value.data(), value.size());
				}
				// Продолжаем разбор
				return true;
			}));
			// Регистрируем получение тела запроса
			parser->on(proto::http::parser_http2_t::data_callback_t([&](const uint32_t sid, const void * data, const size_t size, const bool endStream) noexcept -> bool {
				// Если фрагмент тела запроса не пустой
				if((data != nullptr) && (size > 0)){
					// Буфер фрагмента тела запроса
					const uint8_t * buffer = static_cast <const uint8_t *> (data);
					// Дописываем фрагмент тела запроса
					body.insert(body.end(), buffer, (buffer + size));
				}
				// Если запрос принят целиком
				if(endStream){
					// Учитываем принятый вопрос
					this->_received.fetch_add(1);
					// Если нужно пропустить первый запрос без ответа
					if(this->_ignore > 0){
						// Уменьшаем число пропускаемых запросов
						this->_ignore--;
						// Завершаем обработку запроса
						return true;
					}
					// Если включён отказ кадров GOAWAY — отказываем соединению вместо ответа
					if(this->_goaway){
						// Отправляем серверный кадр GOAWAY с завершением соединения
						parser->sendGoaway(proto::http::parser_http2_t::error_t::NO_ERROR, "stub goaway");
						// Завершаем обработку запроса
						return true;
					}
					// Если включён сброс потока — сбрасываем поток вместо ответа
					if(this->_rst){
						// Отправляем серверный сброс потока
						parser->sendRstStream(sid, proto::http::parser_http2_t::error_t::INTERNAL_ERROR);
						// Завершаем обработку запроса
						return true;
					}
					// Если сервер молчит — пропускаем ответ
					if(this->_silent)
						// Завершаем обработку запроса
						return true;
					// Если ответ следует задержать
					if(this->_delay > 0)
						// Ожидаем перед выдачей ответа
						std::this_thread::sleep_for(std::chrono::milliseconds(this->_delay));
					// Если за время ожидания сервер остановлен
					if(!this->_running.load())
						// Завершаем обработку запроса
						return true;
					// Строка DNS-запроса из тела HTTP-запроса
					const std::string query(reinterpret_cast <const char *> (body.data()), body.size());
					// Строим подставной DNS-ответ
					const std::string answer = __awh_doh_build_answer__(query);
					// Запоминаем параметры последнего принятого запроса
					this->_method = method;
					// Запоминаем путь последнего принятого запроса
					this->_path = path;
					// Запоминаем значение authority последнего принятого запроса
					this->_authority = authority;
					// Запоминаем тип содержимого последнего принятого запроса
					this->_requestContentType = requestContentType;
					// Запоминаем значение заголовка accept последнего принятого запроса
					this->_accept = accept;
					// Запоминаем тело последнего принятого запроса
					this->_body = body;
					// Если подставной ответ не построен — пропускаем
					if(answer.empty())
						// Завершаем обработку запроса
						return true;
					// Заголовки HTTP-ответа
					std::vector <proto::http::h2::hpack::field_t> response;
					// Дописываем код состояния HTTP-ответа
					response.emplace_back(":status", std::string(std::to_string(this->_status)));
					// Дописываем тип содержимого HTTP-ответа
					response.emplace_back("content-type", this->_contentType);
					// Дописываем длину тела HTTP-ответа
					response.emplace_back("content-length", std::string(std::to_string(answer.size())));
					// Отправляем заголовки HTTP-ответа
					parser->sendHeaders(sid, response, false);
					// Отправляем тело HTTP-ответа с завершением потока
					parser->sendData(sid, answer.data(), answer.size(), true);
				}
				// Продолжаем разбор
				return true;
			}));
			// Регистрируем ошибку парсера HTTP/2
			parser->on(proto::http::parser_http2_t::error_callback_t([&](const proto::http::parser_http2_t::error_t, const string_view) noexcept {
				// Отмечаем отказ TLS/HTTP-2
				failed = true;
			}));
			// Запускаем рукопожатие TLS
			tls::coder::io::handshake(ctl);
			// Сбрасываем накопленный шифротекст в сокет
			if(!outgoing.empty()){
				// Отправляем шифротекст в сокет
				sendAll(client, outgoing);
				// Очищаем исходящий шифротекст
				outgoing.clear();
			}
			// Буфер приёма шифротекста
			uint8_t buffer[4096];
			/**
			 * Обслуживаем соединение до закрытия или остановки сервера
			 */
			while(this->_running.load() && !failed){
				// Отправляем накопленный шифротекст
				if(!outgoing.empty()){
					// Отправляем шифротекст в сокет
					if(!sendAll(client, outgoing))
						// Прерываем обслуживание
						break;
					// Очищаем исходящий шифротекст
					outgoing.clear();
				}
				// Ожидаем поступления данных от клиента
				if(!waitReadable(client, 50))
					// Продолжаем ожидание
					continue;
				// Принимаем шифротекст от клиента
				const ssize_t received = ::recv(client, reinterpret_cast <char *> (buffer), sizeof(buffer), 0);
				// Если соединение закрыто или приём не удался
				if(received <= 0)
					// Прерываем обслуживание
					break;
				// Расшифровываем принятый шифротекст
				if(!tls::coder::io::decrypt(ctl, buffer, static_cast <size_t> (received)) && failed)
					// Прерываем обслуживание
					break;
				// Если рукопожатие завершено и признак ECH ещё не снят
				if(handshaked && !shroudedCaptured){
					// Запоминаем признак принятия ECH сервером
					this->_shrouded.store(tls::coder::ech::shrouded(ctl));
					// Отмечаем снятый признак принятия ECH
					shroudedCaptured = true;
				}
				// Если рукопожатие завершено и серверные SETTINGS ещё не отправлены
				if(handshaked && !settingsSent){
					// Отправляем серверные SETTINGS
					parser->sendPreface();
					// Отмечаем отправку серверных SETTINGS
					settingsSent = true;
				}
				// Если поступили расшифрованные байты HTTP/2
				if(!incoming.empty()){
					// Передаём байты парсеру HTTP/2
					parser->parse(incoming.data(), incoming.size());
					// Очищаем накопитель принятых байтов
					incoming.clear();
				}
			}
			// Снимаем отклик отпечатка приветствия клиента
			tls::coder::io::on(ctl, static_cast <tls::coder::fingerprint_callback_t> (nullptr));
			// Снимаем отклик состояния TLS
			tls::coder::io::on(ctl, static_cast <tls::coder::state_callback_t> (nullptr));
			// Снимаем отклик ошибки TLS
			tls::coder::io::on(ctl, static_cast <tls::coder::error_callback_t> (nullptr));
			// Снимаем отклик данных TLS
			tls::coder::io::on(ctl, static_cast <tls::coder::read_callback_t> (nullptr));
			// Удаляем транспортный контекст TLS
			tls::coder::io::destroy(ctl);
		}
		/**
		 * @brief Метод приёма соединений и обслуживания вопросов
		 *
		 */
		void run() noexcept {
			/**
			 * Принимаем соединения, пока сервер работает
			 */
			while(this->_running.load()){
				// Ожидаем готовности слушающего сокета
				if(!waitReadable(this->_fd, 50))
					// Продолжаем ожидание
					continue;
				// Принимаем очередное соединение
				const int32_t client = ::accept(this->_fd, nullptr, nullptr);
				// Если соединение не принято — продолжаем
				if(client < 0)
					// Переходим к следующему соединению
					continue;
				// Учитываем принятое соединение
				this->_connections.fetch_add(1);
				// Устанавливаем срок ожидания приёма
				::setReceiveTimeout(client, 50);
				// Обслуживаем соединение
				this->handle(client);
				// Закрываем принятое соединение
				::closesocket(client);
			}
		}
	public:
		/**
		 * @brief Метод получения порта сервера
		 *
		 * @return порт прослушивания сервера
		 *
		 */
		uint16_t port() const noexcept {
			// Возвращаем порт прослушивания сервера
			return this->_port;
		}
		/**
		 * @brief Метод получения числа принятых вопросов
		 *
		 * @return число принятых вопросов
		 *
		 */
		uint32_t received() const noexcept {
			// Возвращаем число принятых вопросов
			return this->_received.load();
		}
		/**
		 * @brief Метод получения числа принятых соединений
		 *
		 * @return число принятых соединений
		 *
		 */
		uint32_t connections() const noexcept {
			// Возвращаем число принятых соединений
			return this->_connections.load();
		}
		/**
		 * @brief Метод получения перечня конфигураций ECH сервера
		 *
		 * @return перечень конфигураций ECH сервера
		 *
		 */
		const std::vector <uint8_t> & echConfig() const noexcept {
			// Возвращаем перечень конфигураций ECH сервера
			return this->_echConfig;
		}
		/**
		 * @brief Метод получения признака принятия ECH сервером
		 *
		 * @return признак принятия ECH сервером
		 *
		 */
		bool shrouded() const noexcept {
			// Возвращаем признак принятия ECH сервером
			return this->_shrouded.load();
		}
		/**
		 * @brief Метод получения признака наличия GREASE в приветствии клиента
		 *
		 * @return признак наличия GREASE в приветствии клиента
		 *
		 */
		bool grease() const noexcept {
			// Возвращаем признак наличия GREASE в приветствии клиента
			return this->_grease.load();
		}
		/**
		 * @brief Метод получения признака запроса status_request в приветствии клиента
		 *
		 * @return признак запроса status_request в приветствии клиента
		 *
		 */
		bool statusRequest() const noexcept {
			// Возвращаем признак запроса status_request в приветствии клиента
			return this->_statusRequest.load();
		}
		/**
		 * @brief Метод получения признака предложения сжатия сертификата
		 *
		 * @return признак предложения сжатия сертификата
		 *
		 */
		bool compressCertificate() const noexcept {
			// Возвращаем признак предложения сжатия сертификата
			return this->_compressCertificate.load();
		}
		/**
		 * @brief Метод получения пути последнего принятого запроса
		 *
		 * @return путь последнего принятого запроса
		 *
		 */
		const std::string & path() const noexcept {
			// Возвращаем путь последнего принятого запроса
			return this->_path;
		}
		/**
		 * @brief Метод получения значения authority последнего принятого запроса
		 *
		 * @return значение authority последнего принятого запроса
		 *
		 */
		const std::string & authority() const noexcept {
			// Возвращаем значение authority последнего принятого запроса
			return this->_authority;
		}
		/**
		 * @brief Метод получения типа содержимого последнего принятого запроса
		 *
		 * @return тип содержимого последнего принятого запроса
		 *
		 */
		const std::string & requestContentType() const noexcept {
			// Возвращаем тип содержимого последнего принятого запроса
			return this->_requestContentType;
		}
		/**
		 * @brief Метод получения значения заголовка accept последнего принятого запроса
		 *
		 * @return значение заголовка accept последнего принятого запроса
		 *
		 */
		const std::string & accept() const noexcept {
			// Возвращаем значение заголовка accept последнего принятого запроса
			return this->_accept;
		}
		/**
		 * @brief Метод получения метода последнего принятого запроса
		 *
		 * @return метод последнего принятого запроса
		 *
		 */
		proto::http::method_t method() const noexcept {
			// Возвращаем метод последнего принятого запроса
			return this->_method;
		}
		/**
		 * @brief Метод получения тела последнего принятого запроса
		 *
		 * @return тело последнего принятого запроса
		 *
		 */
		const std::vector <uint8_t> & body() const noexcept {
			// Возвращаем тело последнего принятого запроса
			return this->_body;
		}
	public:
		/**
		 * @brief Метод включения поддержки ECH на сервере
		 *
		 * @param enabled признак включения поддержки ECH
		 *
		 */
		void enableEch(const bool enabled) noexcept {
			// Запоминаем признак включения поддержки ECH
			this->_withEch = enabled;
		}
		/**
		 * @brief Метод установки алгоритмов сжатия цепочки сертификатов
		 *
		 * @param methods список алгоритмов сжатия цепочки сертификатов
		 *
		 */
		void compressors(const std::vector <awh::compressor::method_t> & methods) noexcept {
			// Запоминаем алгоритмы сжатия цепочки сертификатов
			this->_compressors = methods;
		}
		/**
		 * @brief Метод установки готового ответа OCSP для сшивки
		 *
		 * @param response запись ответа OCSP
		 *
		 */
		void staple(const std::vector <uint8_t> & response) noexcept {
			// Запоминаем ответ OCSP для сшивки
			this->_staple = response;
		}
		/**
		 * @brief Метод установки кода состояния HTTP-ответа
		 *
		 * @param status код состояния HTTP-ответа
		 *
		 */
		void status(const uint16_t status) noexcept {
			// Запоминаем код состояния HTTP-ответа
			this->_status = status;
		}
		/**
		 * @brief Метод установки типа содержимого HTTP-ответа
		 *
		 * @param contentType тип содержимого HTTP-ответа
		 *
		 */
		void contentType(const std::string & contentType) noexcept {
			// Запоминаем тип содержимого HTTP-ответа
			this->_contentType = contentType;
		}
		/**
		 * @brief Метод установки числа первых запросов без ответа
		 *
		 * @param count число первых запросов без ответа
		 *
		 */
		void ignoreFirst(const uint32_t count) noexcept {
			// Запоминаем число первых запросов без ответа
			this->_ignore = count;
		}
		/**
		 * @brief Метод включения отказа соединением кадром GOAWAY
		 *
		 * @param enabled признак отказа кадром GOAWAY вместо ответа
		 *
		 */
		void goaway(const bool enabled) noexcept {
			// Запоминаем признак отказа кадром GOAWAY
			this->_goaway = enabled;
		}
		/**
		 * @brief Метод включения сброса потока кадром RST_STREAM
		 *
		 * @param enabled признак сброса потока кадром RST_STREAM вместо ответа
		 *
		 */
		void rstStream(const bool enabled) noexcept {
			// Запоминаем признак сброса потока кадром RST_STREAM
			this->_rst = enabled;
		}
	public:
		/**
		 * @brief Метод запуска сервера
		 *
		 * @param delay  задержка ответа в миллисекундах
		 * @param silent признак молчания сервера
		 * @return       результат запуска сервера
		 *
		 */
		bool start(const uint32_t delay, const bool silent) noexcept {
			// Запоминаем задержку ответа
			this->_delay = delay;
			// Запоминаем признак молчания
			this->_silent = silent;
			// Создаём потоковый сокет сервера
			this->_fd = ::socket(AF_INET, SOCK_STREAM, 0);
			// Если сокет не создан
			if(this->_fd < 0)
				// Возвращаем отказ
				return false;
			// Адрес прослушивания сервера
			struct sockaddr_in addr{};
			// Устанавливаем семейство адреса
			addr.sin_family = AF_INET;
			// Устанавливаем адрес устройства петли
			addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
			// Порт выбирается системой
			addr.sin_port = 0;
			// Привязываем сокет к адресу
			if(::bind(this->_fd, reinterpret_cast <struct sockaddr *> (&addr), sizeof(addr)) < 0){
				// Закрываем сокет
				::closesocket(this->_fd);
				// Сбрасываем дескриптор
				this->_fd = -1;
				// Возвращаем отказ
				return false;
			}
			// Размер адреса сокета
			socklen_t length = sizeof(addr);
			// Получаем выбранный системой порт
			if(::getsockname(this->_fd, reinterpret_cast <struct sockaddr *> (&addr), &length) < 0){
				// Закрываем сокет
				::closesocket(this->_fd);
				// Сбрасываем дескриптор
				this->_fd = -1;
				// Возвращаем отказ
				return false;
			}
			// Запоминаем выбранный порт
			this->_port = ntohs(addr.sin_port);
			// Переводим сокет в режим прослушивания
			if(::listen(this->_fd, 4) < 0){
				// Закрываем сокет
				::closesocket(this->_fd);
				// Сбрасываем дескриптор
				this->_fd = -1;
				// Возвращаем отказ
				return false;
			}
			// Создаём шаблон контекста безопасности сервера
			this->_cts = tls::coder::io::context(event::node_t::SERVER, event::protocol_t::TCP);
			// Если шаблон контекста безопасности не создан
			if(this->_cts == 0){
				// Закрываем сокет
				::closesocket(this->_fd);
				// Сбрасываем дескриптор
				this->_fd = -1;
				// Возвращаем отказ
				return false;
			}
			// Устанавливаем сертификат сервера
			tls::coder::certificate::set(this->_cts, this->_certificate);
			// Устанавливаем приватный ключ сервера
			tls::coder::certificate::privateKey(this->_cts, this->_privateKey);
			// Отключаем требование клиентского сертификата
			tls::coder::sni::validate(this->_cts, false);
			// Устанавливаем публичное имя сервера для конфигурации ECH
			tls::coder::sni::set(this->_cts, std::string("localhost"));
			// Устанавливаем прикладной протокол HTTP/2
			tls::coder::alpn::set(this->_cts, {tls::coder::alpn_t{0, "h2"}});
			// Если заданы алгоритмы сжатия цепочки сертификатов
			if(!this->_compressors.empty())
				// Устанавливаем алгоритмы сжатия цепочки сертификатов
				tls::coder::compressors::set(this->_cts, this->_compressors);
			// Если включена поддержка ECH
			if(this->_withEch){
				// Генерируем конфигурацию ECH сервера
				if(!tls::coder::ech::set(this->_cts, {})){
					// Удаляем шаблон контекста безопасности
					tls::coder::io::destroy(this->_cts);
					// Сбрасываем шаблон контекста безопасности
					this->_cts = 0;
					// Закрываем сокет
					::closesocket(this->_fd);
					// Сбрасываем дескриптор
					this->_fd = -1;
					// Возвращаем отказ
					return false;
				}
				// Получаем публичный перечень конфигураций ECH
				this->_echConfig = tls::coder::ech::get(this->_cts);
			}
			// Отмечаем работу сервера
			this->_running.store(true);
			// Запускаем нить приёма соединений
			this->_thread = std::thread(&DOHStubServer::run, this);
			// Возвращаем успешный запуск
			return true;
		}
		/**
		 * @brief Метод остановки сервера
		 *
		 */
		void stop() noexcept {
			// Если сервер уже остановлен
			if(!this->_running.load() && !this->_thread.joinable())
				// Выходим из остановки
				return;
			// Снимаем признак работы сервера
			this->_running.store(false);
			// Ожидаем завершения нити сервера
			if(this->_thread.joinable())
				// Соединяем нить сервера
				this->_thread.join();
			// Если сокет заведён
			if(this->_fd >= 0){
				// Закрываем сокет
				::closesocket(this->_fd);
				// Сбрасываем дескриптор
				this->_fd = -1;
			}
			// Если шаблон контекста безопасности заведён
			if(this->_cts > 0){
				// Удаляем шаблон контекста безопасности
				tls::coder::io::destroy(this->_cts);
				// Сбрасываем шаблон контекста безопасности
				this->_cts = 0;
			}
		}
	public:
		/**
		 * @brief Конструктор класса "DOHStubServer"
		 *
		 * @param certificate путь к файлу сертификата сервера
		 * @param privateKey  путь к файлу приватного ключа сервера
		 *
		 */
		explicit DOHStubServer(const std::string & certificate, const std::string & privateKey) noexcept :
		 _fd(-1), _port(0), _cts(0), _certificate(certificate), _privateKey(privateKey),
		 _delay(0), _ignore(0), _silent(false), _goaway(false), _rst(false), _withEch(false),
		 _status(200), _contentType("application/dns-message"),
		 _method(proto::http::method_t::NONE),
		 _running(false), _received(0), _connections(0),
		 _shrouded(false), _grease(false), _statusRequest(false),
		 _compressCertificate(false) {}
		/**
		 * @brief Деструктор класса "DOHStubServer"
		 *
		 */
		~DOHStubServer() noexcept {
			// Останавливаем сервер
			this->stop();
		}
};

/**
 * @brief Класс фикстуры проверок DoH
 *
 */
class DOHUnitFixture : public DNSUnitFixture {
	protected:
		// Путь к файлу сертификата тестового узла
		std::string _certificate;
		// Путь к файлу приватного ключа тестового узла
		std::string _privateKey;
	public:
		/**
		 * @brief Метод настройки тестового окружения
		 *
		 */
		void SetUp() override {
			// Формируем уникальную основу пути временных файлов
			const std::string base = (__awh_doh_directory__() + "/awh-doh-" + std::to_string(reinterpret_cast <uintptr_t> (this)));
			// Устанавливаем путь к файлу сертификата
			this->_certificate = (base + ".crt");
			// Устанавливаем путь к файлу приватного ключа
			this->_privateKey = (base + ".key");
			// Записываем сертификат и приватный ключ
			ASSERT_TRUE(__awh_doh_store__(this->_certificate, std::string(testCertificate())));
			// Записываем приватный ключ
			ASSERT_TRUE(__awh_doh_store__(this->_privateKey, std::string(testPrivateKey())));
		}
		/**
		 * @brief Метод очистки тестового окружения
		 *
		 */
		void TearDown() override {
			// Удаляем файл сертификата
			::remove(this->_certificate.c_str());
			// Удаляем файл приватного ключа
			::remove(this->_privateKey.c_str());
		}
	protected:
		/**
		 * @brief Метод настройки резолвера на подставной DoH-сервер
		 *
		 * @param dns    объект DNS-резолвера
		 * @param server подставной DoH-сервер
		 * @param delay  срок ожидания ответа в миллисекундах
		 * @param count  число попыток обращения к серверу
		 * @param host   имя сервера для SNI и проверки сертификата
		 *
		 */
		void setupDoh(awh::unit::dns_t & dns, const DOHStubServer & server, const uint32_t delay, const uint8_t count, const std::string & host = "localhost") const noexcept {
			// Устанавливаем порт подставного сервера
			dns.setTargetPort(server.port());
			// Устанавливаем срок ожидания ответа
			dns.setTimeout(delay);
			// Устанавливаем число попыток обращения
			dns.setAttempts(count);
			// Устанавливаем адрес подставного сервера
			dns.setServers(awh::event::family_t::IPV4, {"127.0.0.1"});
			// Устанавливаем имя сервера для SNI и проверки сертификата
			dns.setServerName(host);
			// Устанавливаем файл доверенных центров
			dns.setCAFile(this->_certificate);
			// Оставляем одно соединение в пуле
			dns.init(awh::event::family_t::IPV4, 1);
			// Включаем протокол DoH
			dns.setProtocol(awh::unit::dns_t::protocol_t::DOH);
		}
	protected:
		/**
		 * @brief Структура итога проверки защищённого разрешения
		 *
		 */
		typedef struct DohOutcome {
			// Итог разрешения доменного имени
			outcome_t outcome;
			// Признак полученной ошибки резолвера
			bool errored;
			// Описание полученной ошибки резолвера
			std::string description;
			// Число успешно разрешённых доменных имён
			uint32_t resolved;
			/**
			 * @brief Конструктор структуры "DohOutcome"
			 *
			 */
			DohOutcome() noexcept :
			 outcome(), errored(false), description{""}, resolved(0) {}
		} doh_outcome_t;
	protected:
		/**
		 * @brief Метод разрешения доменных имён через настроенный резолвер
		 *
		 * @param dns     объект DNS-резолвера
		 * @param domains доменные имена для последовательного разрешения
		 * @param timeout сторожевой таймаут в миллисекундах
		 * @return        итог разрешения доменных имён
		 *
		 */
		doh_outcome_t resolveDoh(awh::unit::dns_t & dns, const std::vector <std::string> & domains, const uint32_t timeout = TEST_DELAY * 10) const noexcept {
			// Итог разрешения доменных имён
			doh_outcome_t result;
			// Таймер завершения проверки
			awh::unit::timer_t timer;
			// Заводим таймер остановки
			const awh::event::id_t tid = timer.timeout(timeout);
			// Регистрируем отклик получения адреса
			dns.on <void (const awh::unit::dns_t::id_t, const awh::event::family_t, const std::string &, const awh::net::addr_t *)> (
				"address", [&dns, &timer, &result, &domains](const awh::unit::dns_t::id_t, const awh::event::family_t, const std::string & resolvedDomain, const awh::net::addr_t * ip) noexcept -> void {
					// Учитываем успешно разрешённое доменное имя
					result.resolved++;
					// Запоминаем успешный результат
					result.outcome.resolved = true;
					// Запоминаем доменное имя
					result.outcome.domain = resolvedDomain;
					// Если адрес получен
					if(ip != nullptr){
						// Объект работы с сетевыми адресами
						awh::net_addr_t addr;
						// Устанавливаем полученный адрес
						addr.source(ip);
						// Запоминаем строковый адрес
						result.outcome.address = static_cast <std::string> (addr);
					}
					// Если остались доменные имена для разрешения
					if(result.resolved < domains.size())
						// Разрешаем следующее доменное имя
						dns.resolve(dns.issue(), awh::event::family_t::IPV4, domains[result.resolved]);
					// Иначе завершаем проверку
					else {
						// Останавливаем таймер
						timer.stop();
						// Останавливаем резолвер
						dns.stop();
					}
				}, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3, std::placeholders::_4
			);
			// Регистрируем отклик отказа разрешения
			dns.on <void (const awh::unit::dns_t::id_t, const awh::unit::dns_t::record_t, const std::string &)> (
				"failure", [&dns, &timer, &result](const awh::unit::dns_t::id_t, const awh::unit::dns_t::record_t, const std::string &) noexcept -> void {
					// Запоминаем отказ разрешения
					result.outcome.failed = true;
					// Останавливаем таймер
					timer.stop();
					// Останавливаем резолвер
					dns.stop();
				}, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3
			);
			// Регистрируем отклик исчерпания числа попыток
			dns.on <void (const awh::unit::dns_t::id_t, const std::string &, const uint8_t)> (
				"attempts", [&result](const awh::unit::dns_t::id_t, const std::string &, const uint8_t attempts) noexcept -> void {
					// Запоминаем число выполненных попыток
					result.outcome.attempts = attempts;
				}, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3
			);
			// Регистрируем отклик ошибки резолвера
			dns.on <void (const awh::event::id_t, const awh::event::error_t, const std::string &)> (
				"error", [&result](const awh::event::id_t, const awh::event::error_t, const std::string & description) noexcept -> void {
					// Запоминаем признак полученной ошибки
					result.errored = true;
					// Запоминаем описание полученной ошибки
					result.description = description;
				}, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3
			);
			// Запускаем разрешение при запуске резолвера
			dns.on <void (const awh::event::status_t)> (
				"status", [&dns, &domains](const awh::event::status_t status) noexcept -> void {
					// Если резолвер запущен и список доменов не пуст
					if((status == awh::event::status_t::LAUNCHED) && !domains.empty())
						// Разрешаем первое доменное имя
						dns.resolve(dns.issue(), awh::event::family_t::IPV4, domains.front());
				}, std::placeholders::_1
			);
			// Останавливаем резолвер по таймеру
			timer.on <void (const awh::event::id_t)> (tid, [&dns, &timer](const awh::event::id_t) noexcept -> void {
				// Останавливаем таймер
				timer.stop();
				// Останавливаем резолвер
				dns.stop();
			}, std::placeholders::_1);
			// Запускаем резолвер
			dns.start();
			// Возвращаем итог разрешения доменных имён
			return result;
		}
};

/**
 * @brief Проверка отправки POST-запроса DNS over HTTPS и приёма ответа
 *
 */
TEST_F(DOHUnitFixture, DohPostAnswerAccepted) {
	// Создаём подставной DoH-сервер
	DOHStubServer server(this->_certificate, this->_privateKey);
	// Запускаем сервер, отвечающий сразу
	ASSERT_TRUE(server.start(0, false));
	// Создаём резолвер
	awh::unit::dns_t dns(awh::event::family_t::IPV4);
	// Настраиваем резолвер на подставной сервер
	this->setupDoh(dns, server, TEST_DELAY, 1);
	// Разрешаем доменное имя
	const doh_outcome_t result = this->resolveDoh(dns, {POST_DOMAIN});
	// Останавливаем подставной сервер
	server.stop();
	// Проверяем успешное разрешение
	ASSERT_TRUE(result.outcome.resolved);
	// Проверяем число разрешённых доменных имён
	ASSERT_EQ(result.resolved, static_cast <uint32_t> (1));
	// Проверяем отсутствие отказа
	ASSERT_FALSE(result.outcome.failed);
	// Проверяем полученный адрес
	ASSERT_EQ(result.outcome.address, "192.0.2.77");
	// Проверяем метод POST
	ASSERT_EQ(server.method(), awh::proto::http::method_t::POST);
	// Проверяем путь запроса
	ASSERT_EQ(server.path(), "/dns-query");
	// Проверяем значение псевдозаголовка authority
	ASSERT_EQ(server.authority(), ("localhost:" + std::to_string(server.port())));
	// Проверяем тип содержимого запроса
	ASSERT_EQ(server.requestContentType(), "application/dns-message");
	// Проверяем значение заголовка accept
	ASSERT_EQ(server.accept(), "application/dns-message");
	// Проверяем непустое тело DNS-запроса
	ASSERT_FALSE(server.body().empty());
	// Проверяем, что тело запроса является DNS-сообщением
	ASSERT_GE(server.body().size(), static_cast <size_t> (12));
	// Проверяем, что вопрос дошёл до сервера
	ASSERT_GE(server.received(), static_cast <uint32_t> (1));
}

/**
 * @brief Проверка повторного использования HTTP/2-соединения двумя запросами
 *
 */
TEST_F(DOHUnitFixture, DohConnectionReused) {
	// Создаём подставной DoH-сервер
	DOHStubServer server(this->_certificate, this->_privateKey);
	// Запускаем сервер, отвечающий сразу
	ASSERT_TRUE(server.start(0, false));
	// Создаём резолвер
	awh::unit::dns_t dns(awh::event::family_t::IPV4);
	// Настраиваем резолвер на подставной сервер
	this->setupDoh(dns, server, TEST_DELAY, 1);
	// Разрешаем два доменных имени последовательно
	const doh_outcome_t result = this->resolveDoh(dns, {REUSE_FIRST_DOMAIN, REUSE_DOMAIN});
	// Останавливаем подставной сервер
	server.stop();
	// Проверяем оба полученных ответа
	ASSERT_EQ(result.resolved, static_cast <uint32_t> (2));
	// Проверяем отсутствие отказа
	ASSERT_FALSE(result.outcome.failed);
	// Проверяем число принятых вопросов
	ASSERT_EQ(server.received(), static_cast <uint32_t> (2));
	// Проверяем повторное использование одного соединения
	ASSERT_EQ(server.connections(), static_cast <uint32_t> (1));
}

/**
 * @brief Проверка отказа при ответе сервера с кодом состояния не 200
 *
 */
TEST_F(DOHUnitFixture, DohNonSuccessStatusRejected) {
	// Создаём подставной DoH-сервер
	DOHStubServer server(this->_certificate, this->_privateKey);
	// Устанавливаем код состояния ответа 503
	server.status(503);
	// Запускаем сервер, отвечающий сразу
	ASSERT_TRUE(server.start(0, false));
	// Создаём резолвер
	awh::unit::dns_t dns(awh::event::family_t::IPV4);
	// Настраиваем резолвер на подставной сервер
	this->setupDoh(dns, server, TEST_DELAY, 1);
	// Разрешаем доменное имя
	const doh_outcome_t result = this->resolveDoh(dns, {STATUS_DOMAIN});
	// Останавливаем подставной сервер
	server.stop();
	// Проверяем отсутствие полученного адреса
	ASSERT_FALSE(result.outcome.resolved);
	// Проверяем отказ разрешения
	ASSERT_TRUE(result.outcome.failed);
	// Проверяем наличие ошибки резолвера
	ASSERT_TRUE(result.errored);
	// Проверяем упоминание кода состояния в описании ошибки
	ASSERT_NE(result.description.find("503"), std::string::npos);
}

/**
 * @brief Проверка отказа при неверном типе содержимого ответа DoH
 *
 */
TEST_F(DOHUnitFixture, DohWrongContentTypeRejected) {
	// Создаём подставной DoH-сервер
	DOHStubServer server(this->_certificate, this->_privateKey);
	// Устанавливаем неверный тип содержимого ответа
	server.contentType("application/octet-stream");
	// Запускаем сервер, отвечающий сразу
	ASSERT_TRUE(server.start(0, false));
	// Создаём резолвер
	awh::unit::dns_t dns(awh::event::family_t::IPV4);
	// Настраиваем резолвер на подставной сервер
	this->setupDoh(dns, server, TEST_DELAY, 1);
	// Разрешаем доменное имя
	const doh_outcome_t result = this->resolveDoh(dns, {CONTENT_DOMAIN});
	// Останавливаем подставной сервер
	server.stop();
	// Проверяем отсутствие полученного адреса
	ASSERT_FALSE(result.outcome.resolved);
	// Проверяем отказ разрешения
	ASSERT_TRUE(result.outcome.failed);
	// Проверяем наличие ошибки резолвера
	ASSERT_TRUE(result.errored);
	// Проверяем упоминание типа содержимого в описании ошибки
	ASSERT_NE(result.description.find("content-type"), std::string::npos);
}

/**
 * @brief Проверка повтора запроса и переподключения после таймаута DoH
 *
 */
TEST_F(DOHUnitFixture, DohTimeoutRetryReconnects) {
	// Создаём подставной DoH-сервер
	DOHStubServer server(this->_certificate, this->_privateKey);
	// Пропускаем первый запрос без ответа
	server.ignoreFirst(1);
	// Запускаем сервер, отвечающий сразу
	ASSERT_TRUE(server.start(0, false));
	// Создаём резолвер
	awh::unit::dns_t dns(awh::event::family_t::IPV4);
	// Настраиваем резолвер на подставной сервер с двумя попытками
	this->setupDoh(dns, server, TEST_DELAY, 2);
	// Разрешаем доменное имя
	const doh_outcome_t result = this->resolveDoh(dns, {RETRY_DOMAIN});
	// Останавливаем подставной сервер
	server.stop();
	// Проверяем успешное разрешение после повтора
	ASSERT_TRUE(result.outcome.resolved) << "failed=" << result.outcome.failed << " errored=" << result.errored << " error=" << result.description << " received=" << server.received() << " connections=" << server.connections();
	// Проверяем отсутствие отказа
	ASSERT_FALSE(result.outcome.failed);
	// Проверяем число принятых вопросов
	ASSERT_GE(server.received(), static_cast <uint32_t> (2));
	// Проверяем переподключение после таймаута
	ASSERT_GE(server.connections(), static_cast <uint32_t> (2));
}

/**
 * @brief Проверка отказа при неверном сертификате DoH-сервера
 *
 */
TEST_F(DOHUnitFixture, DohInvalidCertificateRejected) {
	// Создаём подставной DoH-сервер
	DOHStubServer server(this->_certificate, this->_privateKey);
	// Запускаем сервер, отвечающий сразу
	ASSERT_TRUE(server.start(0, false));
	// Создаём резолвер
	awh::unit::dns_t dns(awh::event::family_t::IPV4);
	// Настраиваем резолвер на имя, отсутствующее в сертификате
	this->setupDoh(dns, server, TEST_DELAY, 1, "wrong.example");
	// Разрешаем доменное имя
	const doh_outcome_t result = this->resolveDoh(dns, {INVALID_DOMAIN});
	// Останавливаем подставной сервер
	server.stop();
	// Проверяем отсутствие полученного адреса
	ASSERT_FALSE(result.outcome.resolved);
	// Проверяем отказ разрешения
	ASSERT_TRUE(result.outcome.failed);
}

/**
 * @brief Проверка работы DoH через TLS с включёнными опциями маскировки
 *
 */
TEST_F(DOHUnitFixture, DohMaskingHandshakeTest) {
	// Создаём подставной DoH-сервер
	DOHStubServer server(this->_certificate, this->_privateKey);
	// Включаем поддержку ECH на сервере
	server.enableEch(true);
	// Разрешаем сжатие цепочки сертификатов на сервере
	server.compressors({awh::compressor::method_t::ZLIB, awh::compressor::method_t::ZSTD});
	// Запускаем сервер, отвечающий сразу
	ASSERT_TRUE(server.start(0, false));
	// Проверяем, что перечень конфигураций ECH выработан
	ASSERT_FALSE(server.echConfig().empty());
	// Создаём резолвер
	awh::unit::dns_t dns(awh::event::family_t::IPV4);
	// Устанавливаем пользовательский путь HTTP-ресурса
	dns.setPath(CUSTOM_PATH);
	// Включаем GREASE-значения
	dns.setGrease(true);
	// Включаем сжатие цепочки сертификатов
	dns.setCertificateCompression({awh::compressor::method_t::ZLIB, awh::compressor::method_t::ZSTD});
	// Включаем запрос и проверку OCSP-сшивки
	dns.setOCSPStapling(true);
	// Передаём резолверу конфигурацию ECH сервера
	dns.setECH(server.echConfig());
	// Настраиваем резолвер на подставной сервер
	this->setupDoh(dns, server, TEST_DELAY, 1);
	// Разрешаем доменное имя
	const doh_outcome_t result = this->resolveDoh(dns, {MASKING_DOMAIN});
	// Останавливаем подставной сервер
	server.stop();
	// Проверяем успешное разрешение
	ASSERT_TRUE(result.outcome.resolved) << "failed=" << result.outcome.failed << " errored=" << result.errored << " error=" << result.description;
	// Проверяем отсутствие отказа
	ASSERT_FALSE(result.outcome.failed);
	// Проверяем применение пользовательского пути запроса
	ASSERT_EQ(server.path(), CUSTOM_PATH);
	// Проверяем наличие GREASE в приветствии клиента
	ASSERT_TRUE(server.grease());
	// Проверяем наличие запроса status_request в приветствии клиента
	ASSERT_TRUE(server.statusRequest());
	// Проверяем наличие расширения сжатия сертификата в приветствии клиента
	ASSERT_TRUE(server.compressCertificate());
	// Проверяем, что ECH принят сервером
	ASSERT_TRUE(server.shrouded());
}

/**
 * @brief Проверка отказа DoH без имени сервера
 *
 * @details Резолвер DoH без заданного имени сервера обязан завершаться
 *          отказом разрешения с ошибкой, а не зависанием: отправка без
 *          конфигурации обязана планировать отказ соединения
 *
 */
TEST_F(DOHUnitFixture, DohWithoutServerNameRefused) {
	// Создаём подставной DoH-сервер
	DOHStubServer server(this->_certificate, this->_privateKey);
	// Запускаем сервер, отвечающий сразу
	ASSERT_TRUE(server.start(0, false));
	// Создаём резолвер
	awh::unit::dns_t dns(awh::event::family_t::IPV4);
	// Настраиваем резолвер на подставной сервер
	this->setupDoh(dns, server, TEST_DELAY, 1);
	// Снимаем имя сервера: конфигурация DoH неполна без него
	dns.setServerName("");
	// Разрешаем доменное имя, отсутствующее в кэше резолвера: иначе адрес
	// придёт из кэша предшествующих проверок раньше отправки без имени сервера
	const doh_outcome_t result = this->resolveDoh(dns, {"doh-noname.test"});
	// Останавливаем подставной сервер
	server.stop();
	// Проверяем отсутствие полученного адреса без имени сервера
	ASSERT_FALSE(result.outcome.resolved);
	// Проверяем завершение отказом либо ошибкой без зависания
	ASSERT_TRUE(result.outcome.failed || result.errored) << "no refusal without server name";
}

/**
 * @brief Проверка DoH с пустым доменным именем
 *
 * @details Разрешение пустого доменного имени обязано завершаться без
 *          полученного адреса и без зависания
 *
 */
TEST_F(DOHUnitFixture, DohEmptyDomainRefused) {
	// Создаём подставной DoH-сервер
	DOHStubServer server(this->_certificate, this->_privateKey);
	// Запускаем сервер, отвечающий сразу
	ASSERT_TRUE(server.start(0, false));
	// Создаём резолвер
	awh::unit::dns_t dns(awh::event::family_t::IPV4);
	// Настраиваем резолвер на подставной сервер
	this->setupDoh(dns, server, TEST_DELAY, 1);
	// Разрешаем пустое доменное имя
	const doh_outcome_t result = this->resolveDoh(dns, {""});
	// Останавливаем подставной сервер
	server.stop();
	// Проверяем отсутствие полученного адреса по пустому имени
	ASSERT_FALSE(result.outcome.resolved);
}

/**
 * @brief Проверка DoH с пустым путём запроса
 *
 * @details Пустой путь DoH обязан завершаться без полученного адреса
 *          либо с адресом по умолчанию пути, без зависания обмена
 *
 */
TEST_F(DOHUnitFixture, DohEmptyPathResolve) {
	// Создаём подставной DoH-сервер
	DOHStubServer server(this->_certificate, this->_privateKey);
	// Запускаем сервер, отвечающий сразу
	ASSERT_TRUE(server.start(0, false));
	// Создаём резолвер
	awh::unit::dns_t dns(awh::event::family_t::IPV4);
	// Настраиваем резолвер на подставной сервер
	this->setupDoh(dns, server, TEST_DELAY, 1);
	// Снимаем путь DoH пустой строкой: обязано быть безопасным
	dns.setPath("");
	// Разрешаем доменное имя с пустым путём
	const doh_outcome_t result = this->resolveDoh(dns, {POST_DOMAIN});
	// Останавливаем подставной сервер
	server.stop();
	// Проверяем завершение обмена без зависания: адрес либо отказ
	ASSERT_TRUE(result.outcome.resolved || result.outcome.failed || result.errored) << "no outcome with empty DoH path";
}

/**
 * @brief Проверка отказа активного запроса DoH кадром GOAWAY сервера
 *
 * @details Кадр GOAWAY при активном потоке запроса обязан завершать
 *          разрешение отказом с ошибкой, а не зависанием обмена
 *
 */
TEST_F(DOHUnitFixture, DohGoawayRefusesActiveRequest) {
	// Создаём подставной DoH-сервер
	DOHStubServer server(this->_certificate, this->_privateKey);
	// Включаем отказ соединением кадром GOAWAY вместо ответа
	server.goaway(true);
	// Запускаем сервер, отвечающий сразу
	ASSERT_TRUE(server.start(0, false));
	// Создаём резолвер
	awh::unit::dns_t dns(awh::event::family_t::IPV4);
	// Настраиваем резолвер на подставной сервер
	this->setupDoh(dns, server, TEST_DELAY, 1);
	// Разрешаем доменное имя
	const doh_outcome_t result = this->resolveDoh(dns, {GOAWAY_DOMAIN});
	// Останавливаем подставной сервер
	server.stop();
	// Проверяем отсутствие полученного адреса при GOAWAY
	ASSERT_FALSE(result.outcome.resolved);
	// Проверяем отказ разрешения при GOAWAY
	ASSERT_TRUE(result.outcome.failed);
	// Проверяем упоминание GOAWAY в описании ошибки
	ASSERT_NE(result.description.find("GOAWAY"), std::string::npos) << result.description;
}

/**
 * @brief Проверка отказа активного запроса DoH сбросом потока RST_STREAM
 *
 * @details Кадр RST_STREAM активного потока обязан завершать разрешение
 *          отказом либо ошибкой, а не зависанием обмена
 *
 */
TEST_F(DOHUnitFixture, DohRstStreamRefusesActiveRequest) {
	// Создаём подставной DoH-сервер
	DOHStubServer server(this->_certificate, this->_privateKey);
	// Включаем сброс потока кадром RST_STREAM вместо ответа
	server.rstStream(true);
	// Запускаем сервер, отвечающий сразу
	ASSERT_TRUE(server.start(0, false));
	// Создаём резолвер
	awh::unit::dns_t dns(awh::event::family_t::IPV4);
	// Настраиваем резолвер на подставной сервер
	this->setupDoh(dns, server, TEST_DELAY, 1);
	// Разрешаем доменное имя
	const doh_outcome_t result = this->resolveDoh(dns, {RST_DOMAIN});
	// Останавливаем подставной сервер
	server.stop();
	// Проверяем отсутствие полученного адреса при сбросе потока
	ASSERT_FALSE(result.outcome.resolved);
	// Проверяем завершение отказом либо ошибкой при сбросе потока
	ASSERT_TRUE(result.outcome.failed || result.errored) << "no refusal on RST_STREAM";
}

/**
 * Возвращаем макросы, снятые перед проверками выше
 */
#include "../../../include/sys/macro/restore.hpp"

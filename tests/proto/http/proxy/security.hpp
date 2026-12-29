/**
 * @file security.hpp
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
 * @brief Общие средства тестового окружения транспортной безопасности TLS
 *
 * @copyright Copyright © 2026
 *
 */
#pragma once

/**
 * Подключаем заголовочные файлы операционной системы MS Windows
 *
 * @note Путь к временному каталогу берётся у самой системы вызовом GetTempPathA,
 *       а он вместе с MAX_PATH и DWORD объявлен здесь: без этого заголовка ветка
 *       Windows не собирается вовсе, тогда как прочие системы её не разбирают
 *
 * @note Признак NOCRYPT обязателен: без него заголовок тянет wincrypt.h, а тот
 *       объявляет X509_NAME, X509_EXTENSIONS и PKCS7_SIGNER_INFO макросами, и
 *       заголовки OpenSSL следом за ним не разбираются вовсе
 *
 */
#if defined(_WIN32) || defined(_WIN64)
	/**
	 * Запрещаем включение wincrypt.h: его макросы X509_NAME, X509_EXTENSIONS
	 * и PKCS7_SIGNER_INFO ломают разбор заголовков OpenSSL
	 */
	#define NOCRYPT
	#include "../../../../include/sys/macro/win32.hpp"
#endif

/**
 * Стандартные заголовочные файлы
 */
#include <cstdio>
#include <cstdlib>
#include <string>

/**
 * Подключаем заголовочные файлы проекта
 */
#include "../../../cert.hpp"
#include "../../../include/cryptography/tls/coder.hpp"

/**
 * @brief Внутренние средства интеграционного окружения сквозного TLS через HTTP-прокси
 *
 */
namespace {
	/**
	 * Используем пространство имён AWH
	 */
	using namespace awh;

	/**
	 * @brief Функция получения пути к временному каталогу
	 *
	 * @note У MS Windows путь берётся у самой системы, а не из окружения: оболочка MSYS2
	 *       выставляет TEMP и TMP по правилам POSIX, а собранный под MinGW двоичный файл
	 *       родной для Windows, и такой путь ему непонятен
	 *
	 * @return путь к временному каталогу
	 *
	 */
	static std::string __awh_directory__() noexcept {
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
				 * Удаляем завершающий разделитель, добавляемый системой
				 */
				while(!result.empty() && ((result.back() == '\\') || (result.back() == '/')))
					// Удаляем завершающий разделитель
					result.pop_back();
				// Выводим путь к временному каталогу
				return result;
			}
			// Выводим запасной путь к временному каталогу
			return std::string(".");
		/**
		 * Для всех остальных операционных систем
		 */
		#else
			// Получаем путь к временному каталогу из окружения
			const char * result = ::getenv("TMPDIR");
			// Выводим путь к временному каталогу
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
	static bool __awh_store__(const std::string & path, const std::string & data) noexcept {
		// Открываем файл на запись
		FILE * file = ::fopen(path.c_str(), "wb");
		// Если файл не открыт
		if(file == nullptr)
			// Выводим признак неудачной записи
			return false;
		// Записываем данные в файл
		const size_t written = ::fwrite(data.data(), 1, data.size(), file);
		// Закрываем файл
		::fclose(file);
		// Выводим признак записи данных целиком
		return (written == data.size());
	}
	/**
	 * @brief Функция генерации самоподписанного сертификата тестового узла
	 *
	 * @param certificate вывод сертификата в формате PEM
	 * @param privateKey  вывод приватного ключа в формате PEM
	 * @return            результат генерации
	 *
	 */
	static bool __awh_make_certificate__(std::string & certificate, std::string & privateKey) noexcept {
		// Получаем сертификат тестового узла в формате PEM
		certificate = testCertificate();
		// Получаем приватный ключ тестового узла в формате PEM
		privateKey = testPrivateKey();
		// Выводим признак наличия обоих материалов
		return (!certificate.empty() && !privateKey.empty());
	}
	/**
	 * @brief Класс тестового окружения транспортной безопасности
	 *
	 * @details Владеет временными файлами сертификата и приватного ключа тестового
	 *          узла, а также шаблонами контекста безопасности сервера и клиента.
	 *          Шаблоны живут всё время прогона, транспортные уровни заводятся
	 *          от них отдельными вызовами
	 *
	 */
	class Security {
		private:
			// Путь к файлу сертификата тестового узла
			std::string _certificate;
			// Путь к файлу приватного ключа тестового узла
			std::string _privateKey;
		private:
			// Опознаватель шаблона контекста безопасности клиента
			tls::coder::id_t _client;
			// Опознаватель шаблона контекста безопасности сервера
			tls::coder::id_t _server;
		public:
			/**
			 * @brief Метод получения шаблона контекста безопасности клиента
			 *
			 * @return опознаватель шаблона контекста безопасности клиента
			 *
			 */
			tls::coder::id_t client() const noexcept {
				// Выводим шаблон контекста безопасности клиента
				return this->_client;
			}
			/**
			 * @brief Метод получения шаблона контекста безопасности сервера
			 *
			 * @return опознаватель шаблона контекста безопасности сервера
			 *
			 */
			tls::coder::id_t server() const noexcept {
				// Выводим шаблон контекста безопасности сервера
				return this->_server;
			}
			/**
			 * @brief Метод готовности тестового окружения безопасности
			 *
			 * @return признак готовности окружения
			 *
			 */
			bool ready() const noexcept {
				// Выводим признак создания обоих шаблонов контекста безопасности
				return ((this->_client > 0) && (this->_server > 0));
			}
		public:
			/**
			 * Запрещаем копирование и перемещение (окружение владеет контекстами кодера)
			 */
			Security(const Security &) = delete;
			// Запрещаем конструктор перемещения
			Security(Security &&) = delete;
			// Запрещаем копирующее присваивание
			Security & operator = (const Security &) = delete;
			// Запрещаем перемещающее присваивание
			Security & operator = (Security &&) = delete;
		public:
			/**
			 * @brief Конструктор класса "Security"
			 *
			 */
			explicit Security() noexcept :
			 _client(0), _server(0) {
				// Сертификат тестового узла в формате PEM
				std::string certificate = "";
				// Приватный ключ тестового узла в формате PEM
				std::string privateKey = "";
				// Если генерация самоподписанного сертификата не выполнена
				if(!::__awh_make_certificate__(certificate, privateKey))
					// Выходим из конструктора - контексты останутся несозданными
					return;
				// Формируем основу пути к временным файлам
				const std::string base = (::__awh_directory__() + "/awh-httpproxy-tunnel-" + std::to_string(reinterpret_cast <uintptr_t> (this)));
				// Устанавливаем путь к файлу сертификата
				this->_certificate = (base + ".crt");
				// Устанавливаем путь к файлу приватного ключа
				this->_privateKey = (base + ".key");
				// Если запись сертификата и приватного ключа во временные файлы не выполнена
				if(!::__awh_store__(this->_certificate, certificate) || !::__awh_store__(this->_privateKey, privateKey))
					// Выходим из конструктора - контексты останутся несозданными
					return;
				// Создаём шаблон контекста безопасности сервера поверх TCP
				this->_server = awh::tls::coder::io::context(awh::event::node_t::SERVER, awh::event::protocol_t::TCP);
				// Если шаблон контекста безопасности сервера создан
				if(this->_server > 0){
					// Устанавливаем сертификат тестового узла
					awh::tls::coder::certificate::set(this->_server, this->_certificate);
					// Устанавливаем приватный ключ тестового узла
					awh::tls::coder::certificate::privateKey(this->_server, this->_privateKey);
					/**
					 * Снимаем проверку на сервере: шаблон контекста создаётся с включённой
					 * проверкой, а на серверном узле это означает требование клиентского
					 * сертификата, то есть взаимную аутентификацию. Проверяется односторонний
					 * TLS, поэтому требование снимается явно
					 */
					awh::tls::coder::sni::validate(this->_server, false);
				}
				// Создаём шаблон контекста безопасности клиента поверх TCP
				this->_client = awh::tls::coder::io::context(awh::event::node_t::CLIENT, awh::event::protocol_t::TCP);
				// Если шаблон контекста безопасности клиента создан
				if(this->_client > 0){
					// Устанавливаем доменное имя удалённого узла
					awh::tls::coder::sni::set(this->_client, "localhost");
					// Устанавливаем доверенный центр сертификации тестового узла
					awh::tls::coder::certificate::ca(this->_client, this->_certificate);
					// Снимаем проверку сертификата удалённого узла (сертификат самоподписанный)
					awh::tls::coder::sni::validate(this->_client, false);
				}
			}
			/**
			 * @brief Деструктор класса "Security"
			 *
			 */
			~Security() noexcept {
				// Если файл сертификата создан
				if(!this->_certificate.empty())
					// Удаляем файл сертификата
					::remove(this->_certificate.c_str());
				// Если файл приватного ключа создан
				if(!this->_privateKey.empty())
					// Удаляем файл приватного ключа
					::remove(this->_privateKey.c_str());
			}
	};
};

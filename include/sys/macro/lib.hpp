/**
 * @file lib.hpp
 * @date 2025-10-25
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
 * @brief Заголовочный файл конфигурации библиотеки — версия, название и контактные данные проекта,
 *        локаль по умолчанию для каждой операционной системы и настройки режима отладки,
 *        включая выбор безопасного приведения типов
 *
 * \~english
 * @brief Header file of the configuration of the library — the version, the name and the contact data of the project,
 *        the default locale for every operating system and the settings of the debug mode,
 *        including the choice of the safe type cast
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
 * Если название библиотеки не определено
 */
#if !defined(AWH_NAME)
	/**
	 * \~russian
	 * @brief Устанавливаем название библиотеки
	 *
	 * \~english
	 * @brief Set a name of the library
	 *
	 * \~
	 */
	#define AWH_NAME "ANYKS-WEB"
#endif

/**
 * Если короткое название библиотеки не определено
 */
#if !defined(AWH_SHORT_NAME)
	/**
	 * \~russian
	 * @brief Устанавливаем короткое название библиотеки
	 *
	 * \~english
	 * @brief Set a short name of the library
	 *
	 * \~
	 */
	#define AWH_SHORT_NAME "AWH"
#endif

/**
 * Если версия библиотеки не определена
 */
#if !defined(AWH_VERSION)
	/**
	 * \~russian
	 * @brief Устанавливаем версию библиотеки
	 *
	 * \~english
	 * @brief Set a version of the library
	 *
	 * \~
	 */
	#define AWH_VERSION "5.0.0"
#endif

/**
 * Если хост библиотеки не определён
 */
#if !defined(AWH_HOST)
	/**
	 * \~russian
	 * @brief Устанавливаем хост библиотеки
	 *
	 * \~english
	 * @brief Set a host of the library
	 *
	 * \~
	 */
	#define AWH_HOST "anyks.com"
#endif

/**
 * Если адрес сайта библиотеки не определён
 */
#if !defined(AWH_SITE)
	/**
	 * \~russian
	 * @brief Устанавливаем адрес сайта библиотеки
	 *
	 * \~english
	 * @brief Set an address of a site of the library
	 *
	 * \~
	 */
	#define AWH_SITE "https://anyks.com"
#endif

/**
 * Если адрес электронной почты библиотеки не определён
 */
#if !defined(AWH_EMAIL)
	/**
	 * \~russian
	 * @brief Устанавливаем адрес электронной почты библиотеки
	 *
	 * \~english
	 * @brief Set an address of the e-mail of the library
	 *
	 * \~
	 */
	#define AWH_EMAIL "info@anyks.com"
#endif

/**
 * Если контактный адрес библиотеки не определён
 */
#if !defined(AWH_CONTACT)
	/**
	 * \~russian
	 * @brief Устанавливаем контактный адрес библиотеки
	 *
	 * \~english
	 * @brief Set a contact address of the library
	 *
	 * \~
	 */
	#define AWH_CONTACT "https://t.me/forman"
#endif

/**
 * Если локаль библиотеки не определена
 */
#if !defined(AWH_LOCALE)
	/**
	 * Для операционной системы MS Windows
	 */
	#if defined(_WIN32) || defined(_WIN64)
		/**
		 * \~russian
		 * @brief Устанавливаем локаль словаря по умолчанию
		 *
		 * \~english
		 * @brief Set a locale of a dictionary by default
		 *
		 * \~
		 */
		#define AWH_LOCALE "C"
	/**
	 * Для операционной системы не являющейся MS Windows
	 */
	#else
		/**
		 * \~russian
		 * @brief Устанавливаем локаль словаря по умолчанию
		 *
		 * \~english
		 * @brief Set a locale of a dictionary by default
		 *
		 * \~
		 */
		#define AWH_LOCALE "en_US.UTF-8"
	#endif
#endif

/**
 * Если стандартные DNS-серверы IPv4 не установлены
 */
#if !defined(AWH_IPV4_NS)
	/**
	 * Устанавливаем стандартные DNS-серверы IPv4
	 */
	#define AWH_IPV4_NS \
		"8.8.8.8", \
		"8.8.4.4", \
		"1.1.1.1", \
		"1.0.0.1", \
		"77.88.8.8", \
		"77.88.8.1"
#endif

/**
 * Если стандартные DNS-серверы IPv6 не установлены
 */
#if !defined(AWH_IPV6_NS)
	/**
	 * Устанавливаем стандартные DNS-серверы IPv6
	 */
	#define AWH_IPV6_NS \
		"2001:4860:4860::8888", \
		"2001:4860:4860::8844", \
		"2606:4700:4700::1111", \
		"2606:4700:4700::1001", \
		"2A02:6B8::FEED:0FF", \
		"2A02:6B8:0:1::FEED:0FF"
#endif

/**
 * Если интервал времени на проверку подключения в милисекундах не установлен
 */
#if !defined(AWH_PING_INTERVAL)
	/**
	 * \~russian
	 * @brief Интервал времени на проверку подключения в милисекундах
	 *
	 * \~english
	 * @brief Time interval for connection checks, in milliseconds
	 *
	 * \~
	 */
	#define AWH_PING_INTERVAL 120000
#endif

/**
 * Если максимальный размер файла лога в байтах не установлен
 */
#if !defined(AWH_MAX_SIZE_LOGFILE)
	/**
	 * \~russian
	 * @brief Максимальный размер файла лога в байтах
	 *
	 * \~english
	 * @brief Maximum log file size in bytes
	 *
	 * \~
	 */
	#define AWH_MAX_SIZE_LOGFILE 0xFA000
#endif

/**
 * Если формат даты и времени формируемых файлов логов не установлен
 */
#if !defined(AWH_DATE_FORMAT_LOGFILE)
	/**
	 * \~russian
	 * @brief Формат даты и времени формируемых файлов логов
	 *
	 * \~english
	 * @brief Date and time format for generated log files
	 *
	 * \~
	 */
	#define AWH_DATE_FORMAT_LOGFILE "%m/%d/%Y %H:%M:%S"
#endif

/**
 * Если список файловых путей хранения TLS CA-файла не установлен
 */
#if !defined(AWH_TLS_CA_FILES)
	/**
	 * Для операционной системы MS Windows
	 */
	#if defined(_WIN32) || defined(_WIN64)
		/**
		 * \~russian
		 * @brief Список файловых путей хранения TLS CA-файла
		 *
		 * \~english
		 * @brief List of file paths for storing the TLS CA file
		 *
		 * \~
		 */
		#define AWH_TLS_CA_FILES \
			"/etc/ssl/certs/ca-certificates.crt", \
			"/etc/pki/tls/certs/ca-bundle.crt", \
			"/etc/pki/ca-trust/extracted/pem/tls-ca-bundle.pem", \
			"/etc/ssl/cert.pem", \
			"/etc/ssl/ca-bundle.pem", \
			"/etc/ssl/certs/certSIGN_ROOT_CA.pem", \
			"/etc/openssl/certs/ca-certificates.crt", \
			"/etc/ssl/certs/ca-bundle.crt", \
			"/etc/certs/CA/certSIGN_ROOT_CA.pem", \
			"/usr/local/openssl/cert.pem", \
			"/usr/local/share/certs/ca-root-nss.crt", \
			"/usr/local/etc/ca-certificates/cert.pem", \
			"/usr/src/crypto/external/bsd/openssl/dist/apps/cert.pem", \
			"%ProgramFiles%\\OpenSSL-Win64\\bin\\PEM\\cert.pem" \
			"/etc/certs/CA"
	/**
	 * Для всех остальных операционных систем
	 */
	#else
		/**
		 * \~russian
		 * @brief Список файловых путей хранения TLS CA-файла
		 *
		 * \~english
		 * @brief List of file paths for storing the TLS CA file
		 *
		 * \~
		 */
		#define AWH_TLS_CA_FILES \
			"/etc/ssl/certs/ca-certificates.crt", \
			"/etc/pki/tls/certs/ca-bundle.crt", \
			"/etc/pki/ca-trust/extracted/pem/tls-ca-bundle.pem", \
			"/etc/ssl/cert.pem", \
			"/etc/ssl/ca-bundle.pem", \
			"/etc/ssl/certs/certSIGN_ROOT_CA.pem", \
			"/etc/openssl/certs/ca-certificates.crt", \
			"/etc/ssl/certs/ca-bundle.crt", \
			"/etc/certs/CA/certSIGN_ROOT_CA.pem", \
			"/usr/local/openssl/cert.pem", \
			"/usr/local/share/certs/ca-root-nss.crt", \
			"/usr/local/etc/ca-certificates/cert.pem", \
			"/usr/src/crypto/external/bsd/openssl/dist/apps/cert.pem", \
			"/etc/certs/CA"
	#endif
#endif

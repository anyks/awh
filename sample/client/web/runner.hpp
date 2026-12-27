/**
 * @file runner.hpp
 * @date 2026-12-18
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
 * @brief Общий раннер HTTP-запросов для клиентских семплов WEB — реальные серверы,
 *        произвольные методы, тела fixed/stream/pull, трейлеры, сжатие, авторизация,
 *        ALPN и ручное следование перенаправлениям
 *
 * @copyright Copyright © 2026
 *
 */

#pragma once

/**
 * Стандартные модули
 */
#include <future>
#include <memory>
#include <string>
#include <thread>
#include <vector>
#include <chrono>
#include <cstdlib>
#include <cstdint>
#include <iostream>
#include <algorithm>
#include <functional>
#include <unordered_map>

/**
 * Подключаем заголовочные файлы проекта
 */
#include "../../../include/sys/fs.hpp"
#include "../../../include/sys/fmk.hpp"
#include "../../../include/sys/log.hpp"
#include "../../../include/net/addr.hpp"
#include "../../../include/client/web.hpp"
#include "../../../include/unit/dns/dns.hpp"
#include "../../../include/unit/notifier.hpp"
#include "../../../include/sys/macro/lib.hpp"
#include "../../../include/compressor/block.hpp"
#include "../../../include/proto/quic/params.hpp"
#include "../../../include/cryptography/tls/coder.hpp"

/**
 * Используем пространство имён AWH
 */
using namespace awh;
/**
 * Используем пространство имён заполнителей связывания функций
 */
using namespace std::placeholders;

/**
 * @brief Пространство имён раннера клиентских запросов WEB
 *
 */
namespace webclient {
	/**
	 * @brief Версия HTTP запроса
	 *
	 */
	enum class version_t : uint8_t {
		AUTO    = 0x00, // Автоматический выбор по ALPN
		HTTP1_1 = 0x01, // HTTP/1.1
		HTTP2   = 0x02, // HTTP/2
		HTTP3   = 0x03  // HTTP/3
	};
	/**
	 * @brief Схема HTTP-авторизации запроса
	 *
	 */
	enum class scheme_t : uint8_t {
		NONE   = 0x00, // Без авторизации
		BASIC  = 0x01, // Basic-авторизация
		DIGEST = 0x02, // Digest-авторизация
		BEARER = 0x03, // Bearer-авторизация
		HMAC   = 0x04  // Подпись запроса HMAC
	};
	/**
	 * @brief Режим отправки тела запроса
	 *
	 */
	enum class body_mode_t : uint8_t {
		FIXED  = 0x00, // Фиксированный буфер
		STREAM = 0x01, // Поточная отправка частями
		PULL   = 0x02  // Вытягивающий источник
	};

	/**
	 * @brief Параметры одного HTTP-запроса
	 *
	 */
	typedef struct Options {
		// Признак следования перенаправлениям
		bool follow;
		// Признак включения OCSP-сшивки DNS TLS
		bool dnsOCSP;
		// Признак отказа от проверки сертификата
		bool insecure;
		// Признак включения GREASE-значений в рукопожатие DNS TLS
		bool dnsGrease;
		// Признак регистрации произвольного кодека x-rev
		bool customCodec;
		// Признак сжатия тела запроса GZip
		bool requestGzip;
		// Признак явного задания строки User-Agent
		bool userAgentSet;
		// Признак запуска клиента во внешнем уже работающем цикле событий
		bool externalLoop;
		// Количество повторов шага при таймауте во внешнем цикле
		uint8_t retries;
		// Предел перенаправлений
		uint8_t redirects;
		// Порт DNS-сервера
		uint16_t dnsPort;
		// Сторожевой таймаут в миллисекундах
		uint32_t timeout;
		// Токен проверки живости соединения (ноль отключает)
		uint64_t pingToken;
		// Размер порции вытягивающего источника
		size_t pullChunk;
		// Схема HTTP-авторизации
		scheme_t scheme;
		// Версия HTTP запроса
		version_t version;
		// Режим отправки тела запроса
		body_mode_t mode;
		// Семейство адресов по умолчанию
		event::family_t family;
		// Протокол DNS-резолвера
		unit::dns_t::protocol_t dnsProtocol;
		// Адрес запроса
		string url;
		// Объявляем key
		string key;
		// Тело запроса
		string body;
		// Логин и пароль авторизации
		string user;
		// Объявляем pass
		string pass;
		// Алгоритм хэширования Digest и HMAC
		string hash;
		// Токен доступа Bearer
		string token;
		// Идентификатор и секретный ключ HMAC
		string keyId;
		// Метка подписи HMAC
		string label;
		// Путь к файлу доверенных центров DNS TLS
		string dnsCA;
		// Путь к файлу доверенных центров сертификации
		string cacert;
		// Метод запроса
		string method;
		// Путь HTTP-ресурса DNS over HTTPS
		string dnsPath;
		// Строка User-Agent (пустая отключает заголовок)
		string userAgent;
		// Список DNS-серверов через запятую
		string dnsServers;
		// Имя хоста и адрес для подмены подключения
		string resolveHost;
		// Объявляем resolveAddr
		string resolveAddr;
		// Имя сервера DNS для TLS
		string dnsServerName;
		// Перечень конфигураций ECH для DNS TLS
		vector <uint8_t> dnsECH;
		// Список встроенных кодеков сжатия ответа
		vector <string> compressors;
		// Заголовки запроса
		vector <pair <string, string>> headers;
		// Трейлеры запроса
		vector <pair <string, string>> trailers;
		// Алгоритмы сжатия цепочки сертификатов DNS TLS
		vector <compressor::method_t> dnsCompressors;
		// Функция планирования задачи в потоке внешнего цикла событий
		function <void (function <void ()>)> post;
		/**
		 * @brief Конструктор структуры "Options"
		 *
		 */
		explicit Options() noexcept :
		 follow(false), dnsOCSP(false), insecure(false),
		 dnsGrease(false), customCodec(false), requestGzip(false),
		 userAgentSet(false), externalLoop(false),
		 retries(0), redirects(15), dnsPort(0),
		 timeout(15000), pingToken(0), pullChunk(0),
		 scheme(scheme_t::NONE), version(version_t::AUTO),
		 mode(body_mode_t::FIXED), family(event::family_t::IPV4),
		 dnsProtocol(unit::dns_t::protocol_t::UDP),
		 url{""}, key{""}, body{""}, user{""},
		 pass{""}, hash{"SHA256"}, token{""},
		 keyId{""}, label{"sig1"}, dnsCA{""},
		 cacert{""}, method{"GET"}, dnsPath{"/dns-query"},
		 userAgent{""}, dnsServers{""}, resolveHost{""}, resolveAddr{""},
		 dnsServerName{"common.dot.dns.yandex.net"}, post{nullptr} {}
	} options_t;
	/**
	 * @brief Итоги одного ответа сервера
	 *
	 */
	typedef struct Hop {
		// Признаки успешного завершения и отказа
		bool ok;
		// Признаки отправки и получения PING/PONG
		bool pingSent;
		// Объявляем pongSeen
		bool pongSeen;
		// Объявляем timedOut
		bool timedOut;
		// Объявляем errorSeen
		bool errorSeen;
		// Признаки полученных заголовков и трейлеров
		bool hasHeaders;
		// Объявляем hasTrailers
		bool hasTrailers;
		// Код и сообщение ответа
		uint16_t code;
		// Адрес запроса
		string url;
		// Согласованный протокол ALPN
		string alpn;
		// Тело ответа
		string body;
		// Текст отказа
		string error;
		// Объявляем reason
		string reason;
		// Метод запроса
		string method;
		// Версия HTTP в обмене
		string protocol;
		// Стартовая строка и заголовки запроса
		string requestHead;
		// Тело запроса
		string requestBody;
		// Трейлеры запроса
		string requestTrailers;
		// Заголовки ответа
		proto::http::headers_t headers;
		// Трейлеры ответа
		proto::http::headers_t trailers;
		/**
		 * @brief Конструктор структуры "Hop"
		 *
		 */
		explicit Hop() noexcept :
		 ok(false), pingSent(false), pongSeen(false), timedOut(false),
		 errorSeen(false), hasHeaders(false), hasTrailers(false), code(0),
		 url{""}, alpn{""}, body{""}, error{""}, reason{""}, method{""},
		 protocol{""}, requestHead{""}, requestBody{""}, requestTrailers{""} {}
	} hop_t;
	/**
	 * @brief Итоги выполнения цепочки запросов
	 *
	 */
	typedef struct Result {
		// Признак успешного выполнения
		bool ok;
		// Итоги последнего ответа
		hop_t last;
		// История всех обменов цепочки
		vector <hop_t> hops;
		/**
		 * @brief Конструктор структуры "Result"
		 *
		 */
		explicit Result() noexcept : ok(false) {}
	} result_t;
	/**
	 * @brief Класс раннера HTTP-запросов клиентского фасада WEB
	 *
	 * @details Каждый обмен выполняется на отдельном соединении в фоновом потоке цикла событий;
	 *          ручное следование перенаправлениям создаёт новый обмен для каждого перехода,
	 *          что позволяет менять схему, origin и версию HTTP между шагами цепочки.
	 *
	 */
	typedef class Runner {
		private:
			// Признак завершения обмена
			bool _done;
			// Признак отказа обмена
			bool _failed;
			// Признак срабатывания сторожевого таймаута
			bool _timedOut;
			// Признак работы клиента во внешнем цикле событий
			bool _externalLoop;
			// Признак запрошенной отложенной остановки клиента
			bool _stopRequested;
		private:
			// Идентификатор запроса
			uint64_t _rid;
		private:
			// Итоги текущего обмена
			hop_t _hop;
			// Параметры текущего обмена
			options_t _opt;
		private:
			// Идентификатор контекста TLS транспортного уровня
			tls::coder::id_t _ctl;
		private:
			// Идентификатор события уведомителя сторожевого таймаута
			event::id_t _watchdog;
			// Уведомитель сторожевого таймаута
			unit::notifier_t _notifier;
		private:
			// Тело запроса после возможного сжатия
			string _wireBody;
		private:
			// Завершённые DNS-резолверы, удерживаемые до конца работы раннера
			vector <unique_ptr <unit::dns_t>> _retiredDns;
			// Завершённые клиентские фасады, удерживаемые до конца работы раннера
			vector <unique_ptr <client::web_t>> _retiredClients;
		private:
			// DNS-резолвер текущего обмена
			unique_ptr <unit::dns_t> _dns;
			// Клиентский фасад текущего обмена
			unique_ptr <client::web_t> _client;
		private:
			// Обещание завершения обмена во внешнем цикле
			shared_ptr <promise <void>> _externalFinished;
		private:
			// Функция уведомления о завершении обмена во внешнем цикле
			function <void ()> _notifyDone;
			// Функция планирования задач во внешнем цикле
			function <void (function <void ()>)> _externalPost;
		private:
			/**
			 * @brief Метод получения версии HTTP по перечислению
			 *
			 * @param version версия HTTP раннера
			 * @return        версия HTTP протокола
			 *
			 */
			static proto::http::version_t httpVersion(const version_t version) noexcept {
				/**
				 * Выбираем версию HTTP протокола по версии раннера
				 */
				switch(static_cast <uint8_t> (version)){
					// Версия HTTP/2
					case static_cast <uint8_t> (version_t::HTTP2):
						// Выводим версию HTTP/2
						return proto::http::version_t::HTTP2;
					// Версия HTTP/3
					case static_cast <uint8_t> (version_t::HTTP3):
						// Выводим версию HTTP/3
						return proto::http::version_t::HTTP3;
					// Версия HTTP/1.1
					case static_cast <uint8_t> (version_t::HTTP1_1):
						// Выводим версию HTTP/1.1
						return proto::http::version_t::HTTP1_1;
					// Автоматический выбор версии
					default:
						// Выводим отсутствие явной версии
						return proto::http::version_t::NONE;
				}
			}
			/**
			 * @brief Метод получения имени версии HTTP
			 *
			 * @param version версия HTTP протокола
			 * @return        текстовое имя версии HTTP
			 *
			 */
			static string versionName(const proto::http::version_t version) noexcept {
				/**
				 * Выбираем текстовое имя версии HTTP
				 */
				switch(static_cast <uint8_t> (version)){
					// Версия HTTP/2
					case static_cast <uint8_t> (proto::http::version_t::HTTP2):
						// Выводим имя HTTP/2
						return "HTTP/2";
					// Версия HTTP/3
					case static_cast <uint8_t> (proto::http::version_t::HTTP3):
						// Выводим имя HTTP/3
						return "HTTP/3";
					// Версия HTTP/1.1
					case static_cast <uint8_t> (proto::http::version_t::HTTP1_1):
						// Выводим имя HTTP/1.1
						return "HTTP/1.1";
					// Версия не определена
					default:
						// Выводим отсутствие версии
						return "";
				}
			}
			/**
			 * @brief Метод получения метода запроса по имени
			 *
			 * @param name имя метода запроса
			 * @return     распознанный метод запроса
			 *
			 */
			static proto::http::method_t methodFromName(const string & name) noexcept {
				// Распознаём метод запроса по точному имени
				proto::http::method_t method = proto::http::classifyMethod(name);
				// Если метод не распознан — пробуем имя в верхнем регистре
				if(method == proto::http::method_t::NONE){
					// Имя метода без пробелов по краям
					string upper = fmk::transform(string_view(name), fmk::transform_t::TRIM);
					// Приводим имя метода к верхнему регистру
					fmk::transform(upper, fmk::transform_t::UPPER_CASE);
					// Распознаём метод по имени верхнего регистра
					method = proto::http::classifyMethod(upper);
				}
				// Выводим распознанный метод запроса
				return method;
			}
			/**
			 * @brief Метод получения метода запроса для заголовков
			 *
			 * @param name имя метода запроса
			 * @return     метод запроса с сохранением оригинала для UNKNOWN
			 *
			 */
			static string methodText(const string & name) noexcept {
				// Метод запроса по имени
				const proto::http::method_t method = methodFromName(name);
				// Если метод не распознан — сохраняем исходное написание
				if(method == proto::http::method_t::NONE)
					// Выводим исходное написание метода
					return name;
				// Создаём временный провайдер для получения имени метода
				proto::http::request_t request(proto::http::version_t::HTTP1_1, method, "/");
				// Выводим имя метода из провайдера
				return string(proto::http::methodName(&request));
			}
			/**
			 * @brief Метод разбора имени алгоритма хэширования
			 *
			 * @param name имя алгоритма хэширования
			 * @return     алгоритм хэширования
			 *
			 */
			static proto::http::auth_t::hash_t hashFromName(const string & name) noexcept {
				// Инициалы алгоритма в верхнем регистре
				string upper = fmk::transform(string_view(name), fmk::transform_t::TRIM);
				// Приводим имя алгоритма к верхнему регистру
				fmk::transform(upper, fmk::transform_t::UPPER_CASE);
				// Алгоритм MD5
				if(upper == "MD5")
					// Выводим MD5
					return proto::http::auth_t::hash_t::MD5;
				// Алгоритм SHA1
				if(upper == "SHA1")
					// Выводим SHA1
					return proto::http::auth_t::hash_t::SHA1;
				// Алгоритм SHA224
				if(upper == "SHA224")
					// Выводим SHA224
					return proto::http::auth_t::hash_t::SHA224;
				// Алгоритм SHA256
				if(upper == "SHA256")
					// Выводим SHA256
					return proto::http::auth_t::hash_t::SHA256;
				// Алгоритм SHA384
				if(upper == "SHA384")
					// Выводим SHA384
					return proto::http::auth_t::hash_t::SHA384;
				// Алгоритм SHA512
				if(upper == "SHA512")
					// Выводим SHA512
					return proto::http::auth_t::hash_t::SHA512;
				// Неизвестный алгоритм
				return proto::http::auth_t::hash_t::MD5;
			}
			/**
			 * @brief Метод разбора имени встроенного кодека сжатия
			 *
			 * @param name имя кодирования тела
			 * @return     метод компрессора
			 *
			 */
			static compressor::method_t compressorFromName(const string & name) noexcept {
				// Имя кодирования в нижнем регистре
				string lower = fmk::transform(string_view(name), fmk::transform_t::TRIM);
				// Приводим имя кодирования к нижнему регистру
				fmk::transform(lower, fmk::transform_t::LOWER_CASE);
				// Кодирование gzip
				if(lower == "gzip")
					// Выводим GZip
					return compressor::method_t::GZIP;
				// Кодирование deflate
				if(lower == "deflate")
					// Выводим Zlib
					return compressor::method_t::ZLIB;
				// Кодирование br
				if(lower == "br")
					// Выводим Brotli
					return compressor::method_t::BROTLI;
				// Кодирование zstd
				if(lower == "zstd")
					// Выводим ZStandard
					return compressor::method_t::ZSTD;
				// Кодирование lz4
				if(lower == "lz4")
					// Выводим LZ4
					return compressor::method_t::LZ4;
				// Кодирование bzip2
				if(lower == "bzip2")
					// Выводим BZip2
					return compressor::method_t::BZIP2;
				// Кодирование lzma
				if(lower == "lzma")
					// Выводим LZMA
					return compressor::method_t::LZMA;
				// Кодирование snappy
				if(lower == "snappy")
					// Выводим Snappy
					return compressor::method_t::SNAPPY;
				// Неизвестное кодирование
				return compressor::method_t::NONE;
			}
			/**
			 * @brief Метод поиска системного файла доверенных центров
			 *
			 * @return путь к файлу доверенных центров либо пустая строка
			 *
			 */
			static string systemCA() noexcept {
				// Кандидаты путей доверенных центров сертификации
				const vector <string> candidates = {AWH_TLS_CA_FILES};
				/**
				 * Перебираем пути доверенных центров
				 */
				for(const string & path : candidates){
					// Тип файла или каталога доверенных центров с учётом символьных ссылок
					const fs::type_t type = fs::type(path, false);
					// Если файл или каталог доверенных центров существует — выводим его путь
					if((type == fs::type_t::FILE) || (type == fs::type_t::DIR))
						// Выводим найденный путь
						return path;
				}
				/**
				 * Для операционной системы MS Windows
				 */
				#if defined(_WIN32) || defined(_WIN64)
					// Значение переменной PATH для поиска поставки MSYS2
					const char * env = ::getenv("PATH");
					// Если переменная PATH задана
					if(env != nullptr){
						// Элементы переменной PATH
						vector <string> items;
						// Разделяем PATH по разделителю Windows
						fmk::split(string(env), ";", items);
						/**
						 * Перебираем элементы PATH
						 */
						for(auto & item : items){
							// Убираем пробелы по краям элемента PATH
							fmk::transform(item, fmk::transform_t::TRIM);
							// Приводим элемент PATH к нижнему регистру
							string lower(item);
							// Переводим буквы элемента PATH в нижний регистр
							fmk::transform(lower, fmk::transform_t::LOWER_CASE);
							// Префикс поставки MSYS2 из элемента PATH
							string prefix = "";
							// Если элемент указывает на каталог bin поставки mingw64
							if((lower.size() > 12) && (lower.substr(lower.size() - 12) == "\\mingw64\\bin"))
								// Вычисляем префикс поставки mingw64
								prefix = item.substr(0, (item.size() - 4));
							// Если элемент указывает на каталог bin поставки usr
							else if((lower.size() > 8) && (lower.substr(lower.size() - 8) == "\\usr\\bin"))
								// Вычисляем префикс поставки usr
								prefix = item.substr(0, (item.size() - 4));
							// Если префикс поставки определён
							if(!prefix.empty()){
								// Путь к файлу доверенных центров mingw64
								string path = (prefix + "\\etc\\ssl\\certs\\ca-bundle.crt");
								// Если файл доверенных центров существует
								if(fs::type(path, false) == fs::type_t::FILE)
									// Возвращаем найденный путь
									return path;
								// Путь к файлу доверенных центров usr
								path.assign(prefix).append("\\ssl\\certs\\ca-bundle.crt");
								// Если файл доверенных центров существует
								if(fs::type(path, false) == fs::type_t::FILE)
									// Возвращаем найденный путь
									return path;
							}
						}
					}
				#endif
				// Файл доверенных центров не найден
				return "";
			}
			/**
			 * @brief Метод загрузки сертификатов доверенных центров из файла или каталога
			 *
			 * @param id   идентификатор контекста TLS
			 * @param path путь к файлу или каталогу доверенных центров
			 *
			 */
			static void loadCA(const tls::coder::id_t id, const string & path) noexcept {
				// Если передан каталог доверенных центров
				if(fs::type(path, false) == fs::type_t::DIR){
					// Обходим файлы каталога доверенных центров
					fs::walkdir(path, "pem", false, [id](const fs::type_t fileType, const string_view file) noexcept -> bool {
						// Если найден файл сертификата
						if(fileType == fs::type_t::FILE)
							// Загружаем сертификат доверенного центра
							tls::coder::certificate::ca(id, file);
						// Продолжаем обход каталога
						return true;
					});
				// Иначе загружаем файл доверенных центров
				} else tls::coder::certificate::ca(id, path);
			}
			/**
			 * @brief Метод определения согласованной версии HTTP по ALPN
			 *
			 * @param ctl идентификатор контекста TLS
			 * @return    версия HTTP протокола
			 *
			 */
			static proto::http::version_t selectedVersion(const tls::coder::id_t ctl) noexcept {
				// Без контекста TLS используется HTTP/1.1
				if(ctl == 0)
					// Выводим HTTP/1.1
					return proto::http::version_t::HTTP1_1;
				// Идентификатор согласованного протокола ALPN
				const uint8_t selected = tls::coder::alpn::get(ctl);
				// Список настроенных протоколов ALPN
				const vector <tls::coder::alpn_t> protocols = tls::coder::alpn::protocols(ctl);
				/**
				 * Ищем согласованный протокол в списке
				 */
				for(const auto & item : protocols){
					// Пропускаем несогласованные протоколы
					if(item.id != selected)
						// Переходим к следующему протоколу
						continue;
					// Согласован HTTP/2
					if(item.protocol == "h2")
						// Выводим HTTP/2
						return proto::http::version_t::HTTP2;
					// Согласован HTTP/1.1
					if(item.protocol == "http/1.1")
						// Выводим HTTP/1.1
						return proto::http::version_t::HTTP1_1;
					// Прерываем перебор после найденного протокола
					break;
				}
				// По умолчанию используется HTTP/1.1
				return proto::http::version_t::HTTP1_1;
			}
			/**
			 * @brief Метод получения имени согласованного протокола ALPN
			 *
			 * @param ctl идентификатор контекста TLS
			 * @return    имя согласованного протокола
			 *
			 */
			static string selectedAlpn(const tls::coder::id_t ctl) noexcept {
				// Без контекста TLS протокол не согласуется
				if(ctl == 0)
					// Выводим пустое имя
					return "";
				// Идентификатор согласованного протокола ALPN
				const uint8_t selected = tls::coder::alpn::get(ctl);
				// Список настроенных протоколов ALPN
				const vector <tls::coder::alpn_t> protocols = tls::coder::alpn::protocols(ctl);
				/**
				 * Ищем согласованный протокол в списке
				 */
				for(const auto & item : protocols)
					// Если идентификатор совпал — выводим имя протокола
					if(item.id == selected)
						// Выводим имя протокола
						return item.protocol;
				// Протокол не согласован
				return "";
			}
			/**
			 * @brief Метод обработки срабатывания сторожевого таймаута
			 *
			 * @param eid идентификатор события уведомителя
			 * @param size размер принятого сигнала
			 *
			 */
			void watchdog(const event::id_t, const size_t) noexcept {
				// Если остановка запрошена после завершения обмена — не считаем её таймаутом
				if(!this->_done && !this->_failed && !this->_stopRequested)
					// Помечаем срабатывание сторожевого таймаута
					this->_timedOut = true;
				// Останавливаем клиента
				if(this->_client != nullptr)
					// Останавливаем цикл событий клиента
					this->_client->stop();
			}
			/**
			 * @brief Метод отложенной остановки клиента через уведомитель
			 *
			 */
			void requestStop() noexcept {
				// Помечаем запрошенную отложенную остановку
				this->_stopRequested = true;
				// Если событие уведомителя создано — будим цикл на следующем опросе
				if(this->_watchdog > 0){
					// Октет сигнала остановки
					const uint8_t signal = 1;
					// Передаём сигнал остановки через уведомитель
					this->_notifier.trigger(this->_watchdog, &signal, sizeof(signal));
				// Иначе останавливаем клиента немедленно
				} else if(this->_client != nullptr)
					// Останавливаем цикл событий клиента
					this->_client->stop();
			}
		private:
			/**
			 * @brief Метод отложенного уведомления о завершении внешнего обмена
			 *
			 */
			void notifyExternalDone() noexcept {
				// Если задан внешний цикл и обещание завершения
				if(this->_externalPost && this->_externalFinished){
					// Захватываем обещание для отложенной задачи
					auto finished = this->_externalFinished;
					// Планируем уведомление после выхода из текущего колбэка
					this->_externalPost([finished]() noexcept {
						/**
						 * Выполняем перехват ошибок
						 */
						try {
							// Устанавливаем значение завершения обмена
							finished->set_value();
						/**
						 * Если возникает ошибка
						 */
						} catch(const exception &) {}
					});
				// Иначе вызываем прямое уведомление
				} else if(this->_notifyDone)
					// Вызываем уведомление о завершении обмена
					this->_notifyDone();
			}
			/**
			 * @brief Метод обработки отказа текущего обмена
			 *
			 * @param error текст отказа
			 *
			 */
			void failHop(const string & error) noexcept {
				// Помечаем отказ обмена
				this->_failed = true;
				// Запоминаем текст отказа
				this->_hop.error = error;
				// Если клиент работает во внешнем цикле — уведомляем ожидающего без остановки соединения
				if(this->_externalLoop)
					// Откладываем уведомление ожидающего о завершении обмена
					this->notifyExternalDone();
				// Иначе останавливаем клиента отложенно
				else if(this->_client != nullptr)
					// Запрашиваем отложенную остановку клиента
					this->requestStop();
			}
			/**
			 * @brief Метод обработки открытия соединения и отправки запроса
			 *
			 * @param sid идентификатор потока
			 *
			 */
			void clientOpen(const uint64_t) noexcept {
				/**
				 * Выполняем перехват ошибок
				 */
				try {
					// Адрес запроса в абсолютной форме для корректного разбора IPv6
					uri_t uri;
					// Разбираем адрес запроса
					uri.parse(this->_opt.url);
					// Признак защищённого TLS-соединения
					const bool tls = (uri.type() == uri_t::type_t::HTTPS);
					// Явно заданная версия HTTP
					const proto::http::version_t explicitVersion = httpVersion(this->_opt.version);
					// Версия HTTP/2 на TLS согласуется по ALPN с откатом на HTTP/1.1
					const bool negotiated = ((this->_opt.version == version_t::AUTO) || ((this->_opt.version == version_t::HTTP2) && tls));
					// Определяем версию HTTP обмена
					const proto::http::version_t version = (
						negotiated ?
						selectedVersion(this->_ctl) :
						explicitVersion
					);
					// Сохраняем версию HTTP в итоги обмена
					this->_hop.protocol = versionName(version);
					// Сохраняем согласованный протокол ALPN в итоги обмена
					this->_hop.alpn = selectedAlpn(this->_ctl);
					// Метод запроса в распознанном виде
					const proto::http::method_t method = methodFromName(this->_opt.method);
					// Абсолютный адрес запроса передаём провайдеру целиком
					const string target = this->_opt.url;
					// Провайдер запроса с фактической версией HTTP
					unique_ptr <proto::http::provider_t> provider = make_unique <proto::http::request_t> (version, method, target);
					// Если метод не распознан — сохраняем оригинальное написание
					if(method == proto::http::method_t::NONE){
						// Провайдер запроса как request_t
						auto * request = static_cast <proto::http::request_t *> (provider.get());
						// Устанавливаем нераспознанный метод
						request->method = proto::http::method_t::UNKNOWN;
						// Сохраняем исходное написание метода
						request->methodName = this->_opt.method;
					}
					// Заголовки запроса с провайдером
					proto::http::headers_t headers(::move(provider));
					// Устанавливаем заголовок адресата из разобранного адреса
					headers.emplace("Host", uri.print(uri_t::item_t::HOST), proto::http::headers_t::mode_t::REPLACE);
					// Если строка User-Agent не задана параметром — формируем стандартные заголовки модулем
					if(!this->_opt.userAgentSet)
						// Добавляем стандартные заголовки запроса (User-Agent)
						static_cast <void> (headers.addDefaultHeaders());
					// Если строка User-Agent задана явно и не пуста — устанавливаем её
					else if(!this->_opt.userAgent.empty())
						// Устанавливаем заголовок User-Agent
						headers.emplace("User-Agent", this->_opt.userAgent, proto::http::headers_t::mode_t::REPLACE);
					/**
					 * Перебираем дополнительные заголовки запроса
					 */
					for(const auto & item : this->_opt.headers){
						// Если имя заголовка пустое — пропускаем
						if(item.first.empty())
							// Переходим к следующему заголовку
							continue;
						// Заголовки адресата, агента и тела заменяют автоматические
						const bool replace = (
							fmk::compare(item.first, "Host") ||
							fmk::compare(item.first, "User-Agent") ||
							fmk::compare(item.first, "Content-Type") ||
							fmk::compare(item.first, "Content-Length") ||
							fmk::compare(item.first, "Content-Encoding")
						);
						// Добавляем заголовок в запрос
						headers.emplace(item.first, item.second, (replace ? proto::http::headers_t::mode_t::REPLACE : proto::http::headers_t::mode_t::APPEND));
					}
					// Подготавливаем тело запроса с учётом сжатия
					this->_wireBody = this->_opt.body;
					// Если запрошено сжатие тела запроса GZip и тело не пустое
					if(this->_opt.requestGzip && !this->_wireBody.empty()){
						// Компрессор тела запроса
						compressor::Block block;
						// Результат сжатия тела запроса
						vector <uint8_t> compressed;
						// Сжимаем тело запроса методом GZip
						block.compress(this->_wireBody.data(), this->_wireBody.size(), compressor::method_t::GZIP, compressed);
						// Если тело сжато успешно
						if(!compressed.empty()){
							// Переключаем тело запроса на сжатые данные
							this->_wireBody.assign(compressed.begin(), compressed.end());
							// Устанавливаем заголовок кодирования тела
							headers.emplace("Content-Encoding", "gzip", proto::http::headers_t::mode_t::REPLACE);
							// Устанавливаем длину сжатого тела
							headers.emplace("Content-Length", fmk::itoa <uint64_t> (static_cast <uint64_t> (this->_wireBody.size()), 10), proto::http::headers_t::mode_t::REPLACE);
						}
					}
					// Признак наличия тела запроса
					const bool hasBody = !this->_wireBody.empty();
					// Признак наличия трейлеров запроса
					const bool hasTrailers = !this->_opt.trailers.empty();
					// Протокол HTTP для печати заголовков запроса
					const proto::http::proto_t requestProto = (
						(version == proto::http::version_t::HTTP2) ?
						proto::http::proto_t::HTTP2 :
						((version == proto::http::version_t::HTTP3) ? proto::http::proto_t::HTTP3 : proto::http::proto_t::HTTP1)
					);
					// Сохраняем стартовую строку и заголовки запроса для подробного вывода
					this->_hop.requestHead = headers.print(requestProto);
					// Убираем завершающие переводы строк из блока заголовков запроса
					fmk::transform(this->_hop.requestHead, fmk::transform_t::TRIM);
					// Сохраняем тело запроса для подробного вывода
					this->_hop.requestBody = this->_wireBody;
					/**
					 * Сохраняем трейлеры запроса для подробного вывода
					 */
					for(const auto & item : this->_opt.trailers)
						// Дописываем строку трейлера запроса
						this->_hop.requestTrailers.append(item.first).append(": ").append(item.second).append("\r\n");
					// Убираем завершающие переводы строк из блока трейлеров запроса
					fmk::transform(this->_hop.requestTrailers, fmk::transform_t::TRIM);
					// Отправка PING запрошена
					if(this->_opt.pingToken > 0)
						// Отправляем PING соединения
						this->_hop.pingSent = this->_client->ping(this->_opt.pingToken);
					// Если отправка идёт фиксированным буфером
					if(this->_opt.mode == body_mode_t::FIXED)
						// Отправляем запрос с телом
						this->_rid = this->_client->send(headers, (hasBody ? this->_wireBody.data() : nullptr), this->_wireBody.size());
					// Если отправка идёт потоково
					else if(this->_opt.mode == body_mode_t::STREAM) {
						// Отправляем заголовки запроса
						this->_rid = this->_client->sendHeaders(headers, (!hasBody && !hasTrailers));
						// Если запрос создан
						if(this->_rid > 0){
							// Если тело запроса задано
							if(hasBody){
								// Середина тела запроса
								const size_t half = (this->_wireBody.size() / 2);
								// Если первая часть не пустая — отправляем её
								if(half > 0)
									// Отправляем первую часть тела без завершения
									this->_client->sendData(this->_rid, this->_wireBody.data(), half, false);
								// Если трейлеры заданы — вторая часть без завершения
								if(hasTrailers)
									// Отправляем вторую часть тела без завершения
									this->_client->sendData(this->_rid, (this->_wireBody.data() + half), (this->_wireBody.size() - half), false);
								// Иначе вторая часть завершает запрос
								else
									// Отправляем вторую часть тела с завершением
									this->_client->sendData(this->_rid, (this->_wireBody.data() + half), (this->_wireBody.size() - half), true);
							}
							// Если трейлеры заданы — отправляем их с завершением
							if(hasTrailers){
								// Трейлеры запроса
								proto::http::headers_t trailers;
								/**
								 * Перебираем трейлеры запроса
								 */
								for(const auto & item : this->_opt.trailers)
									// Добавляем трейлер в контейнер
									trailers.emplace(item.first, item.second, proto::http::headers_t::mode_t::REPLACE);
								// Отправляем трейлеры запроса
								this->_client->sendTrailers(this->_rid, trailers);
							}
						}
					// Если отправка идёт вытягивающим источником
					} else {
						// Отправляем заголовки запроса
						this->_rid = this->_client->sendHeaders(headers, (!hasBody));
						// Если запрос создан и тело задано
						if((this->_rid > 0) && hasBody){
							// Вытягиваемое тело запроса
							const string payload = this->_wireBody;
							// Размер порции источника
							const size_t chunk = this->_opt.pullChunk;
							// Позиция выданных данных источника
							auto offset = make_shared <size_t> (0);
							// Назначаем вытягивающий источник тела запроса
							this->_client->dataSource(this->_rid, [payload, offset, chunk](uint8_t * buffer, const size_t cap, bool & eof) noexcept -> int64_t {
								// Остаток невыданных данных тела
								const size_t left = (payload.size() - *offset);
								// Доступная ёмкость порции
								size_t size = ((left < cap) ? left : cap);
								// Если задана порция источника — ограничиваем её
								if((chunk > 0) && (size > chunk))
									// Ограничиваем порцию источника
									size = chunk;
								// Копируем данные тела в буфер
								if(size > 0)
									// Копируем октеты тела
									::memcpy(buffer, (payload.data() + *offset), size);
								// Сдвигаем позицию выданных данных
								*offset += size;
								// Выставляем признак конца тела
								eof = (*offset >= payload.size());
								// Выводим количество выданных октетов
								return static_cast <int64_t> (size);
							});
						}
					}
					// Если идентификатор запроса не получен — фиксируем отказ
					if(this->_rid == 0)
						// Фиксируем отказ отправки запроса
						this->failHop("failed to send request");
				/**
				 * Если возникает ошибка
				 */
				} catch(const exception & error) {
					// Фиксируем отказ отправки запроса
					this->failHop(error.what());
				}
			}
			/**
			 * @brief Метод обработки строки состояния ответа
			 *
			 * @param rid     идентификатор запроса
			 * @param code    код состояния ответа
			 * @param message сообщение состояния ответа
			 *
			 */
			void clientResponse(const uint64_t, const uint16_t code, const string & message) noexcept {
				// Запоминаем код состояния ответа
				this->_hop.code = code;
				// Запоминаем сообщение состояния ответа
				this->_hop.reason = message;
			}
			/**
			 * @brief Метод обработки заголовков ответа
			 *
			 * @param rid     идентификатор запроса
			 * @param headers заголовки ответа
			 *
			 */
			void clientHeaders(const uint64_t, const proto::http::headers_t & headers) noexcept {
				// Запоминаем заголовки ответа
				this->_hop.headers = headers;
				// Отмечаем получение заголовков ответа
				this->_hop.hasHeaders = true;
			}
			/**
			 * @brief Метод обработки трейлеров ответа
			 *
			 * @param rid      идентификатор запроса
			 * @param trailers трейлеры ответа
			 *
			 */
			void clientTrailers(const uint64_t, const proto::http::headers_t & trailers) noexcept {
				// Запоминаем трейлеры ответа
				this->_hop.trailers = trailers;
				// Отмечаем получение трейлеров ответа
				this->_hop.hasTrailers = true;
			}
			/**
			 * @brief Метод обработки фрагмента тела ответа
			 *
			 * @param rid  идентификатор запроса
			 * @param data буфер данных тела
			 * @param size размер буфера данных тела
			 * @param end  признак завершения тела
			 *
			 */
			void clientBody(const uint64_t, const uint8_t * data, const size_t size, const bool) noexcept {
				// Если данные переданы — дописываем их в тело ответа
				if((data != nullptr) && (size > 0))
					// Дописываем принятые октеты тела ответа
					this->_hop.body.append(reinterpret_cast <const char *> (data), size);
			}
			/**
			 * @brief Метод обработки завершения ответа
			 *
			 * @param rid идентификатор запроса
			 *
			 */
			void clientComplete(const uint64_t) noexcept {
				// Отмечаем успешное завершение обмена
				this->_done = true;
				// Если клиент работает во внешнем цикле — уведомляем ожидающего без остановки соединения
				if(this->_externalLoop)
					// Откладываем уведомление ожидающего о завершении обмена
					this->notifyExternalDone();
				// Иначе откладываем остановку на следующий опрос собственного цикла
				else if(this->_client != nullptr) {
					// Закрываем соединение и освобождаем события транспорта
					this->_client->close();
					// Запрашиваем отложенную остановку клиента
					this->requestStop();
				}
			}
			/**
			 * @brief Метод обработки отказа клиентского фасада
			 *
			 * @param code код отказа
			 *
			 */
			void clientError(const uint16_t code) noexcept {
				// Помечаем отказ обмена
				this->_failed = true;
				// Если текст отказа ещё не записан — записываем код
				if(this->_hop.error.empty())
					// Запоминаем код отказа
					this->_hop.error = ("client error " + fmk::itoa <uint16_t> (code, 10));
				// Если клиент работает во внешнем цикле — уведомляем ожидающего без остановки соединения
				if(this->_externalLoop)
					// Откладываем уведомление ожидающего о завершении обмена
					this->notifyExternalDone();
				// Иначе останавливаем клиента отложенно
				else if(this->_client != nullptr)
					// Запрашиваем отложенную остановку клиента
					this->requestStop();
			}
			/**
			 * @brief Метод обработки ошибки TLS
			 *
			 * @param error   код ошибки TLS
			 * @param message сообщение об ошибке TLS
			 *
			 */
			void clientTlsError([[maybe_unused]] const tls::coder::error_t error, const string & message) noexcept {
				// Фиксируем отказ TLS и завершаем ожидание обмена
				this->failHop("TLS error: " + message);
			}
			/**
			 * @brief Метод обработки отказа резолвинга DNS
			 *
			 * @param record тип записи DNS
			 * @param domain доменное имя отказа
			 *
			 */
			void clientDnsFailure([[maybe_unused]] const unit::dns_t::record_t record, const string & domain) noexcept {
				// Помечаем отказ обмена
				this->_failed = true;
				// Запоминаем доменное имя отказа резолвинга
				this->_hop.error = ("DNS failure: " + domain);
				// Если клиент работает во внешнем цикле — уведомляем ожидающего без остановки соединения
				if(this->_externalLoop)
					// Откладываем уведомление ожидающего о завершении обмена
					this->notifyExternalDone();
				// Иначе останавливаем клиента отложенно
				else if(this->_client != nullptr)
					// Запрашиваем отложенную остановку клиента
					this->requestStop();
			}
			/**
			 * @brief Метод обработки ответа PONG
			 *
			 * @param token токен проверки
			 *
			 */
			void clientPong(const uint64_t) noexcept {
				// Отмечаем получение ответа PONG
				this->_hop.pongSeen = true;
			}
			/**
			 * @brief Метод обработки ответа PING
			 *
			 * @param token токен проверки
			 *
			 */
			void clientPing(const uint64_t) noexcept {
				// Отмечаем получение кадра PING
				this->_hop.pingSent = true;
			}
		private:
			/**
			 * @brief Метод подготовки одного HTTP-обмена без перенаправлений
			 *
			 * @param options параметры обмена
			 * @return        признак успешной подготовки
			 *
			 */
			bool setupHop(const options_t & options) noexcept {
				// Разбираем адрес запроса
				uri_t uri;
				// Тип разобранного адреса
				const uri_t::type_t type = uri.parse(options.url);
				// Без HTTP или HTTPS адрес не поддерживается
				if((type != uri_t::type_t::HTTP) && (type != uri_t::type_t::HTTPS)){
					// Запоминаем текст отказа
					this->_hop.error = ("unsupported URL: " + options.url);
					// Выводим отказ подготовки
					return false;
				}
				// Схема запроса защищённая
				const bool tls = (type == uri_t::type_t::HTTPS);
				// Признак HTTP/3 поверх QUIC
				const bool quic = (options.version == version_t::HTTP3);
				// Тип сокета транспорта обмена
				const event::type_t socketType = (quic ? event::type_t::DATAGRAM : event::type_t::STREAM);
				// Протокол транспорта обмена
				const event::protocol_t protocol = (quic ? event::protocol_t::QUIC : event::protocol_t::TCP);
				// Хост запроса из разобранного адреса
				const string host = uri.host();
				// Порт запроса
				const uint16_t port = uri.port();
				// Адрес подключения
				string target = host;
				// Если задана подмена подключения для хоста — применяем её
				if(!options.resolveHost.empty() && fmk::compare(options.resolveHost, host))
					// Подменяем адрес подключения
					target = options.resolveAddr;
				// Объект проверки вида адреса подключения
				net_addr_t probe;
				// Вид адреса подключения
				const net_addr_t::type_t hostType = probe.host(target);
				// Признак IP-литерала
				const bool literal = ((hostType == net_addr_t::type_t::IPV4) || (hostType == net_addr_t::type_t::IPV6));
				// Семейство адресов обмена
				const event::family_t family = (
					(hostType == net_addr_t::type_t::IPV6) ?
					event::family_t::IPV6 :
					((hostType == net_addr_t::type_t::IPV4) ? event::family_t::IPV4 : options.family)
				);
				// Если адрес не IP-литерал — создаём DNS-резолвер
				if(!literal){
					// Создаём DNS-резолвер выбранного семейства
					this->_dns = make_unique <unit::dns_t> (family);
					// Если заданы собственные DNS-серверы — устанавливаем их
					if(!options.dnsServers.empty()){
						// Список DNS-серверов
						vector <string> servers;
						// Разделяем список DNS-серверов через запятую
						fmk::split(options.dnsServers, ",", servers);
						/**
						 * Убираем пробелы вокруг адресов DNS-серверов
						 */
						for(auto & server : servers)
							// Убираем пробелы по краям адреса DNS-сервера
							fmk::transform(server, fmk::transform_t::TRIM);
						// Устанавливаем DNS-серверы резолверу
						this->_dns->setServers(servers);
					}
					// Если выбран шифрованный протокол DNS
					if(options.dnsProtocol != unit::dns_t::protocol_t::UDP){
						// Устанавливаем порт DNS-сервера
						this->_dns->setTargetPort((options.dnsPort > 0) ? options.dnsPort : static_cast <uint16_t> ((options.dnsProtocol == unit::dns_t::protocol_t::DOT) ? 853 : 443));
						// Если имя сервера DNS задано
						if(!options.dnsServerName.empty())
							// Устанавливаем имя сервера для SNI и проверки сертификата
							this->_dns->setServerName(options.dnsServerName);
						// Устанавливаем путь HTTP-ресурса DNS over HTTPS
						this->_dns->setPath(options.dnsPath);
						// Если файл доверенных центров DNS задан
						if(!options.dnsCA.empty())
							// Устанавливаем файл доверенных центров
							this->_dns->setCAFile(options.dnsCA);
						// Если включены GREASE-значения
						if(options.dnsGrease)
							// Включаем GREASE-значения
							this->_dns->setGrease(true);
						// Если заданы алгоритмы сжатия цепочки сертификатов
						if(!options.dnsCompressors.empty())
							// Устанавливаем алгоритмы сжатия цепочки сертификатов
							this->_dns->setCertificateCompression(options.dnsCompressors);
						// Если включена OCSP-сшивка
						if(options.dnsOCSP)
							// Включаем OCSP-сшивку
							this->_dns->setOCSPStapling(true);
						// Если задан перечень конфигураций ECH
						if(!options.dnsECH.empty())
							// Устанавливаем перечень конфигураций ECH
							this->_dns->setECH(options.dnsECH);
						// Оставляем одно соединение в пуле резолверов
						this->_dns->init(family, 1);
						// Включаем выбранный протокол DNS
						this->_dns->setProtocol(options.dnsProtocol);
					// Иначе при явном порте применяем его к UDP-резолверу
					} else if(options.dnsPort > 0)
						// Устанавливаем порт DNS-сервера
						this->_dns->setTargetPort(options.dnsPort);
				}
				// Если обмен защищён или идёт по QUIC — создаём контекст TLS
				if(tls || quic){
					// Шаблон контекста безопасности клиента
					const tls::coder::id_t cts = tls::coder::io::context(event::node_t::CLIENT, protocol);
					// Устанавливаем имя сервера для SNI и проверки сертификата
					tls::coder::sni::set(cts, host);
					// Выбираем список ALPN протоколов
					vector <tls::coder::alpn_t> alpn;
					// Явно заданная версия HTTP/2
					if(options.version == version_t::HTTP2)
						// Согласуем HTTP/2 с откатом на HTTP/1.1
						alpn = {tls::coder::alpn_t{0, "h2"}, tls::coder::alpn_t{1, "http/1.1"}};
					// Явно заданная версия HTTP/3
					else if(options.version == version_t::HTTP3)
						// Устанавливаем ALPN HTTP/3
						alpn = {tls::coder::alpn_t{0, "h3"}};
					// Явно заданная версия HTTP/1.1
					else if(options.version == version_t::HTTP1_1)
						// Устанавливаем ALPN HTTP/1.1
						alpn = {tls::coder::alpn_t{0, "http/1.1"}};
					// Автоматический выбор протокола
					else
						// Устанавливаем оба протокола с приоритетом HTTP/1.1
						alpn = {tls::coder::alpn_t{0, "http/1.1"}, tls::coder::alpn_t{1, "h2"}};
					// Устанавливаем список ALPN протоколов
					tls::coder::alpn::set(cts, alpn);
					// Если проверка сертификата отключена — снимаем проверку
					if(options.insecure)
						// Отключаем проверку сертификата и имени сервера
						tls::coder::sni::validate(cts, false);
					// Иначе загружаем доверенные центры
					else {
						// Путь к файлу доверенных центров
						string caPath = options.cacert;
						// Если путь не задан — ищем системный файл
						if(caPath.empty())
							// Ищем системный файл доверенных центров
							caPath = systemCA();
						// Если файл доверенных центров найден — загружаем его
						if(!caPath.empty())
							// Загружаем доверенные центры
							Runner::loadCA(cts, caPath);
					}
					// Создаём транспортный контекст безопасности клиента
					this->_ctl = tls::coder::io::transport(cts);
				}
				// Создаём клиентский фасад в зависимости от наличия TLS и DNS
				if((this->_ctl > 0) && (this->_dns != nullptr))
					// Создаём фасад с контекстом TLS и DNS-резолвером
					this->_client = make_unique <client::web_t> (this->_ctl, this->_dns.get());
				// Только с контекстом TLS
				else if(this->_ctl > 0)
					// Создаём фасад с контекстом TLS
					this->_client = make_unique <client::web_t> (this->_ctl);
				// Только с DNS-резолвером
				else if(this->_dns != nullptr)
					// Создаём фасад без TLS с DNS-резолвером
					this->_client = make_unique <client::web_t> (0, this->_dns.get());
				// Без TLS и DNS
				else
					// Создаём фасад без TLS и DNS
					this->_client = make_unique <client::web_t> ();
				// Создаём событие клиента транспорта
				this->_client->init(family, socketType, protocol);
				// Устанавливаем опции неблокирующего обмена
				this->_client->setOptions(event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY);
				// Если транспорт QUIC — задаём параметры соединения
				if(quic){
					// Параметры соединения QUIC
					proto::quic::params::params_t params;
					// Устанавливаем таймаут простоя соединения
					params.maxIdleTimeout = 30000;
					// Устанавливаем лимит данных соединения
					params.initialMaxData = 1048576;
					// Устанавливаем лимит числа однонаправленных потоков
					params.initialMaxStreamsUni = 100;
					// Устанавливаем предельный размер датаграммы приложения
					params.maxDatagramFrameSize = 1200;
					// Устанавливаем лимит числа двунаправленных потоков
					params.initialMaxStreamsBidi = 100;
					// Устанавливаем лимит данных однонаправленных потоков
					params.initialMaxStreamDataUni = 262144;
					// Устанавливаем лимит данных локальных двунаправленных потоков
					params.initialMaxStreamDataBidiLocal = 262144;
					// Устанавливаем лимит данных удалённых двунаправленных потоков
					params.initialMaxStreamDataBidiRemote = 262144;
					// Применяем параметры соединения QUIC
					this->_client->params(params);
				}
				// Устанавливаем адрес цели подключения
				this->_client->setTarget(target);
				// Устанавливаем порт цели подключения
				this->_client->setTargetPort(port);
				// Версия HTTP фасада
				proto::http::version_t clientVersion = httpVersion(options.version);
				// На TLS версия HTTP/2 согласуется по ALPN с откатом на HTTP/1.1
				if((options.version == version_t::HTTP2) && tls)
					// Позволяем фасаду выбрать фронт по согласованному ALPN
					clientVersion = proto::http::version_t::NONE;
				// Устанавливаем версию HTTP фасада
				this->_client->version(clientVersion);
				// Отключаем автоматические перенаправления фасада
				this->_client->redirects(0);
				// Устанавливаем схему HTTP-авторизации
				proto::http::auth_t::type_t authType = proto::http::auth_t::type_t::NONE;
				/**
				 * Выбираем тип авторизации по схеме раннера
				 */
				switch(static_cast <uint8_t> (options.scheme)){
					// Basic-авторизация
					case static_cast <uint8_t> (scheme_t::BASIC):
						// Устанавливаем тип Basic
						authType = proto::http::auth_t::type_t::BASIC;
					break;
					// Digest-авторизация
					case static_cast <uint8_t> (scheme_t::DIGEST):
						// Устанавливаем тип Digest
						authType = proto::http::auth_t::type_t::DIGEST;
					break;
					// Bearer-авторизация
					case static_cast <uint8_t> (scheme_t::BEARER):
						// Устанавливаем тип Bearer
						authType = proto::http::auth_t::type_t::BEARER;
					break;
					// Подпись запроса HMAC
					case static_cast <uint8_t> (scheme_t::HMAC):
						// Устанавливаем тип HMAC
						authType = proto::http::auth_t::type_t::HMAC;
					break;
					// Без авторизации
					default:
						// Оставляем тип NONE
						authType = proto::http::auth_t::type_t::NONE;
					break;
				}
				// Устанавливаем схему авторизации
				this->_client->scheme(authType, hashFromName(options.hash));
				// Устанавливаем логин авторизации
				this->_client->user(options.user);
				// Устанавливаем пароль авторизации
				this->_client->pass(options.pass);
				// Устанавливаем токен доступа Bearer
				this->_client->token(options.token);
				// Устанавливаем метку подписи HMAC
				this->_client->label(options.label);
				// Устанавливаем идентификатор ключа HMAC
				this->_client->keyId(options.keyId);
				// Устанавливаем секретный ключ HMAC
				this->_client->key(options.key);
				// Если заданы встроенные кодеки сжатия — устанавливаем их
				if(!options.compressors.empty()){
					// Список встроенных методов компрессии
					vector <compressor::method_t> methods;
					/**
					 * Перебираем имена кодеков сжатия
					 */
					for(const string & name : options.compressors){
						// Метод компрессора по имени кодирования
						const compressor::method_t method = compressorFromName(name);
						// Если метод распознан — добавляем его
						if(method != compressor::method_t::NONE)
							// Добавляем метод компрессии
							methods.push_back(method);
					}
					// Устанавливаем встроенные кодеки компрессии
					this->_client->compressors(methods);
				}
				// Если задан произвольный кодек x-rev — регистрируем его
				if(options.customCodec)
					// Регистрируем произвольный кодек переворота октетов
					this->_client->codec("x-rev", [](const string_view, const void * buffer, const size_t size, vector <uint8_t> & result) noexcept -> bool {
						// Копируем октеты тела в результат
						result.assign(static_cast <const uint8_t *> (buffer), (static_cast <const uint8_t *> (buffer) + size));
						// Разворачиваем порядок октетов тела
						::reverse(result.begin(), result.end());
						// Выводим успешный результат
						return true;
					}, [](const string_view, const void * buffer, const size_t size, vector <uint8_t> & result) noexcept -> bool {
						// Копируем октеты тела в результат
						result.assign(static_cast <const uint8_t *> (buffer), (static_cast <const uint8_t *> (buffer) + size));
						// Разворачиваем порядок октетов тела
						::reverse(result.begin(), result.end());
						// Выводим успешный результат
						return true;
					});
				// Регистрируем коллбэк ответа PONG
				this->_client->on <void (const uint64_t)> ("pong", &Runner::clientPong, this, _1);
				// Регистрируем коллбэк открытия соединения
				this->_client->on <void (const uint64_t)> ("open", &Runner::clientOpen, this, _1);
				// Регистрируем коллбэк кадра PING
				this->_client->on <void (const uint64_t)> ("ping", &Runner::clientPing, this, _1);
				// Регистрируем коллбэк отказа фасада
				this->_client->on <void (const uint16_t)> ("error", &Runner::clientError, this, _1);
				// Регистрируем коллбэк завершения ответа
				this->_client->on <void (const uint64_t)> ("complete", &Runner::clientComplete, this, _1);
				// Регистрируем коллбэк ошибки TLS
				this->_client->on <void (const tls::coder::error_t, const string &)> ("error_tls", &Runner::clientTlsError, this, _1, _2);
				// Регистрируем коллбэк заголовков ответа
				this->_client->on <void (const uint64_t, const proto::http::headers_t &)> ("headers", &Runner::clientHeaders, this, _1, _2);
				// Регистрируем коллбэк трейлеров ответа
				this->_client->on <void (const uint64_t, const proto::http::headers_t &)> ("trailers", &Runner::clientTrailers, this, _1, _2);
				// Регистрируем коллбэк отказа DNS
				this->_client->on <void (const unit::dns_t::record_t, const string &)> ("failure_dns", &Runner::clientDnsFailure, this, _1, _2);
				// Регистрируем коллбэк строки состояния ответа
				this->_client->on <void (const uint64_t, const uint16_t, const string &)> ("response", &Runner::clientResponse, this, _1, _2, _3);
				// Регистрируем коллбэк тела ответа
				this->_client->on <void (const uint64_t, const uint8_t *, const size_t, const bool)> ("body", &Runner::clientBody, this, _1, _2, _3, _4);
				// Выводим успешный результат подготовки
				return true;
			}
			/**
			 * @brief Метод выполнения одного HTTP-обмена
			 *
			 * @param options параметры обмена
			 * @return        итоги обмена
			 *
			 */
			hop_t runHop(const options_t & options) noexcept {
				// Сбрасываем идентификаторы обмена
				this->_ctl = 0;
				// Задаём значение _rid
				this->_rid = 0;
				// Сбрасываем признаки обмена
				this->_done = false;
				// Задаём значение _failed
				this->_failed = false;
				// Признак успешной подготовки обмена
				bool prepared = false;
				// Задаём значение _timedOut
				this->_timedOut = false;
				// Задаём значение _stopRequested
				this->_stopRequested = false;
				// Задаём значение _notifyDone
				this->_notifyDone = nullptr;
				// Сохраняем параметры обмена
				this->_opt = options;
				// Сбрасываем итоги обмена
				this->_hop = hop_t();
				// Запоминаем адрес и метод запроса в итогах
				this->_hop.url = options.url;
				// Задаём значение _hop.method
				this->_hop.method = options.method;
				// Задаём значение _externalLoop
				this->_externalLoop = options.externalLoop;
				// Очищаем тело запроса после сжатия
				this->_wireBody.clear();
				// Если клиент работает во внешнем уже запущенном цикле событий
				if(this->_externalLoop && options.post){
					// Обещание завершения обмена во внешнем цикле
					this->_externalFinished = make_shared <promise <void>> ();
					// Ожидание завершения обмена во внешнем цикле
					future <void> waiter = this->_externalFinished->get_future();
					// Запоминаем функцию планирования задач внешнего цикла
					this->_externalPost = options.post;
					// Готовим клиент и запускаем его в потоке внешнего цикла событий
					options.post([this, &prepared]() noexcept {
						// Готовим клиентский фасад в потоке цикла
						prepared = this->setupHop(this->_opt);
						// Если клиент подготовлен — запускаем его во внешнем цикле
						if(prepared){
							// Запускаем клиент во внешнем цикле
							if(this->_client != nullptr)
								// Запускаем клиент
								this->_client->start();
						// Если подготовка не удалась — уведомляем ожидающего
						} else
							// Откладываем уведомление о завершении обмена
							this->notifyExternalDone();
					});
					// Ожидаем завершения обмена в пределах сторожевого таймаута
					if(waiter.wait_for(chrono::milliseconds(options.timeout)) == future_status::timeout){
						// Помечаем срабатывание сторожевого таймаута
						this->_timedOut = true;
						// Обещание завершения отмены клиента во внешнем цикле
						auto cancelled = make_shared <promise <void>> ();
						// Ожидание завершения отмены клиента
						future <void> cancelWaiter = cancelled->get_future();
						// Планируем остановку клиента и снятие колбэков в потоке внешнего цикла
						options.post([this, cancelled]() noexcept {
							// Снимаем колбэки и останавливаем клиент во внешнем цикле
							if(this->_client != nullptr){
								// Очищаем функции обратного вызова клиента
								this->_client->callback(callback_t());
								// Останавливаем клиент
								this->_client->stop();
							}
							/**
							 * Выполняем перехват ошибок
							 */
							try {
								// Устанавливаем значение завершения отмены
								cancelled->set_value();
							/**
							 * Если возникает ошибка
							 */
							} catch(const exception &) {}
						});
						// Ожидаем выполнения отмены до одной секунды
						cancelWaiter.wait_for(chrono::seconds(1));
					}
				// Иначе клиент запускает собственный цикл событий в фоновом потоке
				} else {
					// Готовим клиентский фасад текущего обмена
					prepared = this->setupHop(options);
					// Если подготовка не удалась — выводим итоги обмена
					if(!prepared)
						// Выводим итоги обмена
						return this->_hop;
					// Создаём событие уведомителя сторожевого таймаута
					if(this->_watchdog == 0){
						// Создаём событие уведомителя
						this->_watchdog = this->_notifier.create();
						// Регистрируем обработчик события уведомителя
						this->_notifier.on <void (const event::id_t, const size_t)> ("trigger", &Runner::watchdog, this, _1, _2);
					}
					// Обещание завершения фонового цикла событий
					promise <void> finished;
					// Ожидание завершения фонового цикла событий
					future <void> waiter = finished.get_future();
					// Запускаем цикл событий клиента в фоновом потоке
					thread worker([this, &finished]() noexcept {
						// Запускаем цикл событий клиента
						this->_client->start();
						// Сигнализируем завершение фонового потока
						finished.set_value();
					});
					// Ожидаем завершения обмена в пределах сторожевого таймаута
					if(waiter.wait_for(chrono::milliseconds(options.timeout)) == future_status::timeout){
						// Октет сигнала сторожевого таймаута
						const uint8_t signal = 1;
						// Передаём сигнал остановки через уведомитель
						this->_notifier.trigger(this->_watchdog, &signal, sizeof(signal));
						// Ожидаем завершения фонового потока после сигнала
						waiter.wait_for(chrono::seconds(3));
					}
					// Дожидаемся завершения фонового потока
					if(worker.joinable())
						// Соединяем фоновый поток
						worker.join();
				}
				// Во внешнем цикле удерживаем клиента до остановки цикла сервера
				if(options.externalLoop){
					// Снимаем колбэки потребителя с завершённого клиента
					if(this->_client != nullptr)
						// Очищаем функции обратного вызова клиента
						this->_client->callback(callback_t());
					// Удерживаем клиентский фасад до остановки внешнего цикла
					Runner::park(::move(this->_client), (options.version == version_t::HTTP3));
					// Удерживаем DNS-резолвер до остановки внешнего цикла
					if(this->_dns != nullptr)
						// Переносим DNS-резолвер в список удерживаемых
						Runner::parkedResolvers().push_back(::move(this->_dns));
					// Сбрасываем обещание завершения внешнего обмена
					this->_externalFinished = nullptr;
					// Сбрасываем функцию планирования внешнего цикла
					this->_externalPost = nullptr;
				// В собственном цикле удерживаем фасады до конца работы раннера
				} else {
					// Удерживаем завершённый клиентский фасад до конца работы раннера
					if(this->_client != nullptr)
						// Переносим клиентский фасад в список завершённых
						this->_retiredClients.push_back(::move(this->_client));
					// Удерживаем завершённый DNS-резолвер до конца работы раннера
					if(this->_dns != nullptr)
						// Переносим DNS-резолвер в список завершённых
						this->_retiredDns.push_back(::move(this->_dns));
				}
				// Формируем итог обмена
				this->_hop.ok = (this->_done && !this->_failed && !this->_timedOut && (this->_hop.code != 0));
				// Если сработал сторожевой таймаут — фиксируем причину
				if(this->_timedOut){
					// Помечаем таймаут в итогах
					this->_hop.timedOut = true;
					// Записываем текст таймаута, если причина ещё не установлена
					if(this->_hop.error.empty())
						// Записываем текст таймаута
						this->_hop.error = "timeout";
				}
				// Если отказ ещё не описан — записываем общий текст
				if(!this->_hop.ok && this->_hop.error.empty())
					// Записываем общий текст отказа
					this->_hop.error = "request failed";
				// Выводим итоги обмена
				return this->_hop;
			}
		public:
			/**
			 * @brief Метод выполнения запроса с цепочкой перенаправлений
			 *
			 * @param options параметры запроса
			 * @return        итоги выполнения
			 *
			 */
			result_t execute(const options_t & options) noexcept {
				// Итоги выполнения запроса
				result_t result;
				// Счётчик выполненных перенаправлений
				uint8_t redirects = 0;
				// Текущий адрес запроса
				string url = options.url;
				// Текущее тело запроса
				string body = options.body;
				// Текущий метод запроса
				string method = options.method;
				// Текущие заголовки запроса
				vector <pair <string, string>> headers = options.headers;
				// Текущие трейлеры запроса
				vector <pair <string, string>> trailers = options.trailers;
				/**
				 * Выполняем цепочку запросов до не-редиректа или исчерпания лимита
				 */
				for(;;){
					// Параметры текущего шага цепочки
					options_t hop = options;
					// Устанавливаем текущий адрес шага
					hop.url = url;
					// Устанавливаем текущее тело шага
					hop.body = body;
					// Устанавливаем текущий метод шага
					hop.method = method;
					// Устанавливаем текущие заголовки шага
					hop.headers = headers;
					// Устанавливаем текущие трейлеры шага
					hop.trailers = trailers;
					// Итоги текущего шага цепочки
					hop_t current;
					/**
					 * Выполняем обмен с повторами при таймауте во внешнем цикле
					 */
					for(uint8_t attempt = 0; ; attempt++){
						// Выполняем один обмен шага цепочки
						current = this->runHop(hop);
						// Прерываем повторы при успехе, отсутствии таймаута или исчерпании попыток
						if(current.ok || !current.timedOut || !options.externalLoop || (attempt >= options.retries))
							// Выходим из цикла повторов
							break;
					}
					// Добавляем итоги шага в историю
					result.hops.push_back(current);
					// Запоминаем итоги последнего шага
					result.last = current;
					// Если шаг завершился отказом — прекращаем цепочку
					if(!current.ok){
						// Отмечаем отказ выполнения
						result.ok = false;
						// Выходим из цепочки
						break;
					}
					// Признак ответа перенаправления
					const bool redirected = (
						((current.code == 301) || (current.code == 302) || (current.code == 303) ||
						 (current.code == 307) || (current.code == 308)) &&
						current.headers.has("Location")
					);
					// Если следование выключено или ответ не является перенаправлением
					if(!options.follow || !redirected){
						// Отмечаем успешное выполнение
						result.ok = true;
						// Выходим из цепочки
						break;
					}
					// Если предел перенаправлений исчерпан
					if(redirects >= options.redirects){
						// Отмечаем отказ по пределу перенаправлений
						result.ok = false;
						// Записываем причину отказа
						result.last.error = "too many redirects";
						// Выходим из цепочки
						break;
					}
					// Адрес перенаправления из заголовка ответа
					string location = current.headers.at("Location");
					// Убираем пробелы по краям адреса перенаправления
					fmk::transform(location, fmk::transform_t::TRIM);
					// Разбираем текущий адрес
					uri_t uri;
					// Загружаем текущий адрес в разбор
					uri.parse(url);
					// Разрешаем адрес перенаправления относительно текущего
					uri_t next = uri;
					// Если адрес перенаправления не разрешён — прекращаем цепочку
					if(location.empty() || !next.resolve(location)){
						// Отмечаем отказ разрешения адреса
						result.ok = false;
						// Записываем причину отказа
						result.last.error = ("cannot resolve redirect location: " + location);
						// Выходим из цепочки
						break;
					}
					// Признак смены origin
					const bool crossOrigin = !uri.sameOrigin(next);
					// Обновляем текущий адрес
					url = next.print();
					// Увеличиваем счётчик перенаправлений
					redirects++;
					// Признак смены метода на GET
					bool getMode = false;
					// При коде 303 метод меняется на GET кроме HEAD
					if(current.code == 303)
						// Разрешаем смену метода на GET
						getMode = (methodFromName(method) != proto::http::method_t::HEAD);
					// При кодах 301 и 302 метод POST меняется на GET
					else if(((current.code == 301) || (current.code == 302)) && (methodFromName(method) == proto::http::method_t::POST))
						// Разрешаем смену метода на GET
						getMode = true;
					// Если требуется смена метода на GET — очищаем тело
					if(getMode){
						// Устанавливаем метод GET
						method = "GET";
						// Очищаем тело запроса
						body.clear();
						// Очищаем трейлеры запроса
						trailers.clear();
						// Убираем заголовки тела прежнего запроса
						headers.erase(remove_if(headers.begin(), headers.end(), [](const pair <string, string> & item) noexcept -> bool {
							// Удаляем заголовки длины, типа и кодирования тела
							return (
								fmk::compare(item.first, "Content-Length") ||
								fmk::compare(item.first, "Content-Type") ||
								fmk::compare(item.first, "Content-Encoding")
							);
						}), headers.end());
					}
					// При смене origin убираем заголовок авторизации
					if(crossOrigin)
						// Удаляем заголовок Authorization при смене origin
						headers.erase(remove_if(headers.begin(), headers.end(), [](const pair <string, string> & item) noexcept -> bool {
							// Удаляем заголовок авторизации прежнего origin
							return fmk::compare(item.first, "Authorization");
						}), headers.end());
				}
				// Возвращаем итоги выполнения
				return result;
			}
			/**
			 * @brief Метод выполнения одиночного запроса без перенаправлений
			 *
			 * @param options параметры запроса
			 * @return        итоги обмена
			 *
			 */
			hop_t single(const options_t & options) noexcept {
				// Копия параметров без следования перенаправлениям
				options_t hop = options;
				// Отключаем следование перенаправлениям
				hop.follow = false;
				// Выполняем один обмен
				return this->runHop(hop);
			}
			/**
			 * @brief Метод получения склада завершённых клиентов внешнего цикла
			 *
			 * @return склад завершённых клиентов
			 *
			 */
			static vector <unique_ptr <client::web_t>> & parkedClients() noexcept {
				// Общий склад завершённых клиентов внешнего цикла
				static auto * clients = new vector <unique_ptr <client::web_t>> ();
				// Выводим склад завершённых клиентов
				return * clients;
			}
			/**
			 * @brief Метод получения склада завершённых QUIC-клиентов внешнего цикла
			 *
			 * @return склад завершённых QUIC-клиентов
			 *
			 */
			static vector <unique_ptr <client::web_t>> & parkedQuicClients() noexcept {
				// Общий склад завершённых QUIC-клиентов внешнего цикла
				static auto * clients = new vector <unique_ptr <client::web_t>> ();
				// Выводим склад завершённых QUIC-клиентов
				return * clients;
			}
			/**
			 * @brief Метод получения склада завершённых резолверов внешнего цикла
			 *
			 * @return склад завершённых резолверов
			 *
			 */
			static vector <unique_ptr <unit::dns_t>> & parkedResolvers() noexcept {
				// Общий склад завершённых резолверов внешнего цикла
				static auto * resolvers = new vector <unique_ptr <unit::dns_t>> ();
				// Выводим склад завершённых резолверов
				return * resolvers;
			}
			/**
			 * @brief Метод удержания завершённого клиента внешнего цикла
			 *
			 * @param client завершённый клиентский фасад
			 *
			 */
			static void park(unique_ptr <client::web_t> client, const bool quic = false) noexcept {
				// Удерживаем клиент до остановки внешнего цикла
				if(client != nullptr){
					// QUIC-клиенты удерживаем отдельно до конца работы процесса
					if(quic)
						// Переносим QUIC-клиент в отдельный список
						Runner::parkedQuicClients().push_back(::move(client));
					// Остальные клиенты удерживаем до освобождения цикла
					else
						// Переносим клиент в список удерживаемых
						Runner::parkedClients().push_back(::move(client));
				}
			}
			/**
			 * @brief Конструктор класса "Runner"
			 *
			 */
			explicit Runner() noexcept :
			 _done(false), _failed(false),
			 _timedOut(false), _externalLoop(false),
			 _stopRequested(false), _rid(0), _ctl(0),
			 _watchdog(0), _wireBody{""},
			 _dns(nullptr), _client(nullptr),
			 _externalFinished(nullptr),
			 _notifyDone(nullptr), _externalPost(nullptr) {}
	} runner_t;
};

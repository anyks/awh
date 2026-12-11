/**
 * @file anchor.cpp
 * @date 2026-12-09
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
 * @brief Пример работы с якорем срока жизни: подпись доказательства и чтение контейнера с проверкой
 *        доказательства на якоре сервиса меток времени, модуля TPM либо аппаратного токена
 *
 * @details Обмен с сервисом меток времени идёт по HTTP, с модулем TPM — по локальному сокету, оба
 *          транспорта собраны на сокетах POSIX. PIN токена берётся из переменной окружения
 *          `AWH_HONEY_TOKEN_PIN` либо из файла `~/.awh-honey-token-pin`: в параметрах он не подаётся
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартные модули
 */
#include <string>
#include <vector>
#include <cstdint>
#include <cstring>
#include <cstdlib>
#include <fstream>
#include <iostream>

/**
 * Подключаем заголовочные файлы проекта
 */
#include <sys/fs.hpp>
#include <sys/fmk.hpp>
#include <args/args.hpp>
#include <cryptography/honey.hpp>

/**
 * @brief Условие сборки транспортов на сокетах POSIX
 *
 */
#if !defined(_WIN32) && !defined(_WIN64)
	#include <unistd.h>
	#include <netdb.h>
	#include <sys/un.h>
	#include <sys/socket.h>
#endif

/**
 * Используем пространство имён AWH
 */
using namespace awh;
/**
 * Используем стандартное пространство имён
 */
using namespace std;
/**
 * Используем пространство имён параметров запуска
 */
using namespace awh::args;

/**
 * @brief Функция чтения файла в буфер
 *
 * @param address путь файла
 * @return        содержимое файла
 *
 */
static vector <uint8_t> readOf(const string & address) noexcept {
	// Содержимое файла
	vector <uint8_t> payload;
	// Читаем файл
	fs::readfile(address, 0x10000, [&payload](const void * buffer, const size_t size) noexcept -> void {
		// Данные очередной части файла
		const uint8_t * data = static_cast <const uint8_t *> (buffer);
		// Дописываем часть файла в содержимое
		payload.insert(payload.end(), data, (data + size));
	});
	// Выводим содержимое файла
	return payload;
}
/**
 * @brief Функция записи буфера в файл
 *
 * @param address путь файла
 * @param data    буфер записи
 * @return        признак того, что файл записан
 *
 */
static bool writeOf(const string & address, const vector <uint8_t> & data) noexcept {
	// Путь временного файла
	string temporary = "";
	// Дескриптор временного файла
	const fs::handle_file_t handle = fs::temporary(address, temporary);
	// Признак записанного временного файла
	const bool written = ((data.empty() || fs::write(temporary, data.data(), data.size(), fs::seek_t::BEGIN, 0, handle)) && fs::flush(temporary, true, handle));
	// Выводим результат записи
	return (written && fs::replaceAddress(temporary, address));
}
/**
 * @brief Функция получения значения переменной окружения
 *
 * @param name имя переменной окружения
 * @return     значение переменной окружения либо пустая строка
 *
 */
static string envOf(const char * name) noexcept {
	// Значение переменной окружения
	const char * value = ::getenv(name);
	// Выводим значение переменной окружения
	return (value == nullptr ? string() : string(value));
}
/**
 * @brief Функция чтения текстового файла
 *
 * @param address путь файла
 * @return        содержимое файла без окружающих пробелов и переводов строки
 *
 */
static string textOf(const string & address) noexcept {
	// Содержимое файла
	string text = "";
	// Читаем файл
	fs::readfile(address, 0x1000, [&text](const void * buffer, const size_t size) noexcept -> void {
		// Данные очередной части файла
		const char * bytes = static_cast <const char *> (buffer);
		// Дописываем часть файла в содержимое
		text.append(bytes, size);
	});
	// Начало содержимого без пробелов
	const size_t begin = text.find_first_not_of(" \t\r\n");
	// Если содержимое пусто
	if(begin == string::npos)
		// Выводим пустую строку
		return "";
	// Конец содержимого без пробелов
	const size_t end = text.find_last_not_of(" \t\r\n");
	// Выводим содержимое файла
	return text.substr(begin, (end - begin + 1));
}
/**
 * @brief Функция получения PIN токена
 *
 * @return PIN токена из окружения либо из файла, пустая строка при отсутствии
 *
 */
static string pinOf() noexcept {
	// PIN из окружения
	string pin = ::envOf("AWH_HONEY_TOKEN_PIN");
	// Если PIN в окружении задан
	if(!pin.empty())
		// Выводим PIN токена
		return pin;
	// Путь файла с PIN
	const string file = ::envOf("AWH_HONEY_TOKEN_PIN_FILE");
	// Домашний каталог пользователя
	const char * home = ::getenv("HOME");
	// Если путь файла задан
	if(!file.empty())
		// Читаем PIN из заданного файла
		return ::textOf(file);
	// Выводим PIN из файла домашнего каталога
	return (home == nullptr ? string() : ::textOf((string(home) + "/.awh-honey-token-pin")));
}
/**
 * @brief Условие сборки функций обмена по сокетам
 *
 */
#if !defined(_WIN32) && !defined(_WIN64)
	/**
	 * @brief Функция чтения заданного числа октетов из сокета
	 *
	 * @param sock   дескриптор сокета
	 * @param buffer накопитель прочитанного
	 * @param place  место, с которого читаем
	 * @param size   число октетов
	 * @return       признак того, что октеты прочитаны
	 *
	 */
	static bool readSocket(const int32_t sock, vector <uint8_t> & buffer, const size_t place, const size_t size) noexcept {
		// Место, до которого чтение дошло
		size_t offset = place;
		/**
		 * Читаем, пока не набрано заданное число октетов
		 */
		while(offset < (place + size)){
			// Число прочитанных октетов за раз
			const ssize_t got = ::recv(sock, (buffer.data() + offset), ((place + size) - offset), 0);
			// Если чтение отказало
			if(got <= 0)
				// Октеты не прочитаны
				return false;
			// Сдвигаем место чтения
			offset += static_cast <size_t> (got);
		}
		// Октеты прочитаны
		return true;
	}
	/**
	 * @brief Функция записи буфера в сокет целиком
	 *
	 * @param sock   дескриптор сокета
	 * @param buffer буфер записи
	 * @return       признак того, что буфер записан
	 *
	 */
	static bool writeSocket(const int32_t sock, const vector <uint8_t> & buffer) noexcept {
		// Место, до которого запись дошла
		size_t place = 0;
		/**
		 * Записываем буфер целиком
		 */
		while(place < buffer.size()){
			// Число записанных октетов за раз
			const ssize_t sent = ::send(sock, (buffer.data() + place), (buffer.size() - place), 0);
			// Если запись отказала
			if(sent <= 0)
				// Буфер не записан
				return false;
			// Сдвигаем место записи
			place += static_cast <size_t> (sent);
		}
		// Буфер записан
		return true;
	}
	/**
	 * @brief Функция получения транспорта обмена с модулем TPM
	 *
	 * @param address путь локального сокета модуля
	 * @return        функция обмена с модулем TPM
	 *
	 */
	static honey::tpm_t::transport_t tpmTransport(const string & address) noexcept {
		// Выводим функцию обмена с модулем TPM
		return [address](const vector <uint8_t> & command, vector <uint8_t> & response) -> bool {
			// Сокет модуля
			const int32_t sock = ::socket(AF_UNIX, SOCK_STREAM, 0);
			// Если сокет не создан
			if(sock < 0)
				// Обмен не состоялся
				return false;
			// Адрес сокета модуля
			struct sockaddr_un target;
			// Очищаем адрес сокета
			::memset(&target, 0, sizeof(target));
			// Семейство адреса сокета
			target.sun_family = AF_UNIX;
			// Путь сокета модуля
			::strncpy(target.sun_path, address.c_str(), (sizeof(target.sun_path) - 1));
			// Признак состоявшегося обмена
			bool result = false;
			// Если сокет подключён и команда записана
			if((::connect(sock, reinterpret_cast <struct sockaddr *> (&target), sizeof(target)) == 0) && ::writeSocket(sock, command)){
				// Заголовок ответа модуля
				vector <uint8_t> head(10, 0x00);
				// Если заголовок прочитан
				if(::readSocket(sock, head, 0, head.size())){
					// Размер ответа целиком
					const size_t size = ((static_cast <size_t> (head[2]) << 24) | (static_cast <size_t> (head[3]) << 16) | (static_cast <size_t> (head[4]) << 8) | head[5]);
					// Если размер ответа годен
					if((size >= 10) && (size <= 0x10000)){
						// Готовим ответ целиком
						response.assign(size, 0x00);
						// Переносим заголовок в ответ
						::memcpy(response.data(), head.data(), head.size());
						// Если тело ответа прочитано
						result = ((size == 10) || ::readSocket(sock, response, 10, (size - 10)));
					}
				}
			}
			// Закрываем сокет модуля
			::close(sock);
			// Выводим признак состоявшегося обмена
			return result;
		};
	}
	/**
	 * @brief Функция получения транспорта обмена с сервисом меток времени
	 *
	 * @param host адрес узла сервиса
	 * @param port порт сервиса
	 * @param path путь запроса сервиса
	 * @return     функция обмена с сервисом меток времени
	 *
	 */
	static honey::tsa_t::transport_t tsaTransport(const string & host, const string & port, const string & path) noexcept {
		// Выводим функцию обмена с сервисом меток времени
		return [host, port, path](const vector <uint8_t> & request, vector <uint8_t> & response) -> bool {
			// Сведения об узле сервиса
			struct addrinfo hints;
			// Очищаем сведения об узле
			::memset(&hints, 0, sizeof(hints));
			// Семейство адресов узла
			hints.ai_family = AF_UNSPEC;
			// Вид сокета узла
			hints.ai_socktype = SOCK_STREAM;
			// Список адресов узла
			struct addrinfo * list = nullptr;
			// Если адреса узла не получены
			if(::getaddrinfo(host.c_str(), port.c_str(), &hints, &list) != 0)
				// Обмен не состоялся
				return false;
			// Сокет сервиса
			int32_t sock = -1;
			/**
			 * Перебираем адреса узла сервиса
			 */
			for(struct addrinfo * item = list; item != nullptr; item = item->ai_next){
				// Сокет очередного адреса
				sock = ::socket(item->ai_family, item->ai_socktype, item->ai_protocol);
				// Если сокет создан и подключён
				if((sock >= 0) && (::connect(sock, item->ai_addr, item->ai_addrlen) == 0))
					// Адрес найден
					break;
				// Если сокет создан
				if(sock >= 0){
					// Закрываем сокет
					::close(sock);
					// Сокета нет
					sock = -1;
				}
			}
			// Освобождаем список адресов узла
			::freeaddrinfo(list);
			// Если сокет не подключён
			if(sock < 0)
				// Обмен не состоялся
				return false;
			// Заголовок запроса сервису
			const string head = ("POST " + path + " HTTP/1.1\r\nHost: " + host + "\r\nContent-Type: application/timestamp-query\r\nContent-Length: " + to_string(request.size()) + "\r\nConnection: close\r\n\r\n");
			// Буфер запроса сервису
			vector <uint8_t> message(head.begin(), head.end());
			// Дописываем тело запроса
			message.insert(message.end(), request.begin(), request.end());
			// Признак состоявшегося обмена
			bool result = false;
			// Если запрос записан
			if(::writeSocket(sock, message)){
				// Ответ сервиса целиком
				vector <uint8_t> raw;
				// Очередная часть ответа
				uint8_t part[4096];
				/**
				 * Читаем ответ сервиса до закрытия соединения
				 */
				while(true){
					// Число прочитанных октетов за раз
					const ssize_t got = ::recv(sock, part, sizeof(part), 0);
					// Если чтение закончилось
					if(got <= 0)
						// Выходим из чтения
						break;
					// Дописываем часть ответа
					raw.insert(raw.end(), part, (part + got));
				}
				// Ищем начало тела ответа
				const string text(raw.begin(), raw.end());
				// Позиция пустой строки заголовков
				const size_t place = text.find("\r\n\r\n");
				// Если тело ответа найдено
				if(place != string::npos){
					// Тело ответа
					const vector <uint8_t> body((raw.begin() + place + 4), raw.end());
					// Если тело ответа не пусто
					if(!body.empty()){
						// Отдаём тело ответа
						response = body;
						// Обмен состоялся
						result = true;
					}
				}
			}
			// Закрываем сокет сервиса
			::close(sock);
			// Выводим признак состоявшегося обмена
			return result;
		};
	}
#endif

/**
 * @brief Функция вывода справки по командам
 *
 * @param args объект сбора параметров запуска
 *
 */
static void usageOf(const args_t & args) noexcept {
	// Справка по командам примера
	const string commands = "commands:\n"
		"  stamp <container> <proof>           sign the lifetime proof of a container\n"
		"  open  <container> <payload> <proof> read a container with the check of its proof\n"
		"anchors: token, tpm, tsa; clock for the token: tsa or tpm\n";
	// Выводим справку по командам
	cout << commands;
	// Выводим подсказку по параметрам запуска
	cout << args.usage() << endl;
}
/**
 * @brief Точка входа
 *
 * @param argc длина массива параметров
 * @param argv массив параметров
 * @return     код завершения
 *
 */
int32_t main(int32_t argc, char * argv[]){
	/**
	 * @brief Заводим модуль ядра первым делом
	 *
	 * @note Заведение захватывает выдачу памяти процесса и обязательно идти
	 *       ДО всякой выдачи и ДО порождения потоков
	 *
	 */
	fmk::initialize();
	// Объект сбора параметров запуска приложения
	args_t args;
	// Задаём название и назначение приложения для справки
	args.schema().application("cryptography-anchor", "пример якоря срока жизни honey-контейнера");
	// Заводим описание параметра пароля
	static_cast <void> (args.schema().add("password", 'p', Schema::value_t::REQUIRED, "пароль вывода ключа"));
	// Заводим описание параметра якоря подписи
	static_cast <void> (args.schema().add("anchor", 'a', Schema::value_t::REQUIRED, "якорь подписи: token, tpm, tsa"));
	// Заводим описание параметра якоря времени
	static_cast <void> (args.schema().add("clock", 'k', Schema::value_t::OPTIONAL, "якорь времени для токена: tsa либо tpm"));
	// Заводим описание параметра срока жизни
	static_cast <void> (args.schema().add("expires", 'e', Schema::value_t::OPTIONAL, "срок жизни в секундах, по умолчанию час от текущего времени"));
	// Заводим описание параметра узла сервиса меток
	static_cast <void> (args.schema().add("tsa", 't', Schema::value_t::OPTIONAL, "узел сервиса меток времени в виде host:port"));
	// Заводим описание параметра пути сервиса меток
	static_cast <void> (args.schema().add("tsa-path", 0x00, Schema::value_t::OPTIONAL, "путь запроса сервиса меток времени"));
	// Заводим описание параметра сертификата доверия
	static_cast <void> (args.schema().add("trust", 0x00, Schema::value_t::OPTIONAL, "сертификат цепочки сервиса в кодировке DER"));
	// Заводим описание параметра сокета модуля TPM
	static_cast <void> (args.schema().add("tpm", 0x00, Schema::value_t::OPTIONAL, "путь локального сокета модуля TPM"));
	// Заводим описание параметра модуля токена
	static_cast <void> (args.schema().add("token-module", 0x00, Schema::value_t::OPTIONAL, "путь к динамическому модулю PKCS#11"));
	// Заводим описание параметра адреса токена
	static_cast <void> (args.schema().add("token-uri", 0x00, Schema::value_t::OPTIONAL, "адрес токена и ключа в записи RFC 7512"));
	// Заводим описание параметра схемы подписи токена
	static_cast <void> (args.schema().add("token-scheme", 0x00, Schema::value_t::OPTIONAL, "схема подписи токена: pkcs1, pss, ecdsa"));
	// Заводим описание параметра справки
	static_cast <void> (args.schema().add("help", 'h', Schema::value_t::NONE, "вывести справку"));
	// Разбираем доводы запуска приложения
	if(!args.parse(argc, const_cast <const char **> (argv))){
		/**
		 * Перебираем отказы разбора доводов запуска
		 */
		for(auto & error : args.errors())
			// Выводим сообщение об отказе разбора
			cout << message(error.first) << endl;
		// Выводим справку по запуску
		::usageOf(args);
		// Завершаем работу
		return EXIT_FAILURE;
	}
	// Позиционные доводы запуска
	const vector <string> & operands = args.operands();
	// Если запрошена справка либо команда не задана
	if(args.has("help") || operands.empty()){
		// Выводим справку по запуску
		::usageOf(args);
		// Завершаем работу
		return (args.has("help") ? EXIT_SUCCESS : EXIT_FAILURE);
	}
	// Команда примера
	const string command = operands[0];
	// Вид якоря подписи
	const string kind = (args.has("anchor") ? args.get <string> ("anchor") : "");
	// Пароль вывода ключа
	const string password = (args.has("password") ? args.get <string> ("password") : "");
	// Если команда не stamp и не open
	if((command != "stamp") && (command != "open")){
		// Выводим сообщение о неизвестной команде
		cout << "unknown command: " << command << endl;
		// Выводим справку по запуску
		::usageOf(args);
		// Завершаем работу
		return EXIT_FAILURE;
	}
	// Если позиционных доводов не хватает либо пароль не задан
	if((operands.size() < 3) || password.empty()){
		// Выводим сообщение об отказе
		cout << "not enough operands or no password" << endl;
		// Выводим справку по запуску
		::usageOf(args);
		// Завершаем работу
		return EXIT_FAILURE;
	}
/**
 * @brief Условие отказа на системе без сокетов POSIX
 *
 */
#if defined(_WIN32) || defined(_WIN64)
	// Выводим сообщение об отказе
	cout << "the example is built on POSIX sockets: not available on this system" << endl;
	// Завершаем работу
	return EXIT_FAILURE;
/**
 * @brief Иначе пример собирается на сокетах POSIX
 *
 */
#else
	// Путь контейнера
	const string source = operands[1];
	// Путь доказательства либо груза
	const string target = operands[2];
	// Путь доказательства при чтении
	const string proofPath = ((command == "open") ? operands[3] : "");
	// Якорь сервиса меток времени
	unique_ptr <honey::tsa_t> tsa;
	// Якорь модуля TPM
	unique_ptr <honey::tpm_t> tpm;
	// Якорь токена
	unique_ptr <honey::token_t> token;
	// Якорь времени для токена
	honey::anchor_t * clock = nullptr;
	// Вид якоря времени для токена
	const string clockKind = (args.has("clock") ? args.get <string> ("clock") : "");
	// Нужен ли якорь времени
	const bool needClock = ((kind == "token") || (clockKind == "tsa") || (clockKind == "tpm") || (kind == "tsa"));
	// Если нужен якорь времени либо якорь сервиса меток
	if(needClock){
		// Узел сервиса меток времени
		const string node = (args.has("tsa") ? args.get <string> ("tsa") : "");
		// Позиция разделителя узла и порта
		const size_t place = node.rfind(':');
		// Путь запроса сервиса
		const string path = (args.has("tsa-path") ? args.get <string> ("tsa-path") : "/");
		// Сертификат цепочки сервиса
		const vector <uint8_t> trust = (args.has("trust") ? ::readOf(args.get <string> ("trust")) : vector <uint8_t> ());
		// Если узел и сертификат заданы
		if((place != string::npos) && !trust.empty()){
			// Сертификаты цепочки сервиса
			vector <vector <uint8_t>> trusted(1, trust);
			// Заводим якорь сервиса меток времени
			tsa.reset(new honey::tsa_t(::tsaTransport(node.substr(0, place), node.substr(place + 1), path), trusted));
			// Якорь времени сервиса меток
			clock = tsa.get();
		}
	}
	// Если нужен якорь модуля TPM
	if((kind == "tpm") || (clockKind == "tpm")){
		// Путь сокета модуля
		const string address = (args.has("tpm") ? args.get <string> ("tpm") : "");
		// Если путь сокета задан
		if(!address.empty()){
			// Заводим якорь модуля TPM
			tpm.reset(new honey::tpm_t(::tpmTransport(address)));
			// Якорь времени модуля TPM
			clock = tpm.get();
		}
	}
	// Якорь подписи
	honey::anchor_t * anchor = nullptr;
	// Если это якорь токена
	if(kind == "token"){
		// Путь модуля токена
		const string module = (args.has("token-module") ? args.get <string> ("token-module") : "/opt/homebrew/lib/libykcs11.2.dylib");
		// Адрес токена и ключа
		const string uri = (args.has("token-uri") ? args.get <string> ("token-uri") : "");
		// Схема подписи токена
		const string name = (args.has("token-scheme") ? args.get <string> ("token-scheme") : "pkcs1");
		// Схема подписи ключом токена
		honey::token_t::scheme_t scheme = honey::token_t::scheme_t::PKCS1;
		// Если задана схема PSS
		if(name == "pss")
			// Берём схему PSS
			scheme = honey::token_t::scheme_t::PSS;
		// Иначе если задана схема ECDSA
		else if(name == "ecdsa")
			// Берём схему ECDSA
			scheme = honey::token_t::scheme_t::ECDSA;
		// Если якорь времени есть
		if(clock != nullptr){
			// Заводим якорь токена
			token.reset(new honey::token_t(module, uri, ::pinOf(), scheme, *clock));
			// Якорь подписи токена
			anchor = token.get();
		}
	// Иначе если это якорь модуля TPM
	} else if(kind == "tpm")
		// Якорь подписи модуля TPM
		anchor = tpm.get();
	// Иначе если это якорь сервиса меток
	else if(kind == "tsa")
		// Якорь подписи сервиса меток
		anchor = tsa.get();
	// Если якоря подписи нет
	if(anchor == nullptr){
		// Выводим сообщение об отказе
		cout << "the anchor is not assembled: check --anchor and its parameters" << endl;
		// Завершаем работу
		return EXIT_FAILURE;
	}
	// Объект honey-контейнера
	honey_t honey;
	// Буфер контейнера
	const vector <uint8_t> file = ::readOf(source);
	// Если это подпись доказательства
	if(command == "stamp"){
		// Текущее время якоря
		uint64_t now = 0;
		// Если время якоря не получено
		if(!anchor->now(now)){
			// Выводим сообщение об отказе
			cout << "failed to obtain the time of the anchor" << endl;
			// Завершаем работу
			return EXIT_FAILURE;
		}
		// Срок жизни
		const uint64_t expires = (args.has("expires") ? static_cast <uint64_t> (::strtoull(args.get <string> ("expires").c_str(), nullptr, 10)) : (now + 3600));
		// Доказательство срока жизни
		vector <uint8_t> proof;
		// Получаем доказательство срока жизни
		if(!honey.stamp(file.data(), file.size(), expires, *anchor, proof)){
			// Выводим сообщение об отказе
			cout << "failed to sign the proof" << endl;
			// Завершаем работу
			return EXIT_FAILURE;
		}
		// Записываем доказательство в файл
		if(!::writeOf(target, proof)){
			// Выводим сообщение об отказе
			cout << "failed to write the proof file" << endl;
			// Завершаем работу
			return EXIT_FAILURE;
		}
		// Выводим размер доказательства
		cout << "proof signed: " << proof.size() << " octets, expires: " << expires << endl;
		// Завершаем работу
		return EXIT_SUCCESS;
	}
	// Буфер доказательства
	const vector <uint8_t> proof = ::readOf(proofPath);
	// Если доказательства нет
	if(proof.empty()){
		// Выводим сообщение об отказе
		cout << "the proof is empty or missing: the container is not read" << endl;
		// Завершаем работу
		return EXIT_FAILURE;
	}
	// Буфер груза
	vector <uint8_t> payload;
	// Читаем контейнер с проверкой доказательства
	if(!honey.read(file.data(), file.size(), password, payload, string_view(), proof.data(), proof.size(), anchor)){
		// Выводим сообщение об отказе
		cout << "failed to read the container: the proof is not accepted" << endl;
		// Завершаем работу
		return EXIT_FAILURE;
	}
	// Записываем груз в файл
	if(!::writeOf(target, payload)){
		// Выводим сообщение об отказе
		cout << "failed to write the payload file" << endl;
		// Завершаем работу
		return EXIT_FAILURE;
	}
	// Выводим размер прочитанного груза
	cout << "payload read: " << payload.size() << " octets" << endl;
	// Завершаем работу
	return EXIT_SUCCESS;
#endif
}

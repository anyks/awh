/**
 * @file curl.cpp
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
 * @brief Семпл-аналог curl для клиентского фасада WEB — проверка реальных серверов,
 *        методов запроса, авторизации, перенаправлений, трейлеров, сжатия,
 *        переключения HTTP/2 и HTTP/1.1 и вытягивающей отправки данных
 *
 * @code{.sh}
 *  #!/usr/bin/env bash
 *
 *  samples/client/client-web-curl --compressed --http2 --max-redirs=15 -L https://apple.com/ru/mac
 * @endcode
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартные модули
 */
#include <fstream>
#include <iostream>
#include <iterator>

/**
 * Подключаем общий раннер клиентских запросов WEB
 */
#include "runner.hpp"

/**
 * Подключаем заголовочные файлы проекта
 */
#include "../../../include/sys/fs.hpp"
#include "../../../include/args/args.hpp"
#include "../../../include/num/lexical/lexical.hpp"

/**
 * Подавляем системный макрос OPTIONAL заголовков MS Windows, занявший имя члена
 * перечисления Schema::value_t: обращение к нему в этом файле называет это имя
 */
#include "../../../include/sys/macro/suppress.hpp"

/**
 * Используем пространство имён AWH
 */
using namespace awh;
/**
 * Используем пространство имён раннера
 */
using namespace webclient;

/**
 * @brief Функция заведения описания параметра запуска
 *
 * @param parser      объект сбора параметров запуска
 * @param name        длинное имя параметра
 * @param letter      короткое имя параметра
 * @param value       потребность параметра в значении
 * @param description описание назначения параметра
 * @param multiple    признак дозволенности повторной подачи
 *
 */
static void addOption(args::args_t & parser, const string_view name, const char letter, const args::Schema::value_t value, const string_view description, const bool multiple = false) noexcept {
	// Собираемое описание ожидаемого параметра
	args::schema_t::param_t param;
	// Устанавливаем длинное имя параметра
	param.name = name;
	// Устанавливаем потребность параметра в значении
	param.value = value;
	// Устанавливаем короткое имя параметра
	param.letter = letter;
	// Устанавливаем признак дозволенности повторной подачи
	param.multiple = multiple;
	// Устанавливаем описание назначения параметра
	param.description = description;
	// Заводим описание ожидаемого параметра в схеме
	static_cast <void> (parser.schema().add(param));
}
/**
 * @brief Функция распознавания метода запроса по имени
 *
 * @param name имя метода запроса
 * @return     распознанный метод запроса
 *
 */
static proto::http::method_t methodOf(const string & name) noexcept {
	// Распознаём метод запроса по имени
	proto::http::method_t method = proto::http::classifyMethod(name);
	// Если метод не распознан — пробуем верхний регистр
	if(method == proto::http::method_t::NONE){
		// Имя метода без пробелов по краям
		string upper = fmk::transform(string_view(name), fmk::transform_t::TRIM);
		// Приводим имя метода к верхнему регистру
		fmk::transform(upper, fmk::transform_t::UPPER_CASE);
		// Распознаём метод по имени верхнего регистра
		method = proto::http::classifyMethod(upper);
	}
	// Выводим распознанный метод
	return method;
}
/**
 * @brief Функция разбора пары заголовка вида "Имя: значение"
 *
 * @param text  исходная строка заголовка
 * @param name  имя заголовка
 * @param value значение заголовка
 *
 */
static void parseHeader(const string & text, string & name, string & value) noexcept {
	// Позиция разделителя имени и значения
	const size_t pos = text.find(':');
	// Если разделитель найден
	if(pos != string::npos){
		// Имя заголовка без пробелов по краям
		name = text.substr(0, pos);
		// Убираем пробелы по краям имени заголовка
		fmk::transform(name, fmk::transform_t::TRIM);
		// Значение заголовка без пробелов по краям
		value = text.substr(pos + 1);
		// Убираем пробелы по краям значения заголовка
		fmk::transform(value, fmk::transform_t::TRIM);
	// Иначе имя задано без значения
	} else {
		// Имя заголовка без пробелов по краям
		name = text;
		// Убираем пробелы по краям имени заголовка
		fmk::transform(name, fmk::transform_t::TRIM);
		// Значение заголовка пустое
		value.clear();
	}
}
/**
 * @brief Функция чтения файла целиком
 *
 * @param filename путь к файлу
 * @param result   содержимое файла
 * @return         результат чтения
 *
 */
static bool readFile(const string & filename, string & result) noexcept {
	// Если путь не указывает на обычный файл — выводим отказ
	if(fs::type(filename) != fs::type_t::FILE)
		// Выводим отказ чтения
		return false;
	// Очищаем буфер результата перед чтением файла
	result.clear();
	// Читаем содержимое файла модулем файловой системы
	fs::read(filename, result);
	// Выводим успешный результат
	return true;
}
/**
 * @brief Функция разбора значения параметра --resolve
 *
 * @param text значение параметра
 * @param host хост для подмены
 * @param addr адрес подключения
 *
 */
static void parseResolve(const string & text, string & host, string & addr) noexcept {
	// Позиция разделителя хоста и адреса
	const size_t pos = text.find(':');
	// Если разделитель найден
	if(pos != string::npos){
		// Устанавливаем хост для подмены
		host = text.substr(0, pos);
		// Убираем пробелы по краям хоста для подмены
		fmk::transform(host, fmk::transform_t::TRIM);
		// Устанавливаем адрес подключения
		addr = text.substr(pos + 1);
		// Убираем пробелы по краям адреса подключения
		fmk::transform(addr, fmk::transform_t::TRIM);
	}
}
/**
 * @brief Функция разбора целого числа лексическим модулем
 *
 * @param text  текст числа
 * @param value разобранное число
 * @return      признак успешного разбора
 *
 */
static bool parseUnsigned(const string & text, uint64_t & value) noexcept {
	// Разбираем целое число лексическим модулем
	const auto parsed = lexical::fromChars(text.data(), (text.data() + text.size()), value);
	// Выводим признак разбора всего текста целиком
	return (parsed && (parsed.ptr == (text.data() + text.size())));
}
/**
 * @brief Функция разбора дробного числа лексическим модулем
 *
 * @param text  текст числа
 * @param value разобранное число
 * @return      признак успешного разбора
 *
 */
static bool parseReal(const string & text, double & value) noexcept {
	// Разбираем дробное число лексическим модулем
	const auto parsed = lexical::fromChars(text.data(), (text.data() + text.size()), value);
	// Выводим признак разбора всего текста целиком
	return (parsed && (parsed.ptr == (text.data() + text.size())));
}
/**
 * @brief Функция вывода многострочного блока с префиксом
 *
 * @param out    поток вывода
 * @param prefix префикс каждой строки блока
 * @param text   текст блока
 *
 */
static void printBlock(ostream & out, const char * prefix, const string & text) noexcept {
	// Начало очередной строки блока
	size_t begin = 0;
	/**
	 * Перебираем строки текста блока
	 */
	while(begin < text.size()){
		// Позиция конца очередной строки
		const size_t end = text.find('\n', begin);
		// Длина очередной строки без перевода строки
		const size_t length = ((end == string::npos) ? (text.size() - begin) : (end - begin));
		// Выводим префикс строки блока
		out << prefix;
		// Выводим строку без завершающего возврата каретки
		if((length > 0) && (text.at(begin + (length - 1)) == '\r'))
			// Выводим строку без возврата каретки
			out.write((text.data() + begin), static_cast <streamsize> (length - 1));
		// Выводим строку целиком
		else out.write((text.data() + begin), static_cast <streamsize> (length));
		// Завершаем строку блока
		out << '\n';
		// Если достигнут конец текста — выходим
		if(end == string::npos)
			// Выходим из перебора строк
			break;
		// Переходим к следующей строке
		begin = (end + 1);
	}
}
/**
 * @brief Функция вывода текстового тела сообщения в стандартный поток ошибок
 *
 * @param out  поток вывода
 * @param prefix префикс строк тела
 * @param body тело сообщения
 *
 */
static void printBodyPreview(ostream & out, const char * prefix, const string & body) noexcept {
	// Крупные и пустые тела не выводим построчно
	if(body.empty() || (body.size() > 1024))
		// Выходим из функции
		return;
	/**
	 * Проверяем тело на наличие непечатаемых октетов
	 */
	for(const char symbol : body){
		// Код очередного октета тела
		const uint8_t code = static_cast <uint8_t> (symbol);
		// Непечатаемые октеты запрещают построчный вывод
		if((code < 0x20) && (code != '\r') && (code != '\n') && (code != '\t'))
			// Выходим из функции
			return;
	}
	// Выводим тело сообщения с префиксом строк
	printBlock(out, prefix, body);
}
/**
 * @brief Точка входа семпла-аналога curl
 *
 * @param argc число аргументов командной строки
 * @param argv аргументы запуска
 * @return     код завершения работы
 *
 */
int32_t main(const int32_t argc, char * argv[]) noexcept {
	// Инициализируем среду выполнения до всякой выдачи памяти
	fmk::initialize();
	// Объект сбора параметров запуска
	args::args_t parser;
	// Устанавливаем название и назначение приложения для справки
	parser.schema().application("client-web-curl", "HTTP client sample for real servers: methods, auth, redirects, trailers, compression and protocol switching (URL is a positional argument)");
	// Взводим строгий разбор незнакомых параметров
	args::args_t::settings_t settings = parser.settings();
	// Устанавливаем признак отказа на незнакомый параметр
	settings.strict = true;
	// Применяем настройки сбора параметров запуска
	parser.settings(settings);
	// Тело запроса
	addOption(parser, "data", 'd', args::Schema::value_t::REQUIRED, "request body; @FILE reads file", true);
	// Явное добавление кодека сжатия
	addOption(parser, "compressor", 0, args::Schema::value_t::REQUIRED, "add response content coding", true);
	// Тело запроса без разворачивания файла
	addOption(parser, "data-raw", 0, args::Schema::value_t::REQUIRED, "request body; @FILE reads file", true);
	// Заголовок запроса
	addOption(parser, "header", 'H', args::Schema::value_t::REQUIRED, "request header \"Name: value\"", true);
	// Трейлер запроса
	addOption(parser, "trailer", 0, args::Schema::value_t::REQUIRED, "request trailer \"Name: value\"", true);
	// Текстовое тело запроса
	addOption(parser, "data-ascii", 0, args::Schema::value_t::REQUIRED, "request body; @FILE reads file", true);
	// Двоичное тело запроса
	addOption(parser, "data-binary", 0, args::Schema::value_t::REQUIRED, "raw request body; @FILE reads file", true);
	// Принудительная версия HTTP/2
	addOption(parser, "http2", 0, args::Schema::value_t::NONE, "use HTTP/2 with HTTP/1.1 fallback (TLS)");
	// Принудительная версия HTTP/3
	addOption(parser, "http3", 0, args::Schema::value_t::NONE, "force HTTP/3");
	// Справка по запуску
	addOption(parser, "help", 'h', args::Schema::value_t::NONE, "show this help");
	// Принудительная версия HTTP/1.1
	addOption(parser, "http1.1", 0, args::Schema::value_t::NONE, "force HTTP/1.1");
	// Bearer-авторизация
	addOption(parser, "bearer", 0, args::Schema::value_t::REQUIRED, "Bearer token");
	// Следование перенаправлениям
	addOption(parser, "location", 'L', args::Schema::value_t::NONE, "follow redirects");
	// HMAC-авторизация
	addOption(parser, "hmac", 0, args::Schema::value_t::NONE, "use HMAC request signing");
	// Basic-авторизация
	addOption(parser, "basic", 0, args::Schema::value_t::NONE, "use Basic authentication");
	// Семейство IPv4
	addOption(parser, "ipv4", '4', args::Schema::value_t::NONE, "use IPv4 address family");
	// Семейство IPv6
	addOption(parser, "ipv6", '6', args::Schema::value_t::NONE, "use IPv6 address family");
	// Digest-авторизация
	addOption(parser, "digest", 0, args::Schema::value_t::NONE, "use Digest authentication");
	// Тихий режим
	addOption(parser, "silent", 's', args::Schema::value_t::NONE, "suppress error messages");
	// Отключение следования перенаправлениям
	addOption(parser, "no-follow", 0, args::Schema::value_t::NONE, "disable redirect following");
	// Файл доверенных центров
	addOption(parser, "cacert", 0, args::Schema::value_t::REQUIRED, "trusted CA certificate file");
	// JSON-тело запроса
	addOption(parser, "json", 0, args::Schema::value_t::REQUIRED, "request body with JSON headers");
	// Метод запроса
	addOption(parser, "request", 'X', args::Schema::value_t::REQUIRED, "HTTP method (default GET)");
	// Вытягивающая отправка тела
	addOption(parser, "pull", 0, args::Schema::value_t::NONE, "send request body from pull source");
	// Список DNS-серверов
	addOption(parser, "dns", 0, args::Schema::value_t::REQUIRED, "DNS servers separated by commas");
	// Токен PING
	addOption(parser, "ping", 0, args::Schema::value_t::REQUIRED, "send connection PING with token");
	// Файл вывода тела
	addOption(parser, "output", 'o', args::Schema::value_t::REQUIRED, "write response body to file");
	// Подробный режим
	addOption(parser, "verbose", 'v', args::Schema::value_t::NONE, "print request/response details");
	// Предел перенаправлений
	addOption(parser, "max-redirs", 0, args::Schema::value_t::REQUIRED, "redirect limit (default 15)");
	// Ключ и идентификатор ключа HMAC
	addOption(parser, "hmac-key", 0, args::Schema::value_t::REQUIRED, "HMAC key id and secret ID:KEY");
	// Отключение проверки сертификата
	addOption(parser, "insecure", 'k', args::Schema::value_t::NONE, "disable certificate verification");
	// Потоковая отправка тела
	addOption(parser, "stream", 0, args::Schema::value_t::NONE, "send request body in streaming chunks");
	// Сжатие тела запроса GZip
	addOption(parser, "request-gzip", 0, args::Schema::value_t::NONE, "compress request body with gzip");
	// Вывод заголовков ответа
	addOption(parser, "include", 'i', args::Schema::value_t::NONE, "include response headers in output");
	// Метод HEAD
	addOption(parser, "head", 'I', args::Schema::value_t::NONE, "send HEAD request and include headers");
	// Логин и пароль
	addOption(parser, "user", 'u', args::Schema::value_t::REQUIRED, "Basic/Digest credentials USER:PASS");
	// Размер порции вытягивающего источника
	addOption(parser, "pull-chunk", 0, args::Schema::value_t::REQUIRED, "pull source chunk size in bytes");
	// Произвольный кодек x-rev
	addOption(parser, "custom-codec", 0, args::Schema::value_t::NONE, "enable custom x-rev content coding");
	// GREASE-значения в рукопожатии DNS TLS
	addOption(parser, "dns-grease", 0, args::Schema::value_t::NONE, "add GREASE values to DNS TLS handshake");
	// OCSP-сшивка DNS TLS
	addOption(parser, "dns-ocsp", 0, args::Schema::value_t::NONE, "request and verify DNS TLS OCSP stapling");
	// Метка подписи HMAC
	addOption(parser, "hmac-label", 0, args::Schema::value_t::REQUIRED, "HMAC signature label (default sig1)");
	// Файл конфигураций ECH для DNS TLS
	addOption(parser, "dns-ech-file", 0, args::Schema::value_t::REQUIRED, "file with ECHConfigList for DNS TLS");
	// Сжатие ответа всеми кодеками
	addOption(parser, "compressed", 0, args::Schema::value_t::NONE, "accept and decode gzip, deflate, br, zstd");
	// Сторожевой таймаут
	addOption(parser, "max-time", 0, args::Schema::value_t::REQUIRED, "watchdog timeout in seconds (default 15)");
	// Файл доверенных центров DNS TLS
	addOption(parser, "dns-ca", 0, args::Schema::value_t::REQUIRED, "trusted CA certificate file for DoT/DoH DNS");
	// Протокол DNS-резолвера
	addOption(parser, "dns-protocol", 0, args::Schema::value_t::REQUIRED, "DNS resolver protocol: udp, dot or doh");
	// Путь HTTP-ресурса DNS over HTTPS
	addOption(parser, "dns-path", 0, args::Schema::value_t::REQUIRED, "DoH HTTP resource path (default /dns-query)");
	// Подмена адреса подключения
	addOption(parser, "resolve", 0, args::Schema::value_t::REQUIRED, "connect HOST to ADDR keeping Host/SNI (HOST:ADDR)");
	// Порт DNS-сервера
	addOption(parser, "dns-port", 0, args::Schema::value_t::REQUIRED, "DNS server port (default 53 udp, 853 dot, 443 doh)");
	// Алгоритм хэширования авторизации
	addOption(parser, "auth-hash", 0, args::Schema::value_t::REQUIRED, "auth hash: MD5, SHA1, SHA224, SHA256, SHA384, SHA512");
	// Строка User-Agent
	addOption(parser, "user-agent", 'A', args::Schema::value_t::REQUIRED, "User-Agent header (default generated; empty disables)");
	// Сжатие цепочки сертификатов DNS TLS
	addOption(parser, "dns-compress", 0, args::Schema::value_t::OPTIONAL, "DNS TLS certificate compression: zlib, brotli, zstd (no value: all)");
	// Имя сервера DNS для TLS
	addOption(parser, "dns-server-name", 0, args::Schema::value_t::REQUIRED, "TLS server name for DoT/DoH DNS (default common.dot.dns.yandex.net)");
	// Разбираем набор аргументов запуска через модуль args
	if(!parser.parse(argc, const_cast <const char **> (argv))){
		/**
		 * Перебираем отказы разбора для вывода в стандартный поток ошибок
		 */
		for(const auto & error : parser.errors())
			// Выводим сообщение об отказе разбора
			cerr << "ERROR: " << args::message(error.first) << endl;
		// Выводим подсказку по запуску приложения
		cout << parser.usage() << endl;
		// Выходим с кодом отказа
		return EXIT_FAILURE;
	}
	// Если запрошена справка
	if(parser.has("help")){
		// Выводим подсказку по запуску
		cout << parser.usage() << endl;
		// Выходим успешно
		return EXIT_SUCCESS;
	}
	// Адрес запроса должен быть подан единственным позиционным доводом
	if(parser.operands().size() != 1){
		// Выводим сообщение об отсутствии либо избытке адреса
		cerr << "ERROR: exactly one URL is required" << endl;
		// Выводим подсказку по запуску приложения
		cout << parser.usage() << endl;
		// Выходим с кодом отказа
		return EXIT_FAILURE;
	}
	// Параметры запроса
	options_t options;
	// Адрес запроса из позиционного довода
	options.url = parser.operands().front();
	// Метод запроса из именованного параметра
	if(parser.has("request"))
		// Устанавливаем метод запроса
		options.method = parser.get <string> ("request");
	// Метод HEAD задаёт и метод, и вывод заголовков
	if(parser.has("head")){
		// Устанавливаем метод HEAD
		options.method = "HEAD";
	}
	// Признак тихого режима
	const bool silent = parser.has("silent");
	// Признак подробного вывода
	const bool verbose = parser.has("verbose");
	// Признак вывода заголовков ответа
	const bool includeHeaders = (parser.has("include") || parser.has("head"));
	// Путь к файлу вывода тела
	const string outputFile = (parser.has("output") ? parser.get <string> ("output") : "");
	// Ошибка разбора значений параметров
	string parseError = "";
	// JSON-тело запроса и его заголовки
	bool bodyRequested = parser.has("json");
	// Признак наличия JSON-тела запроса
	if(parser.has("json")){
		// Устанавливаем тело запроса
		options.body = parser.get <string> ("json");
		// Добавляем заголовок типа содержимого JSON
		options.headers.emplace_back("Content-Type", "application/json");
		// Добавляем заголовок ожидаемого содержимого JSON
		options.headers.emplace_back("Accept", "application/json");
	}
	// Имена параметров тела запроса
	const vector <string> dataKeys = {"data", "data-raw", "data-binary", "data-ascii"};
	/**
	 * Перебираем параметры тела запроса
	 */
	for(const string & key : dataKeys){
		// Пропускаем незаданные параметры тела
		if(!parser.has(key))
			// Переходим к следующему параметру
			continue;
		// Отмечаем наличие заданного тела запроса
		bodyRequested = true;
		/**
		 * Перебираем значения очередного параметра тела
		 */
		for(const string & value : parser.arr <string> (key)){
			// Значение тела после возможного чтения файла
			string data = value;
			// Если значение задано файлом через @ — читаем файл
			if((value.size() > 1) && (value.front() == '@')){
				// Читаем файл тела запроса
				if(!readFile(value.substr(1), data)){
					// Записываем ошибку чтения файла
					parseError = ("cannot read request body file: " + value.substr(1));
					// Прерываем обработку тела
					break;
				}
			}
			// Если тело уже накоплено — разделяем части амперсандом
			if(!options.body.empty())
				// Добавляем разделитель частей тела
				options.body.append("&");
			// Дописываем часть тела запроса
			options.body.append(data);
		}
		// Прерываем перебор тел при ошибке чтения файла
		if(!parseError.empty())
			// Выходим из перебора параметров тела
			break;
	}
	// Если задано тело запроса и метод не указан явно — используем POST
	if(parseError.empty() && bodyRequested && !parser.has("request") && !parser.has("head"))
		// Устанавливаем метод POST
		options.method = "POST";
	// Заголовки запроса
	if(parseError.empty() && parser.has("header")){
		/**
		 * Перебираем повторно поданные заголовки запроса
		 */
		for(const string & value : parser.arr <string> ("header")){
			// Имя заголовка
			string name = "", headerValue = "";
			// Разбираем пару имени и значения
			parseHeader(value, name, headerValue);
			// Добавляем заголовок запроса
			options.headers.emplace_back(name, headerValue);
		}
	}
	// Трейлеры запроса
	if(parseError.empty() && parser.has("trailer")){
		/**
		 * Перебираем повторно поданные трейлеры запроса
		 */
		for(const string & value : parser.arr <string> ("trailer")){
			// Имя трейлера
			string name = "", trailerValue = "";
			// Разбираем пару имени и значения
			parseHeader(value, name, trailerValue);
			// Добавляем трейлер запроса
			options.trailers.emplace_back(name, trailerValue);
		}
	}
	// Логин и пароль авторизации
	if(parseError.empty() && parser.has("user")){
		// Логин и пароль из значения параметра
		const string value = parser.get <string> ("user");
		// Позиция разделителя логина и пароля
		const size_t pos = value.find(':');
		// Если разделитель найден — разделяем пару
		if(pos != string::npos){
			// Устанавливаем логин
			options.user = value.substr(0, pos);
			// Устанавливаем пароль
			options.pass = value.substr(pos + 1);
		// Иначе задан только логин
		} else options.user = value;
	}
	// Схема HTTP-авторизации
	if(parseError.empty()){
		// Подпись запроса HMAC
		if(parser.has("hmac"))
			// Устанавливаем схему HMAC
			options.scheme = scheme_t::HMAC;
		// Bearer-авторизация
		else if(parser.has("bearer")) {
			// Устанавливаем схему Bearer
			options.scheme = scheme_t::BEARER;
			// Устанавливаем токен доступа
			options.token = parser.get <string> ("bearer");
		// Digest-авторизация
		} else if(parser.has("digest"))
			// Устанавливаем схему Digest
			options.scheme = scheme_t::DIGEST;
		// Basic-авторизация
		else if(parser.has("basic"))
			// Устанавливаем схему Basic
			options.scheme = scheme_t::BASIC;
	}
	// Ключ и идентификатор ключа HMAC
	if(parseError.empty() && parser.has("hmac-key")){
		// Значение пары идентификатора и ключа
		const string value = parser.get <string> ("hmac-key");
		// Позиция разделителя идентификатора и ключа
		const size_t pos = value.find(':');
		// Если разделитель найден — разделяем пару
		if(pos != string::npos){
			// Устанавливаем идентификатор ключа
			options.keyId = value.substr(0, pos);
			// Устанавливаем секретный ключ
			options.key = value.substr(pos + 1);
		}
	}
	// Метка подписи HMAC
	if(parseError.empty() && parser.has("hmac-label"))
		// Устанавливаем метку подписи
		options.label = parser.get <string> ("hmac-label");
	// Алгоритм хэширования авторизации
	if(parseError.empty() && parser.has("auth-hash"))
		// Устанавливаем алгоритм хэширования
		options.hash = parser.get <string> ("auth-hash");
	// Принудительная версия HTTP
	if(parseError.empty()){
		// Принудительная версия HTTP/2
		if(parser.has("http2"))
			// Устанавливаем версию HTTP/2
			options.version = version_t::HTTP2;
		// Принудительная версия HTTP/3
		else if(parser.has("http3"))
			// Устанавливаем версию HTTP/3
			options.version = version_t::HTTP3;
		// Принудительная версия HTTP/1.1
		else if(parser.has("http1.1"))
			// Устанавливаем версию HTTP/1.1
			options.version = version_t::HTTP1_1;
	}
	// Следование перенаправлениям
	if(parseError.empty())
		// Включаем следование перенаправлениям при отсутствии запрета
		options.follow = (parser.has("location") && !parser.has("no-follow"));
	// Предел перенаправлений
	if(parseError.empty() && parser.has("max-redirs")){
		// Предел перенаправлений, разобранный из текста
		uint64_t limit = 0;
		// Текст предела перенаправлений
		const string text = parser.get <string> ("max-redirs");
		// Разбираем предел перенаправлений лексическим модулем
		if(!parseUnsigned(text, limit) || (limit > 255))
			// Записываем ошибку разбора предела
			parseError = ("invalid redirect limit: " + text);
		// Иначе устанавливаем предел перенаправлений
		else options.redirects = static_cast <uint8_t> (limit);
	}
	// Сжатие ответа всеми встроенными кодеками
	if(parseError.empty() && parser.has("compressed"))
		// Добавляем встроенные кодеки сжатия
		options.compressors = {"gzip", "deflate", "br", "zstd"};
	// Явно заданные кодеки сжатия
	if(parseError.empty() && parser.has("compressor")){
		/**
		 * Перебираем имена кодеков сжатия
		 */
		for(const string & name : parser.arr <string> ("compressor"))
			// Добавляем кодек сжатия
			options.compressors.push_back(name);
	}
	// Произвольный кодек x-rev
	if(parseError.empty())
		// Включаем произвольный кодек при его запросе
		options.customCodec = parser.has("custom-codec");
	// Сжатие тела запроса GZip
	if(parseError.empty())
		// Включаем сжатие тела запроса при его запросе
		options.requestGzip = parser.has("request-gzip");
	// Режим отправки тела запроса
	if(parseError.empty()){
		// Одновременно указаны два режима тела
		if(parser.has("stream") && parser.has("pull"))
			// Записываем ошибку выбора режима тела
			parseError = "only one of --stream and --pull may be used";
		// Потоковая отправка тела
		else if(parser.has("stream"))
			// Включаем потоковую отправку
			options.mode = body_mode_t::STREAM;
		// Вытягивающая отправка тела
		else if(parser.has("pull"))
			// Включаем вытягивающую отправку
			options.mode = body_mode_t::PULL;
	}
	// Трейлеры запроса требуют потоковой передачи тела
	if(parseError.empty() && parser.has("trailer")){
		// Вытягивающий источник с трейлерами запроса не поддерживается
		if(options.mode == body_mode_t::PULL)
			// Записываем ошибку сочетания режимов
			parseError = "request trailers are not supported with --pull";
		// Иначе включаем потоковую отправку тела
		else options.mode = body_mode_t::STREAM;
	}
	// Размер порции вытягивающего источника
	if(parseError.empty() && parser.has("pull-chunk")){
		// Размер порции, разобранный из текста
		uint64_t chunk = 0;
		// Текст размера порции
		const string text = parser.get <string> ("pull-chunk");
		// Разбираем размер порции лексическим модулем
		if(!parseUnsigned(text, chunk))
			// Записываем ошибку размера порции
			parseError = ("invalid pull chunk: " + text);
		// Иначе устанавливаем размер порции
		else options.pullChunk = static_cast <size_t> (chunk);
	}
	// Отключение проверки сертификата
	if(parseError.empty())
		// Отключаем проверку сертификата при запросе
		options.insecure = parser.has("insecure");
	// Файл доверенных центров
	if(parseError.empty() && parser.has("cacert"))
		// Устанавливаем путь к файлу доверенных центров
		options.cacert = parser.get <string> ("cacert");
	// Подмена адреса подключения
	if(parseError.empty() && parser.has("resolve"))
		// Разбираем хост и адрес подключения
		parseResolve(parser.get <string> ("resolve"), options.resolveHost, options.resolveAddr);
	// Семейство адресов
	if(parseError.empty()){
		// Семейство IPv6
		if(parser.has("ipv6"))
			// Устанавливаем семейство IPv6
			options.family = event::family_t::IPV6;
		// Семейство IPv4
		else if(parser.has("ipv4"))
			// Устанавливаем семейство IPv4
			options.family = event::family_t::IPV4;
	}
	// Список DNS-серверов
	if(parseError.empty() && parser.has("dns"))
		// Устанавливаем список DNS-серверов
		options.dnsServers = parser.get <string> ("dns");
	// Протокол DNS-резолвера
	if(parseError.empty() && parser.has("dns-protocol")){
		// Имя протокола DNS в нижнем регистре
		const string name = fmk::transform(parser.get <string> ("dns-protocol"), fmk::transform_t::LOWER_CASE);
		// Включаем протокол DoT
		if(name == "dot")
			// Протокол DoT
			options.dnsProtocol = unit::dns_t::protocol_t::DOT;
		// Включаем протокол DoH
		else if(name == "doh")
			// Протокол DoH
			options.dnsProtocol = unit::dns_t::protocol_t::DOH;
		// Включаем протокол UDP
		else if(name == "udp")
			// Протокол UDP
			options.dnsProtocol = unit::dns_t::protocol_t::UDP;
		// Неизвестный протокол DNS
		else parseError = ("unsupported DNS protocol: " + name);
	}
	// Порт DNS-сервера
	if(parseError.empty() && parser.has("dns-port")){
		// Текст порта DNS-сервера
		const string text = parser.get <string> ("dns-port");
		// Разобранный порт DNS-сервера
		uint64_t port = 0;
		// Разбираем порт DNS-сервера лексическим модулем
		if(!parseUnsigned(text, port) || (port == 0) || (port > 65535))
			// Записываем ошибку порта DNS-сервера
			parseError = ("invalid DNS port: " + text);
		// Иначе устанавливаем порт DNS-сервера
		else options.dnsPort = static_cast <uint16_t> (port);
	}
	// Имя сервера DNS для TLS
	if(parseError.empty() && parser.has("dns-server-name"))
		// Устанавливаем имя сервера DNS для TLS
		options.dnsServerName = parser.get <string> ("dns-server-name");
	// Путь HTTP-ресурса DNS over HTTPS
	if(parseError.empty() && parser.has("dns-path"))
		// Устанавливаем путь HTTP-ресурса DNS over HTTPS
		options.dnsPath = parser.get <string> ("dns-path");
	// Файл доверенных центров DNS TLS
	if(parseError.empty() && parser.has("dns-ca"))
		// Устанавливаем файл доверенных центров DNS TLS
		options.dnsCA = parser.get <string> ("dns-ca");
	// GREASE-значения в рукопожатии DNS TLS
	if(parseError.empty())
		// Включаем GREASE-значения по флагу
		options.dnsGrease = parser.has("dns-grease");
	// Сжатие цепочки сертификатов DNS TLS
	if(parseError.empty() && parser.has("dns-compress")){
		// Текст параметра сжатия цепочки сертификатов
		string text = parser.get <string> ("dns-compress");
		// Если значение не задано — включаем все поддерживаемые алгоритмы
		if(text.empty() || (text == "true"))
			// Устанавливаем все поддерживаемые алгоритмы
			options.dnsCompressors = {compressor::method_t::ZLIB, compressor::method_t::BROTLI, compressor::method_t::ZSTD};
		// Иначе разбираем перечень алгоритмов
		else {
			// Перечень имён алгоритмов сжатия
			vector <string> names;
			// Разделяем список алгоритмов по запятой
			fmk::split(text, ",", names);
			/**
			 * Перебираем имена алгоритмов сжатия
			 */
			for(auto & name : names){
				// Приводим имя алгоритма к нижнему регистру
				fmk::transform(name, fmk::transform_t::LOWER_CASE);
				// Убираем пробелы по краям имени алгоритма
				fmk::transform(name, fmk::transform_t::TRIM);
				// Если алгоритм сжатия Zlib
				if(name == "zlib")
					// Добавляем алгоритм сжатия Zlib
					options.dnsCompressors.push_back(compressor::method_t::ZLIB);
				// Если алгоритм сжатия Brotli
				else if(name == "brotli")
					// Добавляем алгоритм сжатия Brotli
					options.dnsCompressors.push_back(compressor::method_t::BROTLI);
				// Если алгоритм сжатия Zstandard
				else if(name == "zstd")
					// Добавляем алгоритм сжатия Zstandard
					options.dnsCompressors.push_back(compressor::method_t::ZSTD);
				// Если алгоритм сжатия неизвестен
				else parseError = ("invalid DNS compression method: " + name);
			}
			// Если алгоритмы сжатия не заданы
			if(parseError.empty() && options.dnsCompressors.empty())
				// Записываем ошибку пустого списка алгоритмов сжатия
				parseError = "empty DNS compression methods";
		}
	}
	// OCSP-сшивка DNS TLS
	if(parseError.empty())
		// Включаем OCSP-сшивку по флагу
		options.dnsOCSP = parser.has("dns-ocsp");
	// Файл конфигураций ECH для DNS TLS
	if(parseError.empty() && parser.has("dns-ech-file")){
		// Путь к файлу конфигураций ECH
		const string filename = parser.get <string> ("dns-ech-file");
		// Поток чтения файла конфигураций ECH
		ifstream file(filename, ios::binary);
		// Если файл не открыт
		if(!file)
			// Записываем ошибку открытия файла конфигураций ECH
			parseError = ("failed to open DNS ECH file: " + filename);
		// Иначе читаем файл конфигураций ECH
		else {
			// Читаем содержимое файла конфигураций ECH
			options.dnsECH.assign(istreambuf_iterator <char> (file), istreambuf_iterator <char> ());
			// Если файл конфигураций ECH пуст
			if(options.dnsECH.empty())
				// Записываем ошибку пустого файла конфигураций ECH
				parseError = ("empty DNS ECH file: " + filename);
		}
	}
	// Строка User-Agent
	if(parseError.empty() && parser.has("user-agent")){
		// Отмечаем явное задание строки User-Agent
		options.userAgentSet = true;
		// Устанавливаем строку User-Agent
		options.userAgent = parser.get <string> ("user-agent");
	}
	// Токен проверки живости соединения
	if(parseError.empty() && parser.has("ping")){
		// Токен PING, разобранный из текста
		uint64_t token = 0;
		// Текст токена PING
		const string text = parser.get <string> ("ping");
		// Разбираем токен PING лексическим модулем
		if(!parseUnsigned(text, token))
			// Записываем ошибку токена PING
			parseError = ("invalid ping token: " + text);
		// Иначе устанавливаем ненулевой токен PING
		else options.pingToken = ((token == 0) ? 1 : token);
	}
	// Сторожевой таймаут
	if(parseError.empty() && parser.has("max-time")){
		// Таймаут в секундах, разобранный из текста
		double seconds = .0;
		// Текст таймаута в секундах
		const string text = parser.get <string> ("max-time");
		// Разбираем таймаут лексическим модулем
		if(!parseReal(text, seconds) || (seconds <= 0.))
			// Записываем ошибку таймаута
			parseError = ("invalid timeout: " + text);
		// Иначе преобразуем секунды в миллисекунды
		else options.timeout = static_cast <uint32_t> (seconds * 1000.);
	}
	// Проверяем ошибки разбора значений параметров
	if(!parseError.empty()){
		// Выводим текст ошибки разбора
		cerr << "ERROR: " << parseError << endl;
		// Выводим подсказку по запуску
		cout << parser.usage() << endl;
		// Выходим с кодом отказа
		return EXIT_FAILURE;
	}
	// Создаём раннер запросов
	runner_t runner;
	// Отправляем запрос с цепочкой перенаправлений
	const result_t result = runner.execute(options);
	// Если подробный режим включён — выводим историю шагов
	if(verbose){
		/**
		 * Перебираем шаги цепочки запросов
		 */
		for(const hop_t & hop : result.hops){
			// Выводим адрес, метод и протокол шага
			cerr << "* Request: " << hop.method << " " << hop.url << " (" << hop.protocol;
			// Дописываем согласованный протокол ALPN
			if(!hop.alpn.empty())
				// Дописываем имя протокола ALPN
				cerr << ", alpn=" << hop.alpn;
			// Завершаем строку параметров запроса
			cerr << ")" << endl;
			// Выводим стартовую строку и заголовки запроса
			if(!hop.requestHead.empty())
				// Выводим блок запроса с префиксом
				printBlock(cerr, "> ", hop.requestHead);
			// Выводим трейлеры запроса
			if(!hop.requestTrailers.empty()){
				// Выводим заголовок трейлеров запроса
				cerr << "> trailers:" << endl;
				// Выводим строки трейлеров запроса
				printBlock(cerr, ">   ", hop.requestTrailers);
			}
			// Выводим тело запроса при его наличии
			if(!hop.requestBody.empty()){
				// Выводим размер тела запроса
				cerr << "> <body " << fmk::itoa <uint64_t> (static_cast <uint64_t> (hop.requestBody.size()), 10) << " bytes>" << endl;
				// Выводим содержимое тела запроса
				printBodyPreview(cerr, "> ", hop.requestBody);
			}
			// Выводим строку состояния ответа
			if(hop.code > 0)
				// Выводим версию протокола, код и сообщение ответа
				cerr << "< " << hop.protocol << " " << hop.code << " " << hop.reason << endl;
			/**
			 * Выводим заголовки ответа
			 */
			for(const auto & header : hop.headers)
				// Выводим строку заголовка ответа
				cerr << "< " << header.name << ": " << header.value << endl;
			/**
			 * Выводим трейлеры ответа
			 */
			for(const auto & trailer : hop.trailers)
				// Выводим строку трейлера ответа
				cerr << "< trailer " << trailer.name << ": " << trailer.value << endl;
			// Выводим размер и содержимое тела ответа
			if(hop.code > 0){
				// Выводим размер тела ответа
				cerr << "< <body " << fmk::itoa <uint64_t> (static_cast <uint64_t> (hop.body.size()), 10) << " bytes>" << endl;
				// Выводим содержимое тела ответа
				printBodyPreview(cerr, "< ", hop.body);
			}
			// Если PING отправлялся — выводим его итог
			if(hop.pingSent)
				// Выводим результат проверки PING/PONG
				cerr << "* ping=" << (hop.pongSeen ? "PONG" : "sent") << endl;
			// Если шаг завершился отказом — выводим причину
			if(!hop.ok)
				// Выводим причину отказа шага
				cerr << "* error: " << hop.error << endl;
		}
	}
	// Если запрос не выполнен — выводим ошибку и выходим с отказом
	if(!result.ok){
		// Выводим причину отказа, если не включён тихий режим
		if(!silent)
			// Выводим причину отказа
			cerr << "ERROR: " << result.last.error << endl;
		// Выходим с кодом отказа
		return EXIT_FAILURE;
	}
	// Заголовки ответа для печати
	if(includeHeaders){
		// Выводим строку состояния ответа
		cout << result.last.protocol << " " << result.last.code << " " << result.last.reason << "\r\n";
		/**
		 * Выводим заголовки ответа
		 */
		for(const auto & header : result.last.headers)
			// Выводим строку заголовка ответа
			cout << header.name << ": " << header.value << "\r\n";
		// Завершаем блок заголовков
		cout << "\r\n";
	}
	// Если задан файл вывода тела — записываем тело в файл
	if(!outputFile.empty()){
		// Записываем тело ответа модулем файловой системы
		const bool written = (result.last.body.empty() ? fs::truncate(outputFile, 0) : fs::write(outputFile, result.last.body));
		// Если файл записать не удалось — сообщаем об ошибке
		if(!written){
			// Выводим ошибку записи файла
			cerr << "ERROR: cannot write output file: " << outputFile << endl;
			// Выходим с кодом отказа
			return EXIT_FAILURE;
		}
	// Иначе выводим тело в стандартный поток
	} else if(methodOf(options.method) != proto::http::method_t::HEAD)
		// Выводим тело ответа
		cout.write(result.last.body.data(), static_cast <streamsize> (result.last.body.size()));
	// Выводим завершающий перевод строки при непустом теле
	if(outputFile.empty() && !result.last.body.empty() && (result.last.body.back() != '\n'))
		// Завершаем строку тела
		cout << endl;
	// Возвращаем успешный код завершения
	return EXIT_SUCCESS;
}

/**
 * Возвращаем системный макрос OPTIONAL потребителю библиотеки
 */
#include "../../../include/sys/macro/restore.hpp"

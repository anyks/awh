/**
 * @file awh.cpp
 * @date 2026-12-23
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
 * @brief Пример работы с единым клиентом AWH — HTTP-запрос, Websocket и прокси
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартные заголовочные файлы
 */
#include <string>
#include <memory>
#include <vector>
#include <fstream>
#include <cstdlib>
#include <iterator>
#include <iostream>

/**
 * Подключаем заголовочные файлы проекта
 */
#include "../../../include/sys/fs.hpp"
#include "../../../include/sys/fmk.hpp"
#include "../../../include/sys/log.hpp"
#include "../../../include/net/uri.hpp"
#include "../../../include/net/addr.hpp"
#include "../../../include/args/args.hpp"
#include "../../../include/client/awh.hpp"
#include "../../../include/unit/dns/dns.hpp"
#include "../../../include/sys/macro/lib.hpp"
#include "../../../include/num/lexical/lexical.hpp"
#include "../../../include/cryptography/tls/coder.hpp"

/**
 * Подавляем системный макрос OPTIONAL, занявший имя члена перечисления args::Schema
 */
#include "../../../include/sys/macro/suppress.hpp"

/**
 * Используем пространство имён AWH
 */
using namespace awh;
/**
 * Используем стандартное пространство имён
 */
using namespace std;
/**
 * Используем пространство имён местозаполнителей
 */
using namespace std::placeholders;

/**
 * @brief Точка входа демонстрации единого клиента AWH
 *
 * @param argc число аргументов командной строки
 * @param argv аргументы запуска
 * @return     код завершения работы
 *
 */
int32_t main(const int32_t argc, char * argv[]) noexcept {
	// Инициализируем среду выполнения до всякой выдачи памяти
	fmk::initialize();
	// Создаём объект сбора параметров запуска приложения
	args::args_t args;
	// Описываем признак синхронного HTTP-запроса
	static_cast <void> (args.schema().add("sync", 's', args::schema_t::value_t::NONE, "perform a synchronous HTTP GET"));
	// Описываем файл доверенных центров сертификации TLS
	static_cast <void> (args.schema().add("cacert", 'c', args::schema_t::value_t::OPTIONAL, "trusted CA certificate file"));
	// Описываем необязательный адрес прокси-сервера
	static_cast <void> (args.schema().add("proxy", 'p', args::schema_t::value_t::OPTIONAL, "proxy URL (http/https/socks5)"));
	// Описываем адрес DNS-сервера
	static_cast <void> (args.schema().add("dns-server", 0, args::schema_t::value_t::OPTIONAL, "DNS server IPv4/IPv6 address"));
	// Описываем обязательный адрес назначения
	static_cast <void> (args.schema().add("url", 'u', args::schema_t::value_t::REQUIRED, "destination URL (http/https/ws/wss)"));
	// Описываем передаваемое сообщение Websocket
	static_cast <void> (args.schema().add("message", 'd', args::schema_t::value_t::OPTIONAL, "Websocket message (default hello)"));
	// Описываем отключение проверки сертификата TLS
	static_cast <void> (args.schema().add("insecure", 'k', args::schema_t::value_t::NONE, "disable TLS certificate verification"));
	// Описываем включение GREASE-значений в рукопожатие DNS TLS
	static_cast <void> (args.schema().add("dns-grease", 0, args::schema_t::value_t::NONE, "add GREASE values to DNS TLS handshake"));
	// Описываем включение OCSP-сшивки в рукопожатие DNS TLS
	static_cast <void> (args.schema().add("dns-ocsp", 0, args::schema_t::value_t::NONE, "request and verify DNS TLS OCSP stapling"));
	// Описываем файл доверенных центров сертификации DNS TLS
	static_cast <void> (args.schema().add("dns-ca", 0, args::schema_t::value_t::OPTIONAL, "trusted CA certificate file for DNS TLS"));
	// Описываем имя сервера DNS для TLS
	static_cast <void> (args.schema().add("dns-server-name", 0, args::schema_t::value_t::OPTIONAL, "TLS server name for DoT/DoH DNS (default common.dot.dns.yandex.net)"));
	// Описываем файл конфигураций ECH для DNS TLS
	static_cast <void> (args.schema().add("dns-ech-file", 0, args::schema_t::value_t::REQUIRED, "file with ECHConfigList for DNS TLS"));
	// Описываем путь HTTP-ресурса DNS over HTTPS
	static_cast <void> (args.schema().add("dns-path", 0, args::schema_t::value_t::OPTIONAL, "DoH HTTP resource path (default /dns-query)"));
	// Описываем порт DNS-сервера
	static_cast <void> (args.schema().add("dns-port", 0, args::schema_t::value_t::OPTIONAL, "DNS server port (default 53 udp, 853 dot, 443 doh)"));
	// Описываем режим прикладного протокола
	static_cast <void> (args.schema().add("mode", 'm', args::schema_t::value_t::OPTIONAL, "protocol mode: auto, http or websocket (default auto)"));
	// Описываем протокол DNS-резолвера
	static_cast <void> (args.schema().add("dns-protocol", 0, args::schema_t::value_t::OPTIONAL, "DNS resolver protocol: udp, dot or doh (default udp)"));
	// Описываем сжатие цепочки сертификатов DNS TLS
	static_cast <void> (args.schema().add("dns-compress", 0, args::schema_t::value_t::OPTIONAL, "DNS TLS certificate compression: zlib, brotli, zstd (no value: all)"));
	// Разбираем аргументы запуска
	if(!args.parse(argc, const_cast <const char **> (argv))){
		/**
		 * Перебираем отказы разбора
		 */
		for(auto & error : args.errors())
			// Выводим сообщение об отказе
			log::print("%s", log::flag_t::WARNING, args::message(error.first));
		// Выводим подсказку по запуску
		cout << args.usage() << endl;
		// Возвращаем признак отказа
		return EXIT_FAILURE;
	}
	// Адрес назначения из параметров запуска
	string target = "";
	// Если задан именованный параметр адреса
	if(args.has("url"))
		// Берём адрес из параметра
		target = args.get <string> ("url");
	// Если адрес не задан параметром и передан одним позиционным доводом
	else if(args.operands().size() == 1)
		// Берём адрес из позиционного довода
		target = args.operands().front();
	// Разбираем адрес назначения
	uri_t url;
	// Заполняем URI из найденного адреса
	url = target;
	// Если адрес не разобран, завершаем работу
	if(url.empty() || (url.type() == uri_t::type_t::NONE) || url.scheme().empty() || url.host().empty()){
		// Выводим сообщение об ошибке
		cout << "invalid URL" << endl;
		// Возвращаем признак отказа
		return EXIT_FAILURE;
	}
	// Функция поиска системного файла доверенных центров
	auto systemCA = []() noexcept -> string {
		// Кандидаты путей доверенных центров сертификации
		const vector <string> paths = {AWH_TLS_CA_FILES};
		/**
		 * Перебираем пути доверенных центров
		 */
		for(const auto & path : paths){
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
	};
	// Функция загрузки сертификатов доверенных центров из файла или каталога
	auto loadCA = [](const tls::coder::id_t id, const string & path) noexcept {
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
	};
	// Признак защищённого соединения TLS
	const bool secure = ((url.scheme() == "https") || (url.scheme() == "wss"));
	// Протокол DNS-резолвера из параметров запуска
	const string dnsProtocolName = (args.has("dns-protocol") ? fmk::transform(args.get <string> ("dns-protocol"), fmk::transform_t::LOWER_CASE) : "udp");
	// Выбираем протокол DNS-резолвера
	unit::dns_t::protocol_t dnsProtocol = unit::dns_t::protocol_t::UDP;
	// Включаем протокол DoT
	if(dnsProtocolName == "dot")
		// Протокол DoT
		dnsProtocol = unit::dns_t::protocol_t::DOT;
	// Включаем протокол DoH
	else if(dnsProtocolName == "doh")
		// Протокол DoH
		dnsProtocol = unit::dns_t::protocol_t::DOH;
	// Проверяем допустимость протокола
	else if(dnsProtocolName != "udp") {
		// Выводим сообщение об ошибке
		cout << "unsupported DNS protocol: " << dnsProtocolName << endl;
		// Возвращаем признак отказа
		return EXIT_FAILURE;
	}
	// Семейство IP-адресов DNS-сервера
	event::family_t dnsFamily = event::family_t::IPV4;
	// Адрес DNS-сервера из параметров запуска
	const string dnsServer = (args.has("dns-server") ? args.get <string> ("dns-server") : "");
	// Если адрес DNS-сервера задан
	if(!dnsServer.empty()){
		// Объект для разбора адреса DNS-сервера
		net_addr_t dnsAddress;
		// Разбираем адрес DNS-сервера
		if(!dnsAddress.parse(dnsServer)){
			// Выводим сообщение об ошибке
			cout << "invalid DNS server address: " << dnsServer << endl;
			// Возвращаем признак отказа
			return EXIT_FAILURE;
		}
		// Выбираем семейство по типу адреса DNS-сервера
		dnsFamily = ((dnsAddress.type() == net_addr_t::type_t::IPV6) ? event::family_t::IPV6 : event::family_t::IPV4);
	}
	// Порт DNS-сервера по умолчанию для выбранного протокола
	uint16_t dnsPort = ((dnsProtocol == unit::dns_t::protocol_t::DOT) ? 853 : ((dnsProtocol == unit::dns_t::protocol_t::DOH) ? 443 : 53));
	// Если порт DNS-сервера задан
	if(args.has("dns-port")){
		// Текст порта DNS-сервера
		const string text = args.get <string> ("dns-port");
		// Разбираем порт собственным лексическим модулем
		if(!lexical::fromChars(text.data(), (text.data() + text.size()), dnsPort) || (dnsPort == 0)){
			// Выводим сообщение об ошибке
			cout << "invalid DNS server port" << endl;
			// Возвращаем признак отказа
			return EXIT_FAILURE;
		}
	}
	// Список алгоритмов сжатия цепочки сертификатов DNS TLS
	vector <compressor::method_t> dnsCompressors;
	// Если задано сжатие цепочки сертификатов DNS TLS
	if(args.has("dns-compress")){
		// Текст параметра сжатия цепочки сертификатов
		string text = args.get <string> ("dns-compress");
		// Если значение не задано — включаем все поддерживаемые алгоритмы
		if(text.empty() || (text == "true"))
			// Устанавливаем все поддерживаемые алгоритмы
			dnsCompressors = {compressor::method_t::ZLIB, compressor::method_t::BROTLI, compressor::method_t::ZSTD};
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
					dnsCompressors.push_back(compressor::method_t::ZLIB);
				// Если алгоритм сжатия Brotli
				else if(name == "brotli")
					// Добавляем алгоритм сжатия Brotli
					dnsCompressors.push_back(compressor::method_t::BROTLI);
				// Если алгоритм сжатия Zstandard
				else if(name == "zstd")
					// Добавляем алгоритм сжатия Zstandard
					dnsCompressors.push_back(compressor::method_t::ZSTD);
				// Если алгоритм сжатия неизвестен
				else {
					// Выводим сообщение об ошибке
					cout << "invalid DNS compression method: " << name << endl;
					// Возвращаем признак отказа
					return EXIT_FAILURE;
				}
			}
		}
	}
	// Перечень конфигураций ECH для DNS TLS
	vector <uint8_t> dnsECH;
	// Если задан файл конфигураций ECH
	if(args.has("dns-ech-file")){
		// Путь к файлу конфигураций ECH
		const string filename = args.get <string> ("dns-ech-file");
		// Поток чтения файла конфигураций ECH
		ifstream file(filename, ios::binary);
		// Если файл не открыт
		if(!file){
			// Выводим сообщение об ошибке
			cout << "failed to open DNS ECH file: " << filename << endl;
			// Возвращаем признак отказа
			return EXIT_FAILURE;
		}
		// Читаем содержимое файла конфигураций ECH
		dnsECH.assign(istreambuf_iterator <char> (file), istreambuf_iterator <char> ());
		// Если файл конфигураций ECH пуст
		if(dnsECH.empty()){
			// Выводим сообщение об ошибке
			cout << "empty DNS ECH file: " << filename << endl;
			// Возвращаем признак отказа
			return EXIT_FAILURE;
		}
	}
	// Создаём резолвер доменных имён
	unit::dns_t dns(dnsFamily);
	// Если протокол DNS-резолвера или порт заданы явно
	if((dnsProtocol != unit::dns_t::protocol_t::UDP) || args.has("dns-port"))
		// Устанавливаем порт DNS-сервера
		dns.setTargetPort(dnsPort);
	// Если адрес DNS-сервера задан
	if(!dnsServer.empty())
		// Устанавливаем адрес DNS-сервера
		dns.setServers(dnsFamily, {dnsServer});
	// Если имя сервера DNS задано
	if(args.has("dns-server-name"))
		// Устанавливаем имя сервера для SNI и проверки сертификата
		dns.setServerName(args.get <string> ("dns-server-name"));
	// Если выбран шифрованный протокол и имя сервера не задано
	else if(dnsProtocol != unit::dns_t::protocol_t::UDP)
		// Устанавливаем имя сервера по умолчанию
		dns.setServerName("common.dot.dns.yandex.net");
	// Если путь HTTP-ресурса DoH задан
	if(args.has("dns-path"))
		// Устанавливаем путь HTTP-ресурса DoH
		dns.setPath(args.get <string> ("dns-path"));
	// Если файл доверенных центров задан
	if(args.has("dns-ca"))
		// Устанавливаем файл доверенных центров
		dns.setCAFile(args.get <string> ("dns-ca"));
	// Если включены GREASE-значения
	if(args.has("dns-grease"))
		// Включаем GREASE-значения
		dns.setGrease(true);
	// Если заданы алгоритмы сжатия цепочки сертификатов
	if(!dnsCompressors.empty())
		// Устанавливаем алгоритмы сжатия цепочки сертификатов
		dns.setCertificateCompression(dnsCompressors);
	// Если включена OCSP-сшивка
	if(args.has("dns-ocsp"))
		// Включаем OCSP-сшивку
		dns.setOCSPStapling(true);
	// Если задан перечень конфигураций ECH
	if(!dnsECH.empty())
		// Устанавливаем перечень конфигураций ECH
		dns.setECH(dnsECH);
	// Если выбран шифрованный транспорт DNS
	if(dnsProtocol != unit::dns_t::protocol_t::UDP){
		// Оставляем одно соединение в пуле резолверов
		dns.init(dnsFamily, 1);
		// Включаем выбранный протокол DNS
		dns.setProtocol(dnsProtocol);
	}
	// Указатель на единый клиент
	unique_ptr <client::awh_t> clientPtr;
	// Если соединение защищено TLS
	if(secure){
		// Контекст безопасности клиента
		const tls::coder::id_t ctl = tls::coder::io::context(event::node_t::CLIENT, event::protocol_t::TCP);
		// Если контекст безопасности не создан
		if(ctl == 0){
			// Выводим сообщение об ошибке
			cout << "failed to create TLS context" << endl;
			// Возвращаем признак отказа
			return EXIT_FAILURE;
		}
		// Устанавливаем имя сервера для SNI и проверки сертификата
		tls::coder::sni::set(ctl, url.host());
		// Устанавливаем протокол ALPN HTTP/1.1
		tls::coder::alpn::set(ctl, {tls::coder::alpn_t{0, "http/1.1"}});
		// Если проверка сертификата отключена
		if(args.has("insecure"))
			// Отключаем проверку сертификата и имени сервера
			tls::coder::sni::validate(ctl, false);
		// Иначе загружаем доверенные центры
		else {
			// Путь к файлу доверенных центров
			string caPath = (args.has("cacert") ? args.get <string> ("cacert") : string());
			// Если путь не задан — ищем системный файл
			if(caPath.empty())
				// Ищем системный файл доверенных центров
				caPath = systemCA();
			// Если файл доверенных центров найден
			if(!caPath.empty())
				// Загружаем доверенные центры
				loadCA(ctl, caPath);
			// Иначе проверка сертификата невозможна
			else {
				// Выводим сообщение об ошибке
				cout << "CA bundle not found, use --cacert or --insecure" << endl;
				// Возвращаем признак отказа
				return EXIT_FAILURE;
			}
		}
		// Создаём единый клиент на транспортном контексте TLS
		clientPtr = make_unique <client::awh_t> (tls::coder::io::transport(ctl), & dns);
	// Иначе создаём единый клиент без TLS
	} else clientPtr = make_unique <client::awh_t> (0, & dns);
	// Ссылка на единый клиент
	client::awh_t & client = *clientPtr;
	// Если задан адрес прокси-сервера, подключаем его
	if(args.has("proxy")){
		// Разбираем адрес прокси-сервера
		uri_t proxy;
		// Заполняем URI прокси-сервера
		proxy.parse(args.get <string> ("proxy"));
		// Если адрес прокси-сервера разобран, устанавливаем его
		if(!proxy.empty() && (proxy.type() != uri_t::type_t::NONE) && !proxy.scheme().empty() && !proxy.host().empty())
			// Устанавливаем прокси-сервер
			client.proxy(proxy);
	}
	// Режим прикладного протокола из параметров запуска
	const string mode = (args.has("mode") ? args.get <string> ("mode") : "auto");
	// Выбираем явный режим HTTP
	if((mode == "http") || (mode == "HTTP"))
		// Включаем режим HTTP
		client.mode(client::awh_t::mode_t::HTTP);
	// Выбираем явный режим Websocket
	else if((mode == "websocket") || (mode == "ws") || (mode == "WEBSOCKET"))
		// Включаем режим Websocket
		client.mode(client::awh_t::mode_t::WEBSOCKET);
	// Определяем итоговый протокол по режиму и схеме
	const bool websocket = (client.mode() == client::awh_t::mode_t::WEBSOCKET) || ((client.mode() == client::awh_t::mode_t::AUTO) && ((url.scheme() == "ws") || (url.scheme() == "wss")));
	// Синхронный HTTP-запрос выполняется при заданном флаге
	if(!websocket && args.has("sync")){
		// Отправляем GET-запрос и получаем ответ
		const client::awh_t::response_t response = client.get(url);
		// Выводим код и тело ответа
		cout << response.code << " " << string(response.body.begin(), response.body.end()) << endl;
		// Возвращаем итог обмена
		return (response.ok() ? EXIT_SUCCESS : EXIT_FAILURE);
	}
	// Текст сообщения Websocket
	const string message = (args.has("message") ? args.get <string> ("message") : "hello");
	// Обрабатываем открытие соединения HTTP
	if(!websocket)
		// Отправляем GET-запрос после открытия соединения
		client.on <void (const uint64_t)> ("open", [&](const uint64_t) noexcept {
			// Заголовки запроса
			proto::http::headers_t headers;
			// Отправляем GET-запрос
			client.send(proto::http::method_t::GET, url, headers);
		}, _1);
	// Обрабатываем открытие сессии Websocket
	else client.on <void (const uint64_t)> ("open", [&](const uint64_t) noexcept {
		// Отправляем текстовое сообщение
		client.sendMessage(message.data(), message.size(), true);
	}, _1);
	// Обрабатываем строку ответа HTTP
	client.on <void (const uint64_t, const uint16_t, const string &)> ("response", [&](const uint64_t, const uint16_t code, const string & text) noexcept {
		// Выводим код и сообщение ответа
		cout << code << " " << text << endl;
	}, _1, _2, _3);
	// Обрабатываем тело ответа HTTP
	client.on <void (const uint64_t, const uint8_t *, const size_t, const bool)> ("body", [&](const uint64_t, const uint8_t * data, const size_t size, const bool) noexcept {
		// Выводим полученные октеты тела
		cout.write(reinterpret_cast <const char *> (data), static_cast <streamsize> (size));
	}, _1, _2, _3, _4);
	// Обрабатываем сообщение Websocket
	client.on <void (const uint64_t, const uint8_t *, const size_t, const bool)> ("message", [&](const uint64_t, const uint8_t * data, const size_t size, const bool) noexcept {
		// Выводим полученное сообщение
		cout.write(reinterpret_cast <const char *> (data), static_cast <streamsize> (size));
		// Завершаем переводом строки
		cout << endl;
		// Останавливаем клиент после первого сообщения
		client.stop();
	}, _1, _2, _3, _4);
	// Завершаем обмен после ответа HTTP
	client.on <void (const uint64_t)> ("complete", [&](const uint64_t) noexcept {
		// Выводим перевод строки после тела ответа
		cout << endl;
		// Останавливаем клиент после ответа
		client.stop();
	}, _1);
	// Завершаем работу при ошибке обмена
	client.on <void (const uint16_t)> ("error", [&](const uint16_t code) noexcept {
		// Выводим код ошибки
		cout << "error: " << code << endl;
		// Останавливаем клиент при ошибке
		client.stop();
	}, _1);
	// Подготавливаем подключение по адресу
	if(!client.open(url)){
		// Выводим сообщение об ошибке подготовки
		cout << "failed to prepare connection" << endl;
		// Возвращаем признак отказа
		return EXIT_FAILURE;
	}
	// Запускаем цикл событий клиента
	client.start();
	// Возвращаем успешный код завершения
	return EXIT_SUCCESS;
}

/**
 * Возвращаем системный макрос OPTIONAL потребителю библиотеки
 */
#include "../../../include/sys/macro/restore.hpp"

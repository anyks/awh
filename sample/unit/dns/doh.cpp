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
 * @brief Пример работы с DNS-резолвером AWH по протоколу DoH (RFC 8484) —
 *        запрос к серверу имён Яндекса по IPv4 или IPv6 через HTTP/2
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартные заголовочные файлы
 */
#include <string>
#include <fstream>
#include <cstdlib>
#include <iterator>
#include <iostream>

/**
 * Подключаем заголовочные файлы проекта
 */
#include "../../../include/sys/fmk.hpp"
#include "../../../include/sys/log.hpp"
#include "../../../include/args/args.hpp"
#include "../../../include/unit/timer.hpp"
#include "../../../include/unit/dns/dns.hpp"
#include "../../../include/num/lexical/lexical.hpp"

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
 * @brief Точка входа демонстрации DoH-резолвера AWH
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
	// Описываем включение GREASE-значений в рукопожатие TLS
	static_cast <void> (args.schema().add("grease", 0, args::schema_t::value_t::NONE, "add GREASE values (RFC 8701)"));
	// Описываем файл доверенных центров сертификации
	static_cast <void> (args.schema().add("ca", 'c', args::schema_t::value_t::REQUIRED, "trusted CA certificate file"));
	// Описываем включение OCSP-сшивки в рукопожатие TLS
	static_cast <void> (args.schema().add("ocsp", 0, args::schema_t::value_t::NONE, "request and verify OCSP stapling"));
	// Описываем порт DoH-сервера
	static_cast <void> (args.schema().add("port", 'p', args::schema_t::value_t::REQUIRED, "DoH server port (default 443)"));
	// Описываем файл с сериализованным перечнем конфигураций ECH
	static_cast <void> (args.schema().add("ech-file", 0, args::schema_t::value_t::REQUIRED, "file with serialized ECHConfigList"));
	// Описываем доменное имя для запроса
	static_cast <void> (args.schema().add("domain", 'd', args::schema_t::value_t::REQUIRED, "domain name to resolve (default ya.ru)"));
	// Описываем путь HTTP-ресурса DoH
	static_cast <void> (args.schema().add("path", 0, args::schema_t::value_t::REQUIRED, "DoH HTTP resource path (default /dns-query)"));
	// Описываем число попыток повторной отправки
	static_cast <void> (args.schema().add("attempts", 'a', args::schema_t::value_t::REQUIRED, "number of retransmission attempts (default 2)"));
	// Описываем сторожевой таймаут демонстрации
	static_cast <void> (args.schema().add("timeout", 't', args::schema_t::value_t::REQUIRED, "watchdog timeout in milliseconds (default 8000)"));
	// Описываем адрес DoH-сервера
	static_cast <void> (args.schema().add("server", 's', args::schema_t::value_t::REQUIRED, "DoH server IPv4/IPv6 address (default 77.88.8.8)"));
	// Описываем имя сервера для SNI и authority
	static_cast <void> (args.schema().add("server-name", 'n', args::schema_t::value_t::REQUIRED, "TLS server name (default common.dot.dns.yandex.net)"));
	// Описываем тип запрашиваемой записи
	static_cast <void> (args.schema().add("record", 'r', args::schema_t::value_t::REQUIRED, "record type: A, AAAA, CNAME, MX, TXT, NS, SOA, PTR, ANY (default A)"));
	// Описываем сжатие цепочки сертификатов TLS
	static_cast <void> (args.schema().add("compress", 0, args::schema_t::value_t::OPTIONAL, "certificate compression methods: zlib, brotli, zstd (no value: all)"));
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
	// Порт DoH-сервера
	uint16_t port = 443;
	// Файл доверенных центров сертификации
	const string cafile = (args.has("ca") ? args.get <string> ("ca") : "");
	// Путь HTTP-ресурса DoH
	const string path = (args.has("path") ? args.get <string> ("path") : "/dns-query");
	// Доменное имя для запроса
	const string domain = (args.has("domain") ? args.get <string> ("domain") : "ya.ru");
	// Адрес DoH-сервера
	const string server = (args.has("server") ? args.get <string> ("server") : "77.88.8.8");
	// Имя сервера для SNI и проверки сертификата
	const string serverName = (args.has("server-name") ? args.get <string> ("server-name") : "common.dot.dns.yandex.net");
	// Если порт задан параметром запуска
	if(args.has("port")){
		// Текст порта DoH-сервера
		const string text = args.get <string> ("port");
		// Разбираем порт собственным лексическим модулем
		if(!lexical::fromChars(text.data(), (text.data() + text.size()), port) || (port == 0)){
			// Выводим сообщение об ошибке
			cout << "invalid port" << endl;
			// Возвращаем признак отказа
			return EXIT_FAILURE;
		}
	}
	// Сторожевой таймаут демонстрации
	uint32_t timeout = 8000;
	// Если сторожевой таймаут задан параметром запуска
	if(args.has("timeout")){
		// Текст сторожевого таймаута
		const string text = args.get <string> ("timeout");
		// Разбираем сторожевой таймаут собственным лексическим модулем
		if(!lexical::fromChars(text.data(), (text.data() + text.size()), timeout) || (timeout == 0)){
			// Выводим сообщение об ошибке
			cout << "invalid timeout" << endl;
			// Возвращаем признак отказа
			return EXIT_FAILURE;
		}
	}
	// Число попыток повторной отправки
	uint8_t attempts = 2;
	// Если число попыток задано параметром запуска
	if(args.has("attempts")){
		// Текст числа попыток
		const string text = args.get <string> ("attempts");
		// Разбираем число попыток собственным лексическим модулем
		if(!lexical::fromChars(text.data(), (text.data() + text.size()), attempts) || (attempts == 0)){
			// Выводим сообщение об ошибке
			cout << "invalid attempts" << endl;
			// Возвращаем признак отказа
			return EXIT_FAILURE;
		}
	}
	// Тип запрашиваемой записи из параметров запуска
	const string recordName = (args.has("record") ? fmk::transform(args.get <string> ("record"), fmk::transform_t::UPPER_CASE) : string("A"));
	// Тип запрашиваемой записи DNS
	unit::dns_t::record_t record = unit::dns_t::record_t::NONE;
	// Выбираем тип записи по имени
	if(recordName == "A")
		// Запрашиваем IPv4-адрес
		record = unit::dns_t::record_t::A;
	// Выбираем тип записи AAAA
	else if(recordName == "AAAA")
		// Запрашиваем IPv6-адрес
		record = unit::dns_t::record_t::AAAA;
	// Выбираем тип записи CNAME
	else if(recordName == "CNAME")
		// Запрашиваем каноническое имя
		record = unit::dns_t::record_t::CNAME;
	// Выбираем тип записи MX
	else if(recordName == "MX")
		// Запрашиваем почтовые серверы
		record = unit::dns_t::record_t::MX;
	// Выбираем тип записи TXT
	else if(recordName == "TXT")
		// Запрашиваем текстовые записи
		record = unit::dns_t::record_t::TXT;
	// Выбираем тип записи NS
	else if(recordName == "NS")
		// Запрашиваем серверы имён
		record = unit::dns_t::record_t::NS;
	// Выбираем тип записи SOA
	else if(recordName == "SOA")
		// Запрашиваем информацию о зоне
		record = unit::dns_t::record_t::SOA;
	// Выбираем тип записи PTR
	else if(recordName == "PTR")
		// Запрашиваем обратное имя
		record = unit::dns_t::record_t::PTR;
	// Выбираем тип записи ANY
	else if(recordName == "ANY")
		// Запрашиваем все записи
		record = unit::dns_t::record_t::ANY;
	// Если тип записи не распознан
	else {
		// Выводим сообщение об ошибке
		cout << "invalid record type: " << recordName << endl;
		// Возвращаем признак отказа
		return EXIT_FAILURE;
	}
	// Список алгоритмов сжатия цепочки сертификатов
	vector <compressor::method_t> compressors;
	// Если задано сжатие цепочки сертификатов
	if(args.has("compress")){
		// Текст параметра сжатия цепочки сертификатов
		string text = args.get <string> ("compress");
		// Если значение не задано — включаем все поддерживаемые алгоритмы
		if(text.empty() || (text == "true"))
			// Устанавливаем все поддерживаемые алгоритмы
			compressors = {compressor::method_t::ZLIB, compressor::method_t::BROTLI, compressor::method_t::ZSTD};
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
					compressors.push_back(compressor::method_t::ZLIB);
				// Если алгоритм сжатия Brotli
				else if(name == "brotli")
					// Добавляем алгоритм сжатия Brotli
					compressors.push_back(compressor::method_t::BROTLI);
				// Если алгоритм сжатия Zstandard
				else if(name == "zstd")
					// Добавляем алгоритм сжатия Zstandard
					compressors.push_back(compressor::method_t::ZSTD);
				// Если алгоритм сжатия неизвестен
				else {
					// Выводим сообщение об ошибке
					cout << "invalid compression method: " << name << endl;
					// Возвращаем признак отказа
					return EXIT_FAILURE;
				}
			}
		}
	}
	// Перечень конфигураций ECH
	vector <uint8_t> ech;
	// Если задан файл конфигураций ECH
	if(args.has("ech-file")){
		// Путь к файлу конфигураций ECH
		const string filename = args.get <string> ("ech-file");
		// Поток чтения файла конфигураций ECH
		ifstream file(filename, ios::binary);
		// Если файл не открыт
		if(!file){
			// Выводим сообщение об ошибке
			cout << "failed to open ECH file: " << filename << endl;
			// Возвращаем признак отказа
			return EXIT_FAILURE;
		}
		// Читаем содержимое файла конфигураций ECH
		ech.assign(istreambuf_iterator <char> (file), istreambuf_iterator <char> ());
		// Если файл конфигураций ECH пуст
		if(ech.empty()){
			// Выводим сообщение об ошибке
			cout << "empty ECH file: " << filename << endl;
			// Возвращаем признак отказа
			return EXIT_FAILURE;
		}
	}
	// Объект работы с сетевыми адресами
	net_addr_t addr;
	// Разбираем адрес DoH-сервера
	if(!addr.parse(server)){
		// Выводим сообщение об ошибке
		cout << "invalid server address: " << server << endl;
		// Возвращаем признак отказа
		return EXIT_FAILURE;
	}
	// Семейство IP-адресов DoH-сервера
	const event::family_t family = ((addr.type() == net_addr_t::type_t::IPV6) ? event::family_t::IPV6 : event::family_t::IPV4);
	// Создаём DNS-резолвер заданного семейства
	unit::dns_t dns(family);
	// Устанавливаем порт DoH-сервера
	dns.setTargetPort(port);
	// Устанавливаем срок ожидания ответа сервера имён
	dns.setTimeout(3000);
	// Устанавливаем число попыток обращения к серверу
	dns.setAttempts(attempts);
	// Устанавливаем адрес DoH-сервера
	dns.setServers(family, {server});
	// Устанавливаем имя сервера для SNI и проверки сертификата
	dns.setServerName(serverName);
	// Устанавливаем путь HTTP-ресурса DoH
	dns.setPath(path);
	// Если файл доверенных центров задан
	if(!cafile.empty())
		// Устанавливаем файл доверенных центров
		dns.setCAFile(cafile);
	// Если включены GREASE-значения
	if(args.has("grease"))
		// Включаем GREASE-значения
		dns.setGrease(true);
	// Если заданы алгоритмы сжатия цепочки сертификатов
	if(!compressors.empty())
		// Устанавливаем алгоритмы сжатия цепочки сертификатов
		dns.setCertificateCompression(compressors);
	// Если включена OCSP-сшивка
	if(args.has("ocsp"))
		// Включаем OCSP-сшивку
		dns.setOCSPStapling(true);
	// Если задан перечень конфигураций ECH
	if(!ech.empty())
		// Устанавливаем перечень конфигураций ECH
		dns.setECH(ech);
	// Оставляем одно соединение в пуле резолверов
	dns.init(family, 1);
	// Включаем протокол DoH
	dns.setProtocol(unit::dns_t::protocol_t::DOH);
	// Признак завершения запроса
	bool finished = false;
	// Признак отказа запроса
	bool failed = false;
	// Таймер завершения демонстрации
	unit::timer_t timer;
	// Идентификатор таймера завершения демонстрации
	const event::id_t tid = timer.timeout(timeout);
	// Останавливаем резолвер по сторожевому таймауту
	timer.on <void (const event::id_t)> (tid, [&](const event::id_t) noexcept {
		// Выводим сообщение о таймауте
		log::print("DoH watchdog timeout for %s", log::flag_t::CRITICAL, domain.c_str());
		// Отмечаем отказ запроса
		failed = true;
		// Отмечаем завершение запроса
		finished = true;
		// Останавливаем таймер
		timer.stop();
		// Останавливаем резолвер
		dns.stop();
	}, _1);
	// Запускаем запрос при запуске резолвера
	dns.on <void (const event::status_t)> ("status", [&](const event::status_t status) noexcept {
		// Если резолвер запущен
		if(status == event::status_t::LAUNCHED){
			// Отправляем DNS-запрос выбранного типа
			if(!dns.request(dns.issue(), record, domain, 3000)){
				// Выводим сообщение об ошибке постановки запроса
				log::print("DoH request failed to start for %s", log::flag_t::CRITICAL, domain.c_str());
				// Отмечаем отказ запроса
				failed = true;
				// Отмечаем завершение запроса
				finished = true;
				// Останавливаем таймер и резолвер
				timer.stop();
				// Останавливаем резолвер
				dns.stop();
			}
		}
	}, _1);
	// Регистрируем ошибку резолвера
	dns.on <void (const event::id_t, const event::error_t, const string &)> ("error", [&](const event::id_t, const event::error_t error, const string & description) noexcept {
		// Выводим сообщение об ошибке
		log::print("DoH error (%u): %s", log::flag_t::CRITICAL, static_cast <uint16_t> (error), description.c_str());
	}, _1, _2, _3);
	// Регистрируем отчёт о числе попыток
	dns.on <void (const unit::dns_t::id_t, const string &, const uint8_t)> ("attempts", [&](const unit::dns_t::id_t, const string & resolvedDomain, const uint8_t count) noexcept {
		// Выводим число выполненных попыток
		log::print("DoH attempts exhausted for %s: %u", log::flag_t::WARNING, resolvedDomain.c_str(), count);
	}, _1, _2, _3);
	// Регистрируем получение серверов имён
	dns.on <void (const unit::dns_t::id_t, const unordered_multimap <string, string> &)> ("ns", [&](const unit::dns_t::id_t, const unordered_multimap <string, string> & ns) noexcept {
		/**
		 * Выводим полученные серверы имён
		 */
		for(const auto & item : ns)
			// Выводим строку сервера имён
			log::print("DoH NS %s -> %s", log::flag_t::INFO, item.first.c_str(), item.second.c_str());
		// Отмечаем завершение запроса
		finished = true;
		// Останавливаем таймер и резолвер
		timer.stop();
		// Останавливаем резолвер
		dns.stop();
	}, _1, _2);
	// Регистрируем получение текстовых записей
	dns.on <void (const unit::dns_t::id_t, const unordered_multimap <string, string> &)> ("txt", [&](const unit::dns_t::id_t, const unordered_multimap <string, string> & txt) noexcept {
		/**
		 * Выводим полученные текстовые записи
		 */
		for(const auto & item : txt)
			// Выводим строку текстовой записи
			log::print("DoH TXT %s -> %s", log::flag_t::INFO, item.first.c_str(), item.second.c_str());
		// Отмечаем завершение запроса
		finished = true;
		// Останавливаем таймер и резолвер
		timer.stop();
		// Останавливаем резолвер
		dns.stop();
	}, _1, _2);
	// Регистрируем получение канонического имени
	dns.on <void (const unit::dns_t::id_t, const unordered_multimap <string, string> &)> ("cname", [&](const unit::dns_t::id_t, const unordered_multimap <string, string> & cname) noexcept {
		/**
		 * Выводим полученные канонические имена
		 */
		for(const auto & item : cname)
			// Выводим строку канонического имени
			log::print("DoH CNAME %s -> %s", log::flag_t::INFO, item.first.c_str(), item.second.c_str());
		// Отмечаем завершение запроса
		finished = true;
		// Останавливаем таймер и резолвер
		timer.stop();
		// Останавливаем резолвер
		dns.stop();
	}, _1, _2);
	// Регистрируем отказ разрешения доменного имени
	dns.on <void (const unit::dns_t::id_t, const unit::dns_t::record_t, const string &)> ("failure", [&](const unit::dns_t::id_t, const unit::dns_t::record_t, const string & resolvedDomain) noexcept {
		// Выводим сообщение об отказе разрешения
		log::print("DoH failure: %s", log::flag_t::CRITICAL, resolvedDomain.c_str());
		// Отмечаем отказ запроса
		failed = true;
		// Отмечаем завершение запроса
		finished = true;
		// Останавливаем таймер и резолвер
		timer.stop();
		// Останавливаем резолвер
		dns.stop();
	}, _1, _2, _3);
	// Регистрируем получение почтовых серверов
	dns.on <void (const unit::dns_t::id_t, const unordered_multimap <string, pair <string, uint16_t>> &)> ("mx", [&](const unit::dns_t::id_t, const unordered_multimap <string, pair <string, uint16_t>> & mx) noexcept {
		/**
		 * Выводим полученные почтовые серверы
		 */
		for(const auto & item : mx)
			// Выводим строку почтового сервера
			log::print("DoH MX %s -> %s (priority %u)", log::flag_t::INFO, item.first.c_str(), item.second.first.c_str(), item.second.second);
		// Отмечаем завершение запроса
		finished = true;
		// Останавливаем таймер и резолвер
		timer.stop();
		// Останавливаем резолвер
		dns.stop();
	}, _1, _2);
	// Регистрируем получение адреса
	dns.on <void (const unit::dns_t::id_t, const event::family_t, const string &, const net::addr_t *)> ("address", [&](const unit::dns_t::id_t, const event::family_t resolvedFamily, const string & resolvedDomain, const net::addr_t * ip) noexcept {
		// Создаём объект для строкового представления адреса
		net_addr_t value;
		// Если адрес получен
		if(ip != nullptr)
			// Устанавливаем полученный адрес
			value.source(ip);
		// Выводим результат разрешения доменного имени
		log::print("DoH address %s -> %s (%s)", log::flag_t::INFO, resolvedDomain.c_str(), static_cast <string> (value).c_str(), (resolvedFamily == event::family_t::IPV6 ? "IPv6" : "IPv4"));
		// Отмечаем завершение запроса
		finished = true;
		// Останавливаем таймер и резолвер
		timer.stop();
		// Останавливаем резолвер
		dns.stop();
	}, _1, _2, _3, _4);
	// Запускаем цикл событий резолвера
	dns.start();
	// Возвращаем итог выполнения запроса
	return ((finished && !failed) ? EXIT_SUCCESS : EXIT_FAILURE);
}

/**
 * Возвращаем системный макрос OPTIONAL потребителю библиотеки
 */
#include "../../../include/sys/macro/restore.hpp"

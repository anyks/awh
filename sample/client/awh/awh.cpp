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
#include <cstdlib>
#include <iostream>

/**
 * Подключаем заголовочные файлы проекта
 */
#include "../../../include/sys/fmk.hpp"
#include "../../../include/sys/log.hpp"
#include "../../../include/net/uri.hpp"
#include "../../../include/args/args.hpp"
#include "../../../include/client/awh.hpp"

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
	// Описываем необязательный адрес прокси-сервера
	static_cast <void> (args.schema().add("proxy", 'p', args::schema_t::value_t::OPTIONAL, "proxy URL (http/https/socks5)"));
	// Описываем обязательный адрес назначения
	static_cast <void> (args.schema().add("url", 'u', args::schema_t::value_t::REQUIRED, "destination URL (http/https/ws/wss)"));
	// Описываем передаваемое сообщение Websocket
	static_cast <void> (args.schema().add("message", 'd', args::schema_t::value_t::OPTIONAL, "Websocket message (default hello)"));
	// Описываем режим прикладного протокола
	static_cast <void> (args.schema().add("mode", 'm', args::schema_t::value_t::OPTIONAL, "protocol mode: auto, http or websocket (default auto)"));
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
	// Разбираем адрес назначения
	uri_t url;
	// Заполняем URI из параметров запуска
	url = args.get <string> ("url");
	// Если адрес не разобран, завершаем работу
	if(url.empty() || (url.type() == uri_t::type_t::NONE) || url.scheme().empty() || url.host().empty()){
		// Выводим сообщение об ошибке
		cout << "invalid URL" << endl;
		// Возвращаем признак отказа
		return EXIT_FAILURE;
	}
	// Создаём единый клиент
	client::awh_t client;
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

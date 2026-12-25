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
 * @brief Пример работы с единым сервером AWH — HTTP и Websocket на одном слушателе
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
#include "../../../include/server/awh.hpp"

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
 * @brief Точка входа демонстрации единого сервера AWH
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
	// Описываем адрес слушателя
	static_cast <void> (args.schema().add("url", 'u', args::schema_t::value_t::OPTIONAL, "listener URL (default http://127.0.0.1:8080)"));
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
	// Извлекаем адрес слушателя
	uri_t url;
	// Заполняем URI слушателя из параметров запуска
	url.parse(args.has("url") ? args.get <string> ("url") : "http://127.0.0.1:8080");
	// Если адрес не разобран, завершаем работу
	if(url.empty() || (url.type() == uri_t::type_t::NONE) || url.scheme().empty() || url.host().empty()){
		// Выводим сообщение об ошибке
		cout << "invalid listener URL" << endl;
		// Возвращаем признак отказа
		return EXIT_FAILURE;
	}
	// Создаём единый сервер
	server::awh_t server;
	// Настраиваем слушатель по адресу
	if(!server.bind(url)){
		// Выводим сообщение об ошибке настройки
		cout << "failed to bind listener" << endl;
		// Возвращаем признак отказа
		return EXIT_FAILURE;
	}
	// Запускаем прослушивание и сообщаем адрес после старта цикла
	server.on <void (const event::status_t)> ("status", [&](const event::status_t status) noexcept {
		// Начинаем прослушивание при запуске цикла
		if(status == event::status_t::LAUNCHED){
			// Запускаем прослушивание
			server.listen(100);
			// Выводим адрес запущенного сервера
			cout << "listening on " << url.print() << endl;
		}
	}, _1);
	// Отвечаем на обычный HTTP-запрос
	server.on <void (const event::id_t, const uint64_t)> ("complete", [&](const event::id_t cid, const uint64_t sid) noexcept {
		// Заголовки ответа сервера
		proto::http::headers_t headers(make_unique <proto::http::response_t> (proto::http::version_t::HTTP1_1, static_cast <uint16_t> (200), "OK"));
		// Устанавливаем тип содержимого
		headers.emplace("Content-Type", "text/plain", proto::http::headers_t::mode_t::REPLACE);
		// Добавляем стандартные заголовки ответа
		static_cast <void> (headers.addDefaultHeaders());
		// Текст ответа сервера
		const string body = "hello from AWH server";
		// Отправляем ответ клиенту
		server.send(cid, sid, headers, body.data(), body.size());
	}, _1, _2);
	// Возвращаем эхо сообщений Websocket
	server.on <void (const event::id_t, const uint64_t, const uint8_t *, const size_t, const bool)> ("message", [&](const event::id_t cid, const uint64_t sid, const uint8_t * data, const size_t size, const bool text) noexcept {
		// Отправляем эхо полученного сообщения
		server.sendMessage(cid, sid, data, size, text);
	}, _1, _2, _3, _4, _5);
	// Запускаем цикл событий сервера
	server.start();
	// Возвращаем успешный код завершения
	return EXIT_SUCCESS;
}

/**
 * Возвращаем системный макрос OPTIONAL потребителю библиотеки
 */
#include "../../../include/sys/macro/restore.hpp"

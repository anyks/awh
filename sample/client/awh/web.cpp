/**
 * @file web.cpp
 * @date 2026-12-25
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
 * @brief Пример работы с единым клиентом AWH в HTTP-режимах — асинхронный запрос
 *        и синхронные методы через локальный единый сервер (loopback)
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Подключаем общие средства примеров единого AWH
 */
#include "../../awh/common.hpp"

/**
 * @brief Точка входа демонстрации HTTP-режимов единого клиента AWH
 *
 * @return код завершения работы
 *
 */
int32_t main() noexcept {
	// Инициализируем среду выполнения до всякой выдачи памяти
	fmk::initialize();
	// Список демонстраций HTTP-режимов
	vector <awhdemo::case_t> cases;
	// Описываем асинхронный HTTP/1.1 запрос поверх TCP
	awhdemo::case_t async;
	// Устанавливаем название демонстрации
	async.name = "HTTP/1.1 TCP async";
	// Выбираем асинхронный HTTP-запрос
	async.kind = awhdemo::kind_t::HTTP_ASYNC;
	// Добавляем демонстрацию в список
	cases.push_back(async);
	// Описываем синхронные HTTP-методы поверх TCP
	awhdemo::case_t sync;
	// Устанавливаем название демонстрации
	sync.name = "HTTP/1.1 TCP sync methods";
	// Выбираем синхронные HTTP-запросы
	sync.kind = awhdemo::kind_t::HTTP_SYNC;
	// Добавляем демонстрацию в список
	cases.push_back(sync);
	// Возвращаем итог выполнения всех демонстраций
	return (awhdemo::run(cases) ? EXIT_SUCCESS : EXIT_FAILURE);
}

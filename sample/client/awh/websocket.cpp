/**
 * @file websocket.cpp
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
 * @brief Пример работы с единым клиентом AWH в Websocket-режимах — выбор протокола
 *        по схеме URL и явный режим Websocket через локальный единый сервер (loopback)
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Подключаем общие средства примеров единого AWH
 */
#include "../../awh/common.hpp"

/**
 * @brief Точка входа демонстрации Websocket-режимов единого клиента AWH
 *
 * @return код завершения работы
 *
 */
int32_t main() noexcept {
	// Инициализируем среду выполнения до всякой выдачи памяти
	fmk::initialize();
	// Список демонстраций Websocket-режимов
	vector <awhdemo::case_t> cases;
	// Описываем Websocket с выбором протокола по схеме URL
	awhdemo::case_t automatic;
	// Устанавливаем название демонстрации
	automatic.name = "WebSocket HTTP/1.1 TCP auto";
	// Выбираем Websocket-обмен
	automatic.kind = awhdemo::kind_t::WEBSOCKET;
	// Оставляем автоматический выбор протокола по схеме URL
	automatic.mode = client::Awh::mode_t::AUTO;
	// Добавляем демонстрацию в список
	cases.push_back(automatic);
	// Описываем Websocket с явно заданным режимом
	awhdemo::case_t explicitMode;
	// Устанавливаем название демонстрации
	explicitMode.name = "WebSocket HTTP/1.1 TCP explicit";
	// Выбираем Websocket-обмен
	explicitMode.kind = awhdemo::kind_t::WEBSOCKET;
	// Выбираем явный режим Websocket
	explicitMode.mode = client::Awh::mode_t::WEBSOCKET;
	// Добавляем демонстрацию в список
	cases.push_back(explicitMode);
	// Возвращаем итог выполнения всех демонстраций
	return (awhdemo::run(cases) ? EXIT_SUCCESS : EXIT_FAILURE);
}

/**
 * @file websocket.hpp
 * @date 2026-12-08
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
 * @brief Заголовочный файл тестовой фикстуры протокола WebSocket — объявление класса фикстуры Google Test,
 *        подготавливающего и освобождающего тестовое окружение набора тестов
 *
 * @copyright Copyright © 2026
 *
 */

#pragma once

/**
 * Подключаем заголовочный файлы проекта
 */
#include "../../main.hpp"
#include "../../../include/proto/websocket/client.hpp"
#include "../../../include/proto/websocket/server.hpp"

/**
 * @brief Класс фикстуры для тестов подмодуля протокола WebSocket
 *
 */
class WebsocketFixture : public testing::Test {
	public:
		/**
		 * @brief Метод настройки тестового окружения
		 *
		 */
		void SetUp();
		/**
		 * @brief Метод очистки тестового окружения
		 *
		 */
		void TearDown();
	protected:
		/**
		 * @brief Фабричный метод создания клиента WebSocket
		 *
		 * @return сформированный объект клиента WebSocket
		 *
		 */
		std::unique_ptr <awh::proto::websocket::client_t> makeClient() const noexcept;
		/**
		 * @brief Фабричный метод создания сервера WebSocket
		 *
		 * @return сформированный объект сервера WebSocket
		 *
		 */
		std::unique_ptr <awh::proto::websocket::server_t> makeServer() const noexcept;
};

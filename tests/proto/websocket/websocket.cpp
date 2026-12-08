/**
 * @file websocket.cpp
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
 * @brief Реализация тестовой фикстуры протокола WebSocket —
 *        создание объектов тестового окружения перед каждым тестом и их освобождение после его завершения
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Подключаем заголовочный файлы проекта
 */
#include "websocket.hpp"

/**
 * @brief Метод настройки тестового окружения
 *
 */
void WebsocketFixture::SetUp(){}

/**
 * @brief Метод очистки тестового окружения
 *
 */
void WebsocketFixture::TearDown() {}

/**
 * @brief Фабричный метод создания клиента WebSocket
 *
 * @return сформированный объект клиента WebSocket
 *
 */
std::unique_ptr <awh::proto::websocket::client_t> WebsocketFixture::makeClient() const noexcept {
	// Создаём и возвращаем объект клиента WebSocket
	return std::make_unique <awh::proto::websocket::client_t> ();
}

/**
 * @brief Фабричный метод создания сервера WebSocket
 *
 * @return сформированный объект сервера WebSocket
 *
 */
std::unique_ptr <awh::proto::websocket::server_t> WebsocketFixture::makeServer() const noexcept {
	// Создаём и возвращаем объект сервера WebSocket
	return std::make_unique <awh::proto::websocket::server_t> ();
}

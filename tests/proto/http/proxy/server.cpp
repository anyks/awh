/**
 * @file server.cpp
 * @date 2026-11-28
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
 * @brief Реализация тестовой фикстуры сервера HTTP-прокси —
 *        создание объектов тестового окружения перед каждым тестом и их освобождение после его завершения
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Подключаем заголовочный файл проекта
 */
#include "server.hpp"

/**
 * @brief Метод настройки тестового окружения
 *
 */
void HttpProxyServerFixture::SetUp(){
}

/**
 * @brief Метод очистки тестового окружения
 *
 */
void HttpProxyServerFixture::TearDown() {}

/**
 * @brief Фабричный метод создания сервера HTTP-прокси
 *
 * @return сформированный объект сервера HTTP-прокси
 *
 */
std::unique_ptr <awh::proto::http::proxy::server_t> HttpProxyServerFixture::make() const noexcept {
	// Создаём и возвращаем объект сервера HTTP-прокси
	return std::make_unique <awh::proto::http::proxy::server_t> ();
}

/**
 * @brief Метод подачи входящих данных клиента в сервер
 *
 * @param server объект сервера HTTP-прокси
 * @param ctx    объект контекста обмена
 * @param wire   входящие данные запроса клиента
 * @return       количество потреблённых байтов
 *
 */
size_t HttpProxyServerFixture::feed(awh::proto::http::proxy::server_t & server, awh::proto::http::proxy::server_t::ctx_t & ctx, const std::string & wire) const noexcept {
	// Разбираем входящие данные запроса клиента и возвращаем число потреблённых байтов
	return server.parse(wire.data(), wire.size(), ctx);
}

/**
 * @brief Метод извлечения собранного ответа клиенту
 *
 * @param server объект сервера HTTP-прокси
 * @param ctx    объект контекста обмена
 * @return       собранный ответ клиенту (пустая строка, если ответ не собран)
 *
 */
std::string HttpProxyServerFixture::answer(awh::proto::http::proxy::server_t & server, awh::proto::http::proxy::server_t::ctx_t & ctx) const noexcept {
	// Буфер собранного ответа
	uint8_t * buffer = nullptr;
	// Размер собранного ответа
	size_t size = 0;
	// Если извлечение буфера ответа выполнено успешно
	if(server.buffer(&buffer, size, ctx)){
		// Копируем собранный ответ в строку
		const std::string result(reinterpret_cast <const char *> (buffer), size);
		// Освобождаем отправленные байты ответа
		server.consume(size);
		// Возвращаем собранный ответ
		return result;
	}
	// Возвращаем пустую строку
	return "";
}
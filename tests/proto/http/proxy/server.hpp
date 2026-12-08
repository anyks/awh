/**
 * @file server.hpp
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
 * @brief Заголовочный файл тестовой фикстуры сервера HTTP-прокси — объявление класса фикстуры Google Test,
 *        подготавливающего тестовое окружение набора тестов серверной стороны протокола HTTP-прокси
 *
 * @copyright Copyright © 2026
 *
 */

#pragma once

/**
 * Стандартные заголовочные файлы
 */
#include <string>
#include <memory>
#include <cstdint>

/**
 * Подключаем заголовочные файлы проекта
 */
#include "../../../main.hpp"
#include "../../../../include/proto/http/proxy/server.hpp"

/**
 * @brief Класс фикстуры для тестов подмодуля сервера HTTP-прокси
 *
 */
class HttpProxyServerFixture : public testing::Test {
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
		 * @brief Фабричный метод создания сервера HTTP-прокси
		 *
		 * @return сформированный объект сервера HTTP-прокси
		 *
		 */
		std::unique_ptr <awh::proto::http::proxy::server_t> make() const noexcept;
		/**
		 * @brief Метод подачи входящих данных клиента в сервер
		 *
		 * @param server объект сервера HTTP-прокси
		 * @param ctx    объект контекста обмена
		 * @param wire   входящие данные запроса клиента
		 * @return       количество потреблённых байтов
		 *
		 */
		size_t feed(awh::proto::http::proxy::server_t & server, awh::proto::http::proxy::server_t::ctx_t & ctx, const std::string & wire) const noexcept;
		/**
		 * @brief Метод извлечения собранного ответа клиенту
		 *
		 * @param server объект сервера HTTP-прокси
		 * @param ctx    объект контекста обмена
		 * @return       собранный ответ клиенту (пустая строка, если ответ не собран)
		 *
		 */
		std::string answer(awh::proto::http::proxy::server_t & server, awh::proto::http::proxy::server_t::ctx_t & ctx) const noexcept;
};
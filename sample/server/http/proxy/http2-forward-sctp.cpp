/**
 * @file http2-forward-sctp.cpp
 * @date 2026-12-13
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
 * @brief Пример сервера HTTP-прокси HTTP/2 в режиме FORWARD с приёмом клиентов поверх SCTP
 *
 * @copyright Copyright © 2026
 *
 */

#include "common.hpp"

/**
 * Используем пространство имён AWH
 */
using namespace awh;

/**
 * @brief Функция main — главная функция приложения
 *
 * @return код выхода из приложения
 *
 */
int32_t main(){
	/**
	 * @brief Заводим модуль ядра первым делом
	 *
	 * @note Заведение захватывает выдачу памяти процесса и обязательно идти
	 *       ДО всякой выдачи и ДО порождения потоков
	 *
	 */
	fmk::initialize();
	// Устанавливаем путь к сертификату сервера
	const string cert = "../sh/certificates/server/cert.pem";
	// Устанавливаем путь к приватному ключу сервера
	const string key = "../sh/certificates/server/key.pem";
	// Запускаем пример сервера HTTP-прокси с приёмом клиентов поверх SCTP
	return sample::server::proxy::http2(sample::server::proxy::mode_t::FORWARD, 3139, cert, key, event::protocol_t::SCTP, event::protocol_t::TCP);
}

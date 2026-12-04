/**
 * @file http2-connect.cpp
 * @date 2026-12-02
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
 * @brief Пример сервера HTTP-прокси HTTP/2 в режиме CONNECT — приём h2c с преамбулой, авторизация Basic и туннель к целевому узлу
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Подключаем заголовочные файлы проекта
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
	 * @note Заведение захватывает выдачу памяти процесса и обязано идти
	 *       ДО всякой выдачи и ДО порождения потоков
	 *
	 */
	fmk::initialize();
	// Устанавливаем путь к сертификату сервера
	const string cert = "../sh/certificates/server/cert.pem";
	// Устанавливаем путь к приватному ключу сервера
	const string key = "../sh/certificates/server/key.pem";
	// Запускаем пример сервера HTTP-прокси
	return sample::server::proxy::http2(sample::server::proxy::mode_t::CONNECT, 3129, cert, key);
}

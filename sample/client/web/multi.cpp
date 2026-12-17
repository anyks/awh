/**
 * @file multi.cpp
 * @date 2026-12-17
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
 * @brief Пример работы с клиентским фасадом WEB на всех транспортах
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Подключаем общий файл демонстрации WEB
 */
#include "common.hpp"

/**
 * @brief Точка входа демонстрации WEB на всех транспортах
 *
 * @return код завершения работы
 *
 */
int32_t main() noexcept {
	// Инициализируем среду выполнения до всякой выдачи памяти
	fmk::initialize();
	// Признак успеха всех демонстраций
	bool success = true;
	// Запускаем демонстрацию поверх HTTP/1.1 TCP
	if(!webdemo::demo_t().execute("WEB over HTTP/1.1 TCP", event::type_t::STREAM, event::protocol_t::TCP, proto::http::version_t::HTTP1_1, pickTestPort(24800)))
		// Помечаем неуспех набора демонстраций
		success = false;
	// Запускаем демонстрацию поверх HTTP/2 TCP
	if(!webdemo::demo_t().execute("WEB over HTTP/2 TCP", event::type_t::STREAM, event::protocol_t::TCP, proto::http::version_t::HTTP2, pickTestPort(24900)))
		// Помечаем неуспех набора демонстраций
		success = false;
	// Запускаем демонстрацию поверх HTTP/3 QUIC
	if(!webdemo::demo_t().execute("WEB over HTTP/3 QUIC", event::type_t::DATAGRAM, event::protocol_t::QUIC, proto::http::version_t::HTTP3, pickTestPort(25000)))
		// Помечаем неуспех набора демонстраций
		success = false;
	/**
	 * Для операционных систем с поддержкой SCTP: Linux, FreeBSD, Solaris и illumos
	 */
	#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)
		// Запускаем демонстрацию поверх HTTP/2 SCTP STREAM
		if(!webdemo::demo_t().execute("WEB over HTTP/2 SCTP STREAM", event::type_t::STREAM, event::protocol_t::SCTP, proto::http::version_t::HTTP2, pickTestPort(25100)))
			// Помечаем неуспех набора демонстраций
			success = false;
		// Запускаем демонстрацию поверх HTTP/3 SCTP SEQPACKET
		if(!webdemo::demo_t().execute("WEB over HTTP/3 SCTP SEQPACKET", event::type_t::SEQPACKET, event::protocol_t::SCTP, proto::http::version_t::HTTP3, pickTestPort(25200)))
			// Помечаем неуспех набора демонстраций
			success = false;
	#endif
	// Возвращаем код завершения по итогу всех демонстраций
	return (success ? EXIT_SUCCESS : EXIT_FAILURE);
}

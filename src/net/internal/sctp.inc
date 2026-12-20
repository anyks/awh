/**
 * @file sctp.inc
 * @date 2026-12-20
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
 * @brief Поведенческая проба «больного» ядра SCTP — разовый замер пропускной способности
 *        потока фрагментированных сообщений против недробимых, кэш вердикта на процесс
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Экранируем повторную инициализацию
 */
#pragma once

/**
 * Для операционных систем с нативным SCTP
 */
#if defined(__linux__) || defined(__FreeBSD__) || defined(__sun)
	/**
	 * Стандартные заголовочные файлы
	 */
	#include <chrono>
	#include <cstring>

	/**
	 * Системные заголовочные файлы
	 */
	#include <unistd.h>
	#include <arpa/inet.h>
	#include <sys/socket.h>
	#include <netinet/in.h>
	#include <netinet/sctp.h>

	/**
	 * Подключаем заголовочные файлы проекта
	 */
	#include "../../../include/sys/log.hpp"

	/**
	 * Используем стандартное пространство имён
	 */
	using namespace std;

	/**
	 * Основное пространство имён
	 */
	namespace awh {
		/**
		 * Пространство имён сетевого уровня Ethernet
		 */
		namespace eth {
			/**
			 * Пространство имён протокола SCTP
			 */
			namespace sctp {
				/**
				 * Безымянное пространство имён помощников пробы
				 */
				namespace {
					/**
					 * @brief Функция замера пропускной способности петлевого обмена SCTP
					 *
					 * @details Гонит объём total кусками chunk по петлевой ассоциации и
					 *          возвращает достигнутую пропускную способность в МиБ/с. Объём
					 *          128 КиБ заведомо меньше буфера сокета, потому отправка и приём
					 *          идут последовательно в одном потоке без взаимной блокировки.
					 *
					 * @param total объём передаваемых данных
					 * @param chunk размер куска передачи
					 * @return      пропускная способность в МиБ/с либо ноль при отказе среды
					 *
					 */
					static __AWH_INLINE__ double __awh_sctp_probe_throughput__(const size_t total, const size_t chunk) noexcept {
						/**
						 * Выполняем перехват ошибок
						 */
						try {
							// Слушающий сокет петлевой ассоциации
							const int32_t listenFd = ::socket(AF_INET, SOCK_STREAM, IPPROTO_SCTP);
							// Если слушающий сокет не завёлся
							if(listenFd < 0)
								// Выводим ноль: среда не дала мерить
								return .0;
							// Адрес петлевого узла
							sockaddr_in addr{};
							// Устанавливаем семейство IPv4
							addr.sin_family = AF_INET;
							// Устанавливаем петлевой адрес
							addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
							// Устанавливаем произвольный порт
							addr.sin_port = 0;
							// Если привязка не удалась
							if(::bind(listenFd, reinterpret_cast <const sockaddr *> (&addr), sizeof(addr)) < 0){
								// Закрываем слушающий сокет
								::close(listenFd);
								// Выводим ноль
								return .0;
							}
							// Длина адреса
							socklen_t alen = sizeof(addr);
							// Узнаём назначенный порт
							::getsockname(listenFd, reinterpret_cast <sockaddr *> (&addr), &alen);
							// Начинаем слушать
							::listen(listenFd, 4);
							// Клиентский сокет
							const int32_t clientFd = ::socket(AF_INET, SOCK_STREAM, IPPROTO_SCTP);
							// Если клиентский сокет не завёлся
							if(clientFd < 0){
								// Закрываем слушающий сокет
								::close(listenFd);
								// Выводим ноль
								return .0;
							}
							// Адрес подключения
							sockaddr_in dst{};
							// Устанавливаем семейство IPv4
							dst.sin_family = AF_INET;
							// Устанавливаем петлевой адрес
							dst.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
							// Устанавливаем назначенный порт
							dst.sin_port = addr.sin_port;
							// Если подключение не удалось
							if(::connect(clientFd, reinterpret_cast <const sockaddr *> (&dst), sizeof(dst)) < 0){
								// Закрываем клиентский сокет
								::close(clientFd);
								// Закрываем слушающий сокет
								::close(listenFd);
								// Выводим ноль
								return .0;
							}
							// Принятый серверный сокет
							const int32_t acceptFd = ::accept(listenFd, nullptr, nullptr);
							// Если принятие не удалось
							if(acceptFd < 0){
								// Закрываем клиентский сокет
								::close(clientFd);
								// Закрываем слушающий сокет
								::close(listenFd);
								// Выводим ноль
								return .0;
							}
							// Буфер передаваемых данных
							string data(chunk, 'x');
							// Буфер приёма
							string buf(chunk + 64, '\0');
							// Момент начала обмена
							const auto begin = chrono::steady_clock::now();
							// Количество отправленных октетов
							size_t sent = 0;
							/**
							 * Отправляем объём кусками
							 */
							while(sent < total){
								// Размер очередного куска
								const size_t len = ((total - sent) < chunk) ? (total - sent) : chunk;
								// Отправляем кусок
								const ssize_t octets = ::send(clientFd, data.data(), len, MSG_NOSIGNAL);
								// Если отправка отказала
								if(octets <= 0)
									// Прекращаем отправку
									break;
								// Учитываем отправленные октеты
								sent += static_cast <size_t> (octets);
							}
							// Количество принятых октетов
							size_t got = 0;
							/**
							 * Принимаем объём
							 */
							while(got < sent){
								// Принимаем порцию
								const ssize_t octets = ::recv(acceptFd, &buf[0], buf.size(), 0);
								// Если приём отказал
								if(octets <= 0)
									// Прекращаем приём
									break;
								// Учитываем принятые октеты
								got += static_cast <size_t> (octets);
							}
							// Момент окончания обмена
							const auto finish = chrono::steady_clock::now();
							// Закрываем принятый сокет
							::close(acceptFd);
							// Закрываем клиентский сокет
							::close(clientFd);
							// Закрываем слушающий сокет
							::close(listenFd);
							// Длительность обмена в миллисекундах
							const double elapsed = chrono::duration <double, std::milli> (finish - begin).count();
							// Если длительность нулевая
							if(elapsed <= .0)
								// Выводим ноль
								return .0;
							// Выводим пропускную способность в МиБ/с
							return (got / 1048576.0) / (elapsed / 1000.);
						/**
						 * Если возникает ошибка
						 */
						} catch(const exception & error) {
							/**
							 * Если включён режим отладки
							 */
							#if defined(DEBUG_MODE)
								// Записываем ошибку в лог
								log::debug("%s", __PRETTY_FUNCTION__, {total, chunk}, log::flag_t::CRITICAL, error.what());
							/**
							 * Если режим отладки не включён
							 */
							#else
								// Записываем ошибку в лог
								log::print("%s", log::flag_t::CRITICAL, error.what());
							#endif
							// Выводим ноль: среда не дала мерить
							return .0;
						}
					}
				};

				/**
				 * @brief Функция проверки, медленно ли ядро собирает фрагментированные сообщения SCTP
				 *
				 * @details Вердикт кэшируется на процесс: проба гонится при первом обращении.
				 *          Больное ядро — фрагментированный поток на порядки медленнее
				 *          недробимого при заведомо быстрой недробимой передаче. Замеров
				 *          несколько: берётся наихудший фрагментированный и наилучший
				 *          недробимый, чтобы разовый выброс или нагрузка не исказили вердикт
				 *          (одиночный замер под нагрузкой однажды выдал HEALTHY на больном
				 *          ядре Fedora 7.2, и закэшированный вердикт отключил cap → stall).
				 *
				 * @return признак больного ядра
				 *
				 */
				static __AWH_INLINE__ bool slowFragmentation() noexcept {
					// Кэшированный вердикт пробы (разовый замер на процесс)
					static const bool sick = []{
						// Наихудшая пропускная способность фрагментированного потока
						double frag = 1e9;
						// Наилучшая пропускная способность недробимого потока
						double small = .0;
						/**
						 * Гоним несколько проб для устойчивости к выбросам и нагрузке
						 */
						for(uint8_t attempt = 0; attempt < 3; ++attempt){
							// Замер фрагментированного потока
							const double f = __awh_sctp_probe_throughput__(131072, 65512);
							// Замер недробимого потока
							const double s = __awh_sctp_probe_throughput__(131072, 1380);
							// Запоминаем наихудший фрагментированный (выброс не скроет патологию)
							if(f < frag)
								// Обновляем минимум
								frag = f;
							// Запоминаем наилучший недробимый (нагрузка не скроет способность)
							if(s > small)
								// Обновляем максимум
								small = s;
						}
						// Выводим вердикт: фрагментированный поток медленнее порога, недробимый быстр, разрыв велик
						return ((frag < 10.) && (small > 50.) && ((small / frag) > 20.));
					}();
					// Выводим кэшированный вердикт
					return sick;
				}
			};
		};
	};
#endif

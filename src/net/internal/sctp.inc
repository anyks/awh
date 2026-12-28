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
	#include <cerrno>
	#include <cstring>

	/**
	 * Системные заголовочные файлы
	 */
	#include <poll.h>
	#include <fcntl.h>
	#include <unistd.h>
	#include <arpa/inet.h>
	#include <sys/uio.h>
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
							// Количество отправленных октетов
							size_t sent = 0;
							// Буфер передаваемых данных
							string data(chunk, 'x');
							// Буфер приёма
							string buffer(chunk + 64, '\0');
							// Момент начала обмена
							const auto begin = chrono::steady_clock::now();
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
								const ssize_t octets = ::recv(acceptFd, &buffer[0], buffer.size(), 0);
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
					/**
					 * @brief Функция пробы работоспособности режима явной границы записи SCTP
					 *
					 * @details Объявленного набора у системы для этого режима НЕДОСТАТОЧНО.
					 *          Замерено на Solaris 11.4: набор есть, настройка сокета
					 *          принимается, а после неё сокет перестаёт отдавать данные
					 *          ВОВСЕ - отправка отвечает успехом, а получатель не видит ни
					 *          октета, и снятие настройки уже ничего не возвращает. Проверено
					 *          тремя способами отправки (sctp_sendv, sendmsg с флагом границы
					 *          и обычная отправка), границей на последнем куске, на каждом
					 *          куске и одним обращением, а также включением до и после
					 *          подключения - исход один. Оттого поддержка проверяется
					 *          ПОВЕДЕНИЕМ: кусок уходит двумя обращениями с границей на
					 *          последнем, и получатель обязан принять ОДНУ запись целиком.
					 *          Не пришла запись в срок - режим нерабочий, и включать его
					 *          нельзя: цена ошибки здесь - молчаливая потеря всего обмена.
					 *
					 * @return признак работоспособного режима
					 *
					 */
					static __AWH_INLINE__ bool __awh_sctp_probe_boundary__() noexcept {
						/**
						 * Если система несёт режим явной границы записи
						 */
						#if defined(SCTP_EXPLICIT_EOR)
							/**
							 * Выполняем перехват ошибок
							 */
							try {
								// Слушающий сокет петлевой ассоциации
								const int32_t listenFd = ::socket(AF_INET, SOCK_STREAM, IPPROTO_SCTP);
								// Если слушающий сокет не завёлся
								if(listenFd < 0)
									// Выводим отрицательный вердикт: среда не дала мерить
									return false;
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
									// Выводим отрицательный вердикт
									return false;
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
									// Выводим отрицательный вердикт
									return false;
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
									// Выводим отрицательный вердикт
									return false;
								}
								// Принятый серверный сокет
								const int32_t acceptFd = ::accept(listenFd, nullptr, nullptr);
								// Если принятие не удалось
								if(acceptFd < 0){
									// Закрываем клиентский сокет
									::close(clientFd);
									// Закрываем слушающий сокет
									::close(listenFd);
									// Выводим отрицательный вердикт
									return false;
								}
								// Значение включаемого режима явной границы записи
								const int32_t value = 1;
								// Если режим включить не удалось
								if(::setsockopt(clientFd, IPPROTO_SCTP, SCTP_EXPLICIT_EOR, reinterpret_cast <const char *> (&value), sizeof(value)) != 0){
									// Закрываем принятый сокет
									::close(acceptFd);
									// Закрываем клиентский сокет
									::close(clientFd);
									// Закрываем слушающий сокет
									::close(listenFd);
									// Выводим отрицательный вердикт: режима у системы нет
									return false;
								}
								// Размер одного куска пробы
								const size_t chunk = 512;
								// Буфер отправляемых данных
								string data(chunk, 'x');
								// Отправляем первый кусок без границы записи
								::send(clientFd, data.data(), chunk, MSG_NOSIGNAL);
								// Отправляем второй кусок с границей записи
								::send(clientFd, data.data(), chunk, (MSG_EOR | MSG_NOSIGNAL));
								// Описатель ожидания готовности сокета
								pollfd pfd{};
								// Устанавливаем наблюдаемый сокет
								pfd.fd = acceptFd;
								// Ожидаем готовность к чтению
								pfd.events = POLLIN;
								// Ожидаем прихода записи в пределах срока
								const int32_t ready = ::poll(&pfd, 1, 500);
								// Признак собранной записи
								bool assembled = false;
								// Если срок ожидания не истёк
								if(ready > 0){
									// Буфер приёма
									string buffer((chunk * 2) + 64, '\0');
									// Описание принимаемого сообщения
									msghdr msg{};
									// Описание буфера приёма
									iovec iov{};
									// Указываем буфер приёма
									iov.iov_base = &buffer[0];
									// Указываем размер буфера приёма
									iov.iov_len = buffer.size();
									// Указываем буфер сообщения
									msg.msg_iov = &iov;
									// Указываем количество буферов сообщения
									msg.msg_iovlen = 1;
									// Принимаем запись вместе с флагами
									const ssize_t octets = ::recvmsg(acceptFd, &msg, 0);
									// Запись собрана, если пришла целиком и несёт границу
									assembled = ((octets == static_cast <ssize_t> (chunk * 2)) && ((msg.msg_flags & MSG_EOR) != 0));
								}
								// Закрываем принятый сокет
								::close(acceptFd);
								// Закрываем клиентский сокет
								::close(clientFd);
								// Закрываем слушающий сокет
								::close(listenFd);
								// Выводим вердикт пробы
								return assembled;
							/**
							 * Если возникает ошибка
							 */
							} catch(const exception & error) {
								/**
								 * Если включён режим отладки
								 */
								#if defined(DEBUG_MODE)
									// Записываем ошибку в лог
									log::debug("%s", __PRETTY_FUNCTION__, {}, log::flag_t::CRITICAL, error.what());
								/**
								 * Если режим отладки не включён
								 */
								#else
									// Записываем ошибку в лог
									log::print("%s", log::flag_t::CRITICAL, error.what());
								#endif
								// Выводим отрицательный вердикт: среда не дала мерить
								return false;
							}
						/**
						 * Если режима явной границы записи система не несёт
						 */
						#else
							// Выводим отрицательный вердикт: режима у системы нет
							return false;
						#endif
					}
					/**
					 * @brief Функция пробы затыка ядра SCTP на сообщении длиннее места в пакете
					 *
					 * @details Ядро illumos собирает пакет из кусков и, если в пакете уже висит
					 *          неотправленное подтверждение полученного (SACK, 16 октетов), а
					 *          очередное сообщение длиннее оставшегося места, оставляет сообщение
					 *          в списке неотправленных и НИЧЕГО не отправляет. Пока подтверждение
					 *          висит, обмен стоит; через срок повтора ядро уходит в ложную пробу
					 *          нулевого окна и останавливает таймер повтора навсегда. Дефект
					 *          проявляется только при незакрытом подтверждении, поэтому проба
					 *          строится так: напарник непрерывно шлёт малые встречные сообщения,
					 *          проверяющий читает каждое и СРАЗУ шлёт проверяемое сообщение вдвое
					 *          длиннее точки фрагментации. Все сообщения обязаны дойти за
					 *          ограниченный срок, иначе обмен признаётся застрявшим.
					 *
					 * @param interval шаг отправки встречных сообщений в миллисекундах
					 * @param count    количество проверяемых сообщений
					 * @param deadline предельный срок обмена в миллисекундах
					 * @param stall    срок простоя доставки, после которого обмен считается застрявшим
					 * @return         признак застрявшего обмена
					 *
					 */
					static __AWH_INLINE__ bool __awh_sctp_probe_chunkify__(const int32_t interval, const size_t count, const int32_t deadline, const int32_t stall) noexcept {
						/**
						 * Выполняем перехват ошибок
						 */
						try {
							/**
							 * Гоним несколько попыток: затык проявляется не в каждом обмене
							 */
							for(uint8_t attempt = 0; attempt < 3; ++attempt){
								// Слушающий сокет петлевой ассоциации
								const int32_t listenFd = ::socket(AF_INET, SOCK_STREAM, IPPROTO_SCTP);
								// Если слушающий сокет не завёлся
								if(listenFd < 0)
									// Выводим отрицательный вердикт: среда не дала мерить
									return false;
								// Адрес петлевого узла
								sockaddr_in addr{};
								// Устанавливаем произвольный порт
								addr.sin_port = 0;
								// Устанавливаем семейство IPv4
								addr.sin_family = AF_INET;
								// Устанавливаем петлевой адрес
								addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
								// Если привязка не удалась
								if(::bind(listenFd, reinterpret_cast <const sockaddr *> (&addr), sizeof(addr)) < 0){
									// Закрываем слушающий сокет
									::close(listenFd);
									// Выводим отрицательный вердикт
									return false;
								}
								// Длина адреса
								socklen_t alen = sizeof(addr);
								// Узнаём назначенный порт
								::getsockname(listenFd, reinterpret_cast <sockaddr *> (&addr), &alen);
								// Начинаем слушать
								::listen(listenFd, 4);
								// Сокет проверяющего
								const int32_t clientFd = ::socket(AF_INET, SOCK_STREAM, IPPROTO_SCTP);
								// Если сокет проверяющего не завёлся
								if(clientFd < 0){
									// Закрываем слушающий сокет
									::close(listenFd);
									// Выводим отрицательный вердикт
									return false;
								}
								// Адрес подключения
								sockaddr_in dst{};
								// Устанавливаем семейство IPv4
								dst.sin_family = AF_INET;
								// Устанавливаем назначенный порт
								dst.sin_port = addr.sin_port;
								// Устанавливаем петлевой адрес
								dst.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
								// Если подключение не удалось
								if(::connect(clientFd, reinterpret_cast <const sockaddr *> (&dst), sizeof(dst)) < 0){
									// Закрываем сокет проверяющего
									::close(clientFd);
									// Закрываем слушающий сокет
									::close(listenFd);
									// Выводим отрицательный вердикт
									return false;
								}
								// Сокет напарника
								const int32_t peerFd = ::accept(listenFd, nullptr, nullptr);
								// Если принятие не удалось
								if(peerFd < 0){
									// Закрываем сокет проверяющего
									::close(clientFd);
									// Закрываем слушающий сокет
									::close(listenFd);
									// Выводим отрицательный вердикт
									return false;
								}
								// Переводим сокет напарника в неблокирующий режим
								::fcntl(peerFd, F_SETFL, (::fcntl(peerFd, F_GETFL, 0) | O_NONBLOCK));
								// Переводим сокет проверяющего в неблокирующий режим
								::fcntl(clientFd, F_SETFL, (::fcntl(clientFd, F_GETFL, 0) | O_NONBLOCK));
								// Размер проверяемого сообщения по умолчанию
								size_t probeSize = 16393;
								// Состояние ассоциации проверяющего
								sctp_status status{};
								// Длина состояния ассоциации
								socklen_t length = sizeof(status);
								// Если состояние ассоциации получено
								if(::getsockopt(clientFd, IPPROTO_SCTP, SCTP_STATUS, &status, &length) == 0){
									// Если точка фрагментации известна
									if(status.sstat_fragmentation_point > 0)
										// Удваиваем точку фрагментации: сообщение обязано быть длиннее места в пакете
										probeSize = static_cast <size_t> (status.sstat_fragmentation_point) * 2;
								}
								// Размер встречного сообщения напарника
								const size_t counterSize = 13;
								// Буфер приёма
								string buffer(65536, '\0');
								// Буфер проверяемого сообщения
								string probe(probeSize, 'p');
								// Буфер встречного сообщения
								string counter(counterSize, 'c');
								// Количество доставленных октетов проверяемых сообщений
								size_t got = 0;
								// Смещение внутри текущего проверяемого сообщения
								size_t offset = 0;
								// Количество начатых проверяемых сообщений
								size_t started = 0;
								// Количество отправленных встречных сообщений
								size_t smallSent = 0;
								// Количество прочитанных встречных октетов
								size_t smallRead = 0;
								// Признак застрявшего обмена
								bool stalled = true;
								// Момент начала обмена
								const auto begin = chrono::steady_clock::now();
								// Момент последнего продвижения доставки
								auto lastProgress = begin;
								// Флаги отправки сообщений пробы
								int32_t flags = 0;
								// Срок отправки очередного встречного сообщения в миллисекундах
								double nextSmall = .0;
								/**
								 * Если система умеет подавлять сигнал разорванного канала при отправке
								 */
								#if defined(MSG_NOSIGNAL)
									// Подавляем сигнал разорванного канала
									flags |= MSG_NOSIGNAL;
								#endif
								/**
								 * Гоним обмен до доставки всех сообщений либо до истечения срока
								 */
								for(;;){
									// Текущее время от начала обмена в миллисекундах
									const double now = chrono::duration <double, std::milli> (chrono::steady_clock::now() - begin).count();
									// Если срок обмена истёк
									if(now > static_cast <double> (deadline))
										// Прекращаем обмен
										break;
									// Если напарник отправил не все встречные сообщения и подошёл срок очередного
									if((smallSent < count) && (now >= nextSmall)){
										// Отправляем встречное сообщение
										const ssize_t octets = ::send(peerFd, counter.data(), counterSize, flags);
										// Если встречное сообщение ушло
										if(octets > 0){
											// Учитываем отправленное встречное сообщение
											smallSent++;
											// Сдвигаем срок очередного встречного сообщения
											nextSmall += static_cast <double> (interval);
										}
									}
									// Описатели ожидания готовности сокетов
									pollfd pfds[2]{};
									// Наблюдаем сокет проверяющего
									pfds[0].fd = clientFd;
									// Ожидаем готовность к чтению
									pfds[0].events = POLLIN;
									// Если проверяющему есть что отправлять
									if((offset > 0) || (started < (smallRead / counterSize)))
										// Ожидаем готовность к записи
										pfds[0].events |= POLLOUT;
									// Наблюдаем сокет напарника
									pfds[1].fd = peerFd;
									// Ожидаем готовность к чтению
									pfds[1].events = POLLIN;
									// Ожидаем готовность сокетов
									const int32_t ready = ::poll(pfds, 2, 5);
									// Если ожидание отказало
									if(ready < 0){
										// Если ожидание прервано сигналом
										if(errno == EINTR)
											// Продолжаем обмен
											continue;
										// Обмен измерить не удалось: среда отказала
										stalled = false;
										// Прекращаем обмен
										break;
									}
									// Если проверяющий готов к чтению
									if(pfds[0].revents & POLLIN){
										// Читаем встречные сообщения
										const ssize_t octets = ::recv(clientFd, &buffer[0], buffer.size(), 0);
										// Если встречные октеты пришли
										if(octets > 0)
											// Учитываем прочитанные встречные октеты
											smallRead += static_cast <size_t> (octets);
									}
									// Если встречных сообщений прочитано больше, чем начато проверяемых
									if((started < (smallRead / counterSize)) && (offset == 0)){
										// Начинаем очередное проверяемое сообщение
										started++;
										// Разрешаем отправку в этом же обороте
										pfds[0].revents |= POLLOUT;
									}
									// Если проверяющему есть что отправлять
									if(((pfds[0].revents & POLLOUT) || (offset > 0)) && (started > 0) && (offset < probeSize)){
										// Отправляем остаток проверяемого сообщения
										const ssize_t octets = ::send(clientFd, probe.data() + offset, probeSize - offset, flags);
										// Если часть проверяемого сообщения ушла
										if(octets > 0){
											// Учитываем отправленные октеты
											offset += static_cast <size_t> (octets);
											// Если проверяемое сообщение отправлено целиком
											if(offset >= probeSize){
												// Сбрасываем смещение
												offset = 0;
												// Отмечаем продвижение обмена
												lastProgress = chrono::steady_clock::now();
											}
										}
									}
									// Если напарник готов к чтению
									if(pfds[1].revents & POLLIN){
										// Читаем проверяемые сообщения
										const ssize_t octets = ::recv(peerFd, &buffer[0], buffer.size(), 0);
										// Если проверяемые октеты пришли
										if(octets > 0){
											// Учитываем доставленные октеты
											got += static_cast <size_t> (octets);
											// Отмечаем продвижение обмена
											lastProgress = chrono::steady_clock::now();
										}
									}
									// Если все встречные отправлены, все проверяемые начаты и доставлены
									if((smallSent == count) && (started == count) && (got == (count * probeSize))){
										// Обмен признаём доставленным
										stalled = false;
										// Прекращаем обмен
										break;
									}
									// Длительность простоя доставки в миллисекундах
									const double idle = chrono::duration <double, std::milli> (chrono::steady_clock::now() - lastProgress).count();
									// Если доставка стоит, а проверяемые сообщения ещё не дошли
									if((started > 0) && (got < (started * probeSize)) && (idle > static_cast <double> (stall)))
										// Прекращаем обмен
										break;
								}
								// Закрываем сокет напарника
								::close(peerFd);
								// Закрываем сокет проверяющего
								::close(clientFd);
								// Закрываем слушающий сокет
								::close(listenFd);
								// Если обмен застрял
								if(stalled)
									// Выводим положительный вердикт: ядро больное
									return true;
							}
							// Выводим отрицательный вердикт: все обмены доставлены
							return false;
						/**
						 * Если возникает ошибка
						 */
						} catch(const exception & error) {
							/**
							 * Если включён режим отладки
							 */
							#if defined(DEBUG_MODE)
								// Записываем ошибку в лог
								log::debug("%s", __PRETTY_FUNCTION__, {interval, count, deadline, stall}, log::flag_t::CRITICAL, error.what());
							/**
							 * Если режим отладки не включён
							 */
							#else
								// Записываем ошибку в лог
								log::print("%s", log::flag_t::CRITICAL, error.what());
							#endif
							// Выводим отрицательный вердикт: среда не дала мерить
							return false;
						}
					}
				};

				/**
				 * @brief Функция проверки, застревает ли ядро SCTP на сообщении длиннее места в пакете
				 *
				 * @details Вердикт кэшируется на процесс: проба гонится при первом обращении.
				 *          Больное ядро оставляет сообщение длиннее оставшегося места пакета в
				 *          списке неотправленных, пока на сокете висит неотправленное
				 *          подтверждение полученного, и обмен встаёт навсегда. Обход — не давать
				 *          ядру сообщений длиннее блока по MTU: с ними сборка пакета в место не
				 *          упирается. Проба поведенческая, не по платформе и не по версии ядра:
				 *          illumos застревает, а Solaris 11.4 и FreeBSD 15.1 доставляют всё.
				 *
				 * @return признак больного ядра
				 *
				 */
				static __AWH_INLINE__ bool chunkifyStall() noexcept {
					// Кэшированный вердикт пробы (разовый замер на процесс)
					static const bool sick = __awh_sctp_probe_chunkify__(5, 60, 4000, 1000);
					// Выводим кэшированный вердикт
					return sick;
				}
				/**
				 * @brief Функция проверки работоспособности режима явной границы записи SCTP
				 *
				 * @details Вердикт кэшируется на процесс: проба гонится при первом обращении.
				 *          Режим этот включается лишь там, где он и вправду собирает запись из
				 *          нескольких обращений. Где он нерабочий - а Solaris 11.4 именно таков,
				 *          - включать его нельзя: сокет после включения перестаёт отдавать
				 *          данные вовсе, и обмен встаёт без единой ошибки.
				 *
				 * @return признак работоспособного режима
				 *
				 */
				static __AWH_INLINE__ bool explicitBoundary() noexcept {
					// Кэшированный вердикт пробы (разовый замер на процесс)
					static const bool operational = __awh_sctp_probe_boundary__();
					// Выводим кэшированный вердикт
					return operational;
				}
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

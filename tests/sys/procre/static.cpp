/**
 * @file static.cpp
 * @date 2026-01-26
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
 * @brief Статические тесты модуля резольвера процессов — проверка создания и сброса объекта модуля,
 *        а также корректности сопоставления сетевого соединения по адресам и портам с владеющим им процессом
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Подключаем восполнение средств POSIX, отсутствующих у MS Windows
 */
#include "../../posix.hpp"

/**
 * Подключаем заголовочный файл
 */
#include "procre.hpp"
#include "../../../include/sys/fmk.hpp"
#include "../../../include/sys/log.hpp"

/**
 * Для операционных систем Linux, FreeBSD, NetBSD, OpenBSD, DragonFly, macOS и Solaris
 *
 * @note Заголовки подключаются явно: собственный сокет проверки требует sockaddr_in,
 *       htonl и ntohs, а sys/socket.h, приходящий из posix.hpp, этих имён не выдаёт
 *
 */
#if !defined(_WIN32) && !defined(_WIN64)
	/**
	 * Системные заголовочные файлы работы с адресами IP
	 */
	#include <netinet/in.h>
	#include <arpa/inet.h>
#endif

/**
 * @brief Тест создания объекта резольвера процессов
 *
 */
TEST_F(ProcreFixture, CreateProcreTest){
	// Проверяем создание объекта
	ASSERT_TRUE(this->_procre != nullptr);
	// Сбрасываем объект
	this->_procre.reset();
	// Проверяем сброс объекта
	ASSERT_TRUE(this->_procre == nullptr);
}

/**
 * @brief Тест получения имени текущего процесса
 *
 */
TEST_F(ProcreFixture, CurrentProcessNameTest){
	// Проверяем создание объекта
	ASSERT_TRUE(this->_procre != nullptr);
	// Получаем имя текущего процесса
	std::string name = this->_procre->name();
	// Проверяем что имя не пустое
	ASSERT_FALSE(name.empty());
}

/**
 * @brief Тест получения имени процесса init/launchd
 *
 */
TEST_F(ProcreFixture, InitProcessNameTest){
	// Проверяем создание объекта
	ASSERT_TRUE(this->_procre != nullptr);
	// Получаем имя процесса с PID 1
	std::string name = this->_procre->name(1);
	/**
	 * Для операционной системы MS Windows
	 */
	#if defined(_WIN32) || defined(_WIN64)
		/**
		 * Процесса с идентификатором 1 у MS Windows не существует: идентификаторы
		 * выдаются там кратными четырём, единица среди них не встречается вовсе.
		 * Ни init, ни launchd, ни иного родоначальника всех процессов там нет -
		 * ближайшее по смыслу зовётся System и носит идентификатор 4
		 */
		// Проверяем что имя пустое
		ASSERT_TRUE(name.empty());
	/**
	 * Для операционных систем Linux, FreeBSD, NetBSD, OpenBSD, macOS и Solaris
	 */
	#else
		// Если мы работаем от имени суперпользователя
		if(::geteuid() == 0){
			// Проверяем что имя не пустое
			ASSERT_FALSE(name.empty());
		}
	#endif
	// Счётчик вызовов функции обратного вызова
	size_t calls = 0;
	// Признак того, что обход нашёл собственный сокет проверки
	bool found = false;
	// Порт собственного сокета проверки
	uint16_t port = 0;
	// Идентификатор самого проверяемого процесса
	pid_t self = 0;
	/**
	 * Для операционных систем Linux, FreeBSD, NetBSD, OpenBSD, DragonFly, macOS и Solaris
	 *
	 * @note Обход возвращает лишь те сокеты, что доступны читающему: без прав
	 *       суперпользователя чужие процессы закрыты, и на шести образах кластера
	 *       он не возвращал вовсе ничего, а проверка проходила впустую. Собственный
	 *       сокет доступен читающему всегда, потому служит порукой того, что обход
	 *       действительно состоялся
	 *
	 * @note У MS Windows своего сокета здесь нет: двоичник набора sys не заводит
	 *       Winsock, и ::socket отказал бы кодом 10093. Там порукой остаётся счётчик
	 *       вызовов: таблицы оконечных точек читаются и без заведения Winsock
	 *
	 */
	#if !defined(_WIN32) && !defined(_WIN64)
		// Запоминаем идентификатор самого проверяемого процесса
		self = ::getpid();
		// Создаём собственный сокет UDP
		const int32_t probe = static_cast <int32_t> (::socket(AF_INET, SOCK_DGRAM, 0));
		// Если собственный сокет создан
		if(probe >= 0){
			// Адрес собственного сокета проверки
			struct sockaddr_in addr{};
			// Устанавливаем семейство адресов собственного сокета
			addr.sin_family = AF_INET;
			// Устанавливаем адрес петли собственного сокета
			addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
			// Устанавливаем порт, выдаваемый системой
			addr.sin_port = 0;
			// Если собственный сокет привязан к адресу
			if(::bind(probe, reinterpret_cast <struct sockaddr *> (&addr), sizeof(addr)) == 0){
				// Длина адреса собственного сокета
				socklen_t length = sizeof(addr);
				// Если адрес собственного сокета получен
				if(::getsockname(probe, reinterpret_cast <struct sockaddr *> (&addr), &length) == 0)
					// Запоминаем порт собственного сокета
					port = ntohs(addr.sin_port);
			}
		}
	#endif
	// Устанавливаем функцию обратного вызова для получения информации о процессе
	this->_procre->on([this, &calls, &found, port, self](const pid_t pid, const awh::procre_t::info_t & info){
		// Увеличиваем счётчик вызовов функции обратного вызова
		++calls;
		// Если обход вернул собственный сокет проверки
		if((port != 0) && (pid == self) && (info.ports.src == port))
			// Отмечаем, что собственный сокет найден
			found = true;
		// Семейство адресов процесса
		std::string family = "";
		// Протокол процесса
		std::string protocol = "";
		// Адрес источника процесса
		std::string source = "";
		// Адрес назначения процесса
		std::string destination = "";
		/**
		 * Определяем семейстов адресов сокета
		 */
		switch(static_cast <uint8_t> (info.family)){
			// Для семейства IPv4
			case static_cast <uint8_t> (awh::event::family_t::IPV4):
				// Устанавливаем семейство адресов процесса
				family = "IPv4";
			break;
			// Для семейства IPv6
			case static_cast <uint8_t> (awh::event::family_t::IPV6):
				// Устанавливаем семейство адресов процесса
				family = "IPv6";
			break;
			// Для семейства UDS
			case static_cast <uint8_t> (awh::event::family_t::UDS):
				// Устанавливаем семейство адресов процесса
				family = "UDS";
			break;
		}
		/**
		 * Определяем семейстов адресов сокета
		 */
		switch(static_cast <uint8_t> (info.family)){
			// Для семейства IPv4
			case static_cast <uint8_t> (awh::event::family_t::IPV4): {
				// Устанавливаем IP-адрес источника процесса
				this->_addr->source(info.addresses.src.get());
				// Извлекаем IP-адрес источника процесса
				source = static_cast <std::string> (* this->_addr.get());
				// Устанавливаем IP-адрес назначения процесса
				this->_addr->source(info.addresses.dst.get());
				// Извлекаем IP-адрес назначения процесса
				destination = static_cast <std::string> (* this->_addr.get());
			} break;
			// Для семейства IPv6
			case static_cast <uint8_t> (awh::event::family_t::IPV6): {
				// Устанавливаем IP-адрес источника процесса
				this->_addr->source(info.addresses.src.get());
				// Извлекаем IP-адрес источника процесса
				source = awh::fmk::format("[%s]", static_cast <std::string> (* this->_addr.get()).c_str());
				// Устанавливаем IP-адрес назначения процесса
				this->_addr->source(info.addresses.dst.get());
				// Извлекаем IP-адрес назначения процесса
				destination = awh::fmk::format("[%s]", static_cast <std::string> (* this->_addr.get()).c_str());
			} break;
			// Для семейства UDS
			case static_cast <uint8_t> (awh::event::family_t::UDS): {
				/**
				 * @par Намеренные решения
				 *
				 * Адреса берутся с проверкой на наличие. У сокета Unix собеседника
				 * может не быть вовсе - слушающий сокет его не имеет, - и пустой
				 * указатель адреса назначения тут правда о нём, а не пробел разбора.
				 * Прежде он разыменовывался без проверки, и на OpenBSD, где такие
				 * сокеты в перечислении встречаются, набор падал с дампом
				 *
				 */
				// Если адрес источника процесса получен
				if(info.addresses.src != nullptr)
					// Устанавливаем адрес источника процесса
					source = awh_cast <awh::net::addr_fs_t *> (info.addresses.src.get())->address;
				// Если адрес назначения процесса получен
				if(info.addresses.dst != nullptr)
					// Устанавливаем адрес назначения процесса
					destination = awh_cast <awh::net::addr_fs_t *> (info.addresses.dst.get())->address;
			} break;
		}
		/**
		 * Определяем протокол сокета
		 */
		switch(static_cast <uint8_t> (info.protocol)){
			// Если протокол сокета является RAW-протоколом
			case static_cast <uint8_t> (awh::event::protocol_t::RAW):
				// Устанавливаем протокол сокета
				protocol = "RAW";
			break;
			// Если протокол сокета является TCP-протоколом
			case static_cast <uint8_t> (awh::event::protocol_t::TCP):
				// Устанавливаем протокол сокета
				protocol = "TCP";
			break;
			// Если протокол сокета является UDP-протоколом
			case static_cast <uint8_t> (awh::event::protocol_t::UDP):
				// Устанавливаем протокол сокета
				protocol = "UDP";
			break;
			// Если протокол сокета является ICMP-протоколом
			case static_cast <uint8_t> (awh::event::protocol_t::ICMP):
				// Устанавливаем протокол сокета
				protocol = "ICMP";
			break;
			// Если протокол сокета является IGMP-протоколом
			case static_cast <uint8_t> (awh::event::protocol_t::IGMP):
				// Устанавливаем протокол сокета
				protocol = "IGMP";
			break;
			// Если протокол сокета является SCTP-протоколом
			case static_cast <uint8_t> (awh::event::protocol_t::SCTP):
				// Устанавливаем протокол сокета
				protocol = "SCTP";
			break;
			// Если протокол сокета не определён
			default : protocol = "NONE";
		}
		// Если порты процесса определены
		if((info.ports.dst > 0) && (info.ports.src > 0)){
			// Формируем адрес источника процесса с портом
			source = awh::fmk::format("%s:%u", source.c_str(), info.ports.src);
			// Формируем адрес назначения процесса с портом
			destination = awh::fmk::format("%s:%u", destination.c_str(), info.ports.dst);
		// Если только порт назначения процесса определён
		} else if(info.ports.dst > 0)
			// Формируем адрес назначения процесса с портом
			destination = awh::fmk::format("%s:%u", destination.c_str(), info.ports.dst);
		// Если только порт источника процесса определён
		else if(info.ports.src > 0)
			// Формируем адрес источника процесса с портом
			source = awh::fmk::format("%s:%u", source.c_str(), info.ports.src);
		// Если адрес источника процесса определён
		if(!source.empty()){
			// Проверяем что адрес источника процесса не пустой
			ASSERT_FALSE(source.empty());
			// Если адрес источника процесса не определён а адрес назначения процесса определён
			if(!destination.empty()){
				// Проверяем что адрес назначения процесса не пустой
				ASSERT_FALSE(destination.empty());
				// Записываем в лог информацию о процессе
				awh::log::print("Process Resolver: NAME=%s, SOURCE=%s, DEST=%s, FAMILY=%s, PROTOCOL=%s",
					awh::log::flag_t::INFO,
					this->_procre->name(pid).c_str(),
					source.c_str(),
					destination.c_str(),
					family.c_str(),
					protocol.c_str()
				);
			// Если адрес назначения процесса не определён
			} else {
				// Записываем в лог информацию о процессе
				awh::log::print("Process Resolver: NAME=%s, SOURCE=%s, FAMILY=%s, PROTOCOL=%s",
					awh::log::flag_t::INFO,
					this->_procre->name(pid).c_str(),
					source.c_str(),
					family.c_str(),
					protocol.c_str()
				);
			}
		// Если адрес источника процесса не определён а адрес назначения процесса определён
		} else if(!destination.empty()) {
			// Проверяем что адрес назначения процесса не пустой
			ASSERT_FALSE(destination.empty());
			// Записываем в лог информацию о процессе
			awh::log::print("Process Resolver: NAME=%s, DEST=%s, FAMILY=%s, PROTOCOL=%s",
				awh::log::flag_t::INFO,
				this->_procre->name(pid).c_str(),
				destination.c_str(),
				family.c_str(),
				protocol.c_str()
			);
		}
	});
	// Запускаем процесс сканирования активных процессов и получения информации о них
	this->_procre->scanning();
	/**
	 * Для операционных систем Linux, FreeBSD, NetBSD, OpenBSD, DragonFly, macOS и Solaris
	 */
	#if !defined(_WIN32) && !defined(_WIN64)
		// Если собственный сокет создан
		if(probe >= 0)
			// Закрываем собственный сокет
			::closesocket(probe);
	#endif
	// Проверяем, что обход вернул хотя бы одну запись о сокете
	ASSERT_GT(calls, static_cast <size_t> (0));
	// Если собственный сокет проверки привязан
	if(port != 0){
		// Проверяем, что обход нашёл собственный сокет проверки
		ASSERT_TRUE(found);
	}
}

/**
 * @brief Тест обхода процессов с собственными сокетами разных протоколов
 *
 * @details Собственные сокеты TCP, UDP и IPv6, открытые тестом, обязаны
 *          находиться обходом с протоколом TCP и UDP и семействами IPv4 и
 *          IPv6: классификация сокета по протоколу заводится ветвями
 *          разбора системной информации о процессе
 *
 */
TEST_F(ProcreFixture, ScanningClassifiesOwnSocketsTest){
	/**
	 * Для операционной системы MS Windows
	 */
	#if defined(_WIN32) || defined(_WIN64)
		// Обход на этой платформе классификацию не ведёт
		GTEST_SKIP() << "process socket classification is unavailable on Windows";
	/**
	 * Для всех остальных операционных систем
	 */
	#else
		// Список собственных сокетов проверки: дескриптор и ожидаемый протокол
		struct probe_t {
			// Дескриптор собственного сокета
			int32_t descriptor;
			// Ожидаемый протокол сокета по обходу
			awh::event::protocol_t protocol;
			// Ожидаемое семейство сокета по обходу
			awh::event::family_t family;
		};
		// Собственные сокеты проверки по протоколам
		std::vector <probe_t> probes;
		// Создаём собственный UDP-сокет IPv4
		const int32_t udp4 = static_cast <int32_t> (::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP));
		// Если UDP-сокет создан, заводим проверку
		if(udp4 >= 0)
			// Добавляем UDP-сокет IPv4 в список проверок
			probes.push_back(probe_t{udp4, awh::event::protocol_t::UDP, awh::event::family_t::IPV4});
		// Создаём собственный TCP-сокет IPv4
		const int32_t tcp4 = static_cast <int32_t> (::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP));
		// Если TCP-сокет создан, заводим проверку
		if(tcp4 >= 0)
			// Добавляем TCP-сокет IPv4 в список проверок
			probes.push_back(probe_t{tcp4, awh::event::protocol_t::TCP, awh::event::family_t::IPV4});
		// Создаём собственный UDP-сокет IPv6
		const int32_t udp6 = static_cast <int32_t> (::socket(AF_INET6, SOCK_DGRAM, IPPROTO_UDP));
		// Если UDP-сокет IPv6 создан, заводим проверку
		if(udp6 >= 0)
			// Добавляем UDP-сокет IPv6 в список проверок
			probes.push_back(probe_t{udp6, awh::event::protocol_t::UDP, awh::event::family_t::IPV6});
		// Если собственные сокеты не заведены, проверять нечего
		if(probes.empty())
			// Пропускаем проверку с объяснением
			GTEST_SKIP() << "own probe sockets could not be created";
		// Идентификатор самого проверяемого процесса
		const pid_t self = ::getpid();
		// Признаки нахождения собственных сокетов по протоколам
		bool seenUdp = false;
		// Признак нахождения TCP-сокета собственного процесса
		bool seenTcp = false;
		// Признак нахождения IPv6-сокета собственного процесса
		bool seenV6 = false;
		// Устанавливаем функцию обратного вызова обхода
		this->_procre->on([&seenUdp, &seenTcp, &seenV6, self](const pid_t pid, const awh::procre_t::info_t & info) noexcept {
			// Чужие процессы обхода не касаются
			if(pid != self)
				// Выходим из функции: процесс чужой
				return;
			// Если сокет классифицирован UDP-протоколом
			if(info.protocol == awh::event::protocol_t::UDP)
				// Отмечаем нахождение UDP-сокета
				seenUdp = true;
			// Если сокет классифицирован TCP-протоколом
			if(info.protocol == awh::event::protocol_t::TCP)
				// Отмечаем нахождение TCP-сокета
				seenTcp = true;
			// Если сокет классифицирован семейством IPv6
			if(info.family == awh::event::family_t::IPV6)
				// Отмечаем нахождение IPv6-сокета
				seenV6 = true;
		});
		// Запускаем процесс сканирования активных процессов
		this->_procre->scanning();
		// Закрываем собственные сокеты проверки
		/**
		 * Перебираем собственные сокеты проверки для закрытия
		 */
		for(const probe_t & probe : probes)
			// Закрываем очередной собственный сокет
			::closesocket(probe.descriptor);
		// Проверяем, что обход нашёл собственный UDP-сокет
		ASSERT_TRUE(seenUdp);
		// Проверяем, что обход нашёл собственный TCP-сокет
		ASSERT_TRUE(seenTcp);
		// Проверяем, что обход нашёл собственный IPv6-сокет
		ASSERT_TRUE(seenV6);
	#endif
}

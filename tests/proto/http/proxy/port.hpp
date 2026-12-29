/**
 * @file port.hpp
 * @date 2026-11-29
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
 * @brief Подбор свободного порта прослушивания для интеграционных наборов HTTP-прокси
 *
 * @details Заголовок принадлежит только набору тестов и в поставку библиотеки не идёт.
 *          Интеграционные проверки цепочек HTTP-прокси поднимают несколько слушающих
 *          сокетов в одном процессе на локальной петле. Счётчик портов лишь задаёт
 *          кандидата: слушающий сокет предыдущей проверки уходит в состояние TIME_WAIT,
 *          и повторная привязка к тому же порту не проходит, а отказ привязки движок
 *          обрабатывает разрушением события сервера и уходом из приложения. Оттого
 *          занятость кандидата проверяется пробной привязкой без SO_REUSEADDR — порт,
 *          удерживаемый живым сокетом или оставшийся в TIME_WAIT, проба видит всегда
 *
 * @note Определение выкладывается в глобальное пространство имён намеренно, вслед за
 *       tests/posix.hpp: обращения в тестах записаны без квалификатора пространства
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Экранируем повторную инициализацию модуля
 */
#pragma once

/**
 * Стандартные заголовочные файлы
 */
#include <chrono>
#include <cstdint>
#include <cstring>

/**
 * Системные заголовочные файлы пробного сокета: у MS Windows объявления гнёзд
 * приходят из winsock2.h через единую точку sys/macro/win32.hpp, у прочих систем
 * из заголовков сетевых сокетов
 */
#if defined(_WIN32) || defined(_WIN64)
	/**
	 * Подключаем единую точку подключения системных заголовков MS Windows
	 */
	#include "../../../../include/sys/macro/win32.hpp"
/**
 * Для всех остальных операционных систем
 */
#else
	/**
	 * Системные заголовочные файлы сетевых сокетов
	 */
	#include <arpa/inet.h>
	#include <netinet/in.h>
	#include <sys/socket.h>
#endif

/**
 * Подключаем восполнение средств POSIX, отсутствующих у MS Windows
 */
#include "../../../posix.hpp"

/**
 * Тип пробного сокета: у MS Windows это SOCKET, у прочих систем дескриптор
 */
#if defined(_WIN32) || defined(_WIN64)
	/**
	 * Тип пробного сокета у MS Windows
	 */
	using test_socket_t = SOCKET;
	/**
	 * Признак незаведённого пробного сокета
	 */
	static constexpr test_socket_t TEST_SOCKET_INVALID = INVALID_SOCKET;
/**
 * Для всех остальных операционных систем
 */
#else
	/**
	 * Тип пробного сокета у прочих операционных систем
	 */
	using test_socket_t = int32_t;
	/**
	 * Признак незаведённого пробного сокета
	 */
	static constexpr test_socket_t TEST_SOCKET_INVALID = -1;
#endif

/**
 * @brief Функция получения идентификатора текущего процесса
 *
 * @return идентификатор текущего процесса
 *
 * @note У MS Windows системный вызов process identifier предоставляется через
 *       GetCurrentProcessId(), у остальных операционных систем — через getpid()
 *
 */
inline uint32_t testProcessId() noexcept {
	/**
	 * Для операционной системы MS Windows
	 */
	#if defined(_WIN32) || defined(_WIN64)
		// Возвращаем идентификатор текущего процесса MS Windows
		return static_cast <uint32_t> (::GetCurrentProcessId());
	/**
	 * Для всех остальных операционных систем
	 */
	#else
		// Возвращаем идентификатор текущего процесса POSIX
		return static_cast <uint32_t> (::getpid());
	#endif
}

/**
 * @brief Функция подбора свободного порта прослушивания на локальной петле
 *
 * @param base нижняя граница разряда портов, отведённого набору
 * @return подобранный свободный порт
 *
 * @note Счётчик выданных портов со стартом от монотонного времени разводит порты
 *       между быстрыми перезапусками; внутри прогона счётчик различает кандидатов
 *       достоверно, а пробная привязка отвергает занятые
 *
 */
inline uint16_t pickTestPort(const uint16_t base) noexcept {
	// Счётчик выданных портов со стартом от монотонного времени
	static uint16_t offset = static_cast <uint16_t> (std::chrono::steady_clock::now().time_since_epoch().count() & 0x7FFF);
	// Наибольшее число попыток подобрать свободный порт на случай исчерпания разряда
	constexpr uint16_t ATTEMPTS = 800;
	/**
	 * Подбираем порт, свободный на момент выдачи: счётчик лишь задаёт кандидата,
	 * а занятость проверяется пробной привязкой без SO_REUSEADDR — порт, удерживаемый
	 * живым сокетом или оставшийся в TIME_WAIT, проба видит всегда и отвергает
	 */
	for(uint16_t attempt = 0; attempt < ATTEMPTS; attempt++){
		// Выводим очередной порт-кандидат в разряде из 800 портов от нижней границы
		const uint16_t result = static_cast <uint16_t> (base + ((static_cast <uint32_t> (::testProcessId()) + (offset++)) % 800));
		// Заводим пробный потоковый сокет для проверки занятости порта
		const test_socket_t probe = static_cast <test_socket_t> (::socket(AF_INET, SOCK_STREAM, 0));
		// Если пробный сокет не заведён — судить о занятости нечем
		if(probe == TEST_SOCKET_INVALID)
			// Выдаём порт-кандидат без проверки
			return result;
		// Параметры привязки пробного сокета
		struct sockaddr_in address;
		// Обнуляем параметры привязки
		::memset(&address, 0, sizeof(address));
		// Устанавливаем семейство адреса
		address.sin_family = AF_INET;
		// Проверяем занятость на всех адресах: так охватывается и привязка к петле
		address.sin_addr.s_addr = htonl(INADDR_ANY);
		// Устанавливаем проверяемый порт
		address.sin_port = htons(result);
		// Пробная привязка без SO_REUSEADDR отвечает отказом на занятый порт
		const bool vacant = (::bind(probe, reinterpret_cast <struct sockaddr *> (&address), sizeof(address)) == 0);
		// Закрываем пробный сокет восполненным средством POSIX
		::closesocket(probe);
		// Если порт свободен — выдаём его
		if(vacant)
			// Выводим проверенный свободный порт
			return result;
	}
	// Если свободный порт не найден — выдаём последний порт-кандидат
	return static_cast <uint16_t> (base + ((static_cast <uint32_t> (::testProcessId()) + (offset++)) % 800));
}
/**
 * @brief Функция подбора свободного диапазона UDP-портов на локальной петле
 *
 * @param base  нижняя граница разряда портов, отведённого набору
 * @param count число смежных портов диапазона
 * @return      подобранный базовый порт свободного диапазона
 *
 * @note Проба привязывает все порты диапазона одновременно без SO_REUSEADDR:
 *       так отвергаются и живые сокеты, и порты, удерживаемые прежним прогоном
 *
 */
inline uint16_t pickTestUdpRange(const uint16_t base, const uint16_t count) noexcept {
	// Счётчик выданных базовых портов со стартом от монотонного времени
	static uint16_t offset = static_cast <uint16_t> (std::chrono::steady_clock::now().time_since_epoch().count() & 0x7FFF);
	// Наибольшее число попыток подобрать свободный диапазон
	constexpr uint16_t ATTEMPTS = 800;
	// Предел изменения базового порта с учётом длины диапазона
	const uint32_t span = static_cast <uint32_t> (800 - count);
	/**
	 * Подбираем диапазон, свободный на момент выдачи
	 */
	for(uint16_t attempt = 0; attempt < ATTEMPTS; attempt++){
		// Выводим очередной базовый порт-кандидат
		const uint16_t candidate = static_cast <uint16_t> (base + ((static_cast <uint32_t> (::testProcessId()) + (offset++)) % span));
		// Пробные сокеты диапазона
		test_socket_t probes[64];
		// Число заведённых пробных сокетов
		uint16_t opened = 0;
		// Признак свободного диапазона
		bool vacant = true;
		/**
		 * Заводим и привязываем пробные сокеты всего диапазона
		 */
		for(uint16_t index = 0; (index < count) && (index < 64); index++){
			// Заводим пробный датаграммный сокет
			const test_socket_t probe = static_cast <test_socket_t> (::socket(AF_INET, SOCK_DGRAM, 0));
			// Если сокет не заведён — судить о занятости нечем
			if(probe == TEST_SOCKET_INVALID){
				// Считаем диапазон непроверенным
				vacant = false;
				// Прекращаем привязку
				break;
			}
			// Запоминаем пробный сокет
			probes[opened++] = probe;
			// Параметры привязки пробного сокета
			struct sockaddr_in address;
			// Обнуляем параметры привязки
			::memset(&address, 0, sizeof(address));
			// Устанавливаем семейство адреса
			address.sin_family = AF_INET;
			// Проверяем занятость на всех адресах
			address.sin_addr.s_addr = htonl(INADDR_ANY);
			// Устанавливаем проверяемый порт диапазона
			address.sin_port = htons(static_cast <uint16_t> (candidate + index));
			// Пробная привязка без SO_REUSEADDR отвечает отказом на занятый порт
			if(::bind(probe, reinterpret_cast <struct sockaddr *> (&address), sizeof(address)) != 0){
				// Помечаем диапазон занятым
				vacant = false;
				// Прекращаем привязку
				break;
			}
		}
		/**
		 * Закрываем все заведённые пробные сокеты
		 */
		for(uint16_t index = 0; index < opened; index++)
			// Закрываем очередной пробный сокет
			::closesocket(probes[index]);
		// Если диапазон свободен — выдаём его базовый порт
		if(vacant && (opened == count))
			// Выводим проверенный свободный диапазон
			return candidate;
	}
	// Если свободный диапазон не найден — выдаём последний базовый порт-кандидат
	return static_cast <uint16_t> (base + ((static_cast <uint32_t> (::testProcessId()) + (offset++)) % span));
}


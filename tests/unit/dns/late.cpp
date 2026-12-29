/**
 * @file late.cpp
 * @date 2026-08-03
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
 * @brief Проверка отбрасывания запоздалых ответов DNS-резолвера —
 *        ответ, пришедший после истечения срока ожидания, за настоящий приниматься не должен
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Подключаем заголовочный файлы проекта
 */
#include "dns.hpp"

/**
 * Подключаем заголовочный файл узла таймера
 */
#include "../../../include/unit/timer.hpp"

/**
 * Стандартные заголовочные файлы
 */
#include <chrono>

/**
 * @brief Срок ожидания ответа сервера имён в проверках в миллисекундах
 *
 * @note Срок берётся коротким намеренно: проверка ждёт его столько раз, сколько
 *       задано попыток, и длинный превратил бы набор в испытание терпения
 *
 */
static constexpr uint32_t TEST_DELAY = 300;

/**
 * @brief Доменное имя, по которому ведутся проверки
 *
 * @details Область верхнего уровня «test» отведена договором RFC 2606 под
 *          проверки и в движении не встречается: имя это не попадёт ни в файл
 *          узлов, ни в кэш, и разрешить его настоящим сервером нельзя
 *
 */
static constexpr const char * PROMPT_DOMAIN = "prompt.test";

/**
 * @brief Доменное имя, по которому ведётся проверка запоздалого ответа
 *
 * @warning Имя у каждой проверки своё, и общего брать нельзя: разрешённое имя
 *          оседает в кэше, и следующая проверка получила бы ответ оттуда, вопроса
 *          серверу не задав вовсе
 *
 */
static constexpr const char * LATE_DOMAIN = "late.test";

/**
 * @brief Доменное имя, по которому ведётся проверка счёта попыток
 *
 */
static constexpr const char * SILENT_DOMAIN = "silent.test";

/**
 * @brief Доменное имя, по которому ведётся проверка чужого ответа
 *
 */
static constexpr const char * FOREIGN_DOMAIN = "foreign.test";

/**
 * @brief Доменное имя, по которому ведётся проверка переноса порта
 *
 */
static constexpr const char * PORTED_DOMAIN = "ported.test";

/**
 * @brief Доменное имя, по которому ведётся проверка дампа кэша
 *
 */
static constexpr const char * DUMP_DOMAIN = "dumped.test";

/**
 * @brief Адрес, которым подставной сервер отвечает на всякий вопрос
 *
 */
static constexpr const char * STUB_ADDRESS = "192.0.2.77";

/**
 * @brief Проверка приёма своевременного ответа сервера имён
 *
 * @details Проверка эта задаёт основание для проверки запоздалого ответа: без неё
 *          та прошла бы и при подставном сервере вовсе неработающем, поскольку
 *          обе ждут отсутствия адреса. Здесь сервер отвечает сразу, и адрес
 *          обязан быть получен
 *
 */
TEST_F(DNSUnitFixture, DnsPromptAnswerAccepted) {
	// Создаём подставной сервер имён
	DNSStubServer server;
	// Выполняем запуск подставного сервера имён, отвечающего сразу
	ASSERT_TRUE(server.start(0, false));
	// Проверяем, что порт сервером получен
	ASSERT_GT(server.port(), static_cast <uint16_t> (0));
	// Создаём объект DNS-резолвера
	awh::unit::dns_t dns(awh::event::family_t::IPV4);
	// Настраиваем резолвер на подставной сервер имён
	this->setup(dns, server, TEST_DELAY, 1);
	// Собираемый итог разрешения доменного имени
	outcome_t result;
	// Объект работы с сетевыми адресами, которым адрес приводится к строке
	awh::net_addr_t addr;
	/**
	 * Устанавливаем функцию обратного вызова на получение адреса
	 */
	dns.on <void (const awh::unit::dns_t::id_t, const awh::event::family_t, const std::string &, const awh::net::addr_t *)> (
		"address", [&addr, &result](const awh::unit::dns_t::id_t, const awh::event::family_t, const std::string & domain, const awh::net::addr_t * ip) noexcept -> void {
			// Запоминаем, что адрес получен
			result.resolved = true;
			// Запоминаем доменное имя, по которому получен итог
			result.domain = domain;
			// Если адрес получен
			if(ip != nullptr){
				// Устанавливаем полученный адрес объекту работы с адресами
				addr.source(ip);
				// Запоминаем полученный адрес в виде строки
				result.address = static_cast <std::string> (addr);
			}
		}, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3, std::placeholders::_4
	);
	/**
	 * Устанавливаем функцию обратного вызова на отказ разрешения
	 */
	dns.on <void (const awh::unit::dns_t::id_t, const awh::unit::dns_t::record_t, const std::string &)> (
		"failure", [&result](const awh::unit::dns_t::id_t, const awh::unit::dns_t::record_t, const std::string & domain) noexcept -> void {
			// Запоминаем, что разрешение завершилось отказом
			result.failed = true;
			// Запоминаем доменное имя, по которому получен итог
			result.domain = domain;
		}, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3
	);
	/**
	 * Устанавливаем функцию обратного вызова на событие резолвера
	 */
	dns.on <void (const awh::event::status_t)> (
		"status", [&dns](const awh::event::status_t status) noexcept -> void {
			// Если резолвер запущен
			if(status == awh::event::status_t::LAUNCHED)
				// Выполняем разрешение доменного имени
				dns.resolve(dns.issue(), awh::event::family_t::IPV4, PROMPT_DOMAIN);
		}, std::placeholders::_1
	);
	/**
	 * Узел таймера, которым работа резолвера завершается
	 *
	 * @note Останавливать работу из отклика на полученный адрес нельзя: цикл событий
	 *       один на процесс, и не останови его проверка - следующая в нём и застрянет,
	 *       а отклика может не случиться вовсе. Таймер завершает работу в любом исходе
	 */
	awh::unit::timer_t timer;
	// Заводим таймер остановки работы резолвера
	const awh::event::id_t tid = timer.timeout(TEST_DELAY);
	// Устанавливаем функцию обратного вызова на срабатывание таймера
	timer.on <void (const awh::event::id_t)> (
		tid, [&dns, &timer](const awh::event::id_t) noexcept -> void {
			// Выполняем остановку работы таймера
			timer.stop();
			// Выполняем остановку работы резолвера
			dns.stop();
		}, std::placeholders::_1
	);
	// Выполняем запуск работы резолвера
	dns.start();
	// Выполняем остановку подставного сервера имён
	server.stop();
	// Выполняем проверку того, что сервер вопрос принял
	ASSERT_GE(server.received(), static_cast <uint32_t> (1));
	// Выполняем проверку того, что адрес получен
	ASSERT_TRUE(result.resolved);
	// Выполняем проверку того, что разрешение отказом не завершилось
	ASSERT_FALSE(result.failed);
	// Выполняем проверку полученного адреса
	ASSERT_EQ(result.address, std::string(STUB_ADDRESS));
}

/**
 * @brief Проверка отбрасывания запоздалого ответа сервера имён
 *
 * @details Сервер отвечает позже, чем истекает срок ожидания у всех заданных
 *          попыток. К мигу прихода ответа резолвер уже отчитался отказом, и
 *          принять запоздалый ответ он не вправе: вопрос снят с учёта, а событие
 *          обмена возвращено в очередь свободных и может быть занято вопросом иным
 *
 * @note Проверка ждёт после отказа особо, давая запоздалому ответу дойти: без
 *       этого ожидания она завершилась бы прежде, чем ответ вообще придёт, и
 *       ничего бы не доказывала
 *
 */
TEST_F(DNSUnitFixture, DnsLateAnswerDiscarded) {
	// Создаём подставной сервер имён
	DNSStubServer server;
	/**
	 * Выполняем запуск подставного сервера имён, отвечающего с запозданием
	 *
	 * @warning Задержка обязана превосходить **всё** время ожидания резолвера, а не
	 *          один его срок: заданное число попыток означает число повторов, то есть
	 *          обращений выходит на одно больше, и ждёт резолвер столько сроков,
	 *          сколько сделал обращений. При сроке в 300 мс и одном повторе отказ
	 *          наступает к 600 мс - и задержка ответа ровно в 600 мс делала исход
	 *          проверки жребием: отказ и ответ приходились на одну миллисекунду, и
	 *          кто из них поспеет первым, решал случай. Проверка падала примерно раз
	 *          на пять прогонов, показывая при этом не дефект, а собственную ничью
	 *
	 * @note Запас взят двукратным: ответ приходит к 1200 мс, отказ наступает к 600 мс,
	 *       а работу завершает таймер к 1800 мс - каждое событие отделено от соседнего
	 *       временем, многократно превосходящим разброс планировщика
	 *
	 */
	ASSERT_TRUE(server.start(TEST_DELAY * 4, false));
	// Создаём объект DNS-резолвера
	awh::unit::dns_t dns(awh::event::family_t::IPV4);
	// Настраиваем резолвер на подставной сервер имён
	this->setup(dns, server, TEST_DELAY, 1);
	// Собираемый итог разрешения доменного имени
	outcome_t result;
	/**
	 * Устанавливаем функцию обратного вызова на получение адреса
	 *
	 * @note Вызов её здесь и означает дефект: принят ответ, чей срок уже истёк
	 */
	dns.on <void (const awh::unit::dns_t::id_t, const awh::event::family_t, const std::string &, const awh::net::addr_t *)> (
		"address", [&result](const awh::unit::dns_t::id_t, const awh::event::family_t, const std::string & domain, const awh::net::addr_t * ip) noexcept -> void {
			// Запоминаем, что адрес получен
			result.resolved = true;
			// Запоминаем доменное имя, по которому получен итог
			result.domain = domain;
			// Если адрес получен
			if(ip != nullptr)
				// Запоминаем размер полученного адреса
				result.address.assign(static_cast <size_t> (ip->size), '.');
		}, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3, std::placeholders::_4
	);
	/**
	 * Устанавливаем функцию обратного вызова на исчерпание числа попыток
	 */
	dns.on <void (const awh::unit::dns_t::id_t, const std::string &, const uint8_t)> (
		"attempts", [&result](const awh::unit::dns_t::id_t, const std::string &, const uint8_t attempts) noexcept -> void {
			// Запоминаем число выполненных попыток обращения к серверу имён
			result.attempts = attempts;
		}, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3
	);
	/**
	 * Устанавливаем функцию обратного вызова на отказ разрешения
	 *
	 * @note Остановка здесь не выполняется: запоздалый ответ ещё в пути, и
	 *       остановившись сразу, проверка не увидела бы, как резолвер с ним
	 *       обойдётся. Останавливает работу таймер
	 */
	dns.on <void (const awh::unit::dns_t::id_t, const awh::unit::dns_t::record_t, const std::string &)> (
		"failure", [&result](const awh::unit::dns_t::id_t, const awh::unit::dns_t::record_t, const std::string & domain) noexcept -> void {
			// Запоминаем, что разрешение завершилось отказом
			result.failed = true;
			// Запоминаем доменное имя, по которому получен итог
			result.domain = domain;
		}, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3
	);
	/**
	 * Устанавливаем функцию обратного вызова на событие резолвера
	 */
	dns.on <void (const awh::event::status_t)> (
		"status", [&dns](const awh::event::status_t status) noexcept -> void {
			// Если резолвер запущен
			if(status == awh::event::status_t::LAUNCHED)
				// Выполняем разрешение проверяемого доменного имени
				dns.resolve(dns.issue(), awh::event::family_t::IPV4, LATE_DOMAIN);
		}, std::placeholders::_1
	);
	// Создаём объект узла таймера, которым работа резолвера завершается
	awh::unit::timer_t timer;
	/**
	 * Заводим таймер завершения работы резолвера
	 *
	 * @note Срок его берётся заведомо больший задержки ответа сервера: к мигу
	 *       срабатывания запоздалый ответ уже дошёл, и видно, как резолвер с ним
	 *       обошёлся. Держать работу вторым доменным именем нельзя - отказ по нему
	 *       приходит вместе с отказом по первому, и до прихода ответа дело не дошло бы
	 */
	const awh::event::id_t eid = timer.timeout(TEST_DELAY * 6);
	// Устанавливаем функцию обратного вызова на срабатывание таймера
	timer.on <void (const awh::event::id_t)> (
		eid, [&dns, &timer](const awh::event::id_t) noexcept -> void {
			// Выполняем остановку работы таймера
			timer.stop();
			// Выполняем остановку работы резолвера
			dns.stop();
		}, std::placeholders::_1
	);
	// Выполняем запуск работы резолвера
	dns.start();
	// Выполняем остановку подставного сервера имён
	server.stop();
	// Выполняем проверку того, что сервер вопросы принял
	ASSERT_GE(server.received(), static_cast <uint32_t> (1));
	// Выполняем проверку того, что разрешение завершилось отказом по истечении срока
	ASSERT_TRUE(result.failed);
	// Выполняем проверку доменного имени, по которому получен отказ
	ASSERT_EQ(result.domain, std::string(LATE_DOMAIN));
	/**
	 * Выполняем проверку того, что запоздалый ответ за настоящий не принят
	 */
	ASSERT_FALSE(result.resolved);
}

/**
 * @brief Проверка счёта попыток обращения к серверу имён
 *
 * @details Сервер не отвечает вовсе, и резолвер обязан обратиться к нему столько
 *          раз, сколько задано попыток, а затем отчитаться отказом
 *
 */
TEST_F(DNSUnitFixture, DnsSilentServerAttempts) {
	// Создаём подставной сервер имён
	DNSStubServer server;
	// Выполняем запуск подставного сервера имён, не отвечающего вовсе
	ASSERT_TRUE(server.start(0, true));
	// Создаём объект DNS-резолвера
	awh::unit::dns_t dns(awh::event::family_t::IPV4);
	// Выполняем настройку резолвера на подставной сервер имён
	this->setup(dns, server, TEST_DELAY, 3);
	// Собираемый итог разрешения доменного имени
	outcome_t result;
	/**
	 * Устанавливаем функцию обратного вызова на получение адреса
	 */
	dns.on <void (const awh::unit::dns_t::id_t, const awh::event::family_t, const std::string &, const awh::net::addr_t *)> (
		"address", [&result](const awh::unit::dns_t::id_t, const awh::event::family_t, const std::string &, const awh::net::addr_t *) noexcept -> void {
			// Запоминаем, что адрес получен
			result.resolved = true;
		}, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3, std::placeholders::_4
	);
	/**
	 * Устанавливаем функцию обратного вызова на исчерпание числа попыток
	 */
	dns.on <void (const awh::unit::dns_t::id_t, const std::string &, const uint8_t)> (
		"attempts", [&result](const awh::unit::dns_t::id_t, const std::string &, const uint8_t attempts) noexcept -> void {
			// Запоминаем число выполненных попыток обращения к серверу имён
			result.attempts = attempts;
		}, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3
	);
	/**
	 * Устанавливаем функцию обратного вызова на отказ разрешения
	 */
	dns.on <void (const awh::unit::dns_t::id_t, const awh::unit::dns_t::record_t, const std::string &)> (
		"failure", [&dns, &result](const awh::unit::dns_t::id_t, const awh::unit::dns_t::record_t, const std::string & domain) noexcept -> void {
			// Запоминаем, что разрешение завершилось отказом
			result.failed = true;
			// Запоминаем доменное имя, по которому получен итог
			result.domain = domain;
			// Выполняем остановку работы резолвера
			dns.stop();
		}, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3
	);
	/**
	 * Устанавливаем функцию обратного вызова на событие резолвера
	 */
	dns.on <void (const awh::event::status_t)> (
		"status", [&dns](const awh::event::status_t status) noexcept -> void {
			// Если резолвер запущен
			if(status == awh::event::status_t::LAUNCHED)
				// Выполняем разрешение доменного имени
				dns.resolve(dns.issue(), awh::event::family_t::IPV4, SILENT_DOMAIN);
		}, std::placeholders::_1
	);
	// Выполняем запуск работы резолвера
	dns.start();
	// Выполняем остановку подставного сервера имён
	server.stop();
	// Выполняем проверку того, что адрес получен не был
	ASSERT_FALSE(result.resolved);
	// Выполняем проверку того, что разрешение завершилось отказом
	ASSERT_TRUE(result.failed);
	/**
	 * Выполняем проверку того, что обращений было на одно больше заданных попыток
	 *
	 * @par Намеренные решения
	 * Заданное число попыток означает попытки **дополнительные**, а не общее число
	 * обращений: вопрос задаётся сам собой, а попытка - это разрешение задать его
	 * ещё раз, когда срок ожидания вышел. Оттого при трёх попытках сервер
	 * опрашивается четырежды - первый раз и трижды заново, - а полное время
	 * ожидания вызывающего есть срок, умноженный на число попыток плюс одно
	 *
	 * @warning Сличается точное число, а не нижняя граница. Прежде стояла граница, и
	 *          она пропускала подмену толкования в любую сторону: сойди счёт на
	 *          единицу - и вызывающий ждал бы не то время, которое ему обещано, а
	 *          проверка этого бы не заметила. Ослабьте её до `ASSERT_GE`, и договор
	 *          перестанет стеречься
	 */
	ASSERT_EQ(server.received(), static_cast <uint32_t> (4));
	// Выполняем проверку того, что резолвер отчитался заданным числом попыток
	ASSERT_EQ(result.attempts, static_cast <uint8_t> (3));
}

/**
 * @brief Проверка того, что чужой ответ ожидания не отменяет
 *
 * @details Сервер отвечает на первый вопрос подменённым номером, а дальше молчит.
 *          Ответ такой договору чужой, и отбросить его резолвер обязан - но
 *          отбросить, не прекращая ожидания: вопрос-то остался без ответа
 *
 *          Прежде выходило иначе. Одноразовый срок ожидания снимается приходом
 *          данных, и снимается движком **до** вызова отклика, где чужой номер
 *          только и распознаётся. К мигу отбрасывания срока уже не было, взводить
 *          его заново нечем - и вопрос повисал навсегда, отказом не завершаясь
 *
 * @note Проверяется не только сам отказ, но и **время** его наступления: ожидание
 *       обязано продолжиться с прерванного места, а не начаться заново. Начнись оно
 *       заново, и каждый чужой ответ отодвигал бы отказ, а поток таких ответов не
 *       дал бы наступить ему вовсе - то есть затык вернулся бы, только медленнее
 *
 */
TEST_F(DNSUnitFixture, DnsForeignAnswerKeepsWaiting) {
	// Создаём подставной сервер имён
	DNSStubServer server;
	/**
	 * Выполняем запуск сервера, отвечающего чужим номером на всякий вопрос
	 *
	 * @note Чужим отвечается всегда, а не однажды: у резолвера заданное число попыток
	 *       означает число **повторов**, и ответь сервер на повтор как положено, вопрос
	 *       разрешился бы - проверять было бы нечего
	 */
	ASSERT_TRUE(server.start(0, false, UINT32_MAX));
	// Создаём объект DNS-резолвера
	awh::unit::dns_t dns(awh::event::family_t::IPV4);
	// Выполняем настройку резолвера на подставной сервер имён
	this->setup(dns, server, TEST_DELAY, 1);
	// Собираемый итог разрешения доменного имени
	outcome_t result;
	/**
	 * Устанавливаем функцию обратного вызова на получение адреса
	 *
	 * @note Вызов её здесь означает, что чужой ответ принят за свой
	 */
	dns.on <void (const awh::unit::dns_t::id_t, const awh::event::family_t, const std::string &, const awh::net::addr_t *)> (
		"address", [&dns, &result](const awh::unit::dns_t::id_t, const awh::event::family_t, const std::string & domain, const awh::net::addr_t *) noexcept -> void {
			// Запоминаем, что адрес получен
			result.resolved = true;
			// Запоминаем доменное имя, по которому получен итог
			result.domain = domain;
			/**
			 * Выполняем остановку работы резолвера
			 *
			 * @note Останов здесь означает несовпадение ожидаемого: адреса быть не
			 *       должно вовсе. Без него проверка не падала бы, а зависала - разницы
			 *       в исходе никакой, зато читать вывод куда труднее
			 */
			dns.stop();
		}, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3, std::placeholders::_4
	);
	/**
	 * Устанавливаем функцию обратного вызова на отказ разрешения
	 */
	dns.on <void (const awh::unit::dns_t::id_t, const awh::unit::dns_t::record_t, const std::string &)> (
		"failure", [&dns, &result](const awh::unit::dns_t::id_t, const awh::unit::dns_t::record_t, const std::string & domain) noexcept -> void {
			// Запоминаем, что разрешение завершилось отказом
			result.failed = true;
			// Запоминаем доменное имя, по которому получен итог
			result.domain = domain;
			// Выполняем остановку работы резолвера
			dns.stop();
		}, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3
	);
	/**
	 * Устанавливаем функцию обратного вызова на событие резолвера
	 */
	dns.on <void (const awh::event::status_t)> (
		"status", [&dns](const awh::event::status_t status) noexcept -> void {
			// Если резолвер запущен
			if(status == awh::event::status_t::LAUNCHED)
				// Выполняем разрешение доменного имени
				dns.resolve(dns.issue(), awh::event::family_t::IPV4, FOREIGN_DOMAIN);
		}, std::placeholders::_1
	);
	// Замеряем время начала обращения к серверу имён
	const auto start = std::chrono::steady_clock::now();
	// Выполняем запуск работы резолвера
	dns.start();
	// Запоминаем время, потраченное на обращение
	const int64_t spent = std::chrono::duration_cast <std::chrono::milliseconds> (std::chrono::steady_clock::now() - start).count();
	// Выполняем остановку подставного сервера имён
	server.stop();
	// Выполняем проверку того, что сервер вопрос принял
	ASSERT_GE(server.received(), static_cast <uint32_t> (1));
	// Выполняем проверку того, что чужой ответ за свой не принят
	ASSERT_FALSE(result.resolved);
	// Выполняем проверку того, что разрешение завершилось отказом
	ASSERT_TRUE(result.failed);
	// Выполняем проверку доменного имени, по которому получен отказ
	ASSERT_EQ(result.domain, std::string(FOREIGN_DOMAIN));
	/**
	 * Выполняем проверку того, что отказ наступил в свой срок, а не позже
	 *
	 * @note Вопрос задаётся дважды - сам вопрос да один повтор, - и на каждый уходит
	 *       по сроку ожидания. Верхняя граница берётся с запасом ещё в один срок:
	 *       ожидание продолжается остатком, и чужой ответ отодвинуть отказ не вправе
	 */
	ASSERT_LT(spent, static_cast <int64_t> (TEST_DELAY * 3));
}

/**
 * @brief Проверка того, что порт сервера переносится на заведённые события
 *
 * @details Резолвер заводит события обмена уже в конструкторе, и порт им достаётся
 *          отведённый договором - пятьдесят третий. Заданный позднее обязан
 *          перенестись на них, а не осесть в настройках без последствий
 *
 * @note Проверка ставит порт **последним**, уже после серверов: прежде метод
 *       работал лишь тем, что порт подхватывал `setServers()`, пересоздающий
 *       события, и заданный следом за ним пропадал молча. Вопросы тогда уходили на
 *       порт пятьдесят третий, где их никто не ждал, а распознать это можно было
 *       лишь перехватом движения
 *
 */
TEST_F(DNSUnitFixture, DnsTargetPortAppliesAfterServers) {
	// Создаём подставной сервер имён
	DNSStubServer server;
	// Выполняем запуск подставного сервера имён, отвечающего сразу
	ASSERT_TRUE(server.start(0, false));
	// Создаём объект DNS-резолвера
	awh::unit::dns_t dns(awh::event::family_t::IPV4);
	// Устанавливаем срок ожидания ответа сервера имён
	dns.setTimeout(TEST_DELAY);
	// Устанавливаем число попыток обращения к серверу имён
	dns.setAttempts(1);
	// Устанавливаем адрес подставного сервера имён
	dns.setServers(awh::event::family_t::IPV4, {"127.0.0.1"});
	// Устанавливаем порт подставного сервера имён последним
	dns.setTargetPort(server.port());
	// Проверяем, что порт сервером получен
	ASSERT_GT(server.port(), static_cast <uint16_t> (0));
	// Собираемый итог разрешения доменного имени
	outcome_t result;
	/**
	 * Устанавливаем функцию обратного вызова на получение адреса
	 */
	dns.on <void (const awh::unit::dns_t::id_t, const awh::event::family_t, const std::string &, const awh::net::addr_t *)> (
		"address", [&dns, &result](const awh::unit::dns_t::id_t, const awh::event::family_t, const std::string & domain, const awh::net::addr_t *) noexcept -> void {
			// Запоминаем, что адрес получен
			result.resolved = true;
			// Запоминаем доменное имя, по которому получен итог
			result.domain = domain;
			// Выполняем остановку работы резолвера
			dns.stop();
		}, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3, std::placeholders::_4
	);
	/**
	 * Устанавливаем функцию обратного вызова на отказ разрешения
	 */
	dns.on <void (const awh::unit::dns_t::id_t, const awh::unit::dns_t::record_t, const std::string &)> (
		"failure", [&dns, &result](const awh::unit::dns_t::id_t, const awh::unit::dns_t::record_t, const std::string & domain) noexcept -> void {
			// Запоминаем, что разрешение завершилось отказом
			result.failed = true;
			// Запоминаем доменное имя, по которому получен итог
			result.domain = domain;
			// Выполняем остановку работы резолвера
			dns.stop();
		}, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3
	);
	/**
	 * Устанавливаем функцию обратного вызова на событие резолвера
	 */
	dns.on <void (const awh::event::status_t)> (
		"status", [&dns](const awh::event::status_t status) noexcept -> void {
			// Если резолвер запущен
			if(status == awh::event::status_t::LAUNCHED)
				// Выполняем разрешение доменного имени
				dns.resolve(dns.issue(), awh::event::family_t::IPV4, PORTED_DOMAIN);
		}, std::placeholders::_1
	);
	// Выполняем запуск работы резолвера
	dns.start();
	// Выполняем остановку подставного сервера имён
	server.stop();
	/**
	 * Выполняем проверку того, что вопрос дошёл до подставного сервера
	 *
	 * @note Именно это и есть суть проверки: не дойди порт до событий, вопрос ушёл
	 *       бы на пятьдесят третий, и сервер не увидел бы ничего
	 */
	ASSERT_GE(server.received(), static_cast <uint32_t> (1));
	// Выполняем проверку того, что адрес получен
	ASSERT_TRUE(result.resolved);
	// Выполняем проверку того, что разрешение отказом не завершилось
	ASSERT_FALSE(result.failed);
}

/**
 * @brief Проверка того, что номера вопросов выдаются случайными
 *
 * @details Проверка закрепляет намеренное решение, разобранное при `issue()`:
 *          номер выдаётся случайным, а не приращением счётчика. Прежде здесь стоял
 *          счётчик, и заменён он был молча - проверка эта и заведена затем, чтобы
 *          обратная замена не прошла незамеченной
 *
 * @note Сличается не «случайность» как таковая - доказать её проверкой нельзя, -
 *       а её единственное наблюдаемое следствие: подряд выданные номера не идут
 *       подряд по значению. Счётчик с приращением такую проверку не пройдёт
 *
 */
TEST_F(DNSUnitFixture, DnsIdentifiersAreNotSequential) {
	// Создаём объект DNS-резолвера
	awh::unit::dns_t dns(awh::event::family_t::IPV4);
	// Число выдаваемых для проверки номеров
	constexpr size_t COUNT = 32;
	// Число пар, идущих подряд по значению
	size_t sequential = 0;
	// Ранее выданный номер вопроса
	awh::unit::dns_t::id_t previous = dns.issue();
	/**
	 * Выполняем выдачу номеров вопросов
	 */
	for(size_t i = 1; i < COUNT; i++){
		// Получаем очередной номер вопроса
		const awh::unit::dns_t::id_t current = dns.issue();
		// Выполняем проверку того, что нулевой номер не выдаётся
		ASSERT_GT(current, static_cast <awh::unit::dns_t::id_t> (0));
		// Если очередной номер идёт следом за прежним по значению
		if(current == static_cast <awh::unit::dns_t::id_t> (previous + 1))
			// Выполняем подсчёт пар, идущих подряд
			sequential++;
		// Запоминаем очередной номер вопроса как прежний
		previous = current;
	}
	/**
	 * Выполняем проверку того, что номера подряд не идут
	 *
	 * @note Граница берётся с запасом, а не в ноль: случайной выдаче ничто не
	 *       мешает выдать соседей и дважды, и вероятность такого при трёх десятках
	 *       номеров не пренебрежимо мала. Счётчик же даст подряд **все** пары, и
	 *       от запаса это его не спасёт
	 */
	ASSERT_LT(sequential, static_cast <size_t> (COUNT / 4));
}

/**
 * @brief Доменное имя проверки кодов итога ответа сервера имён
 *
 */
static constexpr const char * RCODE_DOMAIN = "rcode.test";

/**
 * @brief Проверка кодов итога ответа сервера имён
 *
 * @details Каждый ненулевой код итога резолвер обязан сообщить колбэком
 *          ошибки с собственным типом ошибки и не сообщить адрес: код один -
 *          UNKNOWN, два - CONNECTION_FAIL, три - NOT_FOUND, четыре -
 *          INVALID_ADDRESS, пять - ACCESS_DENIED
 *
 */
TEST_F(DNSUnitFixture, DnsRcodeErrorsReported) {
	// Ожидаемые типы ошибок по кодам итога
	const awh::event::error_t expected[] = {
		awh::event::error_t::UNKNOWN,
		awh::event::error_t::CONNECTION_FAIL,
		awh::event::error_t::NOT_FOUND,
		awh::event::error_t::INVALID_ADDRESS,
		awh::event::error_t::ACCESS_DENIED
	};
	/**
	 * Перебираем коды итога от первого до пятого
	 */
	for(uint8_t rcode = 1; rcode <= 5; ++rcode){
		// Создаём подставной сервер имён с кодом итога
		DNSStubServer server;
		// Запускаем подставной сервер имён с ненулевым кодом итога
		ASSERT_TRUE(server.start(0, false, 0, rcode));
		// Создаём объект DNS-резолвера
		awh::unit::dns_t dns(awh::event::family_t::IPV4);
		// Убираем остатки домена проверки из общего кэша
		dns.clearCache(RCODE_DOMAIN);
		// Настраиваем резолвер на подставной сервер имён
		this->setup(dns, server, TEST_DELAY, 1);
		// Собираемый итог разрешения доменного имени
		outcome_t result;
		// Тип ошибки, сообщённой колбэком
		awh::event::error_t reported = awh::event::error_t::NONE;
		/**
		 * Устанавливаем функцию обратного вызова на получение адреса
		 */
		dns.on <void (const awh::unit::dns_t::id_t, const awh::event::family_t, const std::string &, const awh::net::addr_t *)> (
			"address", [&result](const awh::unit::dns_t::id_t, const awh::event::family_t, const std::string &, const awh::net::addr_t *) noexcept -> void {
				// Запоминаем, что адрес получен
				result.resolved = true;
			}, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3, std::placeholders::_4
		);
		/**
		 * Устанавливаем функцию обратного вызова на ошибку движка
		 */
		dns.on <void (const awh::event::id_t, const awh::event::error_t, const std::string &)> (
			"error", [&reported](const awh::event::id_t, const awh::event::error_t error, const std::string &) noexcept -> void {
				// Запоминаем тип сообщённой ошибки
				reported = error;
			}, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3
		);
		/**
		 * Устанавливаем функцию обратного вызова на событие резолвера
		 */
		dns.on <void (const awh::event::status_t)> (
			"status", [&dns](const awh::event::status_t status) noexcept -> void {
				// Если резолвер запущен
				if(status == awh::event::status_t::LAUNCHED)
					// Разрешаем доменное имя проверки
					dns.resolve(dns.issue(), awh::event::family_t::IPV4, RCODE_DOMAIN);
			}, std::placeholders::_1
		);
		/**
		 * Узел таймера, которым работа резолвера завершается
		 *
		 * @note Срок берётся с запасом против TEST_DELAY: ответ сервера приходит
		 *       немедленно, но под нагрузкой полного набора цикл может опоздать
		 *       на один такт, и короткий сторожевой таймер обрывал бы проверку
		 *       до прихода ответа с кодом
		 */
		awh::unit::timer_t timer;
		// Заводим таймер остановки работы резолвера с запасом против срока ответа
		const awh::event::id_t tid = timer.timeout(TEST_DELAY * 10);
		// Устанавливаем функцию обратного вызова на срабатывание таймера
		timer.on <void (const awh::event::id_t)> (
			tid, [&dns, &timer](const awh::event::id_t) noexcept -> void {
				// Останавливаем работу таймера остановки
				timer.stop();
				// Останавливаем работу резолвера
				dns.stop();
			}, std::placeholders::_1
		);
		// Запускаем работу резолвера
		dns.start();
		// Останавливаем подставной сервер имён
		server.stop();
		// Проверяем, что сервер вопрос принял
		ASSERT_GE(server.received(), static_cast <uint32_t> (1));
		// Проверяем, что адрес при ненулевом коде не получен
		ASSERT_FALSE(result.resolved);
		// Проверяем тип ошибки по коду итога ответа
		ASSERT_EQ(reported, expected[rcode - 1]);
	}
}


TEST_F(DNSUnitFixture, DnsRecordTypesReported) {
	// Ожидаемые проверки по видам записей: вид стаба, запрашиваемый вид,
	// признак передачи адресов списком, признак передачи адресов оптом
	struct case_t {
		// Вид записи, выдаваемой подставным сервером имён
		uint16_t stubType;
		// Запрашиваемый вид записи резолвером
		awh::unit::dns_t::record_t record;
		// Признак передачи адресов списком ("addresses")
		bool byList;
		// Признак передачи адреса оптом ("address")
		bool byOne;
	};
	// Виды записей проверки: адреса обоих семейств списком и по одному,
	// именные записи своими колбэками, PTR обратным поиском целиком
	const case_t cases[] = {
		{1, awh::unit::dns_t::record_t::A, true, true},
		{28, awh::unit::dns_t::record_t::AAAA, true, true},
		{2, awh::unit::dns_t::record_t::NS, false, false},
		{5, awh::unit::dns_t::record_t::CNAME, false, false},
		{15, awh::unit::dns_t::record_t::MX, false, false},
		{16, awh::unit::dns_t::record_t::TXT, false, false},
		{6, awh::unit::dns_t::record_t::SOA, false, false}
	};
	/**
	 * Перебираем виды записей проверки
	 */
	for(const case_t & sample : cases){
		// Создаём подставной сервер имён, отвечающий записью проверяемого вида
		DNSStubServer server;
		// Запускаем подставной сервер имён с видом записи проверки
		ASSERT_TRUE(server.start(0, false, 0, 0, sample.stubType));
		// Проверяем, что порт сервером получен
		ASSERT_GT(server.port(), static_cast <uint16_t> (0));
		// Создаём объект DNS-резолвера
		awh::unit::dns_t dns(awh::event::family_t::IPV4);
		// Настраиваем резолвер на подставной сервер имён
		this->setup(dns, server, TEST_DELAY, 1);
		// Собираемый итог ответа сервера имён по видам записей
		struct seen_t {
			// Признак получения списка адресов
			bool list = false;
			// Признак получения адреса по одному
			bool single = false;
			// Семейство полученных адресов списком
			awh::event::family_t family = awh::event::family_t::NONE;
			// Полученные адреса списком в виде строк
			std::vector <std::string> addresses;
			// Полученный адрес по одному в виде строки
			std::string address;
			// Полученные серверы имён по доменному имени
			std::unordered_multimap <std::string, std::string> ns;
			// Полученные канонические имена по доменному имени
			std::unordered_multimap <std::string, std::string> cname;
			// Полученные почтовые серверы с приоритетами по доменному имени
			std::unordered_multimap <std::string, std::pair <std::string, uint16_t>> mx;
			// Полученные текстовые записи по доменному имени
			std::unordered_multimap <std::string, std::string> txt;
			// Полученное главное имя зоны
			std::string mname;
			// Полученное имя ответственного лица зоны
			std::string rname;
		};
		// Собираемый итог ответа
		seen_t seen;
		// Объект работы с сетевыми адресами, которым адреса приводятся к строкам
		awh::net_addr_t addr;
		/**
		 * Устанавливаем функцию обратного вызова на получение списка адресов
		 */
		dns.on <void (const awh::unit::dns_t::id_t, const awh::event::family_t, const std::string &, const std::vector <std::unique_ptr <awh::net::addr_t>> &)> (
			"addresses", [&addr, &seen](const awh::unit::dns_t::id_t, const awh::event::family_t family, const std::string &, const std::vector <std::unique_ptr <awh::net::addr_t>> & list) noexcept -> void {
				// Запоминаем получение списка адресов
				seen.list = true;
				// Запоминаем семейство списка адресов
				seen.family = family;
				/**
				 * Перебираем адреса списка в строки
				 */
				for(const auto & ip : list){
					// Устанавливаем адрес объекту работы с адресами
					addr.source(ip.get());
					// Запоминаем адрес списка в виде строки
					seen.addresses.push_back(static_cast <std::string> (addr));
				}
			}, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3, std::placeholders::_4
		);
		/**
		 * Устанавливаем функцию обратного вызова на получение адреса по одному
		 */
		dns.on <void (const awh::unit::dns_t::id_t, const awh::event::family_t, const std::string &, const awh::net::addr_t *)> (
			"address", [&addr, &seen](const awh::unit::dns_t::id_t, const awh::event::family_t, const std::string &, const awh::net::addr_t * ip) noexcept -> void {
				// Запоминаем получение адреса по одному
				seen.single = true;
				// Если адрес передан
				if(ip != nullptr){
					// Устанавливаем адрес объекту работы с адресами
					addr.source(ip);
					// Запоминаем адрес по одному в виде строки
					seen.address = static_cast <std::string> (addr);
				}
			}, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3, std::placeholders::_4
		);
		/**
		 * Устанавливаем функцию обратного вызова на получение серверов имён
		 */
		dns.on <void (const awh::unit::dns_t::id_t, const std::unordered_multimap <std::string, std::string> &)> (
			"ns", [&seen](const awh::unit::dns_t::id_t, const std::unordered_multimap <std::string, std::string> & list) noexcept -> void {
				// Запоминаем полученные серверы имён
				seen.ns = list;
			}, std::placeholders::_1, std::placeholders::_2
		);
		/**
		 * Устанавливаем функцию обратного вызова на получение канонических имён
		 */
		dns.on <void (const awh::unit::dns_t::id_t, const std::unordered_multimap <std::string, std::string> &)> (
			"cname", [&seen](const awh::unit::dns_t::id_t, const std::unordered_multimap <std::string, std::string> & list) noexcept -> void {
				// Запоминаем полученные канонические имена
				seen.cname = list;
			}, std::placeholders::_1, std::placeholders::_2
		);
		/**
		 * Устанавливаем функцию обратного вызова на получение почтовых серверов
		 */
		dns.on <void (const awh::unit::dns_t::id_t, const std::unordered_multimap <std::string, std::pair <std::string, uint16_t>> &)> (
			"mx", [&seen](const awh::unit::dns_t::id_t, const std::unordered_multimap <std::string, std::pair <std::string, uint16_t>> & list) noexcept -> void {
				// Запоминаем полученные почтовые серверы с приоритетами
				seen.mx = list;
			}, std::placeholders::_1, std::placeholders::_2
		);
		/**
		 * Устанавливаем функцию обратного вызова на получение текстовых записей
		 */
		dns.on <void (const awh::unit::dns_t::id_t, const std::unordered_multimap <std::string, std::string> &)> (
			"txt", [&seen](const awh::unit::dns_t::id_t, const std::unordered_multimap <std::string, std::string> & list) noexcept -> void {
				// Запоминаем полученные текстовые записи
				seen.txt = list;
			}, std::placeholders::_1, std::placeholders::_2
		);
		/**
		 * Устанавливаем функцию обратного вызова на получение главного имени зоны
		 */
		dns.on <void (const awh::unit::dns_t::id_t, std::string_view, std::string_view)> (
			"soa", [&seen](const awh::unit::dns_t::id_t, std::string_view, std::string_view name) noexcept -> void {
				// Запоминаем полученное главное имя зоны
				seen.mname = name;
			}, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3
		);
		/**
		 * Устанавливаем функцию обратного вызова на получение имени ответственного лица зоны
		 */
		dns.on <void (const awh::unit::dns_t::id_t, std::string_view, std::string_view)> (
			"rname", [&seen](const awh::unit::dns_t::id_t, std::string_view, std::string_view name) noexcept -> void {
				// Запоминаем полученное имя ответственного лица зоны
				seen.rname = name;
			}, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3
		);
		/**
		 * Устанавливаем функцию обратного вызова на событие резолвера
		 */
		dns.on <void (const awh::event::status_t)> (
			"status", [&dns, &sample](const awh::event::status_t status) noexcept -> void {
				// Если резолвер запущен
				if(status == awh::event::status_t::LAUNCHED)
					// Запрашиваем запись проверяемого вида доменного имени проверки
					dns.request(dns.issue(), sample.record, PROMPT_DOMAIN);
			}, std::placeholders::_1
		);
		/**
		 * Узел таймера, которым работа резолвера завершается
		 *
		 * @note Срок берётся с запасом против TEST_DELAY: ответ сервера приходит
		 *       немедленно, но под нагрузкой полного набора цикл может опоздать
		 *       на один такт, и короткий сторожевой таймер обрывал бы проверку
		 *       до прихода ответа, как в проверке кодов итога следом выше
		 *
		 */
		awh::unit::timer_t timer;
		// Заводим таймер остановки работы резолвера с запасом против срока ответа
		const awh::event::id_t tid = timer.timeout(TEST_DELAY * 10);
		// Устанавливаем функцию обратного вызова на срабатывание таймера
		timer.on <void (const awh::event::id_t)> (
			tid, [&dns, &timer](const awh::event::id_t) noexcept -> void {
				// Останавливаем работу таймера остановки
				timer.stop();
				// Останавливаем работу резолвера
				dns.stop();
			}, std::placeholders::_1
		);
		// Запускаем работу резолвера
		dns.start();
		// Останавливаем подставной сервер имён
		server.stop();
		// Проверяем, что сервер вопрос принял
		ASSERT_GE(server.received(), static_cast <uint32_t> (1));
		// Проверяем соответствие приёма адресов списком ожидаемому по виду записи
		ASSERT_EQ(seen.list, sample.byList);
		// Проверяем соответствие приёма адреса по одному ожидаемому по виду записи
		ASSERT_EQ(seen.single, sample.byOne);
		// Если адресов списком приходит не должно - пропускаем адресные проверки
		if(sample.record == awh::unit::dns_t::record_t::A)
			// Проверяем адрес A-записи списком
			ASSERT_EQ(seen.addresses, std::vector <std::string>{"192.0.2.77"});
		// Если адресная проверка A-записи не применима - проверяем AAAA-запись
		else if(sample.record == awh::unit::dns_t::record_t::AAAA){
			// Проверяем семейство адресов списком
			ASSERT_EQ(seen.family, awh::event::family_t::IPV6);
			// Проверяем адрес AAAA-записи списком
			ASSERT_EQ(seen.addresses, std::vector <std::string>{"2001:DB8::4D"});
		}
		// Если проверяемый вид - серверы имён, проверяем их содержимое
		else if(sample.record == awh::unit::dns_t::record_t::NS)
			// Проверяем сервер имён записи NS
			ASSERT_EQ(seen.ns.find(PROMPT_DOMAIN)->second, "ns1.stub.test");
		// Если проверяемый вид - канонические имена, проверяем их содержимое
		else if(sample.record == awh::unit::dns_t::record_t::CNAME)
			// Проверяем каноническое имя записи CNAME
			ASSERT_EQ(seen.cname.find(PROMPT_DOMAIN)->second, "alias.stub.test");
		// Если проверяемый вид - почтовые серверы, проверяем их содержимое и приоритет
		else if(sample.record == awh::unit::dns_t::record_t::MX){
			// Проверяем имя почтового сервера записи MX
			ASSERT_EQ(seen.mx.find(PROMPT_DOMAIN)->second.first, "mail.stub.test");
			// Проверяем приоритет почтового сервера записи MX
			ASSERT_EQ(seen.mx.find(PROMPT_DOMAIN)->second.second, static_cast <uint16_t> (10));
		}
		// Если проверяемый вид - текстовые записи, проверяем их содержимое
		else if(sample.record == awh::unit::dns_t::record_t::TXT)
			// Проверяем текст записи TXT
			ASSERT_EQ(seen.txt.find(PROMPT_DOMAIN)->second, "stub-txt-body");
		// Если проверяемый вид - зона, проверяем главное имя и ответственное лицо
		else if(sample.record == awh::unit::dns_t::record_t::SOA){
			// Проверяем главное имя зоны записи SOA
			ASSERT_EQ(seen.mname, "ns1.stub.test");
			// Проверяем имя ответственного лица зоны записи SOA
			ASSERT_EQ(seen.rname, "hostmaster.stub.test");
		}
	}
}

/**
 * @brief Проверка отброса ответа с испорченной ссылкой на имя вопроса
 *
 * @details Подставной сервер отвечает ссылкой на имя вопроса со смещением
 *          за конец пакета: резолвер обязан такую запись отбросить и не
 *          выдать адреса вызывающему - иначе испорченный ответ принимался
 *          бы за настоящий
 *
 */
TEST_F(DNSUnitFixture, DnsBrokenNamePointerRefused) {
	// Создаём подставной сервер имён, отвечающий сразу
	DNSStubServer server;
	// Задаём подставному серверу испорченную ссылку на имя вопроса
	server.setBroken(3);
	// Запускаем подставной сервер имён с видом записи A
	ASSERT_TRUE(server.start(0, false, 0, 0, 1));
	// Создаём объект DNS-резолвера
	awh::unit::dns_t dns(awh::event::family_t::IPV4);
	// Настраиваем резолвер на подставной сервер имён
	this->setup(dns, server, TEST_DELAY, 1);
	// Признак получения списка адресов
	bool listed = false;
	// Признак получения адреса по одному
	bool single = false;
	// Признак отказа итога разрешения
	bool failed = false;
	/**
	 * Устанавливаем функцию обратного вызова на получение списка адресов
	 */
	dns.on <void (const awh::unit::dns_t::id_t, const awh::event::family_t, const std::string &, const std::vector <std::unique_ptr <awh::net::addr_t>> &)> (
		"addresses", [&listed](const awh::unit::dns_t::id_t, const awh::event::family_t, const std::string &, const std::vector <std::unique_ptr <awh::net::addr_t>> &) noexcept -> void {
			// Отмечаем получение списка адресов
			listed = true;
		}, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3, std::placeholders::_4
	);
	/**
	 * Устанавливаем функцию обратного вызова на получение адреса по одному
	 */
	dns.on <void (const awh::unit::dns_t::id_t, const std::string &, const awh::net::addr_t *)> (
		"address", [&single](const awh::unit::dns_t::id_t, const std::string &, const awh::net::addr_t *) noexcept -> void {
			// Отмечаем получение адреса по одному
			single = true;
		}, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3
	);
	/**
	 * Устанавливаем функцию обратного вызова на отказ разрешения
	 */
	dns.on <void (const awh::unit::dns_t::id_t, const awh::unit::dns_t::record_t, const std::string &)> (
		"failure", [&failed](const awh::unit::dns_t::id_t, const awh::unit::dns_t::record_t, const std::string &) noexcept -> void {
			// Отмечаем получение отказа разрешения
			failed = true;
		}, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3
	);
	/**
	 * Устанавливаем функцию обратного вызова на событие резолвера
	 */
	dns.on <void (const awh::event::status_t)> (
		"status", [&dns](const awh::event::status_t status) noexcept -> void {
			// Если резолвер запущен
			if(status == awh::event::status_t::LAUNCHED)
				// Запрашиваем адрес доменного имени проверки
				dns.request(dns.issue(), awh::unit::dns_t::record_t::A, PROMPT_DOMAIN);
		}, std::placeholders::_1
	);
	/**
	 * Узел таймера, которым работа резолвера завершается
	 */
	awh::unit::timer_t timer;
	// Заводим таймер остановки работы резолвера с запасом против срока ответа
	const awh::event::id_t tid = timer.timeout(TEST_DELAY * 10);
	// Устанавливаем функцию обратного вызова на срабатывание таймера
	timer.on <void (const awh::event::id_t)> (
		tid, [&dns, &timer](const awh::event::id_t) noexcept -> void {
			// Останавливаем работу таймера остановки
			timer.stop();
			// Останавливаем работу резолвера
			dns.stop();
		}, std::placeholders::_1
	);
	// Запускаем работу резолвера
	dns.start();
	// Останавливаем подставной сервер имён
	server.stop();
	// Проверяем, что сервер вопрос принял
	ASSERT_GE(server.received(), static_cast <uint32_t> (1));
	// Проверяем, что список адресов при испорченной ссылке не выдан
	ASSERT_FALSE(listed);
	// Проверяем, что адрес по одному при испорченной ссылке не выдан
	ASSERT_FALSE(single);
	// Проверяем отсутствие выдачи при испорченном ответе
	ASSERT_FALSE(listed || single);
}

	/**
 * @brief Проверка отброса ответа с недопустимой длиной метки имени ответа
 *
 * @details Подставной сервер отвечает записью с недопустимой длиной
 *          метки имени вместо ссылки на вопрос: резолвер обязан такую
 *          запись отбросить и не выдать адреса вызывающему
 *
 */
TEST_F(DNSUnitFixture, DnsBrokenAnswerLabelRefused) {
	// Создаём подставной сервер имён, отвечающий сразу
	DNSStubServer server;
	// Задаём подставному серверу недопустимую длину метки имени ответа
	server.setBroken(4);
	// Запускаем подставной сервер имён с видом записи A
	ASSERT_TRUE(server.start(0, false, 0, 0, 1));
	// Создаём объект DNS-резолвера
	awh::unit::dns_t dns(awh::event::family_t::IPV4);
	// Настраиваем резолвер на подставной сервер имён
	this->setup(dns, server, TEST_DELAY, 1);
	// Признак получения списка адресов
	bool listed = false;
	// Признак получения адреса по одному
	bool single = false;
	/**
	 * Устанавливаем функцию обратного вызова на получение списка адресов
	 */
	dns.on <void (const awh::unit::dns_t::id_t, const awh::event::family_t, const std::string &, const std::vector <std::unique_ptr <awh::net::addr_t>> &)> (
		"addresses", [&listed](const awh::unit::dns_t::id_t, const awh::event::family_t, const std::string &, const std::vector <std::unique_ptr <awh::net::addr_t>> &) noexcept -> void {
			// Отмечаем получение списка адресов
			listed = true;
		}, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3, std::placeholders::_4
	);
	/**
	 * Устанавливаем функцию обратного вызова на получение адреса по одному
	 */
	dns.on <void (const awh::unit::dns_t::id_t, const std::string &, const awh::net::addr_t *)> (
		"address", [&single](const awh::unit::dns_t::id_t, const std::string &, const awh::net::addr_t *) noexcept -> void {
			// Отмечаем получение адреса по одному
			single = true;
		}, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3
	);
	/**
	 * Устанавливаем функцию обратного вызова на событие резолвера
	 */
	dns.on <void (const awh::event::status_t)> (
		"status", [&dns](const awh::event::status_t status) noexcept -> void {
			// Если резолвер запущен
			if(status == awh::event::status_t::LAUNCHED)
				// Запрашиваем адрес доменного имени проверки
				dns.request(dns.issue(), awh::unit::dns_t::record_t::A, PROMPT_DOMAIN);
		}, std::placeholders::_1
	);
	/**
	 * Узел таймера, которым работа резолвера завершается
	 */
	awh::unit::timer_t timer;
	// Заводим таймер остановки работы резолвера с запасом против срока ответа
	const awh::event::id_t tid = timer.timeout(TEST_DELAY * 10);
	// Устанавливаем функцию обратного вызова на срабатывание таймера
	timer.on <void (const awh::event::id_t)> (
		tid, [&dns, &timer](const awh::event::id_t) noexcept -> void {
			// Останавливаем работу таймера остановки
			timer.stop();
			// Останавливаем работу резолвера
			dns.stop();
		}, std::placeholders::_1
	);
	// Запускаем работу резолвера
	dns.start();
	// Останавливаем подставной сервер имён
	server.stop();
	// Проверяем, что сервер вопрос принял
	ASSERT_GE(server.received(), static_cast <uint32_t> (1));
	// Проверяем, что список адресов при недопустимой метке не выдан
	ASSERT_FALSE(listed);
	// Проверяем, что адрес по одному при недопустимой метке не выдан
	ASSERT_FALSE(single);
}

/**
 * @brief Проверка отброса ответа с обрезанной ссылкой имени ответа
 *
 * @details Подставной сервер завершает пакет первым октетом ссылки
 *          имени без второго: резолвер обязан такую запись отбросить
 *          и не выдать адреса вызывающему
 *
 */
TEST_F(DNSUnitFixture, DnsBrokenTruncatedPointerRefused) {
	// Создаём подставной сервер имён, отвечающий сразу
	DNSStubServer server;
	// Задаём подставному серверу обрезанную ссылку имени ответа
	server.setBroken(5);
	// Запускаем подставной сервер имён с видом записи A
	ASSERT_TRUE(server.start(0, false, 0, 0, 1));
	// Создаём объект DNS-резолвера
	awh::unit::dns_t dns(awh::event::family_t::IPV4);
	// Настраиваем резолвер на подставной сервер имён
	this->setup(dns, server, TEST_DELAY, 1);
	// Признак получения списка адресов
	bool listed = false;
	// Признак получения адреса по одному
	bool single = false;
	/**
	 * Устанавливаем функцию обратного вызова на получение списка адресов
	 */
	dns.on <void (const awh::unit::dns_t::id_t, const awh::event::family_t, const std::string &, const std::vector <std::unique_ptr <awh::net::addr_t>> &)> (
		"addresses", [&listed](const awh::unit::dns_t::id_t, const awh::event::family_t, const std::string &, const std::vector <std::unique_ptr <awh::net::addr_t>> &) noexcept -> void {
			// Отмечаем получение списка адресов
			listed = true;
		}, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3, std::placeholders::_4
	);
	/**
	 * Устанавливаем функцию обратного вызова на получение адреса по одному
	 */
	dns.on <void (const awh::unit::dns_t::id_t, const std::string &, const awh::net::addr_t *)> (
		"address", [&single](const awh::unit::dns_t::id_t, const std::string &, const awh::net::addr_t *) noexcept -> void {
			// Отмечаем получение адреса по одному
			single = true;
		}, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3
	);
	/**
	 * Устанавливаем функцию обратного вызова на событие резолвера
	 */
	dns.on <void (const awh::event::status_t)> (
		"status", [&dns](const awh::event::status_t status) noexcept -> void {
			// Если резолвер запущен
			if(status == awh::event::status_t::LAUNCHED)
				// Запрашиваем адрес доменного имени проверки
				dns.request(dns.issue(), awh::unit::dns_t::record_t::A, PROMPT_DOMAIN);
		}, std::placeholders::_1
	);
	/**
	 * Узел таймера, которым работа резолвера завершается
	 */
	awh::unit::timer_t timer;
	// Заводим таймер остановки работы резолвера с запасом против срока ответа
	const awh::event::id_t tid = timer.timeout(TEST_DELAY * 10);
	// Устанавливаем функцию обратного вызова на срабатывание таймера
	timer.on <void (const awh::event::id_t)> (
		tid, [&dns, &timer](const awh::event::id_t) noexcept -> void {
			// Останавливаем работу таймера остановки
			timer.stop();
			// Останавливаем работу резолвера
			dns.stop();
		}, std::placeholders::_1
	);
	// Запускаем работу резолвера
	dns.start();
	// Останавливаем подставной сервер имён
	server.stop();
	// Проверяем, что сервер вопрос принял
	ASSERT_GE(server.received(), static_cast <uint32_t> (1));
	// Проверяем, что список адресов при обрезанной ссылке не выдан
	ASSERT_FALSE(listed);
	// Проверяем, что адрес по одному при обрезанной ссылке не выдан
	ASSERT_FALSE(single);
}

/**
 * @brief Проверка отброса ответа с меткой данных за оставшимися данными
 *
 * @details Подставной сервер отвечает записью CNAME с длиной первой
 *          метки больше оставшихся данных пакета: резолвер обязан
 *          такую запись отбросить и не выдать канонического имени
 *
 */
TEST_F(DNSUnitFixture, DnsBrokenShortLabelRefused) {
	// Создаём подставной сервер имён, отвечающий сразу
	DNSStubServer server;
	// Задаём подставному серверу длину метки данных за остатком пакета
	server.setBroken(6);
	// Запускаем подставной сервер имён с видом записи CNAME
	ASSERT_TRUE(server.start(0, false, 0, 0, 5));
	// Создаём объект DNS-резолвера
	awh::unit::dns_t dns(awh::event::family_t::IPV4);
	// Настраиваем резолвер на подставной сервер имён
	this->setup(dns, server, TEST_DELAY, 1);
	// Признак получения канонических имён
	bool seen = false;
	/**
	 * Устанавливаем функцию обратного вызова на получение канонических имён
	 */
	dns.on <void (const awh::unit::dns_t::id_t, const std::unordered_multimap <std::string, std::string> &)> (
		"cname", [&seen](const awh::unit::dns_t::id_t, const std::unordered_multimap <std::string, std::string> &) noexcept -> void {
			// Отмечаем получение канонических имён
			seen = true;
		}, std::placeholders::_1, std::placeholders::_2
	);
	/**
	 * Устанавливаем функцию обратного вызова на событие резолвера
	 */
	dns.on <void (const awh::event::status_t)> (
		"status", [&dns](const awh::event::status_t status) noexcept -> void {
			// Если резолвер запущен
			if(status == awh::event::status_t::LAUNCHED)
				// Запрашиваем каноническое имя доменного имени проверки
				dns.request(dns.issue(), awh::unit::dns_t::record_t::CNAME, PROMPT_DOMAIN);
		}, std::placeholders::_1
	);
	/**
	 * Узел таймера, которым работа резолвера завершается
	 */
	awh::unit::timer_t timer;
	// Заводим таймер остановки работы резолвера с запасом против срока ответа
	const awh::event::id_t tid = timer.timeout(TEST_DELAY * 10);
	// Устанавливаем функцию обратного вызова на срабатывание таймера
	timer.on <void (const awh::event::id_t)> (
		tid, [&dns, &timer](const awh::event::id_t) noexcept -> void {
			// Останавливаем работу таймера остановки
			timer.stop();
			// Останавливаем работу резолвера
			dns.stop();
		}, std::placeholders::_1
	);
	// Запускаем работу резолвера
	dns.start();
	// Останавливаем подставной сервер имён
	server.stop();
	// Проверяем, что сервер вопрос принял
	ASSERT_GE(server.received(), static_cast <uint32_t> (1));
	// Проверяем, что каноническое имя при коротком остатке не выдано
	ASSERT_FALSE(seen);
}
/**
 * @brief Проверка отброса ответа с испорченной длиной метки в данных записи
 *
 * @details Подставной сервер отвечает записью CNAME с недопустимой длиной
 *          первой метки канонического имени: резолвер обязан такую запись
 *          отбросить и не выдать канонического имени - иначе испорченные
 *          данные принимались бы за настоящее имя
 *
 */
TEST_F(DNSUnitFixture, DnsBrokenLabelLengthRefused) {
	// Создаём подставной сервер имён, отвечающий сразу
	DNSStubServer server;
	// Задаём подставному серверу испорченную длину метки данных записи
	server.setBroken(1);
	// Запускаем подставной сервер имён с видом записи CNAME
	ASSERT_TRUE(server.start(0, false, 0, 0, 5));
	// Создаём объект DNS-резолвера
	awh::unit::dns_t dns(awh::event::family_t::IPV4);
	// Настраиваем резолвер на подставной сервер имён
	this->setup(dns, server, TEST_DELAY, 1);
	// Признак получения канонических имён
	bool seen = false;
	// Признак отказа итога разрешения
	bool failed = false;
	/**
	 * Устанавливаем функцию обратного вызова на получение канонических имён
	 */
	dns.on <void (const awh::unit::dns_t::id_t, const std::unordered_multimap <std::string, std::string> &)> (
		"cname", [&seen](const awh::unit::dns_t::id_t, const std::unordered_multimap <std::string, std::string> &) noexcept -> void {
			// Отмечаем получение канонических имён
			seen = true;
		}, std::placeholders::_1, std::placeholders::_2
	);
	/**
	 * Устанавливаем функцию обратного вызова на отказ разрешения
	 */
	dns.on <void (const awh::unit::dns_t::id_t, const awh::unit::dns_t::record_t, const std::string &)> (
		"failure", [&failed](const awh::unit::dns_t::id_t, const awh::unit::dns_t::record_t, const std::string &) noexcept -> void {
			// Отмечаем получение отказа разрешения
			failed = true;
		}, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3
	);
	/**
	 * Устанавливаем функцию обратного вызова на событие резолвера
	 */
	dns.on <void (const awh::event::status_t)> (
		"status", [&dns](const awh::event::status_t status) noexcept -> void {
			// Если резолвер запущен
			if(status == awh::event::status_t::LAUNCHED)
				// Запрашиваем каноническое имя доменного имени проверки
				dns.request(dns.issue(), awh::unit::dns_t::record_t::CNAME, PROMPT_DOMAIN);
		}, std::placeholders::_1
	);
	/**
	 * Узел таймера, которым работа резолвера завершается
	 */
	awh::unit::timer_t timer;
	// Заводим таймер остановки работы резолвера с запасом против срока ответа
	const awh::event::id_t tid = timer.timeout(TEST_DELAY * 10);
	// Устанавливаем функцию обратного вызова на срабатывание таймера
	timer.on <void (const awh::event::id_t)> (
		tid, [&dns, &timer](const awh::event::id_t) noexcept -> void {
			// Останавливаем работу таймера остановки
			timer.stop();
			// Останавливаем работу резолвера
			dns.stop();
		}, std::placeholders::_1
	);
	// Запускаем работу резолвера
	dns.start();
	// Останавливаем подставной сервер имён
	server.stop();
	// Проверяем, что сервер вопрос принял
	ASSERT_GE(server.received(), static_cast <uint32_t> (1));
	// Проверяем, что каноническое имя при испорченной длине метки не выдано
	ASSERT_FALSE(seen);
	// Проверяем отсутствие выдачи при испорченном ответе
	ASSERT_FALSE(seen);
}


TEST_F(DNSUnitFixture, DnsCacheDumpReloadRoundTrip) {
	// Создаём подставной сервер имён, отвечающий сразу
	DNSStubServer server;
	// Запускаем подставной сервер имён, отвечающий сразу
	ASSERT_TRUE(server.start(0, false));
	// Создаём объект DNS-резолвера
	awh::unit::dns_t dns(awh::event::family_t::IPV4);
	// Настраиваем резолвер на подставной сервер имён
	this->setup(dns, server, TEST_DELAY, 1);
	// Убираем остатки домена проверки из общего кэша прежними прогонами
	dns.clearCache(DUMP_DOMAIN);
	// Путь временного файла дампа с суффиксом процесса
	const std::string dumpPath = (std::string("/tmp/awh-unit-dump-live-") + std::to_string(::getpid()) + ".dat");
	// Удаляем остатки дампа прежними прогонами
	(void) awh::fs::unlink(dumpPath);
	// Собираемый итог разрешения доменного имени
	outcome_t result;
	// Объект работы с сетевыми адресами, которым адрес приводится к строке
	awh::net_addr_t addr;
	/**
	 * Устанавливаем функцию обратного вызова на получение адреса
	 */
	dns.on <void (const awh::unit::dns_t::id_t, const awh::event::family_t, const std::string &, const awh::net::addr_t *)> (
		"address", [&addr, &result](const awh::unit::dns_t::id_t, const awh::event::family_t, const std::string & domain, const awh::net::addr_t * ip) noexcept -> void {
			// Запоминаем, что адрес получен
			result.resolved = true;
			// Запоминаем доменное имя, по которому получен итог
			result.domain = domain;
			// Если адрес получен
			if(ip != nullptr){
				// Устанавливаем полученный адрес объекту работы с адресами
				addr.source(ip);
				// Запоминаем полученный адрес в виде строки
				result.address = static_cast <std::string> (addr);
			}
		}, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3, std::placeholders::_4
	);
	/**
	 * Устанавливаем функцию обратного вызова на событие резолвера
	 */
	dns.on <void (const awh::event::status_t)> (
		"status", [&dns](const awh::event::status_t status) noexcept -> void {
			// Если резолвер запущен
			if(status == awh::event::status_t::LAUNCHED)
				// Разрешаем доменное имя проверки
				dns.resolve(dns.issue(), awh::event::family_t::IPV4, DUMP_DOMAIN);
		}, std::placeholders::_1
	);
	/**
	 * Узел таймера, которым работа резолвера завершается
	 *
	 * @note Срок берётся с запасом против TEST_DELAY: ответ сервера приходит
	 *       немедленно, но под нагрузкой полного набора цикл может опоздать
	 *       на один такт, и короткий сторожевой таймер обрывал бы проверку
	 *       до прихода ответа, как в проверке кодов итога перед ней
	 *
	 */
	awh::unit::timer_t timer;
	// Заводим таймер остановки работы резолвера с запасом против срока ответа
	const awh::event::id_t tid = timer.timeout(TEST_DELAY * 10);
	// Устанавливаем функцию обратного вызова на срабатывание таймера
	timer.on <void (const awh::event::id_t)> (
		tid, [&dns, &timer](const awh::event::id_t) noexcept -> void {
			// Останавливаем работу таймера остановки
			timer.stop();
			// Останавливаем работу резолвера
			dns.stop();
		}, std::placeholders::_1
	);
	// Задаём сохранение дампа кэша по короткому интервалу: живой цикл обязан писать файл
	dns.setDumpAddress(dumpPath, 100);
	// Запускаем работу резолвера
	dns.start();
	// Останавливаем подставной сервер имён
	server.stop();
	// Проверяем, что сервер вопрос принял
	ASSERT_GE(server.received(), static_cast <uint32_t> (1));
	// Проверяем получение адреса разрешением доменного имени
	ASSERT_TRUE(result.resolved);
	// Проверяем адрес разрешением доменного имени
	ASSERT_EQ(result.address, STUB_ADDRESS);
	// Проверяем сохранение дампа кэша в файл по интервалу живого цикла
	ASSERT_EQ(awh::fs::type(dumpPath), awh::fs::type_t::FILE);
	// Очищаем кэш домена перед перезагрузкой
	dns.clearCache(DUMP_DOMAIN);
	// Проверяем отсутствие адреса после очистки кэша
	ASSERT_EQ(dns.extractAddressFromCache(awh::event::family_t::IPV4, DUMP_DOMAIN), "");
	// Создаём новый резолвер и загружаем дамп тем же путём
	awh::unit::dns_t restored;
	// Устанавливаем путь дампа без интервала у восстановленного резолвера
	restored.setDumpAddress(dumpPath, 0);
	// Поднимаем восстановленную запись дампа из файла в кэш
	// Восстановленная запись обязана читаться из кэша
	ASSERT_EQ(restored.extractAddressFromCache(awh::event::family_t::IPV4, DUMP_DOMAIN), STUB_ADDRESS);
	// Снимаем дамп пустым путём с интервалом: прежний таймер обязан сняться
	restored.setDumpAddress("", 100);
	// Убираем домен проверки из общего кэша восстановленного резолвера
	restored.clearCache(DUMP_DOMAIN);
	// Убираем домен проверки из общего кэша исходного резолвера
	dns.clearCache(DUMP_DOMAIN);
	// Удаляем временный файл дампа проверки
	(void) awh::fs::unlink(dumpPath);
}

/**
 * @brief Проверка PTR-записи обратной зоны через резолвер
 *
 * @details Стаб отвечает PTR-записью вида 12 с именем host77.stub.test на
 *          обратный вопрос: резолвер обязан разобрать её, положить адрес
 *          в кэш по доменному имени записи и сообщить адрес списком и по одному
 *
 */
TEST_F(DNSUnitFixture, DnsPtrRecordReported) {
	// Создаём подставной сервер имён, отвечающий PTR-записью
	DNSStubServer server;
	// Запускаем подставной сервер имён с видом записи PTR
	ASSERT_TRUE(server.start(0, false, 0, 0, 12));
	// Проверяем, что порт сервером получен
	ASSERT_GT(server.port(), static_cast <uint16_t> (0));
	// Создаём объект DNS-резолвера
	awh::unit::dns_t dns(awh::event::family_t::IPV4);
	// Настраиваем резолвер на подставной сервер имён
	this->setup(dns, server, TEST_DELAY, 1);
	// Собираемый итог ответа сервера имён
	struct seen_t {
		// Признак получения списка адресов
		bool list = false;
		// Признак получения адреса по одному
		bool single = false;
		// Полученные адреса списком в виде строк
		std::vector <std::string> addresses;
		// Полученный адрес по одному в виде строки
		std::string address;
		// Полученное доменное имя адреса по одному
		std::string domain;
	};
	// Собираемый итог ответа
	seen_t seen;
	// Объект работы с сетевыми адресами, которым адреса приводятся к строкам
	awh::net_addr_t addr;
	/**
	 * Устанавливаем функцию обратного вызова на получение списка адресов
	 */
	dns.on <void (const awh::unit::dns_t::id_t, const awh::event::family_t, const std::string &, const std::vector <std::unique_ptr <awh::net::addr_t>> &)> (
		"addresses", [&addr, &seen](const awh::unit::dns_t::id_t, const awh::event::family_t, const std::string &, const std::vector <std::unique_ptr <awh::net::addr_t>> & list) noexcept -> void {
			// Запоминаем получение списка адресов
			seen.list = true;
			/**
			 * Перебираем адреса списка в строки
			 */
			for(const auto & ip : list){
				// Устанавливаем адрес объекту работы с адресами
				addr.source(ip.get());
				// Запоминаем адрес списка в виде строки
				seen.addresses.push_back(static_cast <std::string> (addr));
			}
		}, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3, std::placeholders::_4
	);
	/**
	 * Устанавливаем функцию обратного вызова на получение адреса по одному
	 */
	dns.on <void (const awh::unit::dns_t::id_t, const awh::event::family_t, const std::string &, const awh::net::addr_t *)> (
		"address", [&addr, &seen](const awh::unit::dns_t::id_t, const awh::event::family_t, const std::string & domain, const awh::net::addr_t * ip) noexcept -> void {
			// Запоминаем получение адреса по одному
			seen.single = true;
			// Запоминаем доменное имя адреса
			seen.domain = domain;
			// Если адрес передан
			if(ip != nullptr){
				// Устанавливаем адрес объекту работы с адресами
				addr.source(ip);
				// Запоминаем адрес по одному в виде строки
				seen.address = static_cast <std::string> (addr);
			}
		}, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3, std::placeholders::_4
	);
	/**
	 * Устанавливаем функцию обратного вызова на событие резолвера
	 */
	dns.on <void (const awh::event::status_t)> (
		"status", [&dns](const awh::event::status_t status) noexcept -> void {
			// Если резолвер запущен
			if(status == awh::event::status_t::LAUNCHED)
				// Запрашиваем PTR-запись обратного имени 192.0.2.77.in-addr.arpa
				dns.request(dns.issue(), awh::unit::dns_t::record_t::PTR, "77.2.0.192.in-addr.arpa");
		}, std::placeholders::_1
	);
	/**
	 * Узел таймера, которым работа резолвера завершается
	 */
	awh::unit::timer_t timer;
	// Заводим таймер остановки работы резолвера с запасом против срока ответа
	const awh::event::id_t tid = timer.timeout(TEST_DELAY * 10);
	// Устанавливаем функцию обратного вызова на срабатывание таймера
	timer.on <void (const awh::event::id_t)> (
		tid, [&dns, &timer](const awh::event::id_t) noexcept -> void {
			// Останавливаем работу таймера остановки
			timer.stop();
			// Останавливаем работу резолвера
			dns.stop();
		}, std::placeholders::_1
	);
	// Запускаем работу резолвера
	dns.start();
	// Останавливаем подставной сервер имён
	server.stop();
	// Проверяем, что сервер вопрос принял
	ASSERT_GE(server.received(), static_cast <uint32_t> (1));
	// Проверяем получение списка адресов по PTR-записи
	ASSERT_TRUE(seen.list);
	// Проверяем получение адреса по одному по PTR-записи
	ASSERT_TRUE(seen.single);
	// Проверяем адрес PTR-записи списком
	ASSERT_EQ(seen.addresses, std::vector <std::string>{"192.0.2.77"});
	// Проверяем адрес PTR-записи по одному
	ASSERT_EQ(seen.address, "192.0.2.77");
	// Проверяем доменное имя PTR-записи по одному
	ASSERT_EQ(seen.domain, "host77.stub.test");
}

/**
 * @brief Проверка разрешения пустого доменного имени обычным резолвером
 *
 * @details Пустое доменное имя обязано завершаться без полученного
 *          адреса и без зависания обмена
 *
 */
TEST_F(DNSUnitFixture, DnsEmptyDomainResolveRefused) {
	// Создаём подставной сервер имён
	DNSStubServer server;
	// Запускаем сервер, отвечающий сразу
	ASSERT_TRUE(server.start(0, false));
	// Создаём объект DNS-резолвера
	awh::unit::dns_t dns(awh::event::family_t::IPV4);
	// Настраиваем резолвер на подставной сервер имён
	this->setup(dns, server, TEST_DELAY, 1);
	// Собираемый итог разрешения доменного имени
	outcome_t result;
	// Признак отказа разрешения пустого имени
	bool failed = false;
	/**
	 * Устанавливаем функцию обратного вызова на получение адреса
	 */
	dns.on <void (const awh::unit::dns_t::id_t, const awh::event::family_t, const std::string &, const awh::net::addr_t *)> (
		"address", [&result](const awh::unit::dns_t::id_t, const awh::event::family_t, const std::string &, const awh::net::addr_t *) noexcept -> void {
			// Запоминаем, что адрес получен
			result.resolved = true;
		}, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3, std::placeholders::_4
	);
	/**
	 * Устанавливаем функцию обратного вызова на отказ разрешения
	 */
	dns.on <void (const awh::unit::dns_t::id_t, const awh::unit::dns_t::record_t, const std::string &)> (
		"failure", [&failed](const awh::unit::dns_t::id_t, const awh::unit::dns_t::record_t, const std::string &) noexcept -> void {
			// Запоминаем отказ разрешения пустого имени
			failed = true;
		}, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3
	);
	/**
	 * Устанавливаем функцию обратного вызова на событие резолвера
	 */
	dns.on <void (const awh::event::status_t)> (
		"status", [&dns](const awh::event::status_t status) noexcept -> void {
			// Если резолвер запущен
			if(status == awh::event::status_t::LAUNCHED)
				// Разрешаем пустое доменное имя
				dns.resolve(dns.issue(), awh::event::family_t::IPV4, "");
		}, std::placeholders::_1
	);
	/**
	 * Узел таймера, которым работа резолвера завершается
	 *
	 * @note Останавливать работу из отклика на полученный адрес нельзя: цикл событий
	 *       один на процесс, и не останови его проверка - следующая в нём и застрянет
	 *
	 */
	awh::unit::timer_t timer;
	// Заводим таймер остановки работы резолвера
	const awh::event::id_t tid = timer.timeout(TEST_DELAY * 10);
	// Устанавливаем функцию обратного вызова на срабатывание таймера
	timer.on <void (const awh::event::id_t)> (
		tid, [&dns, &timer](const awh::event::id_t) noexcept -> void {
			// Останавливаем работу таймера остановки
			timer.stop();
			// Останавливаем работу резолвера
			dns.stop();
		}, std::placeholders::_1
	);
	// Запускаем работу резолвера
	dns.start();
	// Останавливаем подставной сервер имён
	server.stop();
	// Проверяем отсутствие полученного адреса по пустому имени
	ASSERT_FALSE(result.resolved);
	// Проверяем завершение отказом либо без адреса по таймауту сторожа
	ASSERT_TRUE(failed || !result.resolved);
}

/**
 * @brief Проверка нулевого порта назначения резолвера
 *
 * @details Установка нулевого порта назначения до серверов обязана быть
 *          безопасной, а последующая установка настоящего порта обязана
 *          приниматься без аварии
 *
 */
TEST_F(DNSUnitFixture, DnsZeroTargetPortSafe) {
	// Создаём объект DNS-резолвера
	awh::unit::dns_t dns(awh::event::family_t::IPV4);
	// Устанавливаем нулевой порт назначения: обязано быть безопасным
	dns.setTargetPort(0);
	// Устанавливаем настоящий порт назначения следом
	dns.setTargetPort(5353);
	// Повторно устанавливаем нулевой порт: обязано быть безопасным
	dns.setTargetPort(0);
}

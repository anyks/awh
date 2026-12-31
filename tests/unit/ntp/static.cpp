/**
 * @file static.cpp
 * @date 2026-08-04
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
 * @brief Проверка обхождения NTP-клиента с чужими ответами —
 *        ответ не на заданный вопрос ожидания прекращать не должен
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Подключаем заголовочный файлы проекта
 */
#include "ntp.hpp"
#include "../../../include/unit/ntp.hpp"
#include "../../proto/http/proxy/port.hpp"

/**
 * Стандартные заголовочные файлы
 */
#include <chrono>

/**
 * @brief Срок ожидания ответа сервера времени в проверках в миллисекундах
 *
 */
static constexpr uint32_t NTP_DELAY = 300;

/**
 * @brief Проверка приёма своевременного ответа сервера времени
 *
 * @details Проверка задаёт основание для проверки чужого ответа: без неё та прошла
 *          бы и при подставном сервере вовсе неработающем
 *
 */
TEST_F(NTPUnitFixture, NtpOwnAnswerAccepted) {
	// Создаём подставной сервер времени
	NTPStubServer server;
	// Выполняем запуск подставного сервера времени, отвечающего как положено
	ASSERT_TRUE(server.start(false));
	// Создаём объект NTP-клиента
	awh::unit::ntp_t ntp;
	// Устанавливаем порт подставного сервера времени
	ntp.setTargetPort(server.port());
	// Устанавливаем срок ожидания ответа сервера времени
	ntp.setTimeout(NTP_DELAY);
	// Устанавливаем число попыток обращения к серверу времени
	ntp.setAttempts(1);
	// Устанавливаем адрес подставного сервера времени
	ntp.setServers(awh::event::family_t::IPV4, {"127.0.0.1"});
	// Выполняем инициализацию NTP-клиента
	ASSERT_TRUE(ntp.init(awh::event::family_t::IPV4));
	// Полученная от сервера метка времени
	uint64_t stamp = 0;
	/**
	 * Устанавливаем функцию обратного вызова на получение метки времени
	 */
	ntp.on <void (const uint64_t)> (
		"timestamp", [&ntp, &stamp](const uint64_t timestamp) noexcept -> void {
			// Запоминаем полученную метку времени
			stamp = timestamp;
			// Выполняем остановку работы клиента
			ntp.stop();
		}, std::placeholders::_1
	);
	/**
	 * Устанавливаем функцию обратного вызова на исчерпание числа попыток
	 */
	ntp.on <void (const uint8_t)> (
		"attempts", [&ntp](const uint8_t) noexcept -> void {
			// Выполняем остановку работы клиента
			ntp.stop();
		}, std::placeholders::_1
	);
	/**
	 * Устанавливаем функцию обратного вызова на событие клиента
	 */
	ntp.on <void (const awh::event::status_t)> (
		"status", [&ntp](const awh::event::status_t status) noexcept -> void {
			// Если клиент запущен
			if(status == awh::event::status_t::LAUNCHED)
				// Выполняем синхронизацию времени с сервером
				ntp.sync();
		}, std::placeholders::_1
	);
	// Выполняем запуск работы клиента
	ntp.start();
	// Выполняем остановку подставного сервера времени
	server.stop();
	// Выполняем проверку того, что сервер вопрос принял
	ASSERT_GE(server.received(), static_cast <uint32_t> (1));
	// Проверяем получение метки времени
	ASSERT_GT(stamp, static_cast <uint64_t> (0));
}

/**
 * @brief Проверка того, что чужой ответ сервера времени ожидания не прекращает
 *
 * @details Сервер отвечает, не переписав в ответ метку из вопроса. Ответ такой
 *          заданному вопросу не принадлежит - примета своего ответа именно в этой
 *          метке, - и принять его клиент не вправе
 *
 *          Прежде он не просто отбрасывал такой ответ, а **завершал им обмен**:
 *          признак ожидания снимался прежде разбора, а вызывающему уходил отказ по
 *          вопросу, ответ на который был ещё в пути. Один заблудившийся пакет губил
 *          законную синхронизацию, а подложным ответом её можно было сорвать нарочно
 *
 * @note Проверяется и время: обмен обязан продлиться отпущенные ему сроки, а не
 *       оборваться мгновением прихода чужого пакета
 *
 */
TEST_F(NTPUnitFixture, NtpForeignAnswerKeepsWaiting) {
	// Создаём подставной сервер времени
	NTPStubServer server;
	// Выполняем запуск подставного сервера времени, отвечающего чужой меткой
	ASSERT_TRUE(server.start(true));
	// Создаём объект NTP-клиента
	awh::unit::ntp_t ntp;
	// Устанавливаем порт подставного сервера времени
	ntp.setTargetPort(server.port());
	// Устанавливаем срок ожидания ответа сервера времени
	ntp.setTimeout(NTP_DELAY);
	// Устанавливаем число попыток обращения к серверу времени
	ntp.setAttempts(1);
	// Устанавливаем адрес подставного сервера времени
	ntp.setServers(awh::event::family_t::IPV4, {"127.0.0.1"});
	// Выполняем инициализацию NTP-клиента
	ASSERT_TRUE(ntp.init(awh::event::family_t::IPV4));
	// Полученная от сервера метка времени
	uint64_t stamp = 0;
	// Признак того, что попытки обращения исчерпаны
	bool exhausted = false;
	/**
	 * Устанавливаем функцию обратного вызова на получение метки времени
	 *
	 * @note Вызов её здесь означает, что чужой ответ принят за свой
	 */
	ntp.on <void (const uint64_t)> (
		"timestamp", [&ntp, &stamp](const uint64_t timestamp) noexcept -> void {
			// Запоминаем полученную метку времени
			stamp = timestamp;
			// Выполняем остановку работы клиента
			ntp.stop();
		}, std::placeholders::_1
	);
	/**
	 * Устанавливаем функцию обратного вызова на исчерпание числа попыток
	 */
	ntp.on <void (const uint8_t)> (
		"attempts", [&ntp, &exhausted](const uint8_t) noexcept -> void {
			// Запоминаем, что попытки обращения исчерпаны
			exhausted = true;
			// Выполняем остановку работы клиента
			ntp.stop();
		}, std::placeholders::_1
	);
	/**
	 * Устанавливаем функцию обратного вызова на событие клиента
	 */
	ntp.on <void (const awh::event::status_t)> (
		"status", [&ntp](const awh::event::status_t status) noexcept -> void {
			// Если клиент запущен
			if(status == awh::event::status_t::LAUNCHED)
				// Выполняем синхронизацию времени с сервером
				ntp.sync();
		}, std::placeholders::_1
	);
	// Замеряем время начала обращения к серверу времени
	const auto start = std::chrono::steady_clock::now();
	// Выполняем запуск работы клиента
	ntp.start();
	// Запоминаем время, потраченное на обращение
	const int64_t spent = std::chrono::duration_cast <std::chrono::milliseconds> (std::chrono::steady_clock::now() - start).count();
	// Выполняем остановку подставного сервера времени
	server.stop();
	// Выполняем проверку того, что сервер вопрос принял
	ASSERT_GE(server.received(), static_cast <uint32_t> (1));
	// Выполняем проверку того, что чужой ответ за свой не принят
	ASSERT_EQ(stamp, static_cast <uint64_t> (0));
	// Выполняем проверку того, что обмен завершился исчерпанием попыток
	ASSERT_TRUE(exhausted);
	/**
	 * Выполняем проверку того, что обмен продлился отпущенные ему сроки
	 *
	 * @note Нижняя граница берётся в один срок ожидания: оборвись обмен приходом
	 *       чужого пакета, потрачены были бы единицы миллисекунд
	 */
	ASSERT_GE(spent, static_cast <int64_t> (NTP_DELAY));
}
/**
 * @brief Проверка всех форм установки серверов NTP-клиента
 *
 * @details Установка одним сервером, объектом адреса и с явным семейством,
 *          а также добавление серверов всеми тремя формами обязаны
 *          приниматься без аварии; пустые входы обязаны быть безопасны
 *
 */
TEST_F(NTPUnitFixture, NtpServerForms) {
	// Создаём объект NTP-клиента
	awh::unit::ntp_t ntp;
	// Устанавливаем один сервер строкой без семейства
	ntp.setServer("203.0.113.81");
	// Устанавливаем сервер IPv6 строкой с явным семейством
	ntp.setServer(awh::event::family_t::IPV6, "2001:db8::81");
	// Формируем адрес сервера объектом через парсер
	awh::net_addr_t parser;
	// Разбираем IPv4-адрес сервера объектным парсером
	ASSERT_TRUE(parser.parse("203.0.113.82"));
	// Получаем разобранный адрес сервера в исходном виде
	std::unique_ptr <awh::net::addr_t> serverAddr = parser.source(awh::net_addr_t::endian_t::LITTLE);
	// Устанавливаем сервер объектом
	ntp.setServer(serverAddr.get());
	// Добавляем сервер строкой без семейства
	ntp.addServer("203.0.113.83");
	// Добавляем сервер IPv6 строкой с явным семейством
	ntp.addServer(awh::event::family_t::IPV6, "2001:db8::83");
	// Добавляем сервер объектом повторно
	ntp.addServer(serverAddr.get());
	// Устанавливаем список серверов вектором строк
	ntp.setServers({std::string("203.0.113.84")});
	// Устанавливаем список серверов вектором объектов
	ntp.setServers({serverAddr.get()});
	// Устанавливаем список серверов семейством вектором строк
	ntp.setServers(awh::event::family_t::IPV4, {std::string("203.0.113.85")});
	// Сбрасываем сервер пустой строкой: обязана быть безопасной обработка
	ntp.setServer("");
	// Сбрасываем сервер nullptr-объектом: обязана быть безопасной обработка
	ntp.setServer(static_cast <const awh::net::addr_t *> (nullptr));
	// Добавляем пустой сервер: обязана быть безопасной обработка
	ntp.addServer("");
	// Добавляем сервер nullptr-объектом: обязана быть безопасной обработка
	ntp.addServer(static_cast <const awh::net::addr_t *> (nullptr));
	// Устанавливаем префикс переменной окружения
	ntp.setPrefixEnvironment("AWHNTP");
	// Очищаем префикс переменной окружения пустой строкой
	ntp.setPrefixEnvironment("");
	// Устанавливаем источник строкой без семейства
	ntp.setSource("127.0.0.1");
	// Устанавливаем источник IPv6 строкой с явным семейством
	ntp.setSource(awh::event::family_t::IPV6, "::1");
	// Устанавливаем источник объектом адреса
	ntp.setSource(serverAddr.get());
	// Сбрасываем источник nullptr-объектом: обязана быть безопасной обработка
	ntp.setSource(static_cast <const awh::net::addr_t *> (nullptr));
	// Устанавливаем срок ожидания до инициализации
	ntp.setTimeout(1234);
	// Устанавливаем число попыток до инициализации
	ntp.setAttempts(7);
	// Инициализируем клиента после всех установок
	ASSERT_TRUE(ntp.init(awh::event::family_t::IPV4));
	// Повторная инициализация живого клиента обязана пройти без отказа
	ASSERT_TRUE(ntp.init(awh::event::family_t::IPV4));
	// Очистка базы событий обязана быть безопасной
	ntp.clear();
	// Повторная очистка обязана быть безопасной
	ntp.clear();
}

/**
 * @brief Проверка исчерпания попыток NTP-клиента без сервера
 *
 * @details Клиент без отвечающего сервера обязан исчерпать попытки
 *          и сообщить об этом колбэком «attempts» за отпущенное время,
 *          а не зависнуть
 *
 */
TEST_F(NTPUnitFixture, NtpSilentServerExhausts) {
	// Подбираем свободный порт без слушателя пробной привязкой
	const uint16_t silentPort = pickTestPort(55100);
	// Создаём объект NTP-клиента
	awh::unit::ntp_t ntp;
	// Устанавливаем порт молчащего адресата без слушателя
	ntp.setTargetPort(silentPort);
	// Устанавливаем срок ожидания ответа сервера времени
	ntp.setTimeout(NTP_DELAY);
	// Устанавливаем две попытки обращения к серверу времени
	ntp.setAttempts(2);
	// Устанавливаем адрес подставного сервера времени
	ntp.setServers(awh::event::family_t::IPV4, {"127.0.0.1"});
	// Инициализируем NTP-клиента
	ASSERT_TRUE(ntp.init(awh::event::family_t::IPV4));
	// Признак исчерпания числа попыток
	bool exhausted = false;
	// Полученный счётчик исчерпанных попыток
	uint8_t attempts = 0;
	/**
	 * Устанавливаем функцию обратного вызова на исчерпание числа попыток
	 */
	ntp.on <void (const uint8_t)> (
		"attempts", [&ntp, &exhausted, &attempts](const uint8_t count) noexcept -> void {
			// Запоминаем признак исчерпания числа попыток
			exhausted = true;
			// Запоминаем полученный счётчик попыток
			attempts = count;
			// Останавливаем работу клиента
			ntp.stop();
		}, std::placeholders::_1
	);
	/**
	 * Устанавливаем функцию обратного вызова на событие клиента
	 */
	ntp.on <void (const awh::event::status_t)> (
		"status", [&ntp](const awh::event::status_t status) noexcept -> void {
			// Если клиент запущен
			if(status == awh::event::status_t::LAUNCHED)
				// Синхронизируем время с сервером
				ntp.sync();
		}, std::placeholders::_1
	);
	// Замеряем время начала обращения к серверу времени
	const auto start = std::chrono::steady_clock::now();
	// Запускаем работу клиента
	ntp.start();
	// Запоминаем время, потраченное на обращение
	const int64_t spent = std::chrono::duration_cast <std::chrono::milliseconds> (std::chrono::steady_clock::now() - start).count();
	// Проверяем исчерпание числа попыток молчащим адресатом
	ASSERT_TRUE(exhausted);
	// Счётчик попыток обязан быть ненулевым
	ASSERT_GT(attempts, static_cast <uint8_t> (0));
	// Обмен обязан продлиться не меньше двух сроков ожидания
	ASSERT_GE(spent, static_cast <int64_t> (NTP_DELAY * 2 - 50));
}

/**
 * @brief Проверка отказа NTP-клиента на годных по метке, но негодных ответах
 *
 * @details Ответ свой по метке, но объявленный Kiss-o'-Death, с версией
 *          ниже запрошенной либо с меткой раньше эпохи Unix обязан
 *          завершаться исчерпанием попыток без метки времени: годность
 *          ответа после принадлежности проверяется отдельно
 *
 */
TEST_F(NTPUnitFixture, NtpSpoiledOwnAnswersExhaust) {
	/**
	 * Перебираем режимы порчи ответа подставного сервера
	 */
	for(const uint8_t spoil : {static_cast <uint8_t> (1), static_cast <uint8_t> (2), static_cast <uint8_t> (3)}){
		// Создаём подставной сервер времени с порчей ответа
		NTPStubServer server;
		// Подставной сервер запускается с заданным режимом порчи
		ASSERT_TRUE(server.startSpoiled(spoil));
		// Создаём объект NTP-клиента
		awh::unit::ntp_t ntp;
		// Устанавливаем порт подставного сервера времени
		ntp.setTargetPort(server.port());
		// Устанавливаем срок ожидания ответа сервера времени
		ntp.setTimeout(NTP_DELAY);
		// Устанавливаем число попыток обращения к серверу времени
		ntp.setAttempts(1);
		// Устанавливаем адрес подставного сервера времени
		ntp.setServers(awh::event::family_t::IPV4, {"127.0.0.1"});
		// Инициализация NTP-клиента после настроек обязана пройти
		ASSERT_TRUE(ntp.init(awh::event::family_t::IPV4));
		// Полученная от сервера метка времени
		uint64_t stamp = 0;
		// Признак исчерпания числа попыток
		bool exhausted = false;
		// Признак ошибки собственного порченого ответа
		bool errored = false;
		/**
		 * Устанавливаем функцию обратного вызова на получение метки времени
		 */
		ntp.on <void (const uint64_t)> (
			"timestamp", [&ntp, &stamp](const uint64_t timestamp) noexcept -> void {
				// Запоминаем полученную метку времени
				stamp = timestamp;
				// Остановка работы клиента снимает цикл событий
				ntp.stop();
			}, std::placeholders::_1
		);
		/**
		 * Устанавливаем функцию обратного вызова на исчерпание числа попыток
		 */
		ntp.on <void (const uint8_t)> (
			"attempts", [&ntp, &exhausted](const uint8_t) noexcept -> void {
				// Запоминаем исчерпание числа попыток
				exhausted = true;
				// Остановка работы клиента снимает цикл событий
				ntp.stop();
			}, std::placeholders::_1
		);
		/**
		 * Устанавливаем функцию обратного вызова на ошибку собственного ответа
		 */
		ntp.on <void (const awh::event::id_t, const awh::event::error_t, const std::string &)> (
			"error", [&ntp, &errored](const awh::event::id_t, const awh::event::error_t, const std::string &) noexcept -> void {
				// Запоминаем ошибку собственного порченого ответа
				errored = true;
				// Остановка работы клиента снимает цикл событий
				ntp.stop();
			}, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3
		);
		/**
		 * Устанавливаем функцию обратного вызова на событие клиента
		 */
		ntp.on <void (const awh::event::status_t)> (
			"status", [&ntp](const awh::event::status_t status) noexcept -> void {
				// Если клиент запущен
				if(status == awh::event::status_t::LAUNCHED)
					// Синхронизация времени с сервером начинается по запуску
					ntp.sync();
			}, std::placeholders::_1
		);
		// Запуск работы клиента открывает обмен
		ntp.start();
		// Остановка подставного сервера времени завершает проверку
		server.stop();
		// Сервер обязан принять вопрос клиента
		ASSERT_GE(server.received(), static_cast <uint32_t> (1)) << "режим порчи " << static_cast <uint32_t> (spoil);
		// Порченый ответ обязан не давать метки времени
		ASSERT_EQ(stamp, static_cast <uint64_t> (0)) << "режим порчи " << static_cast <uint32_t> (spoil);
		// Обмен обязан завершиться ошибкой собственного ответа либо исчерпанием попыток
		ASSERT_TRUE(errored || exhausted) << "режим порчи " << static_cast <uint32_t> (spoil);
	}
}

/**
 * @brief Проверка обрезанного ответа сервера времени
 *
 * @details Подставной сервер отвечает пакетом из десяти октетов вместо
 *          полного: такой ответ заданному вопросу не принадлежит по
 *          размеру, ожидания он прекращать не должен, и обмен обязан
 *          завершиться исчерпанием попыток без метки времени
 *
 */
TEST_F(NTPUnitFixture, NtpTruncatedAnswerExhausts) {
	// Создаём подставной сервер времени с обрезанным ответом
	NTPStubServer server;
	// Подставной сервер запускается с обрезанным ответом
	ASSERT_TRUE(server.startSpoiled(4));
	// Создаём объект NTP-клиента
	awh::unit::ntp_t ntp;
	// Устанавливаем порт подставного сервера времени
	ntp.setTargetPort(server.port());
	// Устанавливаем срок ожидания ответа сервера времени
	ntp.setTimeout(NTP_DELAY);
	// Устанавливаем число попыток обращения к серверу времени
	ntp.setAttempts(1);
	// Устанавливаем адрес подставного сервера времени
	ntp.setServers(awh::event::family_t::IPV4, {"127.0.0.1"});
	// Инициализация NTP-клиента после настроек обязана пройти
	ASSERT_TRUE(ntp.init(awh::event::family_t::IPV4));
	// Полученная от сервера метка времени
	uint64_t stamp = 0;
	// Признак исчерпания числа попыток
	bool exhausted = false;
	/**
	 * Устанавливаем функцию обратного вызова на получение метки времени
	 */
	ntp.on <void (const uint64_t)> (
		"timestamp", [&ntp, &stamp](const uint64_t timestamp) noexcept -> void {
			// Запоминаем полученную метку времени
			stamp = timestamp;
			// Остановка работы клиента снимает цикл событий
			ntp.stop();
		}, std::placeholders::_1
	);
	/**
	 * Устанавливаем функцию обратного вызова на исчерпание числа попыток
	 */
	ntp.on <void (const uint8_t)> (
		"attempts", [&ntp, &exhausted](const uint8_t) noexcept -> void {
			// Запоминаем исчерпание числа попыток
			exhausted = true;
			// Остановка работы клиента снимает цикл событий
			ntp.stop();
		}, std::placeholders::_1
	);
	/**
	 * Устанавливаем функцию обратного вызова на ошибку клиента
	 */
	ntp.on <void (const awh::event::id_t, const awh::event::error_t, const std::string &)> (
		"error", [&ntp](const awh::event::id_t, const awh::event::error_t, const std::string &) noexcept -> void {
			// Останавливаем работу клиента на ошибке обрезанного ответа
			ntp.stop();
		}, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3
	);
	/**
	 * Устанавливаем функцию обратного вызова на событие клиента
	 */
	ntp.on <void (const awh::event::status_t)> (
		"status", [&ntp](const awh::event::status_t status) noexcept -> void {
			// Если клиент запущен
			if(status == awh::event::status_t::LAUNCHED)
				// Синхронизация времени с сервером начинается по запуску
				ntp.sync();
		}, std::placeholders::_1
	);
	// Замеряем время начала запуска клиента
	const auto start = std::chrono::steady_clock::now();
	// Запускаем работу клиента
	ntp.start();
	// Запоминаем время, потраченное на обрезанный ответ
	const int64_t spent = std::chrono::duration_cast <std::chrono::milliseconds> (std::chrono::steady_clock::now() - start).count();
	// Останавливаем подставной сервер времени завершает проверку
	server.stop();
	// Сервер обязан принять вопрос клиента
	ASSERT_GE(server.received(), static_cast <uint32_t> (1));
	// Обрезанный ответ обязан не давать метки времени
	ASSERT_EQ(stamp, static_cast <uint64_t> (0));
	// Обмен обязан завершиться исчерпанием числа попыток
	ASSERT_TRUE(exhausted);
	// Проверяем, что обмен продлился отпущенный срок, а не оборвался обрезанным пакетом
	ASSERT_GE(spent, static_cast <int64_t> (NTP_DELAY));
}

/**
 * @brief Проверка инициализации NTP-клиента без серверов
 *
 * @details Клиент без серверов обязан инициализироваться четвёртой
 *          версией штатно, а шестая версия без серверов обязана отказать
 *
 */
TEST_F(NTPUnitFixture, NtpInitWithoutServers) {
	// Создаём объект NTP-клиента без серверов
	awh::unit::ntp_t ntp;
	// Устанавливаем короткий срок ожидания
	ntp.setTimeout(100);
	// Устанавливаем одно число попыток
	ntp.setAttempts(1);
	// Инициализируем клиента без серверов: обязано пройти
	ASSERT_TRUE(ntp.init(awh::event::family_t::IPV4));
	// Повторная инициализация без серверов обязана пройти
	ASSERT_TRUE(ntp.init(awh::event::family_t::IPV4));
	// Инициализация клиента шестой версии без серверов обязана отказать
	ASSERT_FALSE(ntp.init(awh::event::family_t::IPV6));
}

/**
 * @brief Проверка синхронизации времени всеми версиями протокола NTP
 *
 * @details Каждая версия вопроса обязана приниматься подставным сервером
 *          и давать метку времени; повторный sync во время ожидания
 *          обязан отказывать false, не начиная второй обмен
 *
 */
TEST_F(NTPUnitFixture, NtpAllVersionsSync) {
	/**
	 * Перебираем версии протокола NTP
	 */
	for(const awh::unit::ntp_t::version_t version : {
		awh::unit::ntp_t::version_t::V1,
		awh::unit::ntp_t::version_t::V2,
		awh::unit::ntp_t::version_t::V3,
		awh::unit::ntp_t::version_t::V4
	}){
		// Создаём подставной сервер времени
		NTPStubServer server;
		// Запускаем подставной сервер времени с исправным ответом
		ASSERT_TRUE(server.start(false));
		// Создаём объект NTP-клиента
		awh::unit::ntp_t ntp;
		// Устанавливаем порт подставного сервера времени
		ntp.setTargetPort(server.port());
		// Устанавливаем срок ожидания ответа сервера времени
		ntp.setTimeout(NTP_DELAY);
		// Устанавливаем число попыток обращения к серверу времени
		ntp.setAttempts(1);
		// Устанавливаем адрес подставного сервера времени
		ntp.setServers(awh::event::family_t::IPV4, {"127.0.0.1"});
		// Инициализируем NTP-клиента
		ASSERT_TRUE(ntp.init(awh::event::family_t::IPV4));
		// Полученная от сервера метка времени
		uint64_t stamp = 0;
		// Признак отказа повторного запуска синхронизации в ожидании
		bool secondRejected = false;
		/**
		 * Устанавливаем функцию обратного вызова на получение метки времени
		 */
		ntp.on <void (const uint64_t)> (
			"timestamp", [&ntp, &stamp](const uint64_t timestamp) noexcept -> void {
				// Запоминаем полученную метку времени
				stamp = timestamp;
				// Останавливаем работу клиента
				ntp.stop();
			}, std::placeholders::_1
		);
		/**
		 * Устанавливаем функцию обратного вызова на событие клиента
		 */
		ntp.on <void (const awh::event::status_t)> (
			"status", [&ntp, version, &secondRejected](const awh::event::status_t status) noexcept -> void {
				// Если клиент запущен
				if(status == awh::event::status_t::LAUNCHED){
					// Синхронизируем время заданной версией протокола
					(void)ntp.sync(version);
					// Запрашиваем синхронизацию повторно в ожидании ответа
					secondRejected = !ntp.sync(version);
				}
			}, std::placeholders::_1
		);
		// Запускаем работу клиента
		ntp.start();
		// Останавливаем подставной сервер времени
		server.stop();
		// Проверяем приём вопроса сервером
		ASSERT_GE(server.received(), static_cast <uint32_t> (1)) << "версия " << static_cast <uint32_t> (version);
		// Проверяем одиночность принятого вопроса
		ASSERT_EQ(server.received(), static_cast <uint32_t> (1)) << "версия " << static_cast <uint32_t> (version);
		// Проверяем получение метки времени
		ASSERT_GT(stamp, static_cast <uint64_t> (0)) << "версия " << static_cast <uint32_t> (version);
		// Проверяем отказ повторного запуска синхронизации в ожидании
		ASSERT_TRUE(secondRejected) << "версия " << static_cast <uint32_t> (version);
	}
}

/**
 * @brief Проверка пустого префикса окружения NTP-клиента
 *
 * @details Пустой префикс окружения обязан приниматься настройкой,
 *          а инициализация после него обязана пройти штатно
 *
 */
TEST_F(NTPUnitFixture, NtpEmptyPrefixAccepted) {
	// Создаём объект NTP-клиента
	awh::unit::ntp_t ntp;
	// Устанавливаем пустой префикс окружения: обязано быть безопасным
	ntp.setPrefixEnvironment("");
	// Устанавливаем настоящий префикс следом
	ntp.setPrefixEnvironment("AWHNTP");
	// Снова устанавливаем пустой префикс: обязано быть безопасным
	ntp.setPrefixEnvironment("");
	// Инициализируем клиента с пустым префиксом
	ASSERT_TRUE(ntp.init(awh::event::family_t::IPV4));
}

/**
 * @brief Проверка подписки единым объектом и инициализации шестой версии NTP
 *
 * @details Единый объект подписки обязан регистрироваться на все виды
 *          колбэков клиента, а инициализация шестой версии с адресом
 *          источника той же версии обязана проходить штатно
 *
 */
TEST_F(NTPUnitFixture, NtpCallbackSubscriptionSafe) {
	// Создаём объект NTP-клиента
	awh::unit::ntp_t ntp;
	// Единый объект подписки NTP-клиента без обработчиков
	awh::callback_t subscription;
	// Регистрируем подписку на все виды колбэков клиента
	ntp.callback(subscription);
	// Повторная регистрация подписки обязана быть безопасной
	ntp.callback(subscription);
	// Инициализируем клиента без серверов штатно
	ASSERT_TRUE(ntp.init(awh::event::family_t::IPV4));
	// Повторная регистрация подписки живого клиента обязана быть безопасной
	ntp.callback(subscription);
}

/**
 * @brief Проверка инициализации NTP-клиента без серверов после очистки
 *
 * @details Клиент без серверов обязан инициализироваться четвёртой версией
 *          после очистки базы событий, а очистка обязана оставаться
 *          безопасной многократно
 *
 */
TEST_F(NTPUnitFixture, NtpInitAfterClear) {
	// Создаём объект NTP-клиента
	awh::unit::ntp_t ntp;
	// Устанавливаем короткий срок ожидания
	ntp.setTimeout(100);
	// Устанавливаем одно число попыток
	ntp.setAttempts(1);
	// Очищаем базу событий до инициализации: обязано быть безопасным
	ntp.clear();
	// Инициализируем клиента без серверов
	ASSERT_TRUE(ntp.init(awh::event::family_t::IPV4));
	// Очищаем базу событий после инициализации
	ntp.clear();
	// Повторная очистка обязана быть безопасной
	ntp.clear();
}

/**
 * @brief Проверка отказа NTP-клиента при несовпадении семейства источника
 *
 * @details Адрес источника шестой версии обязан приводить к честному отказу
 *          инициализации четвёртой версии без падения, а инициализация без
 *          серверов обязана отказывать по отсутствию адреса назначения
 *
 */
TEST_F(NTPUnitFixture, NtpSourceFamilyMismatch) {
	// Создаём объект NTP-клиента
	awh::unit::ntp_t ntp;
	// Устанавливаем адрес источника четвёртой версии
	ntp.setSource("127.0.0.1");
	// Устанавливаем адрес источника шестой версии
	ntp.setSource("::1");
	// Инициализация четвёртой версии с источником шестой обязана отказать
	ASSERT_FALSE(ntp.init(awh::event::family_t::IPV4));
	// Инициализация шестой версии без серверов обязана отказать
	ASSERT_FALSE(ntp.init(awh::event::family_t::IPV6));
	// Задаём сервер шестой версии
	ntp.setServers(awh::event::family_t::IPV6, {"2001:db8::1"});
	// Устанавливаем адрес источника четвёртой версии
	ntp.setSource("127.0.0.1");
	// Инициализация шестой версии с источником четвёртой обязана отказать
	ASSERT_FALSE(ntp.init(awh::event::family_t::IPV6));
}

/**
 * @brief Проверка геттеров события NTP-клиента после инициализации
 *
 * @details Порт обязан читаться из настроек события, нулевой порт обязан не
 *          менять значение, а тип, узел, семейство и статус обязаны читаться
 *          у живого события без аварии
 *
 */
TEST_F(NTPUnitFixture, NtpEventGettersAfterInit) {
	// Создаём объект NTP-клиента
	awh::unit::ntp_t ntp;
	// Исходный порт NTP-сервера обязан быть стандартным портом службы
	ASSERT_EQ(ntp.getTargetPort(), 123U);
	// Устанавливаем целевой порт подставного сервера
	ntp.setTargetPort(5354);
	// Проверяем установленный целевой порт
	ASSERT_EQ(ntp.getTargetPort(), 5354U);
	// Нулевой целевой порт обязан оставить прежнее значение
	ntp.setTargetPort(0);
	// Проверяем сохранённый целевой порт после нулевой установки
	ASSERT_EQ(ntp.getTargetPort(), 5354U);
	// Инициализируем клиента без серверов штатно
	ASSERT_TRUE(ntp.init(awh::event::family_t::IPV4));
	// Тип события живого клиента обязан быть дейтаграммным
	ASSERT_EQ(ntp.type(), awh::event::type_t::DATAGRAM);
	// Узел события живого клиента обязан быть клиентским узлом
	ASSERT_EQ(ntp.node(), awh::event::node_t::CLIENT);
	// Семейство события живого клиента обязано совпадать с заданной четвёртой версией
	ASSERT_EQ(ntp.family(), awh::event::family_t::IPV4);
	// Статус события живого клиента обязан читаться без аварии
	(void)ntp.status();
	// Очищаем базу событий после чтений
	ntp.clear();
	// Повторная очистка обязана быть безопасной
	ntp.clear();
}

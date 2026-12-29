/**
 * @file ntp.hpp
 * @date 2026-12-28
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
 * @brief Заголовочный файл тестовой фикстуры NTP-клиента —
 *        подставной сервер времени и ожидание итога синхронизации
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Экранируем повторную инициализацию модуля
 */
#pragma once

/**
 * Подключаем общие заголовки тестов
 */
#include "../../main.hpp"

/**
 * Стандартные заголовочные файлы
 */
#include <atomic>
#include <thread>
#include <vector>
#include <string>
#include <cstdint>

/**
 * Подключаем заголовочный файл модуля NTP
 */
#include "../../../include/unit/ntp.hpp"

/**
 * @brief Подставной сервер времени для проверки NTP-клиента
 *
 * @details Отвечает на вопросы сам, своей нитью. Примета своего ответа у NTP —
 *          переписанная в ответ метка отправки из вопроса, и портится в
 *          подставном ответе именно она
 *
 */
class NTPStubServer {
	private:
		// Дескриптор дейтаграммного сокета сервера
		int32_t _fd;
		// Порт, на котором сервер принимает вопросы
		uint16_t _port;
	private:
		// Признак того, что метку вопроса в ответ переписывать не следует
		bool _foreign;
	private:
		// Режим порчи ответа: Kiss-o'-Death, версия ниже запрошенной, прежняя эпоха, обрезанный пакет
		uint8_t _spoil;
	private:
		// Признак работы нити сервера
		std::atomic <bool> _running;
		// Число принятых сервером вопросов
		std::atomic <uint32_t> _received;
	private:
		// Нить, которой ведётся приём вопросов
		std::thread _thread;
	private:
		/**
		 * @brief Метод приёма вопросов и выдачи ответов
		 *
		 */
		void run() noexcept;
	public:
		/**
		 * @brief Метод получения порта, на котором сервер принимает вопросы
		 *
		 * @return порт сервера
		 *
		 */
		uint16_t port() const noexcept;
		/**
		 * @brief Метод получения числа принятых сервером вопросов
		 *
		 * @return число принятых вопросов
		 *
		 */
		uint32_t received() const noexcept;
	public:
		/**
		 * @brief Метод запуска сервера
		 *
		 * @param foreign признак того, что метку вопроса в ответ переписывать не следует
		 * @return        результат запуска сервера
		 *
		 */
		bool start(const bool foreign) noexcept;
		/**
		 * @brief Метод запуска сервера с порчей ответа
		 *
		 * @param spoil режим порчи ответа: 1 - Kiss-o'-Death (страта нуль),
		 *              2 - версия ответа ниже запрошенной,
		 *              3 - метка передачи раньше эпохи Unix,
		 *              4 - ответ обрезан до десяти октетов
		 * @return        результат запуска сервера
		 *
		 */
		bool startSpoiled(const uint8_t spoil) noexcept;
		/**
		 * @brief Метод остановки сервера
		 *
		 */
		void stop() noexcept;
	public:
		/**
		 * @brief Конструктор класса "NTPStubServer"
		 *
		 */
		NTPStubServer() noexcept;
		/**
		 * @brief Деструктор класса "NTPStubServer"
		 *
		 */
		~NTPStubServer() noexcept;
};

/**
 * @brief Класс фикстуры для проверок NTP-клиента
 *
 * @details NTP-клиент ведёт обмен циклом базы событий, и цикл этот один
 *          на процесс: запускает его тот, кто первым позвал `start()`,
 *          а останавливает он же. Оттого каждая проверка обязана цикл
 *          остановить - иначе следующая в нём и застрянет
 *
 */
class NTPUnitFixture : public testing::Test {
	public:
		/**
		 * @brief Метод настройки тестового окружения
		 *
		 */
		void SetUp() override;
		/**
		 * @brief Метод очистки тестового окружения
		 *
		 */
		void TearDown() override;
};

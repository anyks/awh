/**
 * @file static.cpp
 * @date 2025-12-14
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
 * @brief Статические тесты модуля партнёрских сокетов — проверка получения и установки
 *        предела файловых дескрипторов
 *
 * @copyright Copyright © 2025
 *
 */

/**
 * Подключаем заголовочный файлы проекта
 */
#include "fds.hpp"

/**
 * @brief Тест набора сетевых тестов
 *
 */
TEST_F(FdsFixture, FdsSuiteTest){
	// Получаем лимит файловых дескрипторов
	auto limits = awh::fds::limit();
	// Проверяем, что лимит файловых дескрипторов получен
	ASSERT_TRUE(limits.first > 0);
	ASSERT_TRUE(limits.second >= limits.first);
	// Пытаемся установить лимит файловых дескрипторов на текущее значение
	bool result = awh::fds::limit(limits.second);
	// Проверяем, что лимит файловых дескрипторов установлен
	ASSERT_TRUE(result);
	// Записываем в лог справку по файловым дескрипторам
	awh::fds::help(limits.first, limits.second);
}

/**
 * @brief Тест оценки лимита одновременно открытых сокетов
 *
 * @details На POSIX оценка ограничена мягким пределом файловых дескрипторов
 *          и верхним пределом пробинга: с малым пределом оценка обязана быть
 *          не выше него, а верхний предел обязан вернуться как задан
 *
 */
TEST_F(FdsFixture, SocketsEstimateRespectsProbingCap){
	// Запрашиваем оценку с малым верхним пределом пробинга
	const auto capped = awh::fds::sockets(8);
	// Проверяем, что оценка не превышает верхний предел пробинга
	ASSERT_LE(capped.first, 8u);
	// Проверяем, что верхний предел пробинга возвращён как задан
	ASSERT_EQ(capped.second, 8u);
	// Проверяем, что оценка положительна при доступном мягком лимите
	ASSERT_GT(capped.first, 0u);
	// Запрашиваем оценку с пределом выше мягкого лимита дескрипторов
	const auto limits = awh::fds::limit();
	// Оцениваем сокеты с верхним пределом пробинга выше мягкого лимита
	const auto above = awh::fds::sockets(limits.first + 4096);
	// Проверяем, что оценка не превышает мягкий лимит дескрипторов
	ASSERT_LE(above.first, limits.first);
	// Проверяем, что заданный верхний предел пробинга возвращён как есть
	ASSERT_EQ(above.second, limits.first + 4096);
}

/**
 * @brief Тест установки лимита дескрипторов выше жёсткого предела
 *
 * @details Запросить предел выше жёсткого без прав администратора нельзя:
 *          функция обязана отказать, а прежние значения мягкого и жёсткого
 *          пределов обязаны восстановиться тестом на выходе
 *
 */
TEST_F(FdsFixture, LimitAboveHardRefusedAndRestored){
	// Получаем исходные лимиты файловых дескрипторов
	const auto before = awh::fds::limit();
	// Проверяем, что жёсткий лимит задан положительным значением
	ASSERT_GT(before.second, 0u);
	// На бесконечном жёстком пределе сценарий отказа неприменим
	if(before.second == UINT32_MAX)
		// Пропускаем проверку с объяснением среды
		GTEST_SKIP() << "hard FD limit is unbounded on this host";
	// Запрашиваем предел выше жёсткого: без прав ужесточение недоступно
	const bool raised = awh::fds::limit(before.second + 1024);
	// Проверяем отказ повышения выше жёсткого предела
	ASSERT_FALSE(raised);
	// Получаем лимиты после отказа
	const auto after = awh::fds::limit();
	// Проверяем, что жёсткий лимит неизменен после отказа
	ASSERT_EQ(after.second, before.second);
	// Проверяем, что мягкий лимит не выше жёсткого после отказа
	ASSERT_LE(after.first, after.second);
	// Восстанавливаем исходный мягкий лимит
	ASSERT_TRUE(awh::fds::limit(before.first));
}

/**
 * @brief Тест нулевого запроса лимита дескрипторов
 *
 * @details Запрос нулевого предела обязан проходить тривиально:
 *          мягкий и жёсткий пределы обязаны совпасть с полученными ранее
 *          значениями после запроса
 *
 */
TEST_F(FdsFixture, ZeroLimitRequestKeepsCurrentTest){
	// Получаем исходные лимиты файловых дескрипторов
	const auto before = awh::fds::limit();
	// Проверяем положительность исходного мягкого лимита
	ASSERT_GT(before.first, 0u);
	// Запрашиваем нулевой предел: мягкий лимит уже не ниже нуля, установка обязана пройти тривиально
	ASSERT_TRUE(awh::fds::limit(0));
	// Получаем лимиты после нулевого запроса
	const auto after = awh::fds::limit();
	// Проверяем неизменность мягкого лимита после нулевого запроса
	ASSERT_EQ(after.first, before.first);
	// Проверяем неизменность жёсткого лимита после нулевого запроса
	ASSERT_EQ(after.second, before.second);
}

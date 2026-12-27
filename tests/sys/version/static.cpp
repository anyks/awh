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
 * @brief Статические тесты модуля работы с версиями — проверка создания и сброса объекта модуля,
 *        а также корректности разбора строкового представления версии, её сравнения и обратного преобразования
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартные заголовочные файлы
 */
#include <memory>
#include <sstream>
#include <string>

/**
 * Подключаем заголовочный файл
 */
#include "version.hpp"

/**
 * @brief Тест создания объекта версии
 *
 */
TEST_F(VersionFixture, CreateVersionTest){
	// Проверяем создание объекта версии
	ASSERT_TRUE(this->_version != nullptr);

	// Сбрасываем объект версии
	this->_version.reset();

	// Проверяем сброс объекта версии
	ASSERT_TRUE(this->_version == nullptr);
}

/**
 * @brief Тест сброса и повторного создания объекта версии
 *
 */
TEST_F(VersionFixture, ResetAndCreateVersionTest){
	// Проверяем создание объекта версии
	ASSERT_TRUE(this->_version != nullptr);

	// Сбрасываем объект версии
	this->_version.reset();
	// Проверяем сброс объекта версии
	ASSERT_TRUE(this->_version == nullptr);

	// Повторно создаём объект версии
	this->_version = std::make_unique <awh::version_t> ();
	// Проверяем создание объекта версии
	ASSERT_TRUE(this->_version != nullptr);
}

/**
 * @brief Тест повторного создания объекта версии
 *
 */
TEST_F(VersionFixture, ReCreateVersionTest){
	// Проверяем создание объекта версии
	ASSERT_TRUE(this->_version != nullptr);

	// Повторно создаём объект версии
	this->_version = std::make_unique <awh::version_t> ();
	// Проверяем создание объекта версии
	ASSERT_TRUE(this->_version != nullptr);
}

/**
 * @brief Тест сравнения версий
 *
 */
TEST_F(VersionFixture, VersionTest){
	// Создаём объекты версий
	awh::version_t version1("39.28.44.52"); // 875306023
	awh::version_t version2(1160518695);    // 39.28.44.69

	// Проверяем сравнение версий
	ASSERT_LT(version1, version2);
	ASSERT_GT(version2, version1);
	ASSERT_LE(version1, version2);
	ASSERT_GE(version2, version1);
	ASSERT_NE(version2, version1);

	// Устанавливаем одинаковые версии
	version2 = 875306023;

	// Проверяем сравнение версий
	ASSERT_LE(version1, version2);
	ASSERT_EQ(version1, version2);

	// Устанавливаем одинаковые версии
	version1 = "39.28.44.69";
	version2 = "39.28.44.69";

	// Проверяем сравнение версий
	ASSERT_GE(version1, version2);
	ASSERT_EQ(version1, version2);
}

/**
 * @brief Тест границ разбора и представления версии
 *
 * @details Октеты обязаны разбираться по границам диапазона, пустая
 *          версия и версия из одного октета обязаны давать нули
 *          в остальных разрядах, а число октетов представления обязано
 *          клампиться пределами от одного до четырёх
 *
 */
TEST_F(VersionFixture, VersionBoundsTest){
	// Граничная версия с предельными октетами
	awh::version_t edge("0.255.0.255");
	// Проверяем представление граничной версии целиком
	ASSERT_EQ(edge.str(), "0.255.0");
	// Проверяем представление граничной версии четырьмя октетами
	ASSERT_EQ(edge.str(4), "0.255.0.255");
	// Проверяем представление одним октетом
	ASSERT_EQ(edge.str(1), "0");
	// Проверяем кламп нуля октетов в один
	ASSERT_EQ(edge.str(0), "0");
	// Проверяем кламп избытка октетов в четыре
	ASSERT_EQ(edge.str(9), "0.255.0.255");
	// Проверяем числовое значение граничной версии: первый октет — младший,
	// поэтому 0.255.0.255 читается числом 0xFF00FF00
	ASSERT_EQ(edge.num(), 4278255360U);
	// Проверяем строковое преобразование граничной версии
	ASSERT_EQ(static_cast <std::string> (edge), "0.255.0");
	// Проверяем однооктетную версию
	awh::version_t single("7");
	// Однооктетная версия обязана дополниться нулями
	ASSERT_EQ(single.str(4), "7.0.0.0");
	// Пустая версия обязана остаться нулевой
	awh::version_t empty;
	// Пустая версия обязана представляться нулями
	ASSERT_EQ(empty.str(), "0.0.0");
	// Проверяем установку пустой строки: версия обязана сохраниться
	edge.set(std::string(""));
	// Версия после пустой установки обязана сохраниться
	ASSERT_EQ(edge.str(4), "0.255.0.255");
	// Проверяем установку по строковому литералу через оператор
	edge = "1.2";
	// Версия обязана стать двухоктетной с нулями далее
	ASSERT_EQ(edge.str(4), "1.2.0.0");
	// Проверяем установку по числу через конструктор
	awh::version_t numeric(0x01020304U);
	// Числовая версия обязана представиться октетами от младшего к старшему
	ASSERT_EQ(numeric.str(4), "4.3.2.1");
}

/**
 * @brief Тест отказов разбора версии с сохранением прежней
 *
 * @details Октет вне диапазона, нецифровой октет и пустой октет обязаны
 *          отказывать ошибкой разбора, а прежняя версия объекта при
 *          этом обязана сохраняться без изменений
 *
 */
TEST_F(VersionFixture, VersionParseRefusalTest){
	// Опорная версия объекта
	awh::version_t version("5.6.7.8");
	// Проверяем сохранение версии при октете вне диапазона
	version.set(std::string("5.256.7.8"));
	// Версия обязана сохраниться после отказа диапазона
	ASSERT_EQ(version.str(4), "5.6.7.8");
	// Проверяем сохранение версии при нецифровом октете
	version.set(std::string("5.x.7.8"));
	// Версия обязана сохраниться после отказа формата
	ASSERT_EQ(version.str(4), "5.6.7.8");
	// Проверяем сохранение версии при пустом октете
	version.set(std::string("5..7.8"));
	// Версия обязана сохраниться после отказа пустого октета
	ASSERT_EQ(version.str(4), "5.6.7.8");
	// Проверяем установку копированием объекта версии
	awh::version_t copy = version;
	// Копия обязана получить прежнюю версию
	ASSERT_EQ(copy.str(4), "5.6.7.8");
	// Проверяем потоковый вывод версии
	std::ostringstream out;
	// Выводим версию в поток
	out << version;
	// Поток обязан содержать представление версии
	ASSERT_EQ(out.str(), "5.6.7");
	// Проверяем потоковый ввод версии
	std::istringstream in("9.10.11");
	// Читаем версию из потока
	in >> copy;
	// Версия из потока обязана установиться
	ASSERT_EQ(copy.str(), "9.10.11");
	// Проверяем потоковый ввод пустого потока
	std::istringstream emptyIn("");
	// Читаем версию из пустого потока
	emptyIn >> copy;
	// Версия после пустого ввода обязана сохраниться
	ASSERT_EQ(copy.str(), "9.10.11");
}

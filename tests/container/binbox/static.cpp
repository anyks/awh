/**
 * @file static.cpp
 * @date 2026-12-27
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
 * @brief Статические тесты бинарного контейнера — проверка создания,
 *        добавления и чтения записей всех видов, обхода итератором,
 *        удаления, сохранения и загрузки контейнера
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Подключаем заголовочный файлы проекта
 */
#include "binbox.hpp"

/**
 * Стандартные заголовочные файлы
 */
#include <cstdio>

/**
 * @brief Проверка создания пустого контейнера
 *
 */
TEST_F(BinBoxFixture, CreateEmptyContainerTest){
	// Проверяем создание объекта контейнера
	ASSERT_TRUE(this->_binbox != nullptr);
	// Проверяем пустоту свежесозданного контейнера
	ASSERT_TRUE(this->_binbox->empty());
	// Проверяем количество записей свежесозданного контейнера
	ASSERT_EQ(this->_binbox->count(), 0U);
}

/**
 * @brief Проверка добавления строковой записи и её чтения
 *
 */
TEST_F(BinBoxFixture, AddStringByKeyTest){
	// Добавляем строковую запись по ключу
	ASSERT_TRUE(this->_binbox->add("Text", std::string{"Hello World!!!"}));
	// Проверяем непустоту контейнера после добавления
	ASSERT_FALSE(this->_binbox->empty());
	// Проверяем количество записей после добавления
	ASSERT_EQ(this->_binbox->count(), 1U);
	// Проверяем существование ключа
	ASSERT_TRUE(this->_binbox->has("Text"));
	// Проверяем размер записанной записи
	ASSERT_EQ(this->_binbox->size("Text"), 14U);
	// Проверяем содержимое записанной записи
	ASSERT_EQ(this->_binbox->get <std::string> ("Text"), "Hello World!!!");
	// Получаем указатель начала записанной записи
	const char * raw = reinterpret_cast <const char *> (this->_binbox->get("Text"));
	// Проверяем указатель начала записанной записи
	ASSERT_NE(raw, nullptr);
	// Проверяем содержимое записи по её указателю
	ASSERT_EQ(std::string(raw, this->_binbox->size("Text")), "Hello World!!!");
}

/**
 * @brief Проверка добавления бинарных данных и их чтения буфером
 *
 */
TEST_F(BinBoxFixture, AddBufferByKeyTest){
	// Добавляем бинарные данные по ключу
	ASSERT_TRUE(this->_binbox->add("Buffer", "Hello World!!!", 14));
	// Проверяем размер записанной записи
	ASSERT_EQ(this->_binbox->size("Buffer"), 14U);
	// Извлекаем бинарные данные в буфер
	std::vector <uint8_t> buffer;
	// Проверяем успешность извлечения в буфер
	ASSERT_TRUE(this->_binbox->get("Buffer", buffer));
	// Проверяем размер извлечённого буфера
	ASSERT_EQ(buffer.size(), 14U);
	// Проверяем содержимое извлечённого буфера
	ASSERT_EQ(std::string(reinterpret_cast <const char *> (buffer.data()), buffer.size()), "Hello World!!!");
}

/**
 * @brief Проверка добавления простых типов и их чтения
 *
 */
TEST_F(BinBoxFixture, AddSimpleTypesTest){
	// Добавляем простые типы данных в контейнер
	ASSERT_TRUE(this->_binbox->add("Int", 123456789));
	ASSERT_TRUE(this->_binbox->add("Uint", 4000000000U));
	ASSERT_TRUE(this->_binbox->add("Long", static_cast <int64_t> (-5000000000LL)));
	ASSERT_TRUE(this->_binbox->add("Float", 3.1415926f));
	ASSERT_TRUE(this->_binbox->add("Double", 3.14159265358979323846));
	ASSERT_TRUE(this->_binbox->add("Boolean", true));
	ASSERT_TRUE(this->_binbox->add("Byte", static_cast <uint8_t> (200)));
	ASSERT_TRUE(this->_binbox->add("Char", 'q'));
	// Проверяем количество записей после добавления
	ASSERT_EQ(this->_binbox->count(), 8U);
	// Проверяем содержимое каждой записанной записи
	ASSERT_EQ(this->_binbox->get <int> ("Int"), 123456789);
	// Проверяем беззнаковое значение шире знакового int
	ASSERT_EQ(this->_binbox->get <uint32_t> ("Uint"), 4000000000U);
	// Проверяем отрицательное значение шире int
	ASSERT_EQ(this->_binbox->get <int64_t> ("Long"), -5000000000LL);
	// Проверяем дробное значение с одинарной точностью
	ASSERT_FLOAT_EQ(this->_binbox->get <float> ("Float"), 3.1415926f);
	// Проверяем дробное значение с двойной точностью
	ASSERT_DOUBLE_EQ(this->_binbox->get <double> ("Double"), 3.14159265358979323846);
	// Проверяем логическое значение
	ASSERT_TRUE(this->_binbox->get <bool> ("Boolean"));
	// Проверяем однобайтное беззнаковое значение
	ASSERT_EQ(this->_binbox->get <uint8_t> ("Byte"), 200);
	// Проверяем символьное значение
	ASSERT_EQ(this->_binbox->get <char> ("Char"), 'q');
}

/**
 * @brief Проверка добавления вектора чисел
 *
 */
TEST_F(BinBoxFixture, AddVectorTest){
	// Формируем вектор для записи
	const std::vector <uint32_t> values = {7U, 11U, 13U};
	// Добавляем вектор чисел по ключу
	ASSERT_TRUE(this->_binbox->add("Numbers", values));
	// Проверяем размер записанной записи
	ASSERT_EQ(this->_binbox->size("Numbers"), sizeof(values[0]) * values.size());
	// Извлекаем записанные данные в бинарный буфер
	std::vector <uint8_t> buffer;
	// Проверяем успешность извлечения в буфер
	ASSERT_TRUE(this->_binbox->get("Numbers", buffer));
	// Проверяем содержимое извлечённого буфера
	ASSERT_TRUE(std::memcmp(buffer.data(), values.data(), buffer.size()) == 0);
	// Добавляем вектор байт по ключу
	ASSERT_TRUE(this->_binbox->add("Bytes", std::vector <uint8_t> {9, 8, 7, 6}));
	// Извлекаем вектор байт целиком
	const std::vector <uint8_t> bytes = this->_binbox->get <std::vector <uint8_t>> ("Bytes");
	// Проверяем содержимое вектора байт
	ASSERT_EQ(bytes, std::vector <uint8_t> ({9, 8, 7, 6}));
	// Добавляем вектор символов по ключу
	ASSERT_TRUE(this->_binbox->add("Chars", std::vector <char> {'a', 'b', 'c'}));
	// Извлекаем вектор символов целиком
	const std::vector <char> chars = this->_binbox->get <std::vector <char>> ("Chars");
	// Проверяем содержимое вектора символов
	ASSERT_EQ(chars, std::vector <char> ({'a', 'b', 'c'}));
}

/**
 * @brief Проверка отказов добавления записей с неполными данными
 *
 * @details Пустой ключ, пустая строка, нулевой идентификатор, пустой вектор,
 *          указатель null и нулевой размер обязаны отказывать, не добавляя запись
 *
 */
TEST_F(BinBoxFixture, AddInvalidDataRejectedTest){
	// Проверяем отказ добавления по пустому ключу
	ASSERT_FALSE(this->_binbox->add("", 1));
	// Проверяем отказ добавления пустой строки по ключу
	ASSERT_FALSE(this->_binbox->add("Empty", std::string{""}));
	// Проверяем отказ добавления строки по нулевому идентификатору
	ASSERT_FALSE(this->_binbox->add(0U, std::string{"value"}));
	// Проверяем отказ добавления пустого вектора по ключу
	ASSERT_FALSE(this->_binbox->add("EmptyVector", std::vector <uint32_t> {}));
	// Проверяем отказ добавления буфера без указателя по ключу
	ASSERT_FALSE(this->_binbox->add("NullBuffer", nullptr, 4));
	// Проверяем отказ добавления с нулевым размером по ключу
	ASSERT_FALSE(this->_binbox->add("ZeroSize", "data", 0));
	// Проверяем отказ добавления с нулевым идентификатором буфером
	ASSERT_FALSE(this->_binbox->add(0U, "data", 4));
	// Проверяем отсутствие добавленных записей после отказов
	ASSERT_TRUE(this->_binbox->empty());
	// Добавляем запись коротких бинарных данных по ключу
	ASSERT_TRUE(this->_binbox->add("Short", "ab", 2));
	// Собираем значение короткой записи по её байтам
	uint16_t shortValue = 0;
	// Копируем байты короткой записи в собираемое значение
	::memcpy(&shortValue, "ab", sizeof(shortValue));
	// Проверяем чтение записи её собственным размером
	ASSERT_EQ(this->_binbox->get <uint16_t> ("Short"), shortValue);
	// Проверяем чтение шире записанных данных: доступные байты занимают
	// младшие позиции результата, остальные остаются нулевыми
	ASSERT_EQ(this->_binbox->get <int> ("Short") & 0xFFFF, shortValue);
	ASSERT_EQ(this->_binbox->get <int> ("Short") >> 16, 0);
	// Добавляем запись длинных бинарных данных по ключу
	ASSERT_TRUE(this->_binbox->add("Long", "abcdef", 6));
	// Проверяем чтение первых байт длинной записи младшим типом
	ASSERT_EQ(this->_binbox->get <uint16_t> ("Long"), shortValue);
	// Проверяем нулевой результат чтения отсутствующей записи
	ASSERT_EQ(this->_binbox->get <int> ("Absent"), 0);
	// Проверяем пустую строку чтения отсутствующей записи
	ASSERT_EQ(this->_binbox->get <std::string> ("Absent"), "");
	// Проверяем нулевой идентификатор пустого ключа
	ASSERT_EQ(this->_binbox->idw(""), 0U);
	// Проверяем отсутствие пустого ключа и нулевого идентификатора
	ASSERT_FALSE(this->_binbox->has(""));
	ASSERT_FALSE(this->_binbox->has(0U));
	// Проверяем нулевой размер пустого ключа и нулевого идентификатора
	ASSERT_EQ(this->_binbox->size(""), 0U);
	ASSERT_EQ(this->_binbox->size(0U), 0U);
}

/**
 * @brief Проверка идентификатора ключа и доступа по нему
 *
 */
TEST_F(BinBoxFixture, IdwAccessTest){
	// Добавляем запись по ключу
	ASSERT_TRUE(this->_binbox->add("Keyed", std::string{"payload"}));
	// Получаем идентификатор ключа записи
	const uint64_t idw = this->_binbox->idw("Keyed");
	// Проверяем ненулевой идентификатор ключа
	ASSERT_NE(idw, 0U);
	// Проверяем стабильность идентификатора одного ключа
	ASSERT_EQ(this->_binbox->idw("Keyed"), idw);
	// Проверяем существование ключа по идентификатору
	ASSERT_TRUE(this->_binbox->has(idw));
	// Проверяем размер записи по идентификатору
	ASSERT_EQ(this->_binbox->size(idw), 7U);
	// Проверяем содержимое записи по идентификатору
	ASSERT_EQ(this->_binbox->get <std::string> (idw), "payload");
	// Добавляем запись по идентификатору
	ASSERT_TRUE(this->_binbox->add(idw + 1, 4242));
	// Проверяем содержимое записи, добавленной по идентификатору
	ASSERT_EQ(this->_binbox->get <int> (idw + 1), 4242);
}

/**
 * @brief Проверка отсутствующих ключей
 *
 */
TEST_F(BinBoxFixture, MissingKeyTest){
	// Проверяем отсутствие несуществующего ключа
	ASSERT_FALSE(this->_binbox->has("Absent"));
	// Проверяем размер отсутствующей записи
	ASSERT_EQ(this->_binbox->size("Absent"), 0U);
	// Проверяем указатель отсутствующей записи
	ASSERT_EQ(this->_binbox->get("Absent"), nullptr);
	// Извлекаем отсутствующую запись в буфер
	std::vector <uint8_t> buffer;
	// Проверяем безуспешность извлечения отсутствующей записи
	ASSERT_FALSE(this->_binbox->get("Absent", buffer));
	// Проверяем удаление отсутствующей записи
	ASSERT_FALSE(this->_binbox->erase("Absent"));
	// Проверяем отсутствие отсутствующего идентификатора
	ASSERT_FALSE(this->_binbox->has(this->_binbox->idw("Absent")));
	// Проверяем размер отсутствующего идентификатора
	ASSERT_EQ(this->_binbox->size(this->_binbox->idw("Absent")), 0U);
	// Проверяем указатель отсутствующего идентификатора
	ASSERT_EQ(this->_binbox->get(this->_binbox->idw("Absent")), nullptr);
	// Проверяем отказ удаления отсутствующего идентификатора
	ASSERT_FALSE(this->_binbox->erase(this->_binbox->idw("Absent")));
	// Проверяем отказ удаления по пустому ключу и нулевому идентификатору
	ASSERT_FALSE(this->_binbox->erase(""));
	ASSERT_FALSE(this->_binbox->erase(0U));
}

/**
 * @brief Проверка перезаписи существующей записи
 *
 */
TEST_F(BinBoxFixture, OverwriteRecordTest){
	// Добавляем запись по ключу впервые
	ASSERT_TRUE(this->_binbox->add("Slot", std::string{"first"}));
	// Перезаписываем запись тем же ключом
	ASSERT_TRUE(this->_binbox->add("Slot", std::string{"second!"}));
	// Проверяем количество записей после перезаписи
	ASSERT_EQ(this->_binbox->count(), 1U);
	// Проверяем размер перезаписанной записи
	ASSERT_EQ(this->_binbox->size("Slot"), 7U);
	// Проверяем содержимое перезаписанной записи
	ASSERT_EQ(this->_binbox->get <std::string> ("Slot"), "second!");
	// Перезаписываем запись другим типом данных
	ASSERT_TRUE(this->_binbox->add("Slot", 77));
	// Проверяем размер записи после смены типа
	ASSERT_EQ(this->_binbox->size("Slot"), sizeof(int));
	// Проверяем значение записи после смены типа
	ASSERT_EQ(this->_binbox->get <int> ("Slot"), 77);
}

/**
 * @brief Проверка удаления записей по ключу и идентификатору
 *
 */
TEST_F(BinBoxFixture, EraseRecordsTest){
	// Добавляем две записи в контейнер
	ASSERT_TRUE(this->_binbox->add("One", 1));
	ASSERT_TRUE(this->_binbox->add("Two", 2));
	// Удаляем первую запись по ключу
	ASSERT_TRUE(this->_binbox->erase("One"));
	// Проверяем отсутствие удалённой записи
	ASSERT_FALSE(this->_binbox->has("One"));
	// Удаляем вторую запись по идентификатору её ключа
	ASSERT_TRUE(this->_binbox->erase(this->_binbox->idw("Two")));
	// Проверяем пустоту контейнера после удалений
	ASSERT_TRUE(this->_binbox->empty());
	// Проверяем повторные отказы удаления уже удалённых записей
	ASSERT_FALSE(this->_binbox->erase("One"));
	ASSERT_FALSE(this->_binbox->erase(this->_binbox->idw("Two")));
	// Проверяем нулевое чтение удалённой записи
	ASSERT_EQ(this->_binbox->get <int> ("One"), 0);
}

/**
 * @brief Проверка очистки контейнера
 *
 */
TEST_F(BinBoxFixture, ClearContainerTest){
	// Добавляем запись в контейнер
	ASSERT_TRUE(this->_binbox->add("Slot", std::string{"data"}));
	// Очищаем контейнер
	this->_binbox->clear();
	// Проверяем пустоту контейнера после очистки
	ASSERT_TRUE(this->_binbox->empty());
	// Проверяем количество записей после очистки
	ASSERT_EQ(this->_binbox->count(), 0U);
	// Проверяем отсутствие ключа после очистки
	ASSERT_FALSE(this->_binbox->has("Slot"));
	// Проверяем добавление после очистки
	ASSERT_TRUE(this->_binbox->add("Slot", 5));
	// Проверяем значение после очистки и нового добавления
	ASSERT_EQ(this->_binbox->get <int> ("Slot"), 5);
}

/**
 * @brief Проверка обхода записей итератором
 *
 */
TEST_F(BinBoxFixture, IterateRecordsTest){
	// Добавляем три записи в контейнер
	ASSERT_TRUE(this->_binbox->add("Alpha", std::string{"aaaa"}));
	ASSERT_TRUE(this->_binbox->add("Bravo", std::string{"bbbbbb"}));
	ASSERT_TRUE(this->_binbox->add("Charlie", std::string{"cc"}));
	// Суммируем размеры всех записей обходом
	size_t total = 0;
	// Счётчик обойдённых записей
	size_t visited = 0;
	/**
	 * Перебираем записи контейнера итератором, накапливая их размеры
	 */
	for(auto it = this->_binbox->begin(); it != this->_binbox->end(); ++it){
		// Накапливаем размер очередной записи
		total += it->size;
		// Увеличиваем счётчик обойдённых записей
		visited++;
	}
	// Проверяем суммарный размер всех записей
	ASSERT_EQ(total, 12U);
	// Проверяем количество обойдённых записей
	ASSERT_EQ(visited, 3U);
	// Удаляем первую запись итератором, запоминая следующий
	auto next = this->_binbox->erase(this->_binbox->begin());
	// Проверяем количество записей после удаления итератором
	ASSERT_EQ(this->_binbox->count(), 2U);
	// Проверяем, что возвращённый итератор указывает на оставшуюся запись
	ASSERT_NE(next->size, 0U);
	// Удаляем оставшиеся записи итераторами до конца
	this->_binbox->erase(next);
	// Проверяем количество записей после второго удаления итератором
	ASSERT_EQ(this->_binbox->count(), 1U);
	// Удаляем последнюю запись итератором
	auto last = this->_binbox->erase(this->_binbox->begin());
	// Проверяем пустоту контейнера после удалений итераторами
	ASSERT_TRUE(this->_binbox->empty());
	// Проверяем, что последний удалённый итератор равен конечному
	ASSERT_EQ(last, this->_binbox->end());
}

/**
 * @brief Проверка поиска записей итератором по ключу и идентификатору
 *
 * @details Поиск отсутствующего или пустого ключа обязан возвращать конечный итератор
 *
 */
TEST_F(BinBoxFixture, FindRecordsTest){
	// Добавляем две записи в контейнер
	ASSERT_TRUE(this->_binbox->add("Alpha", std::string{"aaaa"}));
	ASSERT_TRUE(this->_binbox->add("Bravo", 42));
	// Ищем запись по её ключу
	auto found = this->_binbox->find("Alpha");
	// Проверяем, что итератор не конечный
	ASSERT_NE(found, this->_binbox->end());
	// Проверяем размер найденной записи
	ASSERT_EQ(found->size, 4U);
	// Проверяем содержимое найденной записи разыменованием
	ASSERT_EQ(std::string(reinterpret_cast <const char *> ((*found).buffer.get()), (*found).size), "aaaa");
	// Ищем запись по идентификатору её ключа
	auto byIdw = this->_binbox->find(this->_binbox->idw("Bravo"));
	// Проверяем, что итератор по идентификатору не конечный
	ASSERT_NE(byIdw, this->_binbox->end());
	// Проверяем размер найденной по идентификатору записи
	ASSERT_EQ(byIdw->size, sizeof(int));
	// Ищем отсутствующий ключ
	auto absent = this->_binbox->find("Absent");
	// Проверяем конечный итератор отсутствующего ключа
	ASSERT_EQ(absent, this->_binbox->end());
	// Проверяем конечный итератор пустого ключа
	ASSERT_EQ(this->_binbox->find(""), this->_binbox->end());
	// Проверяем конечный итератор нулевого идентификатора
	ASSERT_EQ(this->_binbox->find(0U), this->_binbox->end());
	// Проверяем сравнение итераторов друг с другом
	ASSERT_TRUE(this->_binbox->find("Alpha") == found);
	ASSERT_TRUE(this->_binbox->find("Alpha") != byIdw);
}

/**
 * @brief Проверка названия и версии контейнера
 *
 */
TEST_F(BinBoxFixture, NameAndVersionTest){
	// Устанавливаем название контейнера
	this->_binbox->setName("sample");
	// Устанавливаем версию контейнера
	this->_binbox->setVersion("1.0");
	// Проверяем установленное название контейнера
	ASSERT_EQ(this->_binbox->getName(), "sample");
	// Проверяем установленную версию контейнера
	ASSERT_EQ(this->_binbox->getVersion(), "1.0.0");
	// Проверяем булево значение пустого контейнера
	ASSERT_FALSE(static_cast <bool> (*this->_binbox));
	// Добавляем запись в контейнер
	ASSERT_TRUE(this->_binbox->add("Slot", 1));
	// Проверяем булево значение непустого контейнера
	ASSERT_TRUE(static_cast <bool> (*this->_binbox));
}

/**
 * @brief Проверка обмена содержимым контейнеров
 *
 */
TEST_F(BinBoxFixture, SwapContainersTest){
	// Создаём второй контейнер
	awh::binbox_t other;
	// Добавляем запись в первый контейнер
	ASSERT_TRUE(this->_binbox->add("First", std::string{"one"}));
	// Добавляем запись во второй контейнер
	ASSERT_TRUE(other.add("Second", std::string{"two"}));
	// Устанавливаем название первому контейнеру
	this->_binbox->setName("first-name");
	// Устанавливаем название второму контейнеру
	other.setName("second-name");
	// Устанавливаем версию первому контейнеру
	this->_binbox->setVersion("2.0");
	// Устанавливаем версию второму контейнеру
	other.setVersion("3.0");
	// Обмениваем содержимое контейнеров
	this->_binbox->swap(other);
	// Проверяем запись первого контейнера после обмена
	ASSERT_TRUE(this->_binbox->has("Second"));
	// Проверяем запись второго контейнера после обмена
	ASSERT_TRUE(other.has("First"));
	// Проверяем содержимое записей после обмена
	ASSERT_EQ(this->_binbox->get <std::string> ("Second"), "two");
	ASSERT_EQ(other.get <std::string> ("First"), "one");
	// Проверяем обмен названиями контейнеров
	ASSERT_EQ(this->_binbox->getName(), "second-name");
	ASSERT_EQ(other.getName(), "first-name");
	// Проверяем, что версии при обмене не меняются
	ASSERT_EQ(this->_binbox->getVersion(), "2.0.0");
	ASSERT_EQ(other.getVersion(), "3.0.0");
}

/**
 * @brief Проверка перемещения контейнера
 *
 */
TEST_F(BinBoxFixture, MoveContainerTest){
	// Добавляем запись в контейнер
	ASSERT_TRUE(this->_binbox->add("Kept", std::string{"moved"}));
	// Перемещаем контейнер в новый объект
	awh::binbox_t moved(std::move(*this->_binbox));
	// Проверяем запись после перемещения
	ASSERT_TRUE(moved.has("Kept"));
	// Проверяем содержимое записи после перемещения
	ASSERT_EQ(moved.get <std::string> ("Kept"), "moved");
	// Проверяем пустоту источника после перемещения
	ASSERT_TRUE(this->_binbox->empty());
	// Проверяем восстановление названия источника после перемещения
	ASSERT_EQ(this->_binbox->getName(), "AWH");
	// Перемещаем другой контейнер присваиванием
	awh::binbox_t assigned;
	// Присваиваем перемещением содержимое в другой контейнер
	assigned = std::move(moved);
	// Проверяем запись после присваивания перемещением
	ASSERT_EQ(assigned.get <std::string> ("Kept"), "moved");
	// Проверяем пустоту промежуточного источника после перемещения
	ASSERT_TRUE(moved.empty());
	// Проверяем восстановление названия промежуточного источника
	ASSERT_EQ(moved.getName(), "AWH");
}

/**
 * @brief Проверка преобразования контейнера в бинарный буфер и обратно
 *
 */
TEST_F(BinBoxFixture, BufferRoundtripTest){
	// Устанавливаем название контейнера перед дампом
	this->_binbox->setName("round");
	// Устанавливаем версию контейнера перед дампом
	this->_binbox->setVersion("1.0");
	// Добавляем запись в контейнер
	ASSERT_TRUE(this->_binbox->add("Blob", std::string{"roundtrip"}));
	// Добавляем вторую запись в контейнер
	ASSERT_TRUE(this->_binbox->add("Number", 123456789));
	// Преобразуем контейнер в бинарный буфер
	const std::vector <uint8_t> buffer = static_cast <std::vector <uint8_t>> (*this->_binbox);
	// Проверяем непустоту полученного буфера
	ASSERT_FALSE(buffer.empty());
	// Получаем размер заголовка дампа по его формату "имя/версия"
	const size_t headerSize = std::string("round/1.0.0").size();
	// Получаем размер тела дампа: версия, число записей и записи
	// по 16 байт служебных данных плюс полезная нагрузка
	const size_t bodySize = 2 * sizeof(uint32_t)
		+ (sizeof(uint64_t) + sizeof(uintmax_t) + sizeof("roundtrip") - 1)
		+ (sizeof(uint64_t) + sizeof(uintmax_t) + sizeof(int));
	// Проверяем размер буфера дампа по его формату
	ASSERT_EQ(buffer.size(), headerSize + sizeof(uintmax_t) + bodySize);
	// Проверяем заголовок дампа в начале буфера
	ASSERT_EQ(std::string(reinterpret_cast <const char *> (buffer.data()), headerSize), "round/1.0.0");
	// Создаём контейнер из полученного буфера
	awh::binbox_t restored;
	// Устанавливаем восстанавливающему контейнеру то же название
	restored.setName("round");
	// Устанавливаем восстанавливающему контейнеру ту же версию
	restored.setVersion("1.0");
	// Присваиваем буфер восстановленному контейнеру
	restored = buffer;
	// Проверяем количество восстановленных записей
	ASSERT_EQ(restored.count(), 2U);
	// Проверяем запись восстановленного контейнера
	ASSERT_EQ(restored.get <std::string> ("Blob"), "roundtrip");
	// Проверяем вторую запись восстановленного контейнера
	ASSERT_EQ(restored.get <int> ("Number"), 123456789);
}

/**
 * @brief Проверка добавления и чтения записей узких скалярных типов
 *
 * @details Значения каждого скалярного типа обязаны укладываться по ключу и
 *          по числовому идентификатору и читаться обратно тем же числом,
 *          а списки чисел обязаны собираться целиком обеими формами add
 *
 */
TEST_F(BinBoxFixture, NarrowScalarAddGetTest){
	// Добавляем логическое значение по ключу
	ASSERT_TRUE(this->_binbox->add("Flag", true));
	// Логическое значение обязано читаться обратно
	ASSERT_TRUE(this->_binbox->get <bool> ("Flag"));
	// Добавляем символьное значение по ключу
	ASSERT_TRUE(this->_binbox->add("Letter", static_cast <char> ('A')));
	// Символьное значение обязано читаться обратно
	ASSERT_EQ(this->_binbox->get <char> ("Letter"), static_cast <char> ('A'));
	// Добавляем знаковое значение по числовому идентификатору
	ASSERT_TRUE(this->_binbox->add(static_cast <uint64_t> (11), static_cast <signed char> (-7)));
	// Знаковое значение обязано читаться обратно по идентификатору
	ASSERT_EQ(this->_binbox->get <signed char> (static_cast <uint64_t> (11)), static_cast <signed char> (-7));
	// Добавляем короткое значение по числовому идентификатору
	ASSERT_TRUE(this->_binbox->add(static_cast <uint64_t> (12), static_cast <short> (300)));
	// Короткое значение обязано читаться обратно по идентификатору
	ASSERT_EQ(this->_binbox->get <short> (static_cast <uint64_t> (12)), static_cast <short> (300));
	// Добавляем вещественное значение по числовому идентификатору
	ASSERT_TRUE(this->_binbox->add(static_cast <uint64_t> (13), 1.5f));
	// Вещественное значение обязано читаться обратно по идентификатору
	ASSERT_FLOAT_EQ(this->_binbox->get <float> (static_cast <uint64_t> (13)), 1.5F);
	// Добавляем точное вещественное значение по числовому идентификатору
	ASSERT_TRUE(this->_binbox->add(static_cast <uint64_t> (14), 2.5));
	// Точное вещественное значение обязано читаться обратно по идентификатору
	ASSERT_DOUBLE_EQ(this->_binbox->get <double> (static_cast <uint64_t> (14)), 2.5);
	// Добавляем наибольшее целое значение по числовому идентификатору
	ASSERT_TRUE(this->_binbox->add(static_cast <uint64_t> (15), static_cast <long long> (5000000000LL)));
	// Наибольшее целое значение обязано читаться обратно по идентификатору
	ASSERT_EQ(this->_binbox->get <long long> (static_cast <uint64_t> (15)), static_cast <long long> (5000000000LL));
	// Добавляем длинное значение по числовому идентификатору
	ASSERT_TRUE(this->_binbox->add(static_cast <uint64_t> (16), static_cast <long> (70000L)));
	// Длинное значение обязано читаться обратно по идентификатору
	ASSERT_EQ(this->_binbox->get <long> (static_cast <uint64_t> (16)), static_cast <long> (70000L));
	// Добавляем список целых значений по ключу
	ASSERT_TRUE(this->_binbox->add("Ints", std::vector <int> {1, 2, 3}));
	// Список целых значений обязан читаться обратно целиком
	ASSERT_EQ(this->_binbox->get <std::vector <int>> ("Ints"), std::vector <int> ({1, 2, 3}));
	// Добавляем список вещественных значений по числовому идентификатору
	ASSERT_TRUE(this->_binbox->add(static_cast <uint64_t> (17), std::vector <double> {1.0, 2.0}));
	// Список вещественных значений обязан читаться обратно целиком
	ASSERT_EQ(this->_binbox->get <std::vector <double>> (static_cast <uint64_t> (17)), std::vector <double> ({1.0, 2.0}));
	// Добавляем список коротких значений по числовому идентификатору
	ASSERT_TRUE(this->_binbox->add(static_cast <uint64_t> (18), std::vector <short> {7, 8}));
	// Список коротких значений обязан читаться обратно целиком
	ASSERT_EQ(this->_binbox->get <std::vector <short>> (static_cast <uint64_t> (18)), std::vector <short> ({7, 8}));
}

/**
 * @brief Проверка сохранения контейнера в файл и загрузки обратно
 *
 */
TEST_F(BinBoxFixture, SaveLoadRoundtripTest){
	// Формируем путь временного файла контейнера
	const std::string filename = (std::string("/tmp/awh-binbox-test-") + std::to_string(::getpid()) + ".dat");
	// Добавляем записи в контейнер
	ASSERT_TRUE(this->_binbox->add("Text", std::string{"Hello World!!!"}));
	ASSERT_TRUE(this->_binbox->add("Int", 123456789));
	// Устанавливаем название сохраняемого контейнера
	this->_binbox->setName("saved");
	// Сохраняем контейнер в файл
	this->_binbox->save(filename);
	// Создаём контейнер для загрузки
	awh::binbox_t loaded;
	// Устанавливаем загружающему контейнеру то же название, что у сохранённого:
	// загрузка сверяет заголовок дампа с именем и версией загружающего контейнера
	loaded.setName("saved");
	// Загружаем контейнер из файла
	loaded.load(filename);
	// Удаляем временный файл контейнера
	::remove(filename.c_str());
	// Проверяем количество загруженных записей
	ASSERT_EQ(loaded.count(), 2U);
	// Проверяем содержимое загруженных записей
	ASSERT_EQ(loaded.get <std::string> ("Text"), "Hello World!!!");
	ASSERT_EQ(loaded.get <int> ("Int"), 123456789);
}

/**
 * @brief Проверка отказа загрузки дампа с чужим названием и усечённого дампа
 *
 * @details Загрузка сверяет заголовок дампа с именем и версией загружающего
 *          контейнера и точным размером тела; несовпадение обязано отказом
 *          молча оставлять контейнер пустым
 *
 */
TEST_F(BinBoxFixture, LoadMismatchedContainerRejectedTest){
	// Добавляем запись в контейнер
	ASSERT_TRUE(this->_binbox->add("Blob", std::string{"payload"}));
	// Устанавливаем название сохраняемого контейнера
	this->_binbox->setName("saved");
	// Преобразуем контейнер в бинарный буфер
	const std::vector <uint8_t> buffer = static_cast <std::vector <uint8_t>> (*this->_binbox);
	// Создаём контейнер с чужим названием
	awh::binbox_t foreign;
	// Присваиваем чужому контейнеру дамп с другим заголовком
	foreign = buffer;
	// Проверяем пустоту контейнера после отказа чужого дампа
	ASSERT_TRUE(foreign.empty());
	// Создаём контейнер с тем же названием
	awh::binbox_t truncated;
	// Устанавливаем тому же названию, что у сохранённого
	truncated.setName("saved");
	// Присваиваем усечённый буфер дампа
	truncated = std::vector <uint8_t> (buffer.begin(), buffer.begin() + buffer.size() / 2);
	// Проверяем пустоту контейнера после отказа усечённого дампа
	ASSERT_TRUE(truncated.empty());
	// Создаём контейнер с тем же названием и версией
	awh::binbox_t matching;
	// Устанавливаем тому же названию, что у сохранённого
	matching.setName("saved");
	// Устанавливаем ту же версию, что у сохранённого
	matching.setVersion(this->_binbox->getVersion());
	// Присваиваем целый буфер дампа
	matching = buffer;
	// Проверяем запись после загрузки дампа
	ASSERT_EQ(matching.get <std::string> ("Blob"), "payload");
	// Проверяем загрузку отсутствующего файла
	awh::binbox_t absent;
	// Устанавливаем загружающему контейнеру название
	absent.setName("saved");
	// Загружаем отсутствующий файл
	absent.load("/tmp/awh-binbox-test-absent-file.dat");
	// Проверяем пустоту контейнера после отсутствующего файла
	ASSERT_TRUE(absent.empty());
}

/**
 * @brief Проверка отказа разбора усечённого и битого дампа
 *
 * @details Усечение на заголовке, на размере тела, на служебных полях
 *          тела и на полезной нагрузке записи, а также запись с нулевым
 *          идентификатором или нулевым размером обязаны оставлять
 *          загружающий контейнер пустым, не извлекая ни одной записи
 *
 */
TEST_F(BinBoxFixture, TruncatedDumpStagesRejectedTest){
	// Добавляем запись в контейнер
	ASSERT_TRUE(this->_binbox->add("Blob", std::string{"payload"}));
	// Устанавливаем название сохраняемого контейнера
	this->_binbox->setName("saved");
	// Преобразуем контейнер в бинарный буфер
	const std::vector <uint8_t> buffer = static_cast <std::vector <uint8_t>> (*this->_binbox);
	// Размер заголовка дампа по его формату «имя/версия»
	const size_t headerSize = std::string("saved/5.0.0").size();
	/**
	 * Перебираем длины усечения по стадиям разбора дампа
	 */
	for(const size_t cut : {headerSize - 1, headerSize + 2, headerSize + sizeof(uintmax_t) + 2, buffer.size() - 2}){
		// Создаём контейнер усечения
		awh::binbox_t truncated;
		// Устанавливаем тому же названию, что у сохранённого
		truncated.setName("saved");
		// Присваиваем усечённый буфер дампа заданной длины
		truncated = std::vector <uint8_t> (buffer.begin(), buffer.begin() + cut);
		// Проверяем пустоту контейнера после усечённого дампа
		ASSERT_TRUE(truncated.empty());
	}
	// Создаём контейнер битой записи
	awh::binbox_t broken;
	// Устанавливаем тому же названию, что у сохранённого
	broken.setName("saved");
	// Копируем целый дамп для порчи записи
	std::vector <uint8_t> damaged = buffer;
	// Размер тела дампа в его формате: версия, число записей
	// и запись из идентификатора, размера и полезных данных
	const size_t bodyOffset = headerSize + sizeof(uintmax_t) + 2 * sizeof(uint32_t);
	// Портим идентификатор единственной записи нулевым значением
	::memset(damaged.data() + bodyOffset, 0, sizeof(uint64_t));
	// Присваиваем дамп с битой записью
	broken = damaged;
	// Проверяем пустоту контейнера после битой записи
	ASSERT_TRUE(broken.empty());
	// Создаём контейнер записи с нулевым размером
	awh::binbox_t zeroSized;
	// Устанавливаем тому же названию, что у сохранённого
	zeroSized.setName("saved");
	// Копируем целый дамп для порчи размера записи
	std::vector <uint8_t> zeroed = buffer;
	// Портим размер единственной записи нулевым значением
	::memset(zeroed.data() + bodyOffset + sizeof(uint64_t), 0, sizeof(uintmax_t));
	// Присваиваем дамп с нулевым размером записи
	zeroSized = zeroed;
	// Проверяем пустоту контейнера после нулевого размера записи
	ASSERT_TRUE(zeroSized.empty());
	// Проверяем целый дамп после всех усечений: запись обязана читаться
	awh::binbox_t whole;
	// Устанавливаем тому же названию, что у сохранённого
	whole.setName("saved");
	// Присваиваем целый буфер дампа
	whole = buffer;
	// Проверяем запись целого дампа
	ASSERT_EQ(whole.get <std::string> ("Blob"), "payload");
}

TEST_F(BinBoxFixture, RawBufferAccessByIdTest){
	// Добавляем запись по ключу
	ASSERT_TRUE(this->_binbox->add("RawSlot", std::string{"raw-payload"}));
	// Получаем сырой указатель и размер записи по ключу
	unsigned char * raw = nullptr;
	// Извлекаемое количество октетов записи
	size_t copied = 0;
	// Проверяем успешность сырой формы по ключу
	ASSERT_TRUE(this->_binbox->get("RawSlot", &raw, &copied));
	// Проверяем ненулевой указатель сырой формы
	ASSERT_NE(raw, nullptr);
	// Проверяем размер сырой формы
	ASSERT_EQ(copied, static_cast <size_t> (11));
	// Проверяем содержимое сырой формы
	ASSERT_EQ(std::string(reinterpret_cast <char *> (raw), copied), "raw-payload");
	// Проверяем отказ сырой формы по пустому ключу
	ASSERT_FALSE(this->_binbox->get("", &raw, &copied));
	// Проверяем отказ сырой формы по нулевому идентификатору
	ASSERT_FALSE(this->_binbox->get(static_cast <uint64_t> (0), &raw, &copied));
	// Проверяем отказ сырой формы по отсутствующему ключу
	ASSERT_FALSE(this->_binbox->get("AbsentRaw", &raw, &copied));
	// Проверяем отказ сырой формы при пустом указателе результата
	ASSERT_FALSE(this->_binbox->get("RawSlot", nullptr, &copied));
	// Проверяем отказ сырой формы при пустом указателе размера
	ASSERT_FALSE(this->_binbox->get("RawSlot", &raw, nullptr));
}

/**
 * @brief Проверка дампа пустого контейнера и обратного чтения
 *
 * @details Пустой контейнер обязан давать пустой дамп, а восстановленный
 *          из пустого дампа контейнер обязан остаться пустым
 *
 */
TEST_F(BinBoxFixture, EmptyContainerDumpRoundtripTest){
	// Устанавливаем название пустого контейнера перед дампом
	this->_binbox->setName("emptybox");
	// Устанавливаем версию пустого контейнера перед дампом
	this->_binbox->setVersion("1.0");
	// Преобразуем пустой контейнер в бинарный буфер
	const std::vector <uint8_t> buffer = static_cast <std::vector <uint8_t>> (*this->_binbox);
	// Проверяем пустоту дампа пустого контейнера
	ASSERT_TRUE(buffer.empty());
	// Создаём контейнер из полученного буфера
	awh::binbox_t restored;
	// Устанавливаем восстанавливающему контейнеру то же название
	restored.setName("emptybox");
	// Устанавливаем восстанавливающему контейнеру ту же версию
	restored.setVersion("1.0");
	// Присваиваем буфер восстановленному контейнеру
	restored = buffer;
	// Проверяем пустоту восстановленного контейнера
	ASSERT_TRUE(restored.empty());
	// Проверяем нулевое количество восстановленных записей
	ASSERT_EQ(restored.count(), 0U);
}

/**
 * @brief Проверка извлечения чисел узких типов из контейнера
 *
 * @details Числа, записанные узкими типами, обязаны извлекаться теми же
 *          типами и широкими типами с тем же значением, а отсутствующий
 *          ключ обязан давать нулевое извлечение без аварии
 *
 */
TEST_F(BinBoxFixture, NarrowNumericExtractTest){
	// Записываем короткое целое значение
	ASSERT_TRUE(this->_binbox->add("Short", static_cast <short> (1234)));
	// Записываем длинное целое значение
	ASSERT_TRUE(this->_binbox->add("Long", static_cast <long> (987654321L)));
	// Записываем знаковое целое в один октет
	ASSERT_TRUE(this->_binbox->add("Tiny", static_cast <signed char> (42)));
	// Записываем беззнаковое целое наибольшей разрядности
	ASSERT_TRUE(this->_binbox->add("Huge", static_cast <unsigned long long> (18446744073709551615ULL)));
	// Записываем беззнаковое целое в восемь октетов
	ASSERT_TRUE(this->_binbox->add("Wide", static_cast <unsigned long> (123456789UL)));
	// Извлекаем короткое целое тем же типом
	ASSERT_EQ(this->_binbox->get <short> ("Short"), static_cast <short> (1234));
	// Извлекаем длинное целое тем же типом
	ASSERT_EQ(this->_binbox->get <long> ("Long"), static_cast <long> (987654321L));
	// Извлекаем знаковое целое в один октет тем же типом
	ASSERT_EQ(this->_binbox->get <signed char> ("Tiny"), static_cast <signed char> (42));
	// Извлекаем беззнаковое целое наибольшей разрядности тем же типом
	ASSERT_EQ(this->_binbox->get <unsigned long long> ("Huge"), 18446744073709551615ULL);
	// Извлекаем беззнаковое целое в восемь октетов тем же типом
	ASSERT_EQ(this->_binbox->get <unsigned long> ("Wide"), static_cast <unsigned long> (123456789UL));
	// Извлекаем отсутствующий ключ коротким типом: обязан быть ноль
	ASSERT_EQ(this->_binbox->get <short> ("Absent"), static_cast <short> (0));
	// Извлекаем отсутствующий ключ длинным типом: обязан быть ноль
	ASSERT_EQ(this->_binbox->get <long> ("Absent"), 0L);
}

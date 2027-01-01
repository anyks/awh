/**
 * @file static.cpp
 * @date 2025-12-13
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
 * @brief Статические тесты бинарного смарт-буфера — проверка создания и сброса объекта модуля,
 *        а также корректности добавления и извлечения записей, обхода итераторами и транзакционной записи с откатом
 *
 * @copyright Copyright © 2025
 *
 */

/**
 * Стандартные заголовочные файлы
 */
#include <string>
#include <vector>
#include <memory>
#include <cstring>
#include <cstdint>

/**
 * Подключаем заголовочный файлы проекта
 */
#include "buffer.hpp"

/**
 * @brief Метод настройки тестового окружения
 *
 */
TEST_F(BufferFixture, CreateBufferTest){
	// Если объект буфера создан
	ASSERT_TRUE(this->_buffer != nullptr);
	// Выполняем сброс объекта буфера
	this->_buffer.reset();
	// Проверяем что объект буфера удалён
	ASSERT_TRUE(this->_buffer == nullptr);
}

/**
 * @brief Метод пересоздания тестового окружения
 *
 */
TEST_F(BufferFixture, ResetAndCreateBufferTest){
	// Если объект буфера создан
	ASSERT_TRUE(this->_buffer != nullptr);
	// Выполняем сброс объекта буфера
	this->_buffer.reset();
	// Проверяем что объект буфера удалён
	ASSERT_TRUE(this->_buffer == nullptr);
	// Создаём объект буфера заново
	this->_buffer = std::make_unique <awh::buffer_t> ();
	// Проверяем что объект буфера создан
	ASSERT_TRUE(this->_buffer != nullptr);
}

/**
 * @brief Метод пересоздания тестового окружения
 *
 */
TEST_F(BufferFixture, ReCreateBufferTest){
	// Если объект буфера создан
	ASSERT_TRUE(this->_buffer != nullptr);
	// Создаём объект буфера заново
	this->_buffer = std::make_unique <awh::buffer_t> ();
	// Проверяем что объект буфера создан
	ASSERT_TRUE(this->_buffer != nullptr);
}

/**
 * @brief Метод копирования буфера
 *
 */
TEST_F(BufferFixture, CopyBufferTest){
	// Создаём первый буфер данных
	awh::buffer_t buffer1;
	// Создаём второй буфер данных
	awh::buffer_t buffer2;
	/**
	 * В цикле добавляем данные в буфер
	 */
	for(auto & item : std::vector <size_t> ({888,9320,444,228,713,908,41134,77,24,1,66,39}))
		// Добавляем данные в буфер
		buffer1.push(&item, sizeof(item));
	// Копируем первый буфер во второй
	buffer2 = buffer1;
	// Сравниваем размеры буферов
	ASSERT_EQ(buffer1.size(), buffer2.size());
	// Сравниваем содержимое буферов
	ASSERT_TRUE(buffer1 == buffer2);
}

/**
 * @brief Метод перемещения буфера
 *
 */
TEST_F(BufferFixture, MoveBufferTest){
	// Создаём первый буфер данных
	awh::buffer_t buffer1;
	// Создаём второй буфер данных
	awh::buffer_t buffer2;
	// Заполняем первый буфер данными
	std::vector <size_t> data = {888,9320,444,228,713,908,41134,77,24,1,66,39};
	/**
	 * В цикле добавляем данные в буфер
	 */
	for(auto & item : data)
		// Добавляем данные в буфер
		buffer1.push(&item, sizeof(item));
	// Перемещаем первый буфер во второй
	buffer2 = std::move(buffer1);
	// Проверяем что первый буфер пустой
	ASSERT_EQ(buffer1.size(), 0);
	// Проверяем что во втором буфере корректные данные
	ASSERT_EQ(buffer2.count <size_t> (), data.size());
	/**
	 * В цикле сравниваем данные второго буфера с исходными данными
	 */
	for(size_t i = 0; i < buffer2.count <size_t> (); i++)
		// Сравниваем данные
		ASSERT_EQ(buffer2.at <size_t> (i), data.at(i));
}

/**
 * @brief Метод индексации буфера
 *
 */
TEST_F(BufferFixture, IndexesBufferTest){
	// Создаём первый буфер данных
	awh::buffer_t buffer1;
	// Создаём второй буфер данных
	awh::buffer_t buffer2;
	/**
	 * В цикле добавляем данные в буфер
	 */
	for(auto & item : std::vector <size_t> ({888,9320,444,228,713,908,41134,77,24,1,66,39}))
		// Добавляем данные в буфер
		buffer1.push(item);
	// Проверяем количество элементов в буфере
	ASSERT_EQ(buffer1.count <size_t> (), 12);
	/**
	 * В цикле копируем данные из первого буфера во второй по индексам
	 */
	for(size_t i = 0; i < buffer1.size(); i++){
		// Извлекаем данные по индексу
		uint8_t data = buffer1.at <uint8_t> (i);
		// Добавляем данные во второй буфер
		buffer2.push(&data, sizeof(data));
	}
	// Сравниваем размеры буферов
	ASSERT_TRUE(buffer1 == buffer2);
	// Сравниваем первые элементы буфера
	ASSERT_EQ(buffer1.front <size_t> (), buffer2.front <size_t> ());
	// Сравниваем последние элементы буфера
	ASSERT_EQ(buffer1.back <size_t> (), buffer2.back <size_t> ());
	/**
	 * Перебираем буфер пока не достигнем конца
	 */
	while(!buffer1.empty())
		// Удаляем первый элемент буфера
		buffer1.pop <size_t> ();
	// Проверяем что буфер пустой
	ASSERT_TRUE(buffer1.empty());
	// Устанавливаем значение по индексу
	buffer2.set <size_t> (555, 3);
	// Проверяем что значение установлено корректно
	ASSERT_EQ(buffer2.at <size_t> (3), 555);
}

/**
 * @brief Метод проверки zero-copy записи через prepare/commit
 *
 */
TEST_F(BufferFixture, ZeroCopyPrepareCommitBufferTest){
	// Создаём буфер данных
	awh::buffer_t buffer;
	// Данные для записи
	const std::string text = "Hello Zero-Copy World";
	// Резервируем место в хвосте буфера
	void * area = buffer.prepare(text.size());
	// Проверяем что место зарезервировано
	ASSERT_TRUE(area != nullptr);
	// Пишем данные напрямую в зарезервированную область
	::memcpy(area, text.data(), text.size());
	// Фиксируем записанные данные
	const size_t committed = buffer.commit(text.size());
	// Проверяем что зафиксировано столько же сколько записано
	ASSERT_EQ(committed, text.size());
	// Проверяем размер буфера
	ASSERT_EQ(buffer.size(), text.size());
	// Проверяем содержимое буфера
	ASSERT_EQ(std::string(static_cast <const char *> (buffer.data()), buffer.size()), text);
	// Проверяем что commit ограничен доступным местом хвоста
	void * area2 = buffer.prepare(4);
	// Проверяем что место зарезервировано
	ASSERT_TRUE(area2 != nullptr);
	// Пытаемся зафиксировать больше чем зарезервировано
	const size_t committed2 = buffer.commit(1000);
	// Проверяем что фиксация ограничена доступным местом
	ASSERT_TRUE(committed2 <= buffer.capacity());
}

/**
 * @brief Метод проверки RAII-обёртки записи в буфер
 *
 */
TEST_F(BufferFixture, WriterGuardBufferTest){
	// Создаём буфер данных
	awh::buffer_t buffer;
	// Данные для записи
	const std::string text = "Framed payload";
	/**
	 * Записываем данные через RAII-обёртку с автоматической фиксацией
	 */
	{
		// Получаем объект записи
		awh::buffer_t::Writer writer = buffer.write(text.size());
		// Проверяем корректность резервирования
		ASSERT_TRUE(writer.valid());
		// Проверяем что зарезервировано достаточно места
		ASSERT_TRUE(writer.size() >= text.size());
		// Пишем данные напрямую в зарезервированную область
		::memcpy(writer.get(), text.data(), text.size());
		// Указываем количество записанных данных
		writer.commit(text.size());
	}
	// Проверяем что данные зафиксированы автоматически
	ASSERT_EQ(buffer.size(), text.size());
	// Проверяем содержимое буфера
	ASSERT_EQ(std::string(static_cast <const char *> (buffer.data()), buffer.size()), text);
	/**
	 * Записываем данные но отменяем фиксацию
	 */
	{
		// Получаем объект записи
		awh::buffer_t::Writer writer = buffer.write(8);
		// Проверяем корректность резервирования
		ASSERT_TRUE(writer.valid());
		// Пишем данные напрямую в зарезервированную область
		::memcpy(writer.get(), "ZZZZ", 4);
		// Отменяем фиксацию данных
		writer.cancel();
	}
	// Проверяем что размер буфера не изменился
	ASSERT_EQ(buffer.size(), text.size());
	// Проверяем что содержимое буфера не изменилось
	ASSERT_EQ(std::string(static_cast <const char *> (buffer.data()), buffer.size()), text);
}

/**
 * @brief Метод проверки потокового извлечения данных (сценарий Websocket)
 *
 */
TEST_F(BufferFixture, StreamConsumeBufferTest){
	// Создаём буфер данных
	awh::buffer_t buffer;
	// Добавляем полный фрейм и кусок следующего фрейма
	ASSERT_TRUE(buffer.push(std::string("FRAME1")));
	// Добавляем часть следующего фрейма
	ASSERT_TRUE(buffer.push(std::string("PARTIAL")));
	// Проверяем общий размер данных
	ASSERT_EQ(buffer.size(), 13u);
	// Извлекаем первый полный фрейм
	buffer.consume(6);
	// Проверяем что остался только недокопленный хвост
	ASSERT_EQ(buffer.size(), 7u);
	// Проверяем содержимое хвоста
	ASSERT_EQ(std::string(static_cast <const char *> (buffer.data()), buffer.size()), "PARTIAL");
	// Дописываем остаток второго фрейма
	ASSERT_TRUE(buffer.push(std::string("END")));
	// Проверяем что хвост дополнился
	ASSERT_EQ(std::string(static_cast <const char *> (buffer.data()), buffer.size()), "PARTIALEND");
	// Извлекаем оставшиеся данные
	buffer.consume(buffer.size());
	// Проверяем что буфер пустой
	ASSERT_TRUE(buffer.empty());
}

/**
 * @brief Метод проверки защиты по лимиту памяти без потери данных
 *
 */
TEST_F(BufferFixture, OverflowLimitBufferTest){
	// Создаём буфер данных
	awh::buffer_t buffer;
	// Устанавливаем максимальный размер потребления памяти
	buffer.setMaxMemory(16);
	// Добавляем данные в пределах лимита
	ASSERT_TRUE(buffer.push(std::string("0123456789")));
	// Проверяем размер буфера
	ASSERT_EQ(buffer.size(), 10u);
	// Пытаемся добавить данные сверх лимита (10 + 10 > 16)
	ASSERT_FALSE(buffer.push(std::string("ABCDEFGHIJ")));
	// Проверяем что данные не потеряны
	ASSERT_EQ(buffer.size(), 10u);
	// Проверяем что содержимое не повреждено
	ASSERT_EQ(std::string(static_cast <const char *> (buffer.data()), buffer.size()), "0123456789");
	// Извлекаем часть данных
	buffer.consume(4);
	// Проверяем граничный случай (6 + 10 == 16)
	ASSERT_TRUE(buffer.push(std::string("ABCDEFGHIJ")));
	// Проверяем итоговый размер буфера
	ASSERT_EQ(buffer.size(), 16u);
	// Проверяем итоговое содержимое буфера
	ASSERT_EQ(std::string(static_cast <const char *> (buffer.data()), buffer.size()), "456789ABCDEFGHIJ");
}

/**
 * @brief Метод проверки переиспользования памяти при потоковой работе
 *
 */
TEST_F(BufferFixture, CompactionReuseBufferTest){
	// Создаём буфер данных
	awh::buffer_t buffer;
	// Устанавливаем максимальный размер потребления памяти
	buffer.setMaxMemory(64);
	/**
	 * Многократно добавляем и извлекаем данные
	 */
	for(size_t i = 0; i < 1000; i++){
		// Добавляем порцию данных
		ASSERT_TRUE(buffer.push(std::string("0123456789")));
		// Извлекаем добавленные данные
		buffer.consume(10);
		// Проверяем что буфер опустел
		ASSERT_TRUE(buffer.empty());
	}
	// Проверяем что объём выделенной памяти не вырос безгранично
	ASSERT_TRUE(buffer.capacity() <= 64u);
}

/**
 * @brief Метод проверки корректности front/back после извлечения данных
 *
 */
TEST_F(BufferFixture, BackFrontAfterEraseBufferTest){
	// Создаём буфер данных
	awh::buffer_t buffer;
	/**
	 * Добавляем элементы в буфер
	 */
	for(uint16_t value : std::vector <uint16_t> ({10, 20, 30, 40}))
		// Добавляем элемент в буфер
		ASSERT_TRUE(buffer.push(value));
	// Проверяем количество элементов
	ASSERT_EQ(buffer.count <uint16_t> (), 4u);
	// Проверяем первый и последний элементы
	ASSERT_EQ(buffer.front <uint16_t> (), 10);
	// Проверяем последний элемент
	ASSERT_EQ(buffer.back <uint16_t> (), 40);
	// Удаляем первый элемент (смещаем начало буфера)
	buffer.pop <uint16_t> ();
	// Проверяем количество элементов
	ASSERT_EQ(buffer.count <uint16_t> (), 3u);
	// Проверяем что первый элемент сместился
	ASSERT_EQ(buffer.front <uint16_t> (), 20);
	// Проверяем что последний элемент корректен при смещённом начале буфера
	ASSERT_EQ(buffer.back <uint16_t> (), 40);
	// Удаляем ещё один элемент
	buffer.pop <uint16_t> ();
	// Проверяем что первый элемент сместился
	ASSERT_EQ(buffer.front <uint16_t> (), 30);
	// Проверяем что последний элемент по-прежнему корректен
	ASSERT_EQ(buffer.back <uint16_t> (), 40);
}

/**
 * @brief Метод проверки обмена содержимым буферов
 *
 */
TEST_F(BufferFixture, SwapContentBufferTest){
	// Создаём первый буфер данных
	awh::buffer_t buffer1;
	// Создаём второй буфер данных
	awh::buffer_t buffer2;
	// Заполняем первый буфер данными
	ASSERT_TRUE(buffer1.push(std::string("AAA")));
	// Заполняем второй буфер данными
	ASSERT_TRUE(buffer2.push(std::string("BBBBB")));
	// Выполняем обмен содержимым буферов
	buffer1.swap(buffer2);
	// Проверяем содержимое первого буфера
	ASSERT_EQ(std::string(static_cast <const char *> (buffer1.data()), buffer1.size()), "BBBBB");
	// Проверяем содержимое второго буфера
	ASSERT_EQ(std::string(static_cast <const char *> (buffer2.data()), buffer2.size()), "AAA");
}

/**
 * @brief Метод проверки добавления буфера через перемещение
 *
 */
TEST_F(BufferFixture, PushMoveAppendBufferTest){
	// Создаём первый буфер данных
	awh::buffer_t buffer1;
	// Создаём второй буфер данных
	awh::buffer_t buffer2;
	// Заполняем первый буфер данными
	ASSERT_TRUE(buffer1.push(std::string("HEAD")));
	// Заполняем второй буфер данными
	ASSERT_TRUE(buffer2.push(std::string("TAIL")));
	// Добавляем второй буфер в первый через перемещение
	ASSERT_TRUE(buffer1.push(std::move(buffer2)));
	// Проверяем что данные были дописаны, а не заменены
	ASSERT_EQ(std::string(static_cast <const char *> (buffer1.data()), buffer1.size()), "HEADTAIL");
}

/**
 * @brief Метод проверки отсутствия переаллокаций в установившемся потоковом режиме
 *
 * @details Инвариант, на который опирается сборка исходящих сообщений HTTP: после
 *          выхода на рабочий объём цикл prepare/commit/clear обязан переиспользовать
 *          уже выделенную память, не трогая аллокатор и не переинициализируя хвост
 *
 */
TEST_F(BufferFixture, SteadyStateNoReallocationBufferTest){
	// Создаём буфер данных
	awh::buffer_t buffer;
	// Размер порции потоковой записи
	static constexpr size_t PORTION = (16 * 1024);
	/**
	 * Выполняем прогрев буфера, чтобы он вышел на рабочий объём
	 */
	for(size_t i = 0; i < 4; i++){
		// Резервируем место под порцию в хвосте буфера
		void * area = buffer.prepare(PORTION);
		// Проверяем что резервирование выполнено
		ASSERT_NE(area, nullptr);
		// Заполняем зарезервированную область данными
		std::memset(area, static_cast <int> ('a' + i), PORTION);
		// Фиксируем записанную порцию
		ASSERT_EQ(buffer.commit(PORTION), PORTION);
		// Освобождаем отданную порцию
		buffer.clear();
	}
	// Запоминаем объём выделенной памяти после прогрева
	const size_t capacity = buffer.capacity();
	// Проверяем что рабочий объём выделен
	ASSERT_GE(capacity, PORTION);
	/**
	 * Прогоняем через буфер заведомо больший объём данных
	 */
	for(size_t i = 0; i < 1000; i++){
		// Резервируем место под порцию в хвосте буфера
		void * area = buffer.prepare(PORTION);
		// Проверяем что резервирование выполнено
		ASSERT_NE(area, nullptr);
		// Заполняем зарезервированную область данными
		std::memset(area, static_cast <int> ('x'), PORTION);
		// Фиксируем записанную порцию
		ASSERT_EQ(buffer.commit(PORTION), PORTION);
		// Проверяем что порция доступна целиком
		ASSERT_EQ(buffer.size(), PORTION);
		// Освобождаем отданную порцию
		buffer.clear();
	}
	// Проверяем что прокачка 16 МБ данных не потребовала ни одной переаллокации
	ASSERT_EQ(buffer.capacity(), capacity);
}

/**
 * @brief Метод проверки роста хранилища с запасом при потоковой дозаписи
 *
 * @details Рост ровно до требуемого объёма означал бы переаллокацию на каждой
 *          дозаписи - потоковая запись состоит из множества мелких дозаписей подряд
 *
 */
TEST_F(BufferFixture, GeometricGrowthBufferTest){
	// Создаём буфер данных
	awh::buffer_t buffer;
	// Количество зафиксированных увеличений выделенной памяти
	size_t growths = 0;
	// Предыдущий объём выделенной памяти
	size_t previous = buffer.capacity();
	/**
	 * Выполняем множество мелких дозаписей подряд без извлечения данных
	 */
	for(size_t i = 0; i < 4096; i++){
		// Дописываем очередную мелкую порцию данных
		ASSERT_TRUE(buffer.push(std::string("0123456789")));
		// Если объём выделенной памяти вырос
		if(buffer.capacity() != previous){
			// Учитываем увеличение выделенной памяти
			++growths;
			// Запоминаем новый объём выделенной памяти
			previous = buffer.capacity();
		}
	}
	// Проверяем что все данные на месте
	ASSERT_EQ(buffer.size(), (4096u * 10u));
	/**
	 * Проверяем что рост оказался логарифмическим: при росте ровно до требуемого
	 * объёма увеличений было бы на порядки больше
	 */
	ASSERT_LT(growths, 32u);
}

/**
 * @brief Метод проверки ограничения фиксации зарезервированным объёмом
 *
 * @details Хранилище растёт с запасом, поэтому свободного места в хвосте больше
 *          запрошенного - фиксация сверх резервирования протащила бы в буфер
 *          неинициализированные байты
 *
 */
TEST_F(BufferFixture, CommitBeyondReservationBufferTest){
	// Создаём буфер данных
	awh::buffer_t buffer;
	// Выполняем прогрев буфера, чтобы в хвосте появился запас
	ASSERT_TRUE(buffer.push(std::string(4096, 'a')));
	// Освобождаем добавленные данные (хранилище сохраняется)
	buffer.clear();
	// Резервируем место под небольшую порцию данных
	void * area = buffer.prepare(16);
	// Проверяем что резервирование выполнено
	ASSERT_NE(area, nullptr);
	// Заполняем зарезервированную область данными
	std::memset(area, static_cast <int> ('z'), 16);
	// Проверяем что фиксация сверх зарезервированного объёма ограничена резервированием
	ASSERT_EQ(buffer.commit(4096), 16u);
	// Проверяем что в буфер попала ровно зарезервированная порция
	ASSERT_EQ(buffer.size(), 16u);
	// Проверяем что повторная фиксация без резервирования ничего не добавляет
	ASSERT_EQ(buffer.commit(16), 0u);
	// Проверяем что размер данных буфера не изменился
	ASSERT_EQ(buffer.size(), 16u);
}

/**
 * @brief Метод проверки перемещения объекта записи буфера
 *
 * @details Перемещённый объект записи обязан писать в ту же область,
 *          источник обязан стать невалидным и не фиксировать ничего
 *          при разрушении, а область назначения обязана зафиксироваться
 *          при разрушении перемещённого объекта
 *
 */
TEST_F(BufferFixture, WriterMoveBufferTest){
	// Создаём буфер данных
	awh::buffer_t buffer;
	// Данные для записи
	const std::string text = "moved";
	// Создаём объект записи и перемещаем его
	awh::buffer_t::Writer moved = [&]() {
		// Создаём исходный объект записи
		awh::buffer_t::Writer origin = buffer.write(text.size());
		// Перемещаем объект записи в возвращаемое значение
		return awh::buffer_t::Writer(std::move(origin));
	}();
	// Перемещённый объект обязан остаться валидным
	ASSERT_TRUE(moved.valid());
	// Пишем данные в перемещённую область
	::memcpy(moved.get(), text.data(), text.size());
	// Разрушаем перемещённый объект снятием фиксацией деструктором через блок
	{
		// Переносим владение объектом записи во временный блок
		awh::buffer_t::Writer scoped = std::move(moved);
		// Временный объект обязан остаться валидным после перемещения
		ASSERT_TRUE(scoped.valid());
		// Фиксируем записанные данные временным объектом
		scoped.commit(text.size());
	}
	// Проверяем что данные зафиксированы перемещённым объектом
	ASSERT_EQ(buffer.size(), text.size());
	// Проверяем содержимое буфера после перемещения записи
	ASSERT_EQ(std::string(static_cast <const char *> (buffer.data()), buffer.size()), text);
}

/**
 * @brief Метод проверки отказов добавления пустых данных в буфер
 *
 * @details Пустая строка, пустой текстовый вид, пустой буфер, пустой
 *          вектор и нулевой размер обязаны отказывать, не меняя буфер;
 *          reserve обязан готовить ёмкость без изменения содержимого
 *
 */
TEST_F(BufferFixture, PushRejectsEmptyBufferTest){
	// Создаём буфер данных
	awh::buffer_t buffer;
	// Добавляем опорные данные
	ASSERT_TRUE(buffer.push(std::string("base")));
	// Проверяем отказ добавления пустой строки
	ASSERT_FALSE(buffer.push(std::string("")));
	// Проверяем отказ добавления пустого текстового вида
	ASSERT_FALSE(buffer.push(std::string_view{}));
	// Проверяем отказ добавления пустого буфера перемещением
	awh::buffer_t emptyMoved;
	// Добавляем пустой буфер перемещением и проверяем отказ
	ASSERT_FALSE(buffer.push(std::move(emptyMoved)));
	// Проверяем отказ добавления пустого буфера по ссылке
	awh::buffer_t emptyRef;
	// Добавляем пустой буфер по ссылке и проверяем отказ
	ASSERT_FALSE(buffer.push(emptyRef));
	// Проверяем отказ добавления пустого вектора байт
	ASSERT_FALSE(buffer.push(std::vector <uint8_t> {}));
	// Проверяем отказ добавления нулевого размера
	ASSERT_FALSE(buffer.push("data", 0));
	// Проверяем отказ добавления по нулевому указателю
	ASSERT_FALSE(buffer.push(nullptr, 4));
	// Проверяем сохранение опорных данных после всех отказов
	ASSERT_EQ(std::string(static_cast <const char *> (buffer.data()), buffer.size()), "base");
	// Резервируем ёмкость буфера
	buffer.reserve(1024);
	// Проверяем что ёмкость после резервирования не меньше запроса
	ASSERT_GE(buffer.capacity(), 1024U);
	// Проверяем сохранение данных после резервирования
	ASSERT_EQ(std::string(static_cast <const char *> (buffer.data()), buffer.size()), "base");
	// Обмениваем буфер с пустым буфером
	awh::buffer_t empty;
	// Обмениваем содержимое буфера с пустым буфером
	buffer.swap(empty);
	// Проверяем что буфер стал пустым после обмена
	ASSERT_TRUE(buffer.empty());
	// Проверяем что пустой буфер получил опорные данные
	ASSERT_EQ(std::string(static_cast <const char *> (empty.data()), empty.size()), "base");
}

/**
 * @brief Метод проверки всех форм присваивания буфера
 *
 * @details Присваивание от строки, перемещаемой строки, вектора байт
 *          и другого буфера — копированием и перемещением — обязано
 *          ставить содержимое и размеры, перемещённый источник обязан
 *          опустеть, а присваивание пустого указателя обязано очистить
 *
 */
TEST_F(BufferFixture, AssignmentFormsBufferTest){
	// Создаём буфер данных
	awh::buffer_t buffer;
	// Присваиваем буферу строку литералом
	buffer = "literal";
	// Проверяем содержимое после присваивания литералом
	ASSERT_EQ(std::string(static_cast <const char *> (buffer.data()), buffer.size()), "literal");
	// Присваиваем буферу строку копированием
	const std::string copied = "copied";
	// Присваиваем буферу строку по ссылке
	buffer = copied;
	// Проверяем содержимое после копирования строки
	ASSERT_EQ(std::string(static_cast <const char *> (buffer.data()), buffer.size()), "copied");
	// Проверяем сохранение источника копирования
	ASSERT_EQ(copied, "copied");
	// Присваиваем буферу перемещаемую строку
	std::string movedText = "moved-text";
	// Присваиваем буферу строку перемещением
	buffer = std::move(movedText);
	// Проверяем содержимое после перемещения строки
	ASSERT_EQ(std::string(static_cast <const char *> (buffer.data()), buffer.size()), "moved-text");
	// Источник перемещения строки обязан очиститься
	ASSERT_TRUE(movedText.empty());
	// Присваиваем буферу вектор байт копированием
	const std::vector <uint8_t> bytes = {9, 8, 7};
	// Присваиваем буферу вектор байт по ссылке
	buffer = bytes;
	// Проверяем размер после копирования вектора
	ASSERT_EQ(buffer.size(), bytes.size());
	// Проверяем содержимое после копирования вектора
	ASSERT_TRUE(std::memcmp(buffer.data(), bytes.data(), bytes.size()) == 0);
	// Присваиваем буферу вектор байт перемещением
	std::vector <uint8_t> moveBytes = {1, 2, 3, 4};
	// Присваиваем буферу вектор байт перемещением
	buffer = std::move(moveBytes);
	// Проверяем размер после перемещения вектора
	ASSERT_EQ(buffer.size(), 4U);
	// Проверяем содержимое после перемещения вектора
	ASSERT_EQ(static_cast <const uint8_t *> (buffer.data())[3], 4);
	// Создаём второй буфер с опорными данными
	awh::buffer_t other;
	// Заполняем второй буфер данными
	ASSERT_TRUE(other.push(std::string("other-data")));
	// Присваиваем буферу второй буфер копированием
	buffer = other;
	// Проверяем содержимое после копирования буфера
	ASSERT_EQ(std::string(static_cast <const char *> (buffer.data()), buffer.size()), "other-data");
	// Проверяем сохранение источника копирования буфера
	ASSERT_EQ(std::string(static_cast <const char *> (other.data()), other.size()), "other-data");
	// Присваиваем буферу второй буфер перемещением
	buffer = std::move(other);
	// Проверяем содержимое после перемещения буфера
	ASSERT_EQ(std::string(static_cast <const char *> (buffer.data()), buffer.size()), "other-data");
	// Источник перемещения буфера обязан опустеть
	ASSERT_TRUE(other.empty());
	// Создаём буфер перемещающим конструктором
	awh::buffer_t constructed(std::move(buffer));
	// Проверяем содержимое сконструированного буфера
	ASSERT_EQ(std::string(static_cast <const char *> (constructed.data()), constructed.size()), "other-data");
	// Источник конструктора перемещения обязан опустеть
	ASSERT_TRUE(buffer.empty());
	// Присваиваем сконструированному буферу пустой указатель
	constructed = static_cast <const char *> (nullptr);
	// Буфер после пустого присваивания обязан очиститься
	ASSERT_TRUE(constructed.empty());
	// Проверяем числовое преобразование пустого буфера
	ASSERT_EQ(static_cast <size_t> (constructed), 0U);
}

/**
 * @brief Метод проверки нормализации сырого буфера и преобразований
 *
 * @details raw() на буфере со смещённым началом обязан нормализовать
 *          хранилище: полезные данные в начале и размер равен размеру
 *          данных; на пустом буфере raw() обязан освободить память
 *
 */
TEST_F(BufferFixture, RawNormalizationBufferTest){
	// Создаём буфер данных
	awh::buffer_t buffer;
	// Заполняем буфер данными
	ASSERT_TRUE(buffer.push(std::string("0123456789")));
	// Извлекаем данные с головы: начало диапазона смещается
	buffer.consume(4);
	// Получаем сырой буфер после смещения
	const std::vector <uint8_t> & raw = buffer.raw();
	// Сырой буфер обязан содержать только полезные данные остатка
	ASSERT_EQ(raw.size(), 6U);
	// Сырой буфер обязан начинаться с остатка данных
	ASSERT_EQ(std::string(reinterpret_cast <const char *> (raw.data()), raw.size()), "456789");
	// Проверяем преобразование в вектор байт того же содержимого
	const std::vector <uint8_t> & converted = static_cast <const std::vector <uint8_t> &> (buffer);
	// Преобразованный вектор обязан совпасть с сырым
	ASSERT_EQ(converted, raw);
	// Проверяем числовое преобразование буфера
	ASSERT_EQ(static_cast <size_t> (buffer), 6U);
	// Проверяем указательное преобразование в символьный указатель
	const char * text = static_cast <const char *> (buffer);
	// Символьный указатель обязан указать на начало полезных данных
	ASSERT_EQ(std::string(text, buffer.size()), "456789");
	// Проверяем указательное преобразование в байтовый указатель
	const uint8_t * bytes = static_cast <const uint8_t *> (buffer);
	// Байтовый указатель обязан совпасть с данными сырого буфера
	ASSERT_EQ(bytes, raw.data());
	// Очищаем буфер целиком
	buffer.clear();
	// Получаем сырой буфер пустого буфера
	const std::vector <uint8_t> & emptyRaw = buffer.raw();
	// Сырой буфер пустого буфера обязан быть пустым
	ASSERT_TRUE(emptyRaw.empty());
	// Ёмкость пустого буфера после raw() обязана освободиться
	ASSERT_EQ(buffer.capacity(), 0U);
}

/**
 * @brief Метод проверки обхода буфера итераторами
 *
 * @details Итераторы обязаны идти от первого элемента к конечному
 *          по порядку добавления, разыменование обязано давать значения,
 *          а сравнение итераторов обязано различать позиции
 *
 */
TEST_F(BufferFixture, IteratorTraversalBufferTest){
	// Создаём буфер данных
	awh::buffer_t buffer;
	/**
	 * Добавляем элементы по порядку
	 */
	for(uint16_t value : std::vector <uint16_t> ({10, 20, 30}))
		// Добавляем элемент в буфер
		ASSERT_TRUE(buffer.push(value));
	// Собранные итератором значения
	std::vector <uint16_t> collected;
	/**
	 * Обходим буфер итератором от начала до конца
	 */
	for(auto it = buffer.begin <uint16_t> (); it != buffer.end <uint16_t> (); ++it)
		// Собираем очередное значение итератора
		collected.push_back(*it);
	// Итератор обязан собрать значения по порядку добавления
	ASSERT_EQ(collected, std::vector <uint16_t> ({10, 20, 30}));
	// Проверяем сравнение начального и конечного итераторов
	ASSERT_NE(buffer.begin <uint16_t> (), buffer.end <uint16_t> ());
	// Проверяем разыменование через указатель итератора
	ASSERT_EQ(*buffer.begin <uint16_t> (), 10);
	// Константный буфер для const-обхода
	const awh::buffer_t & view = buffer;
	// Собранные const-итератором значения
	std::vector <uint16_t> constCollected;
	/**
	 * Обходим const-буфер const-итератором
	 */
	for(auto it = view.begin <uint16_t> (); it != view.end <uint16_t> (); ++it)
		// Собираем очередное значение const-итератора
		constCollected.push_back(*it);
	// Const-итератор обязан собрать те же значения
	ASSERT_EQ(constCollected, std::vector <uint16_t> ({10, 20, 30}));
	// Проверяем разыменование cbegin const-буфера против begin
	ASSERT_EQ(*view.cbegin <uint16_t> (), *view.begin <uint16_t> ());
	// Проверяем различие cbegin и cend const-буфера
	ASSERT_TRUE(view.cbegin <uint16_t> () != view.cend <uint16_t> ());
}

/**
 * @brief Метод проверки копирования конструктором, сравнения и потоков
 *
 * @details Копирующий конструктор обязан дать равный независимый буфер,
 *          сравнение обязано различать равные, пустые и разные буферы,
 *          а потоковый ввод-вывод обязан roundtrip-ить содержимое
 *
 */
TEST_F(BufferFixture, CopyConstructCompareStreamBufferTest){
	// Создаём исходный буфер данных
	awh::buffer_t origin;
	// Заполняем исходный буфер данными
	ASSERT_TRUE(origin.push(std::string("stream-data")));
	// Создаём копию копирующим конструктором
	awh::buffer_t copied(origin);
	// Проверяем равенство копии исходному буферу
	ASSERT_EQ(copied, origin);
	// Изменяем копию
	copied.clear();
	// Проверяем неравенство после очистки копии
	ASSERT_FALSE(copied == origin);
	// Проверяем сохранение исходного буфера после очистки копии
	ASSERT_EQ(std::string(static_cast <const char *> (origin.data()), origin.size()), "stream-data");
	// Проверяем равенство двух пустых буферов
	awh::buffer_t emptyA;
	// Создаём второй пустой буфер
	awh::buffer_t emptyB;
	// Пустые буферы обязаны быть равны
	ASSERT_EQ(emptyA, emptyB);
	// Проверяем неравенство буферов разного размера
	ASSERT_FALSE(emptyA == origin);
	// Выводим буфер в поток
	std::ostringstream out;
	// Записываем буфер в поток вывода
	out << origin;
	// Поток обязан содержать содержимое буфера
	ASSERT_EQ(out.str(), "stream-data");
	// Вводим текст из потока обратно в буфер
	std::istringstream in("stream-data");
	// Создаём буфер приёма из потока
	awh::buffer_t received;
	// Читаем текст из потока в буфер
	in >> received;
	// Принятый буфер обязан совпасть с исходным содержимым
	ASSERT_EQ(std::string(static_cast <const char *> (received.data()), received.size()), "stream-data");
	// Проверяем ввод из пустого потока: буфер обязан остаться прежним
	std::istringstream emptyIn("");
	// Читаем пустой поток в буфер
	emptyIn >> received;
	// Буфер после пустого ввода обязан сохраниться
	ASSERT_EQ(std::string(static_cast <const char *> (received.data()), received.size()), "stream-data");
}

TEST_F(BufferFixture, PushTextAndNullRefusalsBufferTest){
	// Создаём буфер данных
	awh::buffer_t buffer;
	// Добавляем текст узкой строкой в буфер
	ASSERT_TRUE(buffer.push("text-data"));
	// Добавляем текст с явной длиной в буфер
	ASSERT_TRUE(buffer.push("tail", static_cast <size_t> (4)));
	// Проверяем содержимое после текстовых добавлений
	ASSERT_EQ(std::string(static_cast <const char *> (buffer.data()), buffer.size()), "text-datatail");
	// Проверяем отказ добавления пустого указателя
	ASSERT_FALSE(buffer.push(static_cast <const char *> (nullptr)));
	// Проверяем отказ добавления пустой строки
	ASSERT_FALSE(buffer.push(""));
	// Проверяем отказ добавления пустого буфера
	awh::buffer_t empty;
	// Добавление пустого буфера обязано отказать
	ASSERT_FALSE(buffer.push(empty));
	// Проверяем отказ добавления пустого вектора байт
	ASSERT_FALSE(buffer.push(std::vector <uint8_t>()));
	// Проверяем неизменность содержимого после отказов
	ASSERT_EQ(std::string(static_cast <const char *> (buffer.data()), buffer.size()), "text-datatail");
}

TEST_F(BufferFixture, PushBufferFormsAndRefusalsBufferTest){
	// Создаём буфер данных
	awh::buffer_t buffer;
	// Создаём второй буфер с данными для перемещения
	awh::buffer_t moved;
	// Заполняем второй буфер данными
	ASSERT_TRUE(moved.push(std::string("moved-buffer-data")));
	// Добавляем второй буфер перемещением в пустой буфер
	ASSERT_TRUE(buffer.push(std::move(moved)));
	// Проверяем содержимое после перемещения в пустой буфер
	ASSERT_EQ(std::string(static_cast <const char *> (buffer.data()), buffer.size()), "moved-buffer-data");
	// Источник перемещения обязан опустеть
	ASSERT_TRUE(moved.empty());
	// Создаём третий буфер с данными для дописывания
	awh::buffer_t tail;
	// Заполняем третий буфер данными
	ASSERT_TRUE(tail.push(std::string("-tail")));
	// Добавляем третий буфер перемещением в непустой буфер
	ASSERT_TRUE(buffer.push(std::move(tail)));
	// Проверяем содержимое после дописывания перемещением
	ASSERT_EQ(std::string(static_cast <const char *> (buffer.data()), buffer.size()), "moved-buffer-data-tail");
	// Источник дописывания обязан опустеть после успеха
	ASSERT_TRUE(tail.empty());
	// Проверяем отказ добавления пустого буфера перемещением
	ASSERT_FALSE(buffer.push(awh::buffer_t()));
	// Проверяем отказ добавления пустого вектора байт
	ASSERT_FALSE(buffer.push(std::vector <uint8_t>()));
	// Проверяем неизменность содержимого после отказов
	ASSERT_EQ(std::string(static_cast <const char *> (buffer.data()), buffer.size()), "moved-buffer-data-tail");
}

TEST_F(BufferFixture, PushFormsPrepareZeroAndIndexedBufferTest){
	// Создаём буфер данных
	awh::buffer_t buffer;
	// Добавляем текст представлением string_view в буфер
	ASSERT_TRUE(buffer.push(std::string_view("view-data")));
	// Добавляем непустой байтовый вектор в буфер
	ASSERT_TRUE(buffer.push(std::vector <uint8_t> {'-', 'v', 'e', 'c'}));
	// Добавляем непустой буфер копированием в буфер
	awh::buffer_t extra;
	// Заполняем буфер копирования данными
	ASSERT_TRUE(extra.push(std::string("-buf")));
	// Добавляем буфер копированием в основной буфер
	ASSERT_TRUE(buffer.push(extra));
	// Проверяем содержимое после добавлений всеми формами
	ASSERT_EQ(std::string(static_cast <const char *> (buffer.data()), buffer.size()), "view-data-vec-buf");
	// Заготовка нулевого размера обязана отказать пустым указателем
	ASSERT_EQ(buffer.prepare(0), nullptr);
	// Число элементов буфера обязано считаться по размеру элемента
	ASSERT_EQ(buffer.count <uint8_t> (), buffer.size() / sizeof(uint8_t));
	// Устанавливаем значение по индексу внутри данных
	buffer.set <uint8_t> (static_cast <uint8_t> ('V'), 0);
	// Установленное значение обязано читаться обратно по тому же индексу
	ASSERT_EQ(buffer.at <uint8_t> (0), static_cast <uint8_t> ('V'));
	// Чтение за пределами числа элементов обязано дать нуль
	ASSERT_EQ(buffer.at <uint8_t> (buffer.size() + 100), static_cast <uint8_t> (0));
	// Установка значения за пределами числа элементов обязана молчать без смены содержимого
	buffer.set <uint8_t> (static_cast <uint8_t> ('Z'), buffer.size() + 100);
	// Содержимое после отказа записи по индексу обязано сохраниться
	ASSERT_EQ(std::string(static_cast <const char *> (buffer.data()), buffer.size()).at(0), 'V');
	// Пустой буфер обязан считать элементы нулём
	awh::buffer_t empty;
	// Число элементов пустого буфера обязано быть нулевым
	ASSERT_EQ(empty.count <uint8_t> (), 0U);
	// Данные пустого буфера обязаны отсутствовать
	ASSERT_EQ(empty.data(), nullptr);
	// Полный сброс буфера обязан освободить память и опустошить содержимое
	buffer.reset();
	// Содержимое после полного сброса обязано отсутствовать
	ASSERT_TRUE(buffer.empty());
	// Размер после полного сброса обязан быть нулевым
	ASSERT_EQ(buffer.size(), 0U);
}

/**
 * @brief Проверка индексированного доступа к пустому буферу
 *
 * @details Чтение по индексу пустого буфера обязано дать нуль, а установка
 *          по индексу обязана молчать без создания данных
 *
 */
TEST_F(BufferFixture, IndexedAccessOnEmptyBufferTest){
	// Пустой буфер без данных
	awh::buffer_t empty;
	// Чтение по нулевому индексу пустого буфера обязано дать нуль
	ASSERT_EQ(empty.at <uint8_t> (0), static_cast <uint8_t> (0));
	// Чтение по большому индексу пустого буфера обязано дать нуль
	ASSERT_EQ(empty.at <uint32_t> (424242), static_cast <uint32_t> (0));
	// Установка по нулевому индексу пустого буфера обязана молчать
	empty.set <uint8_t> (static_cast <uint8_t> ('Z'), 0);
	// Буфер после установки по индексу обязан остаться пустым
	ASSERT_TRUE(empty.empty());
	// Размер буфера после установки по индексу обязан остаться нулевым
	ASSERT_EQ(empty.size(), 0U);
	// Данные буфера после установки по индексу обязаны отсутствовать
	ASSERT_EQ(empty.data(), nullptr);
}

/**
 * @brief Проверка итераторов буфера узкими типами
 *
 * @details Начало и конец для каждого узкого типа обязаны различаться на
 *          непустом буфере, разыменование начала обязано давать первое
 *          значение, а обход обязан собирать значения по порядку
 *
 */
TEST_F(BufferFixture, NarrowIteratorsBufferTest){
	// Буфер проверки знакового октета
	awh::buffer_t tiny;
	// Добавляем знаковое значение в один октет
	ASSERT_TRUE(tiny.push(static_cast <signed char> (7)));
	// Добавляем второе знаковое значение в один октет
	ASSERT_TRUE(tiny.push(static_cast <signed char> (9)));
	// Первое значение обязано читаться началом узкого итератора
	ASSERT_EQ(*tiny.begin <signed char> (), static_cast <signed char> (7));
	// Начало и конец узкого итератора обязаны различаться
	ASSERT_NE(tiny.begin <signed char> (), tiny.end <signed char> ());
	// Буфер проверки короткого типа
	awh::buffer_t small;
	// Добавляем короткое значение
	ASSERT_TRUE(small.push(static_cast <short> (300)));
	// Добавляем второе короткое значение
	ASSERT_TRUE(small.push(static_cast <short> (301)));
	// Первое значение обязано читаться началом короткого итератора
	ASSERT_EQ(*small.begin <short> (), static_cast <short> (300));
	// Конец короткого итератора обязан отличаться от начала
	ASSERT_NE(small.begin <short> (), small.end <short> ());
	// Буфер проверки длинного типа
	awh::buffer_t wide;
	// Добавляем длинное значение
	ASSERT_TRUE(wide.push(static_cast <long> (70000L)));
	// Добавляем наибольшее целое значение
	ASSERT_TRUE(wide.push(static_cast <long long> (5000000000LL)));
	// Первое значение обязано читаться началом длинного итератора
	ASSERT_EQ(*wide.begin <long> (), static_cast <long> (70000L));
	// Конец длинного итератора обязан отличаться от начала
	ASSERT_NE(wide.begin <long> (), wide.end <long> ());
	// Буфер проверки беззнаковых типов
	awh::buffer_t plain;
	// Добавляем беззнаковое значение наибольшей разрядности
	ASSERT_TRUE(plain.push(static_cast <unsigned long> (4000000000UL)));
	// Добавляем беззнаковое короткое значение
	ASSERT_TRUE(plain.push(static_cast <unsigned short> (513)));
	// Первое значение обязано читаться началом беззнакового итератора
	ASSERT_EQ(*plain.begin <unsigned long> (), static_cast <unsigned long> (4000000000UL));
	// Конец беззнакового итератора обязан отличаться от начала
	ASSERT_NE(plain.begin <unsigned long> (), plain.end <unsigned long> ());
	// Конец беззнакового наибольшего итератора обязан отличаться от начала того же буфера
	ASSERT_NE(plain.begin <unsigned long long> (), plain.end <unsigned long long> ());
	// Конец беззнакового целого итератора обязан отличаться от начала
	ASSERT_NE(plain.begin <unsigned int> (), plain.end <unsigned int> ());
	// Буфер проверки вещественных типов
	awh::buffer_t real;
	// Добавляем вещественное значение одинарной точности
	ASSERT_TRUE(real.push(static_cast <float> (1.5F)));
	// Добавляем вещественное значение двойной точности
	ASSERT_TRUE(real.push(2.5));
	// Первое значение обязано читаться началом вещественного итератора
	ASSERT_EQ(*real.begin <float> (), 1.5F);
	// Буфер проверки точного вещественного типа отдельно
	awh::buffer_t precise;
	// Добавляем вещественное значение двойной точности в отдельный буфер
	ASSERT_TRUE(precise.push(2.5));
	// Первое значение обязано читаться началом точного вещественного итератора по своему буферу
	ASSERT_EQ(*precise.begin <double> (), 2.5);
	// Конец вещественного итератора обязан отличаться от начала
	ASSERT_NE(real.begin <float> (), real.end <float> ());
	// Конец точного вещественного итератора обязан отличаться от начала
	ASSERT_NE(real.begin <double> (), real.end <double> ());
	// Первое значение обязано читаться константным началом узкого итератора
	ASSERT_EQ(*static_cast <const awh::buffer_t &> (tiny).begin <signed char> (), static_cast <signed char> (7));
	// Константное начало и конец узкого итератора обязаны различаться
	ASSERT_NE(static_cast <const awh::buffer_t &> (tiny).begin <signed char> (), static_cast <const awh::buffer_t &> (tiny).end <signed char> ());
	// Константное начало символьного итератора обязано отличаться от конца
	ASSERT_NE(static_cast <const awh::buffer_t &> (tiny).begin <char> (), static_cast <const awh::buffer_t &> (tiny).end <char> ());
	// Константное начало и конец наибольшего целого итератора обязаны различаться
	ASSERT_NE(static_cast <const awh::buffer_t &> (wide).begin <long long> (), static_cast <const awh::buffer_t &> (wide).end <long long> ());
	// Константное начало и конец вещественного итератора обязаны различаться
	ASSERT_NE(static_cast <const awh::buffer_t &> (real).begin <float> (), static_cast <const awh::buffer_t &> (real).end <float> ());
	// Константное начало и конец точного вещественного итератора обязаны различаться
	ASSERT_NE(static_cast <const awh::buffer_t &> (precise).begin <double> (), static_cast <const awh::buffer_t &> (precise).end <double> ());
	// Константное начало и конец целого итератора обязаны различаться
	ASSERT_NE(static_cast <const awh::buffer_t &> (tiny).begin <int> (), static_cast <const awh::buffer_t &> (tiny).end <int> ());
}

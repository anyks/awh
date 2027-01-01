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
 * @brief Статические тесты бинарной очереди — проверка создания и сброса объекта модуля,
 *        а также корректности добавления, чтения и извлечения записей произвольного размера и контроля лимитов
 *
 * @copyright Copyright © 2025
 *
 */

/**
 * Подключаем заголовочный файлы проекта
 */
#include "queue.hpp"

/**
 * Стандартные заголовочные файлы нитей и времени для ожидания пустой очереди
 */
#include <chrono>
#include <thread>

/**
 * @brief Метод инициализации тестовой среды
 *
 */
TEST_F(QueueFixture, CreateQueueTest){
	// Проверяем создание объекта очереди
	ASSERT_TRUE(this->_queue != nullptr);
	// Очищаем объект очереди
	this->_queue.reset();
	// Проверяем удаление объекта очереди
	ASSERT_TRUE(this->_queue == nullptr);
}

/**
 * @brief Метод очистки тестовой среды
 *
 */
TEST_F(QueueFixture, ResetAndCreateQueueTest){
	// Проверяем создание объекта очереди
	ASSERT_TRUE(this->_queue != nullptr);
	// Очищаем объект очереди
	this->_queue.reset();
	// Проверяем удаление объекта очереди
	ASSERT_TRUE(this->_queue == nullptr);
	// Создаём объект очереди
	this->_queue = std::make_unique <awh::queue_t> ();
	// Проверяем создание объекта очереди
	ASSERT_TRUE(this->_queue != nullptr);
}

/**
 * @brief Метод очистки тестовой среды
 *
 */
TEST_F(QueueFixture, ReCreateQueueTest){
	// Проверяем создание объекта очереди
	ASSERT_TRUE(this->_queue != nullptr);
	// Cоздаём объект очереди заново
	this->_queue = std::make_unique <awh::queue_t> ();
	// Проверяем создание объекта очереди
	ASSERT_TRUE(this->_queue != nullptr);
}

/**
 * @brief Проверка полного цикла записей очереди
 *
 * @details Добавленные записи обязаны читаться в порядке добавления
 *          через data/size с commit чтения, count обязан уменьшаться
 *          на каждой извлечённой записи, а после опустошения очередь
 *          обязана принимать новые записи снова
 *
 */
TEST_F(QueueFixture, PushPopCycleQueueTest){
	// Очищаем очередь фикстуры
	this->_queue->clear();
	// Устанавливаем просторный лимит памяти проверки
	this->_queue->setMaxMemory(65536);
	// Устанавливаем просторный лимит записей проверки
	this->_queue->setMaxRecords(65536);
	// Список чисел для добавления в очередь
	const std::vector <size_t> numbers = {111, 222, 333};
	/**
	 * Перебираем числа и добавляем их в очередь
	 */
	for(auto & number : numbers)
		// Добавляем очередное число в очередь
		this->_queue->push(&number, sizeof(number));
	// Проверяем количество записей после добавлений
	ASSERT_EQ(this->_queue->count(), numbers.size());
	// Проверяем непустоту очереди после добавлений
	ASSERT_FALSE(this->_queue->empty());
	// Индекс очередного извлекаемого числа
	size_t index = 0;
	/**
	 * Извлекаем записи по одной, пока очередь не опустеет
	 */
	while(!this->_queue->empty()){
		// Извлекаемое число
		size_t number = 0;
		// Копируем данные головной записи в число
		::memcpy(&number, this->_queue->data(), this->_queue->size());
		// Фиксируем прочитанный размер записи
		this->_queue->commit(this->_queue->size());
		// Проверяем извлечённое число против эталона по порядку
		ASSERT_EQ(number, numbers.at(index));
		// Удаляем головную запись из очереди
		this->_queue->pop();
		// Увеличиваем индекс очередной записи
		index++;
	}
	// Проверяем что все записи извлечены по порядку
	ASSERT_EQ(index, numbers.size());
	// Проверяем нулевое количество записей после опустошения
	ASSERT_EQ(this->_queue->count(), 0U);
	// Добавляем запись в опустошённую очередь повторно
	const size_t again = 444;
	// Добавляем очередное число в очередь
	this->_queue->push(&again, sizeof(again));
	// Проверяем количество записей после повторного добавления
	ASSERT_EQ(this->_queue->count(), 1U);
	// Извлекаемое повторно число
	size_t replayed = 0;
	// Копируем данные головной записи в число
	::memcpy(&replayed, this->_queue->data(), this->_queue->size());
	// Проверяем повторное извлечение
	ASSERT_EQ(replayed, again);
}

/**
 * @brief Проверка отказов очереди по лимитам и нулевым входам
 *
 * @details Добавление сверх лимита памяти и сверх лимита записей
 *          обязано отказывать предсказуемо, нулевой размер и нулевой
 *          указатель обязаны отказывать, а существующие записи при
 *          этом обязаны сохраняться
 *
 */
TEST_F(QueueFixture, LimitsAndZeroInputQueueTest){
	// Очищаем очередь фикстуры и освобождаем память
	this->_queue->reset();
	// Устанавливаем малый лимит памяти очереди
	this->_queue->setMaxMemory(64);
	// Устанавливаем малый лимит записей очереди
	this->_queue->setMaxRecords(2);
	// Проверяем отказ добавления с нулевым размером
	ASSERT_EQ(this->_queue->push("data", 0), 0U);
	// Проверяем отказ добавления по нулевому указателю
	ASSERT_EQ(this->_queue->push(nullptr, 4), 0U);
	// Добавляем первую запись в пределах лимитов
	const size_t first = 1001;
	// Добавляем первую запись и запоминаем текущий размер очереди
	const size_t firstSize = this->_queue->push(&first, sizeof(first));
	// Первая запись обязана добавиться, возврат равен количеству записей
	ASSERT_EQ(firstSize, 1U);
	// Добавляем вторую запись в пределах лимита записей
	const size_t second = 2002;
	// Добавляем вторую запись и запоминаем текущий размер очереди
	const size_t secondSize = this->_queue->push(&second, sizeof(second));
	// Вторая запись обязана добавиться, возврат равен количеству записей
	ASSERT_EQ(secondSize, 2U);
	// Проверяем количество записей на лимите
	ASSERT_EQ(this->_queue->count(), 2U);
	// Добавляем третью запись сверх лимита записей
	const size_t third = 3003;
	// Добавляем третью запись сверх лимита: возврат остаётся текущим размером
	ASSERT_EQ(this->_queue->push(&third, sizeof(third)), 2U);
	// Проверяем сохранение количества записей после отказа
	ASSERT_EQ(this->_queue->count(), 2U);
	// Удаляем головную запись, освобождая место по записям
	this->_queue->pop();
	// Проверяем остаток после удаления головной записи
	ASSERT_EQ(this->_queue->count(), 1U);
	// Добавляем запись сверх малого лимита памяти
	std::vector <uint8_t> huge(4096, 0xAB);
	// Добавляем большую запись сверх лимита памяти: возврат остаётся текущим размером
	ASSERT_EQ(this->_queue->push(huge.data(), huge.size()), 1U);
	// Проверяем сохранение оставшейся записи после отказа по памяти
	ASSERT_EQ(this->_queue->count(), 1U);
	// Извлекаемая оставшаяся запись обязана совпасть со второй
	size_t survived = 0;
	// Копируем данные головной записи в число
	::memcpy(&survived, this->_queue->data(), this->_queue->size());
	// Проверяем сохранность второй записи
	ASSERT_EQ(survived, second);
}

/**
 * @brief Проверка сброса памяти очереди и переключения безопасности потоков
 *
 * @details reset на непустой очереди обязан освобождать хранилище,
 *          после чего очередь обязана принимать записи снова;
 *          переключение безопасности потоков обязано не ломать обмен
 *
 */
TEST_F(QueueFixture, ResetAndThreadSafetyQueueTest){
	// Очищаем очередь фикстуры и освобождаем память
	this->_queue->reset();
	// Устанавливаем просторный лимит памяти проверки
	this->_queue->setMaxMemory(65536);
	// Устанавливаем просторный лимит записей проверки
	this->_queue->setMaxRecords(65536);
	// Добавляем запись в очередь
	const size_t value = 777;
	// Добавляем запись в очередь
	this->_queue->push(&value, sizeof(value));
	// Проверяем непустоту очереди перед сбросом
	ASSERT_FALSE(this->_queue->empty());
	// Сбрасываем память непустой очереди
	this->_queue->reset();
	// Проверяем нулевую ёмкость после сброса памяти
	ASSERT_EQ(this->_queue->capacity(), 0U);
	// Проверяем нулевое количество записей после сброса
	ASSERT_EQ(this->_queue->count(), 0U);
	// Выключаем безопасность потоков очереди
	this->_queue->threadSafety(false);
	// Добавляем запись при выключенной безопасности потоков
	this->_queue->push(&value, sizeof(value));
	// Проверяем количество записей после добавления
	ASSERT_EQ(this->_queue->count(), 1U);
	// Извлекаемое число при выключенной безопасности потоков
	size_t read = 0;
	// Копируем данные головной записи в число
	::memcpy(&read, this->_queue->data(), this->_queue->size());
	// Проверяем извлечённое число
	ASSERT_EQ(read, value);
	// Включаем безопасность потоков очереди обратно
	this->_queue->threadSafety(true);
	// Удаляем запись при включённой безопасности потоков
	this->_queue->pop();
	// Проверяем пустоту очереди после удаления
	ASSERT_TRUE(this->_queue->empty());
	// Сбрасываем память второй раз на пустой очереди: отказа быть не должно
	this->_queue->reset();
	// Проверяем нулевую ёмкость после второго сброса
	ASSERT_EQ(this->_queue->capacity(), 0U);
}

/**
 * @brief Проверка перемещения, копирования и обмена очередями
 *
 * @details Перемещённая очередь обязана передать записи и опустошить
 *          источник, копия обязана сохранить источник, а обмен двух
 *          непустых очередей обязан обменять содержимое и счётчики
 *
 */
TEST_F(QueueFixture, MoveCopySwapQueueTest){
	// Очищаем очередь фикстуры и освобождаем память
	this->_queue->reset();
	// Устанавливаем просторные лимиты проверки
	this->_queue->setMaxMemory(65536);
	// Устанавливаем просторный лимит записей проверки
	this->_queue->setMaxRecords(65536);
	// Добавляем запись в очередь
	const size_t value = 31337;
	// Добавляем запись в очередь
	this->_queue->push(&value, sizeof(value));
	// Создаём копию очереди
	awh::queue_t copied(*this->_queue);
	// Проверяем количество записей копии
	ASSERT_EQ(copied.count(), 1U);
	// Извлекаемое число копии
	size_t copiedValue = 0;
	// Копируем данные головной записи копии в число
	::memcpy(&copiedValue, copied.data(), copied.size());
	// Проверяем значение копии
	ASSERT_EQ(copiedValue, value);
	// Проверяем сохранение источника копирования
	ASSERT_EQ(this->_queue->count(), 1U);
	// Создаём перемещённую очередь из фикстурной
	awh::queue_t moved(std::move(*this->_queue));
	// Проверяем количество записей перемещённой очереди
	ASSERT_EQ(moved.count(), 1U);
	// Проверяем опустошение источника перемещения
	ASSERT_EQ(this->_queue->count(), 0U);
	// Извлекаемое число перемещённой очереди
	size_t movedValue = 0;
	// Копируем данные головной записи перемещённой очереди в число
	::memcpy(&movedValue, moved.data(), moved.size());
	// Проверяем значение перемещённой очереди
	ASSERT_EQ(movedValue, value);
	// Создаём вторую очередь с другой записью для обмена
	awh::queue_t other;
	// Добавляем запись во вторую очередь
	const size_t otherValue = 555;
	// Добавляем значение во вторую очередь
	other.push(&otherValue, sizeof(otherValue));
	// Обмениваем перемещённую очередь со второй очередью
	moved.swap(other);
	// Проверяем количество записей после обмена
	ASSERT_EQ(moved.count(), 1U);
	ASSERT_EQ(other.count(), 1U);
	// Извлекаемое число первой очереди после обмена
	size_t firstValue = 0;
	// Копируем данные головной записи первой очереди в число
	::memcpy(&firstValue, moved.data(), moved.size());
	// Первая очередь обязана получить значение второй
	ASSERT_EQ(firstValue, otherValue);
	// Извлекаемое число второй очереди после обмена
	size_t secondValue = 0;
	// Копируем данные головной записи второй очереди в число
	::memcpy(&secondValue, other.data(), other.size());
	// Вторая очередь обязана получить прежнее значение первой
	ASSERT_EQ(secondValue, value);
	// Обмениваем очередь с самой собой: состояние обязано сохраниться
	moved.swap(moved);
	// Проверяем количество записей после обмена с собой
	ASSERT_EQ(moved.count(), 1U);
	// Извлекаемое число после обмена с собой
	size_t selfValue = 0;
	// Копируем данные головной записи в число
	::memcpy(&selfValue, moved.data(), moved.size());
	// Значение после обмена с собой обязано сохраниться
	ASSERT_EQ(selfValue, otherValue);
}

/**
 * @brief Проверка компактизации и отказа переполнения очереди
 *
 * @details После извлечения головных записей освобождённое место в
 *          начале буфера обязано переиспользоваться компактизацией,
 *          а запись, не помещающаяся в лимит даже после неё, обязана
 *          отказывать, сохраняя оставшиеся записи
 *
 */
TEST_F(QueueFixture, CompactionAndOverflowQueueTest){
	// Очищаем очередь фикстуры и освобождаем память
	this->_queue->reset();
	// Устанавливаем лимит памяти ровно под несколько записей
	this->_queue->setMaxMemory(96);
	// Устанавливаем просторный лимит записей проверки
	this->_queue->setMaxRecords(64);
	/**
	 * Добавляем четыре записи по восемь байт данных
	 */
	for(size_t i = 0; i < 4; i++){
		// Очередное значение записи
		const size_t value = (1000 + i);
		// Добавляем запись в очередь малым куском
		this->_queue->push(&value, sizeof(value));
	}
	// Проверяем количество записей перед извлечением
	ASSERT_EQ(this->_queue->count(), 4U);
	// Извлекаем две головные записи: начало буфера освобождается
	this->_queue->pop();
	this->_queue->pop();
	// Проверяем остаток после извлечения
	ASSERT_EQ(this->_queue->count(), 2U);
	/**
	 * Добавляем ещё записи: компактизация обязана переиспользовать освобождённое место
	 */
	for(size_t i = 0; i < 2; i++){
		// Очередное значение записи
		const size_t value = (2000 + i);
		// Добавляем запись в очередь после компактизации
		this->_queue->push(&value, sizeof(value));
	}
	// Проверяем количество записей после компактизации
	ASSERT_EQ(this->_queue->count(), 4U);
	// Извлекаемое число после компактизации обязано быть третьей исходной записью
	size_t head = 0;
	// Копируем данные головной записи в число
	::memcpy(&head, this->_queue->data(), this->_queue->size());
	// Головная запись после компактизации обязана сохранить порядок
	ASSERT_EQ(head, 1002U);
	// Добавляем запись заведомо сверх лимита памяти
	std::vector <uint8_t> huge(4096, 0xCD);
	// Добавляем большую запись и запоминаем текущий размер очереди
	const size_t refused = this->_queue->push(huge.data(), huge.size());
	// Возврат обязан остаться текущим размером без добавления
	ASSERT_EQ(refused, 4U);
	// Проверяем неизменность количества записей после отказа
	ASSERT_EQ(this->_queue->count(), 4U);
	// Извлекаемая головная запись обязана уцелеть после отказа
	size_t survived = 0;
	// Копируем данные головной записи в число
	::memcpy(&survived, this->_queue->data(), this->_queue->size());
	// Головная запись обязана сохраниться после отказа переполнения
	ASSERT_EQ(survived, 1002U);
}

/**
 * @brief Проверка обмена и перемещения при включённой потокобезопасности
 *
 * @details Swap и перемещающий конструктор при включённой безопасности
 *          потоков обязаны захватывать обе блокировки и сохранять
 *          содержимое: обмен двух очередей обязан обменять записи,
 *          а перемещение обязано передать записи с опустошением источника
 *
 */
TEST_F(QueueFixture, ThreadSafeSwapMoveQueueTest){
	// Очищаем очередь фикстуры и освобождаем память
	this->_queue->reset();
	// Устанавливаем просторный лимит памяти проверки
	this->_queue->setMaxMemory(65536);
	// Устанавливаем просторный лимит записей проверки
	this->_queue->setMaxRecords(65536);
	// Включаем безопасность потоков фикстурной очереди
	this->_queue->threadSafety(true);
	// Добавляем запись в фикстурную очередь
	const size_t first = 7001;
	// Добавляем первую запись в очередь
	this->_queue->push(&first, sizeof(first));
	// Создаём вторую очередь с включённой безопасностью потоков
	awh::queue_t other;
	// Устанавливаем просторный лимит памяти второй очереди
	other.setMaxMemory(65536);
	// Устанавливаем просторный лимит записей второй очереди
	other.setMaxRecords(65536);
	// Включаем безопасность потоков второй очереди
	other.threadSafety(true);
	// Добавляем запись во вторую очередь
	const size_t second = 7002;
	// Добавляем вторую запись в очередь
	other.push(&second, sizeof(second));
	// Обмениваем очереди при включённых блокировках обеих
	this->_queue->swap(other);
	// Извлекаемое число фикстурной очереди после обмена
	size_t firstRead = 0;
	// Копируем данные головной записи в число
	::memcpy(&firstRead, this->_queue->data(), this->_queue->size());
	// Фикстурная очередь обязана получить значение второй
	ASSERT_EQ(firstRead, second);
	// Извлекаемое число второй очереди после обмена
	size_t secondRead = 0;
	// Копируем данные головной записи второй очереди в число
	::memcpy(&secondRead, other.data(), other.size());
	// Вторая очередь обязана получить прежнее значение фикстурной
	ASSERT_EQ(secondRead, first);
	// Создаём перемещённую очередь при включённой безопасности источника
	awh::queue_t moved(std::move(other));
	// Проверяем количество записей перемещённой очереди
	ASSERT_EQ(moved.count(), 1U);
	// Источник перемещения обязан опустеть
	ASSERT_EQ(other.count(), 0U);
	// Извлекаемое число перемещённой очереди
	size_t movedRead = 0;
	// Копируем данные головной записи в число
	::memcpy(&movedRead, moved.data(), moved.size());
	// Перемещённая очередь обязана сохранить значение
	ASSERT_EQ(movedRead, first);
	// Создаём копию потокобезопасной очереди
	awh::queue_t copied(moved);
	// Проверяем количество записей копии
	ASSERT_EQ(copied.count(), 1U);
	// Источник копирования обязан сохраниться
	ASSERT_EQ(moved.count(), 1U);
}

TEST_F(QueueFixture, AssignmentAndEqualityQueueTest){
	// Очищаем очередь фикстуры и освобождаем память
	this->_queue->reset();
	// Устанавливаем просторные лимиты проверки
	this->_queue->setMaxMemory(65536);
	// Устанавливаем просторный лимит записей проверки
	this->_queue->setMaxRecords(65536);
	// Добавляем запись в фикстурную очередь
	const size_t value = 4242;
	// Добавляем запись в фикстурную очередь
	this->_queue->push(&value, sizeof(value));
	// Создаём вторую очередь для копирования
	awh::queue_t copied;
	// Присваиваем копию фикстурной очереди
	copied = *this->_queue;
	// Проверяем количество записей копии после присваивания
	ASSERT_EQ(copied.count(), 1U);
	// Проверяем сохранение источника копирования после присваивания
	ASSERT_EQ(this->_queue->count(), 1U);
	// Проверяем равенство скопированной очереди исходной
	ASSERT_TRUE(copied == *this->_queue);
	// Извлекаемое число копии после присваивания
	size_t copiedValue = 0;
	// Копируем данные головной записи копии в число
	::memcpy(&copiedValue, copied.data(), copied.size());
	// Проверяем значение копии после присваивания
	ASSERT_EQ(copiedValue, value);
	// Создаём третью очередь для перемещения
	awh::queue_t moved;
	// Присваиваем перемещённую фикстурную очередь
	moved = std::move(copied);
	// Проверяем количество записей перемещённой очереди
	ASSERT_EQ(moved.count(), 1U);
	// Проверяем опустошение источника перемещения
	ASSERT_EQ(copied.count(), 0U);
	// Проверяем неравенство перемещённой очереди опустевшей копии
	ASSERT_FALSE(moved == copied);
	// Псевдоним очереди для самоприсваиваний вне поля зрения компилятора
	awh::queue_t & self = copied;
	// Присваиваем очередь самой себе копированием: обязано быть безопасно
	copied = self;
	// Присваиваем очередь самой себе перемещением: обязано быть безопасно
	copied = std::move(self);
	// Проверяем пустую очередь после самоприсваиваний
	ASSERT_EQ(copied.count(), 0U);
	// Создаём четвёртую пустую очередь для сличения
	awh::queue_t empty;
	// Проверяем равенство двух пустых очередей
	ASSERT_TRUE(copied == empty);
}

TEST_F(QueueFixture, EmptyWaitsForProducerQueueTest){
	// Очищаем очередь фикстуры и освобождаем память
	this->_queue->reset();
	// Устанавливаем просторный лимит памяти проверки
	this->_queue->setMaxMemory(65536);
	// Устанавливаем просторный лимит записей проверки
	this->_queue->setMaxRecords(65536);
	// Включаем безопасность потоков фикстурной очереди: ожидание обязано блокироваться
	this->_queue->threadSafety(true);
	// Значение записи производителя
	size_t produced = 9002;
	// Производитель добавляет запись с задержкой
	std::thread producer([this, &produced]() noexcept {
		// Пауза производителя перед записью
		std::this_thread::sleep_for(std::chrono::milliseconds(150));
		// Производитель добавляет запись в очередь
		this->_queue->push(&produced, sizeof(produced));
	});
	// Ожидаем появления записи с таймаутом: ожидание обязано завершиться появлением
	ASSERT_FALSE(this->_queue->empty(5000));
	// Дожидаемся завершения нити производителя штатно
	producer.join();
	// Проверяем количество записей после ожидания
	ASSERT_EQ(this->_queue->count(), 1U);
	// Извлекаемое число после ожидания
	size_t waited = 0;
	// Копируем данные головной записи в число
	::memcpy(&waited, this->_queue->data(), this->_queue->size());
	// Проверяем значение записи после ожидания
	ASSERT_EQ(waited, produced);
	// Извлекаем запись после ожидания
	this->_queue->pop();
	// Проверяем то, что ожидание без производителя истекает пустым результатом
	ASSERT_TRUE(this->_queue->empty(50));
}

TEST_F(QueueFixture, ThreadSafeAssignmentQueueTest){
	// Очищаем очередь фикстуры и освобождаем память
	this->_queue->reset();
	// Устанавливаем просторные лимиты проверки
	this->_queue->setMaxMemory(65536);
	// Устанавливаем просторный лимит записей проверки
	this->_queue->setMaxRecords(65536);
	// Включаем безопасность потоков фикстурной очереди: присваивания обязаны захватывать обе блокировки
	this->_queue->threadSafety(true);
	// Добавляем запись в фикстурную очередь
	const size_t value = 777001;
	// Добавляем запись в фикстурную очередь
	this->_queue->push(&value, sizeof(value));
	// Создаём вторую потокобезопасную очередь
	awh::queue_t other;
	// Устанавливаем просторный лимит памяти второй очереди
	other.setMaxMemory(65536);
	// Устанавливаем просторный лимит записей второй очереди
	other.setMaxRecords(65536);
	// Включаем безопасность потоков второй очереди
	other.threadSafety(true);
	// Присваиваем копию фикстурной очереди второй: блокировки обеих обязаны взяться
	other = *this->_queue;
	// Проверяем количество записей второй очереди после копирования
	ASSERT_EQ(other.count(), 1U);
	// Проверяем равенство потокобезопасных очередей после копирования
	ASSERT_TRUE(other == *this->_queue);
	// Извлекаемое число второй очереди после копирования
	size_t copiedValue = 0;
	// Копируем данные головной записи второй очереди в число
	::memcpy(&copiedValue, other.data(), other.size());
	// Проверяем значение второй очереди после копирования
	ASSERT_EQ(copiedValue, value);
	// Присваиваем перемещённую фикстурную очередь второй: источник обязан опустеть
	other = std::move(*this->_queue);
	// Проверяем количество записей второй очереди после перемещения
	ASSERT_EQ(other.count(), 1U);
	// Проверяем опустошение источника перемещения при блокировках
	ASSERT_EQ(this->_queue->count(), 0U);
	// Проверяем неравенство перемещённой и опустевшей очередей
	ASSERT_FALSE(other == *this->_queue);
}

TEST_F(QueueFixture, IteratorsAndVectorPushRefusalsQueueTest){
	// Очищаем очередь фикстуры и освобождаем память
	this->_queue->reset();
	// Устанавливаем просторные лимиты проверки
	this->_queue->setMaxMemory(65536);
	// Устанавливаем просторный лимит записей проверки
	this->_queue->setMaxRecords(65536);
	// Добавляем запись в очередь
	const size_t value = 424242;
	// Добавляем запись в очередь
	this->_queue->push(&value, sizeof(value));
	// Итератор начала обязан указывать на начало активных данных
	ASSERT_TRUE(this->_queue->begin <uint8_t> () != this->_queue->end <uint8_t> ());
	// Итератор начала обязан разыменовываться в первый байт заголовка размера записи
	ASSERT_EQ(*this->_queue->begin <uint8_t> (), static_cast <uint8_t> (sizeof(value) & 0xFF));
	// Константные итераторы обязаны совпадать с обычными границами
	const awh::queue_t & view = *this->_queue;
	// Константный итератор начала обязан совпадать по границе с обычным началом
	ASSERT_TRUE(view.cbegin <uint8_t> () == view.begin <uint8_t> ());
	// Константный итератор конца обязан совпадать по границе с обычным концом
	ASSERT_TRUE(view.cend <uint8_t> () == view.end <uint8_t> ());
	// Константные begin/end обязаны совпадать с cbegin/cend
	ASSERT_TRUE(view.begin <uint8_t> () == view.cbegin <uint8_t> ());
	ASSERT_TRUE(view.end <uint8_t> () == view.cend <uint8_t> ());
	// Приведение к const uint8_t* обязано отдавать данные головной записи
	const uint8_t * raw = static_cast <const uint8_t *> (*this->_queue);
	// Приведение обязано совпадать с data()
	ASSERT_EQ(raw, static_cast <const uint8_t *> (this->_queue->data()));
	// Список записей для векторного добавления
	const std::vector <awh::queue_t::record_t> records = {{&value, sizeof(value)}};
	// Векторное добавление с неверным суммарным размером обязано отказывать без добавления
	ASSERT_EQ(this->_queue->push(records, sizeof(value) + 1), 1U);
	// Количество записей после отказа векторного добавления обязано сохраниться
	ASSERT_EQ(this->_queue->count(), 1U);
	// Устанавливаем лимит записей на текущее количество
	this->_queue->setMaxRecords(1);
	// Векторное добавление сверх лимита записей обязано отказывать без добавления
	ASSERT_EQ(this->_queue->push(records, sizeof(value)), 1U);
	// Количество записей после отказа по лимиту обязано сохраниться
	ASSERT_EQ(this->_queue->count(), 1U);
	// Пустой список векторного добавления обязан отказывать
	const std::vector <awh::queue_t::record_t> empty;
	// Векторное добавление пустого списка с нулевым размером обязано вернуть нуль результата
	ASSERT_EQ(this->_queue->push(empty, 0), 0U);
	// Восстанавливаем просторный лимит записей проверки
	this->_queue->setMaxRecords(65536);
	// Устанавливаем малый лимит памяти проверки
	this->_queue->setMaxMemory(8);
	// Векторное добавление сверх малого лимита памяти обязано отказывать без добавления
	ASSERT_EQ(this->_queue->push(records, sizeof(value)), 1U);
	// Количество записей после отказа по памяти обязано сохраниться
	ASSERT_EQ(this->_queue->count(), 1U);
	// Восстанавливаем просторный лимит памяти проверки
	this->_queue->setMaxMemory(65536);
	// Векторное добавление с верным размером обязано добавить ещё одну запись
	ASSERT_EQ(this->_queue->push(records, sizeof(value)), 2U);
	// Количество записей после успешного векторного добавления обязано вырасти
	ASSERT_EQ(this->_queue->count(), 2U);
}

/**
 * @brief Проверка итераторов очереди узкими типами
 *
 * @details Начало и конец для каждого узкого типа обязаны различаться на
 *          непустой очереди, а разыменование начала обязано давать первый
 *          байт заголовка записи
 *
 */
TEST_F(QueueFixture, NarrowIteratorsQueueTest){
	// Очищаем очередь фикстуры и освобождаем память
	this->_queue->reset();
	// Устанавливаем просторные лимиты проверки
	this->_queue->setMaxMemory(65536);
	// Устанавливаем просторный лимит записей проверки
	this->_queue->setMaxRecords(65536);
	// Добавляем запись в очередь
	const size_t value = 424242;
	// Добавляем запись в очередь
	this->_queue->push(&value, sizeof(value));
	// Начало знакового октета обязано отличаться от конца
	ASSERT_NE(this->_queue->begin <signed char> (), this->_queue->end <signed char> ());
	// Начало короткого типа обязано отличаться от конца
	ASSERT_NE(this->_queue->begin <short> (), this->_queue->end <short> ());
	// Начало длинного типа обязано отличаться от конца
	ASSERT_NE(this->_queue->begin <long> (), this->_queue->end <long> ());
	// Начало наибольшего целого типа обязано отличаться от конца
	ASSERT_NE(this->_queue->begin <long long> (), this->_queue->end <long long> ());
	// Начало беззнакового типа обязано отличаться от конца
	ASSERT_NE(this->_queue->begin <unsigned int> (), this->_queue->end <unsigned int> ());
	// Начало беззнакового наибольшего типа обязано отличаться от конца
	ASSERT_NE(this->_queue->begin <unsigned long long> (), this->_queue->end <unsigned long long> ());
	// Начало беззнакового длинного типа обязано отличаться от конца
	ASSERT_NE(this->_queue->begin <unsigned long> (), this->_queue->end <unsigned long> ());
	// Начало беззнакового короткого типа обязано отличаться от конца
	ASSERT_NE(this->_queue->begin <unsigned short> (), this->_queue->end <unsigned short> ());
	// Начало вещественного типа обязано отличаться от конца
	ASSERT_NE(this->_queue->begin <float> (), this->_queue->end <float> ());
	// Начало точного вещественного типа обязано отличаться от конца
	ASSERT_NE(this->_queue->begin <double> (), this->_queue->end <double> ());
	// Начало символьного типа обязано отличаться от конца
	ASSERT_NE(this->_queue->begin <char> (), this->_queue->end <char> ());
	// Константное начало знакового октета обязано отличаться от конца
	ASSERT_NE(static_cast <const awh::queue_t &> (*this->_queue).begin <signed char> (), static_cast <const awh::queue_t &> (*this->_queue).end <signed char> ());
	// Константное начало короткого типа обязано отличаться от конца
	ASSERT_NE(static_cast <const awh::queue_t &> (*this->_queue).begin <short> (), static_cast <const awh::queue_t &> (*this->_queue).end <short> ());
	// Константное начало длинного типа обязано отличаться от конца
	ASSERT_NE(static_cast <const awh::queue_t &> (*this->_queue).begin <long> (), static_cast <const awh::queue_t &> (*this->_queue).end <long> ());
	// Константное начало наибольшего целого типа обязано отличаться от конца
	ASSERT_NE(static_cast <const awh::queue_t &> (*this->_queue).begin <long long> (), static_cast <const awh::queue_t &> (*this->_queue).end <long long> ());
	// Константное начало целого типа обязано отличаться от конца
	ASSERT_NE(static_cast <const awh::queue_t &> (*this->_queue).begin <int> (), static_cast <const awh::queue_t &> (*this->_queue).end <int> ());
	// Константное начало вещественного типа обязано отличаться от конца
	ASSERT_NE(static_cast <const awh::queue_t &> (*this->_queue).begin <float> (), static_cast <const awh::queue_t &> (*this->_queue).end <float> ());
	// Константное начало точного вещественного типа обязано отличаться от конца
	ASSERT_NE(static_cast <const awh::queue_t &> (*this->_queue).begin <double> (), static_cast <const awh::queue_t &> (*this->_queue).end <double> ());
	// Константное начало символьного типа обязано отличаться от конца
	ASSERT_NE(static_cast <const awh::queue_t &> (*this->_queue).begin <char> (), static_cast <const awh::queue_t &> (*this->_queue).end <char> ());
}

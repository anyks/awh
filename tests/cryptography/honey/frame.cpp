/**
 * @file frame.cpp
 * @date 2026-12-05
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
 * @brief Тесты открытых каркасов honey-контейнера — обратимость упаковки, открытая магия типа файла,
 *        отказ на битом каркасе и независимость отказа от пароля
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартные заголовочные файлы
 */
#include <vector>
#include <string>
#include <cstdint>
#include <cstring>
#include <string_view>

/**
 * Подключаем заголовочные файлы проекта
 */
#include "honey.hpp"

/**
 * @brief Функция получения псевдослучайного буфера заданного размера
 *
 * @param size  размер буфера в октетах
 * @param state состояние генератора псевдослучайных чисел
 * @return      буфер заданного размера
 *
 */
static std::vector <uint8_t> bufferOf(const size_t size, uint64_t & state) {
	// Буфер заданного размера
	std::vector <uint8_t> data(size);
	/**
	 * Заполняем буфер
	 */
	for(size_t i = 0; i < size; i++){
		// Сдвигаем состояние генератора
		state ^= (state << 13);
		// Сдвигаем состояние генератора
		state ^= (state >> 7);
		// Сдвигаем состояние генератора
		state ^= (state << 17);
		// Записываем очередной октет буфера
		data[i] = static_cast <uint8_t> (state);
	}
	// Выводим буфер
	return data;
}
/**
 * @brief Функция обучения модели на малом корпусе обманки
 *
 * @param model квантованная статистика модели
 * @return      признак того, что модель обучена
 *
 */
static bool trained(awh::honey::model_t & model) {
	// Состояние генератора псевдослучайных чисел
	uint64_t state = 0x2545F4914F6CDD1D;
	// Данные малого корпуса обманки
	const std::vector <uint8_t> data = bufferOf(65536, state);
	// Обучаем модель на малом корпусе обманки
	return awh::honey::train(awh::honey::profile_t::BINARY, data, model);
}
/**
 * @brief Функция получения вида пароля из строки
 *
 * @param text строка пароля
 * @return      вид пароля
 *
 */
static std::string_view viewOf(const std::string & text) {
	// Вид пароля
	return std::string_view(text.data(), text.size());
}
/**
 * @brief Функция получения списка разновидностей каркаса
 *
 * @return список разновидностей каркаса
 *
 */
static std::vector <awh::honey::frame_t> frames() {
	// Список разновидностей каркаса
	std::vector <awh::honey::frame_t> kinds;
	// Добавляем каркас JPEG
	kinds.push_back(awh::honey::frame_t::JPEG);
	// Добавляем каркас MP3
	kinds.push_back(awh::honey::frame_t::MP3);
	// Добавляем каркас PE
	kinds.push_back(awh::honey::frame_t::PE);
	// Добавляем каркас ELF
	kinds.push_back(awh::honey::frame_t::ELF);
	// Выводим список разновидностей каркаса
	return kinds;
}
/**
 * @brief Тест обратимости упаковки контейнера в каркас и извлечения из него
 *
 */
TEST(HoneyFrame, RoundTripKeepsContainer){
	// Состояние генератора псевдослучайных чисел
	uint64_t state = 0x1234567890ABCDEF;
	// Размеры контейнеров: малый, на границе сегмента JPEG и большой
	const std::vector <size_t> sizes = {1, 4096, 65525, 65526, 140000};
	// Список разновидностей каркаса
	const std::vector <awh::honey::frame_t> kinds = frames();
	/**
	 * Перебираем разновидности каркаса
	 */
	for(size_t i = 0; i < kinds.size(); i++){
		/**
		 * Перебираем размеры контейнеров
		 */
		for(size_t j = 0; j < sizes.size(); j++){
			// Контейнер заданного размера
			const std::vector <uint8_t> container = bufferOf(sizes[j], state);
			// Файл с каркасом
			std::vector <uint8_t> file;
			// Упаковываем контейнер в каркас
			ASSERT_TRUE(awh::honey::wrap(kinds[i], container.data(), container.size(), file));
			// Контейнер, извлечённый из каркаса
			std::vector <uint8_t> back;
			// Разновидность найденного каркаса
			awh::honey::frame_t frame = awh::honey::frame_t::NONE;
			// Извлекаем контейнер из каркаса
			ASSERT_TRUE(awh::honey::unwrap(file.data(), file.size(), back, frame));
			// Разновидность каркаса обязана совпасть с записанной
			EXPECT_EQ(frame, kinds[i]);
			// Контейнер обязан совпасть с исходным
			EXPECT_EQ(back, container);
		}
	}
}
/**
 * @brief Тест открытой магии типа файла в каркасе
 *
 */
TEST(HoneyFrame, MagicOfTypeIsOpen){
	// Состояние генератора псевдослучайных чисел
	uint64_t state = 0x0F0F0F0F0F0F0F0F;
	// Контейнер для упаковки в каркас
	const std::vector <uint8_t> container = bufferOf(2048, state);
	// Файл JPEG
	std::vector <uint8_t> jpeg;
	// Упаковываем контейнер в каркас JPEG
	ASSERT_TRUE(awh::honey::wrap(awh::honey::frame_t::JPEG, container.data(), container.size(), jpeg));
	// Файл обязан начинаться с начала файла JPEG
	EXPECT_EQ(jpeg[0], 0xFF);
	EXPECT_EQ(jpeg[1], 0xD8);
	// Файл обязан заканчиваться концом файла JPEG
	EXPECT_EQ(jpeg[jpeg.size() - 2], 0xFF);
	EXPECT_EQ(jpeg[jpeg.size() - 1], 0xD9);
	// Файл MP3
	std::vector <uint8_t> mp3;
	// Упаковываем контейнер в каркас MP3
	ASSERT_TRUE(awh::honey::wrap(awh::honey::frame_t::MP3, container.data(), container.size(), mp3));
	// Файл обязан начинаться с магии тега ID3v2.3
	EXPECT_EQ(::memcmp(mp3.data(), "ID3", 3), 0);
	EXPECT_EQ(mp3[3], 0x03);
	// Файл обязан заканчиваться звуковым кадром MPEG-1 Layer III
	EXPECT_EQ(mp3[mp3.size() - 417], 0xFF);
	EXPECT_EQ(mp3[mp3.size() - 416], 0xFB);
	// Файл PE
	std::vector <uint8_t> pe;
	// Упаковываем контейнер в каркас PE
	ASSERT_TRUE(awh::honey::wrap(awh::honey::frame_t::PE, container.data(), container.size(), pe));
	// Файл обязан начинаться с магии DOS
	EXPECT_EQ(::memcmp(pe.data(), "MZ", 2), 0);
	// Файл обязан нести подпись PE по смещению заголовка
	EXPECT_EQ(::memcmp((pe.data() + 0x40), "PE\0\0", 4), 0);
	// Файл ELF
	std::vector <uint8_t> elf;
	// Упаковываем контейнер в каркас ELF
	ASSERT_TRUE(awh::honey::wrap(awh::honey::frame_t::ELF, container.data(), container.size(), elf));
	// Файл обязан начинаться с магии ELF
	EXPECT_EQ(::memcmp(elf.data(), "\x7F""ELF", 4), 0);
	// Файл обязан быть шестидесятичетырёхразрядным с порядком октетов от младшего к старшему
	EXPECT_EQ(elf[4], 0x02);
	EXPECT_EQ(elf[5], 0x01);
}
/**
 * @brief Тест того, что голый контейнер каркасом не считается
 *
 */
TEST(HoneyFrame, BareContainerIsNotFramed){
	// Состояние генератора псевдослучайных чисел
	uint64_t state = 0x3344556677889900;
	// Голый контейнер
	std::vector <uint8_t> container = bufferOf(1024, state);
	// Записываем магию контейнера
	::memcpy(container.data(), "AWHHONEY", 8);
	// Контейнер, извлечённый из файла
	std::vector <uint8_t> back;
	// Разновидность найденного каркаса
	awh::honey::frame_t frame = awh::honey::frame_t::JPEG;
	// Разбираем файл
	ASSERT_TRUE(awh::honey::unwrap(container.data(), container.size(), back, frame));
	// Каркаса быть не должно
	EXPECT_EQ(frame, awh::honey::frame_t::NONE);
	// Контейнер из файла не извлекается
	EXPECT_TRUE(back.empty());
}
/**
 * @brief Тест отказа на битом каркасе и на чужом файле
 *
 */
TEST(HoneyFrame, BrokenFrameIsRefused){
	// Состояние генератора псевдослучайных чисел
	uint64_t state = 0x0102030405060708;
	// Контейнер для упаковки в каркас
	const std::vector <uint8_t> container = bufferOf(8192, state);
	// Список разновидностей каркаса
	const std::vector <awh::honey::frame_t> kinds = frames();
	/**
	 * Перебираем разновидности каркаса
	 */
	for(size_t i = 0; i < kinds.size(); i++){
		// Файл с каркасом
		std::vector <uint8_t> file;
		// Упаковываем контейнер в каркас
		ASSERT_TRUE(awh::honey::wrap(kinds[i], container.data(), container.size(), file));
		// Усечённый файл
		const std::vector <uint8_t> cut(file.begin(), file.begin() + (file.size() / 2));
		// Контейнер, извлечённый из файла
		std::vector <uint8_t> back;
		// Разновидность найденного каркаса
		awh::honey::frame_t frame = awh::honey::frame_t::NONE;
		// Усечённый каркас должен быть отвергнут
		EXPECT_FALSE(awh::honey::unwrap(cut.data(), cut.size(), back, frame));
	}
	// Чужой файл
	const std::vector <uint8_t> alien = bufferOf(64, state);
	// Контейнер, извлечённый из файла
	std::vector <uint8_t> back;
	// Разновидность найденного каркаса
	awh::honey::frame_t frame = awh::honey::frame_t::NONE;
	// Чужой файл должен быть отвергнут
	EXPECT_FALSE(awh::honey::unwrap(alien.data(), alien.size(), back, frame));
}
/**
 * @brief Тест того, что байты каркаса зависят только от размера контейнера
 *
 */
TEST(HoneyFrame, FrameDependsOnSizeOnly){
	// Состояние генератора псевдослучайных чисел
	uint64_t state = 0x55AA55AA55AA55AA;
	// Первый контейнер
	const std::vector <uint8_t> first = bufferOf(3000, state);
	// Второй контейнер того же размера
	const std::vector <uint8_t> second = bufferOf(3000, state);
	// Файл первого контейнера
	std::vector <uint8_t> one;
	// Упаковываем первый контейнер в каркас
	ASSERT_TRUE(awh::honey::wrap(awh::honey::frame_t::JPEG, first.data(), first.size(), one));
	// Файл второго контейнера
	std::vector <uint8_t> two;
	// Упаковываем второй контейнер в каркас
	ASSERT_TRUE(awh::honey::wrap(awh::honey::frame_t::JPEG, second.data(), second.size(), two));
	// Размеры файлов обязаны совпасть
	EXPECT_EQ(one.size(), two.size());
	// Повторная упаковка первого контейнера
	std::vector <uint8_t> again;
	// Упаковываем первый контейнер в каркас ещё раз
	ASSERT_TRUE(awh::honey::wrap(awh::honey::frame_t::JPEG, first.data(), first.size(), again));
	// Файлы одного контейнера обязаны совпасть побайтно
	EXPECT_EQ(one, again);
	// Файлы разных контейнеров обязаны различаться
	EXPECT_NE(one, two);
}
/**
 * @brief Тест обратимости контейнера в каркасе через публичный интерфейс
 *
 */
TEST(HoneyFrame, FramedContainerRoundTrip){
	// Квантованная статистика модели
	awh::honey::model_t model;
	// Обучаем модель на малом корпусе обманки
	ASSERT_TRUE(trained(model));
	// Объект honey-контейнера
	awh::honey_t honey;
	// Включаем двоичный профиль модели
	honey.profile(awh::honey::profile_t::BINARY);
	// Передаём обученную модель
	ASSERT_TRUE(honey.model(model));
	// Состояние генератора псевдослучайных чисел
	uint64_t state = 0x0F1E2D3C4B5A6978;
	// Груз записи
	const std::vector <uint8_t> payload = bufferOf(4096, state);
	// Строка верного пароля
	const std::string text = "пароль";
	// Вид верного пароля
	const std::string_view password = viewOf(text);
	// Строка неверного пароля
	const std::string other = "чужой";
	// Вид неверного пароля
	const std::string_view wrong = viewOf(other);
	// Параметры вывода ключа
	const awh::honey::params_t params(8, 1, 1);
	// Список разновидностей каркаса
	const std::vector <awh::honey::frame_t> kinds = frames();
	/**
	 * Перебираем разновидности каркаса
	 */
	for(size_t i = 0; i < kinds.size(); i++){
		// Файл записи
		std::vector <uint8_t> file;
		// Записываем контейнер в каркасе
		ASSERT_TRUE(honey.write(payload.data(), payload.size(), password, file, awh::honey::CONTAINER_LIMIT, 0, params, std::string_view(), kinds[i]));
		// Груз чтения
		std::vector <uint8_t> back;
		// Читаем контейнер из каркаса
		ASSERT_TRUE(honey.read(file.data(), file.size(), password, back));
		// Груз обязан совпасть с исходным
		EXPECT_EQ(back, payload);
		// Вывод чтения с неверным паролем
		std::vector <uint8_t> decoy;
		// Читаем контейнер из каркаса с неверным паролем
		ASSERT_TRUE(honey.read(file.data(), file.size(), wrong, decoy));
		// Длина вывода обязана совпасть с длиной груза
		EXPECT_EQ(decoy.size(), payload.size());
	}
}
/**
 * @brief Тест отказа записи, когда файл вместе с каркасом не помещается в предел
 *
 */
TEST(HoneyFrame, FramedLimitIsRefused){
	// Квантованная статистика модели
	awh::honey::model_t model;
	// Обучаем модель на малом корпусе обманки
	ASSERT_TRUE(trained(model));
	// Объект honey-контейнера
	awh::honey_t honey;
	// Включаем двоичный профиль модели
	honey.profile(awh::honey::profile_t::BINARY);
	// Передаём обученную модель
	ASSERT_TRUE(honey.model(model));
	// Состояние генератора псевдослучайных чисел
	uint64_t state = 0x1020304050607080;
	// Груз записи
	const std::vector <uint8_t> payload = bufferOf(4096, state);
	// Строка пароля
	const std::string text = "пароль";
	// Вид пароля
	const std::string_view password = viewOf(text);
	// Параметры вывода ключа
	const awh::honey::params_t params(8, 1, 1);
	// Голый контейнер
	std::vector <uint8_t> bare;
	// Записываем голый контейнер
	ASSERT_TRUE(honey.write(payload.data(), payload.size(), password, bare, awh::honey::CONTAINER_LIMIT, 0, params));
	// Файл записи
	std::vector <uint8_t> file;
	// Записываем контейнер в каркасе с пределом голого контейнера
	ASSERT_FALSE(honey.write(payload.data(), payload.size(), password, file, bare.size(), 0, params, std::string_view(), awh::honey::frame_t::JPEG));
	// Файл не должен быть записан вовсе
	EXPECT_TRUE(file.empty());
}
/**
 * @brief Тест независимости отказа на битом каркасе от пароля
 *
 */
TEST(HoneyFrame, BrokenFrameRefusalIsPasswordIndependent){
	// Квантованная статистика модели
	awh::honey::model_t model;
	// Обучаем модель на малом корпусе обманки
	ASSERT_TRUE(trained(model));
	// Объект honey-контейнера
	awh::honey_t honey;
	// Включаем двоичный профиль модели
	honey.profile(awh::honey::profile_t::BINARY);
	// Передаём обученную модель
	ASSERT_TRUE(honey.model(model));
	// Состояние генератора псевдослучайных чисел
	uint64_t state = 0x0A0B0C0D0E0F1011;
	// Груз записи
	const std::vector <uint8_t> payload = bufferOf(4096, state);
	// Строка верного пароля
	const std::string text = "пароль";
	// Вид верного пароля
	const std::string_view password = viewOf(text);
	// Строка неверного пароля
	const std::string other = "чужой";
	// Вид неверного пароля
	const std::string_view wrong = viewOf(other);
	// Параметры вывода ключа
	const awh::honey::params_t params(8, 1, 1);
	// Файл записи
	std::vector <uint8_t> file;
	// Записываем контейнер в каркасе
	ASSERT_TRUE(honey.write(payload.data(), payload.size(), password, file, awh::honey::CONTAINER_LIMIT, 0, params, std::string_view(), awh::honey::frame_t::JPEG));
	// Усечённый файл
	const std::vector <uint8_t> broken(file.begin(), file.begin() + (file.size() / 2));
	// Груз чтения на верном пароле
	std::vector <uint8_t> right;
	// Битый каркас должен быть отвергнут на верном пароле
	EXPECT_FALSE(honey.read(broken.data(), broken.size(), password, right));
	// Груз чтения на неверном пароле
	std::vector <uint8_t> left;
	// Битый каркас должен быть отвергнут на неверном пароле
	EXPECT_FALSE(honey.read(broken.data(), broken.size(), wrong, left));
}
/**
 * @brief Функция очистки идентификатора полезной нагрузки в файле обманки
 *
 * @details Идентификатор заменяется на строку той же длины, поэтому файл обманки остаётся верным
 *
 * @param file буфер файла обманки
 *
 */
static void clearMark(std::vector <uint8_t> & file){
	// Идентификатор полезной нагрузки
	static const uint8_t mark[8] = {'A', 'W', 'H', 'H', 'O', 'N', 'E', 'Y'};
	// Замена идентификатора
	static const uint8_t other[8] = {'A', 'W', 'H', 'H', 'O', 'N', 'E', 'Z'};
	/**
	 * Перебираем начала идентификатора в буфере
	 */
	for(size_t i = 0; (i + 8) <= file.size(); i++){
		// Если идентификатор совпал
		if(std::memcmp((file.data() + i), mark, 8) == 0){
			// Записываем замену идентификатора
			std::memcpy((file.data() + i), other, 8);
			// Выходим из перебора
			break;
		}
	}
}
/**
 * @brief Функция переименования секции полезной нагрузки в файле обманки
 *
 * @param file буфер файла обманки
 *
 */
static void renameSection(std::vector <uint8_t> & file){
	// Имя секции полезной нагрузки
	static const uint8_t mark[7] = {'.', 'h', 'o', 'n', 'e', 'y', 0x00};
	// Имя секции обманки
	static const uint8_t other[7] = {'.', 'o', 't', 'h', 'e', 'r', 0x00};
	/**
	 * Перебираем начала имени секции в буфере
	 */
	for(size_t i = 0; (i + 7) <= file.size(); i++){
		// Если имя секции совпало
		if(std::memcmp((file.data() + i), mark, 7) == 0){
			// Записываем имя секции обманки
			std::memcpy((file.data() + i), other, 7);
			// Выходим из перебора
			break;
		}
	}
}
/**
 * @brief Функция получения файла обманки заданного типа
 *
 * @param kind  разновидность каркаса
 * @param state состояние генератора псевдослучайных чисел
 * @return      файл обманки без полезной нагрузки
 *
 */
static std::vector <uint8_t> decoyOf(const awh::honey::frame_t kind, uint64_t & state){
	// Контейнер обманки
	const std::vector <uint8_t> dummy = bufferOf(4096, state);
	// Файл обманки
	std::vector <uint8_t> decoy;
	// Строим файл обманки
	if(!awh::honey::wrap(kind, dummy.data(), dummy.size(), decoy))
		// Файла обманки нет
		return decoy;
	// Если это каркас JPEG либо MP3
	if((kind == awh::honey::frame_t::JPEG) || (kind == awh::honey::frame_t::MP3))
		// Очищаем идентификатор полезной нагрузки
		clearMark(decoy);
	// Иначе это каркас PE либо ELF
	else
		// Переименовываем секцию полезной нагрузки
		renameSection(decoy);
	// Выводим файл обманки
	return decoy;
}
/**
 * @brief Проверка встраивания контейнера в файл обманки пользователя
 *
 * @details Контейнер встраивается в файл обманки того же типа, тип файла сохраняется, а контейнер
 *          читается обратно байт в байт
 *
 */
TEST(HoneyFrame, UserDecoyRoundTrip){
	// Состояние генератора псевдослучайных чисел
	uint64_t state = 0x9E3779B97F4A7C15;
	// Разновидности каркасов
	const std::vector <awh::honey::frame_t> kinds = {awh::honey::frame_t::JPEG, awh::honey::frame_t::MP3, awh::honey::frame_t::PE, awh::honey::frame_t::ELF};
	/**
	 * Перебираем разновидности каркаса
	 */
	for(size_t i = 0; i < kinds.size(); i++){
		// Файл обманки
		const std::vector <uint8_t> decoy = decoyOf(kinds[i], state);
		// Файл обманки обязан быть построен
		ASSERT_FALSE(decoy.empty());
		// Контейнер записи
		const std::vector <uint8_t> container = bufferOf(3000, state);
		// Файл с контейнером
		std::vector <uint8_t> file;
		// Упаковываем контейнер в файл обманки
		ASSERT_TRUE(awh::honey::wrap(kinds[i], container.data(), container.size(), file, decoy));
		// Файл с контейнером обязан быть длиннее файла обманки
		EXPECT_GT(file.size(), decoy.size());
		// Контейнер, извлечённый из файла
		std::vector <uint8_t> back;
		// Разновидность найденного каркаса
		awh::honey::frame_t frame = awh::honey::frame_t::NONE;
		// Извлекаем контейнер из файла
		ASSERT_TRUE(awh::honey::unwrap(file.data(), file.size(), back, frame));
		// Разновидность каркаса обязана совпасть с записанной
		EXPECT_EQ(frame, kinds[i]);
		// Контейнер обязан совпасть с исходным
		EXPECT_EQ(back, container);
	}
}
/**
 * @brief Проверка отказа на файле обманки чужого типа
 *
 * @details Файл обманки обязан быть того же типа, что и каркас: иначе каркас не строится
 *
 */
TEST(HoneyFrame, UserDecoyOfAnotherTypeIsRefused){
	// Состояние генератора псевдослучайных чисел
	uint64_t state = 0x243F6A8885A308D3;
	// Разновидности каркасов
	const std::vector <awh::honey::frame_t> kinds = {awh::honey::frame_t::JPEG, awh::honey::frame_t::MP3, awh::honey::frame_t::PE, awh::honey::frame_t::ELF};
	// Контейнер записи
	const std::vector <uint8_t> container = bufferOf(1024, state);
	/**
	 * Перебираем разновидности каркаса
	 */
	for(size_t i = 0; i < kinds.size(); i++){
		/**
		 * Перебираем файлы обманки остальных типов
		 */
		for(size_t j = 0; j < kinds.size(); j++){
			// Если тип файла обманки совпадает с каркасом
			if(i == j)
				// Такой файл обманки не проверяется
				continue;
			// Файл обманки чужого типа
			const std::vector <uint8_t> decoy = decoyOf(kinds[j], state);
			// Файл с контейнером
			std::vector <uint8_t> file;
			// Файл обманки чужого типа обязан быть отвергнут
			EXPECT_FALSE(awh::honey::wrap(kinds[i], container.data(), container.size(), file, decoy));
		}
	}
}
/**
 * @brief Проверка отказа на файле обманки с полезной нагрузкой
 *
 * @details Файл обманки, в котором уже лежит полезная нагрузка, не принимается: иначе чтение
 *          нашло бы чужой контейнер
 *
 */
TEST(HoneyFrame, UserDecoyWithPayloadIsRefused){
	// Состояние генератора псевдослучайных чисел
	uint64_t state = 0x13198A2E03707344;
	// Разновидности каркасов
	const std::vector <awh::honey::frame_t> kinds = {awh::honey::frame_t::JPEG, awh::honey::frame_t::MP3, awh::honey::frame_t::PE, awh::honey::frame_t::ELF};
	// Контейнер записи
	const std::vector <uint8_t> container = bufferOf(1024, state);
	/**
	 * Перебираем разновидности каркаса
	 */
	for(size_t i = 0; i < kinds.size(); i++){
		// Контейнер обманки
		const std::vector <uint8_t> dummy = bufferOf(2048, state);
		// Файл обманки с полезной нагрузкой
		std::vector <uint8_t> decoy;
		// Строим файл обманки с полезной нагрузкой
		ASSERT_TRUE(awh::honey::wrap(kinds[i], dummy.data(), dummy.size(), decoy));
		// Файл с контейнером
		std::vector <uint8_t> file;
		// Файл обманки с полезной нагрузкой обязан быть отвергнут
		EXPECT_FALSE(awh::honey::wrap(kinds[i], container.data(), container.size(), file, decoy));
	}
}
/**
 * @brief Проверка случайного файла обманки
 *
 * @details Случайные октеты файла обманки модуль не роняют: каркас либо не строится, либо строится
 *          и контейнер из него читается обратно байт в байт
 *
 */
TEST(HoneyFrame, RandomDecoyIsSafe){
	// Состояние генератора псевдослучайных чисел
	uint64_t state = 0xA4093822299F31D0;
	// Разновидности каркасов
	const std::vector <awh::honey::frame_t> kinds = {awh::honey::frame_t::JPEG, awh::honey::frame_t::MP3, awh::honey::frame_t::PE, awh::honey::frame_t::ELF};
	// Контейнер записи
	const std::vector <uint8_t> container = bufferOf(512, state);
	/**
	 * Перебираем разновидности каркаса
	 */
	for(size_t i = 0; i < kinds.size(); i++){
		/**
		 * Перебираем размеры файла обманки
		 */
		for(size_t size = 0; size < 512; size++){
			// Случайный файл обманки
			const std::vector <uint8_t> decoy = bufferOf(size, state);
			// Файл с контейнером
			std::vector <uint8_t> file;
			// Если каркас построен
			if(awh::honey::wrap(kinds[i], container.data(), container.size(), file, decoy)){
				// Контейнер, извлечённый из файла
				std::vector <uint8_t> back;
				// Разновидность найденного каркаса
				awh::honey::frame_t frame = awh::honey::frame_t::NONE;
				// Контейнер обязан читаться обратно байт в байт
				ASSERT_TRUE(awh::honey::unwrap(file.data(), file.size(), back, frame));
				// Разновидность каркаса обязана совпасть с записанной
				EXPECT_EQ(frame, kinds[i]);
				// Контейнер обязан совпасть с исходным
				EXPECT_EQ(back, container);
			}
		}
	}
}

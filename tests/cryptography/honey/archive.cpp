/**
 * @file archive.cpp
 * @date 2026-12-07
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
 * @brief Тесты индекса архива: обратимость сериализации, валидность UTF-8 при любом имени,
 *        отказ на битом индексе, воспроизводимость корпуса имён и кодирование индекса моделью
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
#include <utility>

/**
 * Подключаем заголовочные файлы проекта
 */
#include <nts/sign/ed25519.hpp>
#include "honey.hpp"

/**
 * @brief Функция получения записи индекса архива
 *
 * @param ordinal   порядковый номер записи
 * @param directory признак каталога
 * @param name      имя записи
 * @return          запись индекса архива
 *
 */
static awh::honey::entry_t entryOf(const uint64_t ordinal, const bool directory, const std::string & name) {
	// Запись индекса архива
	awh::honey::entry_t entry;
	// Порядковый номер записи
	entry.ordinal = ordinal;
	// Признак каталога
	entry.directory = directory;
	// Имя записи
	entry.name = name;
	// Права доступа записи
	entry.mode = (directory ? 0755 : 0644);
	// Время изменения записи
	entry.mtime = (1700000000 + ordinal);
	// Имя владельца записи
	entry.user = "forman";
	// Имя группы владельца записи
	entry.group = "staff";
	// Размер содержимого файла
	entry.size = (directory ? 0 : (ordinal * 4096));
	// Число чанков содержимого файла
	entry.chunks = (directory ? 0 : ordinal);
	// Выводим запись индекса архива
	return entry;
}

/**
 * @brief Функция получения модели имён
 *
 * @return квантованная статистика модели имён
 *
 */
static awh::honey::model_t namesModelOf(){
	// Корпус имён
	std::vector <uint8_t> corpus;
	// Привязка модели к корпусу имён
	uint64_t binding = 0;
	// Квантованная статистика модели имён
	awh::honey::model_t model;
	// Собираем корпус имён
	if(!awh::honey::names("", corpus, binding))
		// Модели нет
		return model;
	// Обучаем модель имён
	awh::honey::train(awh::honey::profile_t::TEXT, corpus, model);
	// Выводим модель имён
	return model;
}
/**
 * @brief Функция получения модели содержимого
 *
 * @return квантованная статистика модели содержимого
 *
 */
static awh::honey::model_t contentModelOf(){
	// Корпус содержимого
	std::vector <uint8_t> corpus(0x100000, 0x00);
	// Состояние генератора псевдослучайных чисел
	uint64_t state = 0x243F6A8885A308D3;
	// Квантованная статистика модели содержимого
	awh::honey::model_t model;
	/**
	 * Наполняем корпус содержимого
	 */
	for(size_t i = 0; i < corpus.size(); i++){
		// Сдвигаем состояние генератора влево
		state ^= (state << 13);
		// Сдвигаем состояние генератора вправо
		state ^= (state >> 7);
		// Сдвигаем состояние генератора влево ещё раз
		state ^= (state << 17);
		// Записываем очередной октет корпуса
		corpus[i] = static_cast <uint8_t> (state >> 24);
	}
	// Обучаем модель содержимого
	awh::honey::train(awh::honey::profile_t::BINARY, corpus, model);
	// Выводим модель содержимого
	return model;
}
/**
 * @brief Проверка обратимости сериализации индекса архива
 *
 * @details Имена записей берутся с управляющими знаками, знаком процента и октетами вне
 *          печатного диапазона: сериализация обязана вернуть их байт в байт
 *
 */
TEST(HoneyArchive, IndexRoundTripKeepsEntries){
	// Записи индекса архива
	std::vector <awh::honey::entry_t> entries;
	// Добавляем каталог
	entries.push_back(::entryOf(1, true, "документы"));
	// Добавляем файл с именем, содержащим знак табуляции
	entries.push_back(::entryOf(2, false, "отчёт\t2026.txt"));
	// Добавляем файл с именем, содержащим перевод строки
	entries.push_back(::entryOf(3, false, "строка\nвторая.txt"));
	// Добавляем файл с именем, содержащим знак процента
	entries.push_back(::entryOf(4, false, "скидка%50.txt"));
	// Добавляем файл с именем из октетов вне печатного диапазона
	entries.push_back(::entryOf(5, false, std::string("битые\xFF\xFEоктеты.bin")));
	// Добавляем файл с пустым именем
	entries.push_back(::entryOf(6, false, ""));
	// Расширенные атрибуты второй записи
	entries[1].xattrs.emplace_back("user.comment", "проверка");
	// Расширенные атрибуты с битым значением
	entries[1].xattrs.emplace_back("user.binary", std::string("\x00\x01\x02", 3));
	// Буфер сериализованного индекса
	std::vector <uint8_t> data;
	// Сериализуем индекс архива
	ASSERT_TRUE(awh::honey::index(entries, data));
	// Разобранные записи индекса архива
	std::vector <awh::honey::entry_t> parsed;
	// Разбираем индекс архива
	ASSERT_TRUE(awh::honey::parse(data, parsed));
	// Число записей обязано совпасть
	ASSERT_EQ(parsed.size(), entries.size());
	/**
	 * Перебираем записи индекса архива
	 */
	for(size_t i = 0; i < entries.size(); i++){
		// Порядковый номер записи обязан совпасть
		EXPECT_EQ(parsed[i].ordinal, entries[i].ordinal);
		// Признак каталога обязан совпасть
		EXPECT_EQ(parsed[i].directory, entries[i].directory);
		// Имя записи обязано совпасть байт в байт
		EXPECT_EQ(parsed[i].name, entries[i].name);
		// Права доступа обязаны совпасть
		EXPECT_EQ(parsed[i].mode, entries[i].mode);
		// Время изменения обязано совпасть
		EXPECT_EQ(parsed[i].mtime, entries[i].mtime);
		// Имя владельца обязано совпасть
		EXPECT_EQ(parsed[i].user, entries[i].user);
		// Имя группы обязано совпасть
		EXPECT_EQ(parsed[i].group, entries[i].group);
		// Размер содержимого обязан совпасть
		EXPECT_EQ(parsed[i].size, entries[i].size);
		// Число чанков обязано совпасть
		EXPECT_EQ(parsed[i].chunks, entries[i].chunks);
		// Число расширенных атрибутов обязано совпасть
		ASSERT_EQ(parsed[i].xattrs.size(), entries[i].xattrs.size());
		/**
		 * Перебираем расширенные атрибуты записи
		 */
		for(size_t j = 0; j < entries[i].xattrs.size(); j++){
			// Ключ атрибута обязан совпасть
			EXPECT_EQ(parsed[i].xattrs[j].first, entries[i].xattrs[j].first);
			// Значение атрибута обязано совпасть
			EXPECT_EQ(parsed[i].xattrs[j].second, entries[i].xattrs[j].second);
		}
	}
}
/**
 * @brief Проверка валидности UTF-8 сериализованного индекса
 *
 * @details Индекс кодируется текстовым профилем модели, поэтому обязан оставаться валидным
 *          UTF-8 при любом имени: все октеты вне печатного диапазона экранируются
 *
 */
TEST(HoneyArchive, IndexStaysValidUtf8OnBrokenNames){
	// Записи индекса архива
	std::vector <awh::honey::entry_t> entries;
	// Добавляем запись с именем из битых октетов
	entries.push_back(::entryOf(1, false, std::string("\xC0\xC1\xFE\xFF.bin")));
	// Добавляем запись с именем из управляющих знаков
	entries.push_back(::entryOf(2, false, std::string("управляющие\x01\x02\x1F.bin")));
	// Буфер сериализованного индекса
	std::vector <uint8_t> data;
	// Сериализуем индекс архива
	ASSERT_TRUE(awh::honey::index(entries, data));
	// Индекс не должен быть пустым
	ASSERT_FALSE(data.empty());
	/**
	 * Перебираем октеты сериализованного индекса
	 */
	for(const uint8_t octet : data)
		// Октет индекса обязан быть печатным знаком либо разделителем
		EXPECT_TRUE((octet == '\n') || (octet == '\t') || ((octet >= 0x20) && (octet <= 0x7E)));
}
/**
 * @brief Проверка отказа на битом индексе архива
 *
 * @details Индекс архива не терпит ни усечения, ни чужого издания, ни несошедшегося числа
 *          записей, ни лишнего поля, ни неразборчивого числа, ни битого экранирования
 *
 */
TEST(HoneyArchive, BrokenIndexIsRefused){
	// Записи индекса архива
	std::vector <awh::honey::entry_t> entries;
	// Добавляем запись индекса
	entries.push_back(::entryOf(1, false, "файл.txt"));
	// Буфер сериализованного индекса
	std::vector <uint8_t> data;
	// Сериализуем индекс архива
	ASSERT_TRUE(awh::honey::index(entries, data));
	// Разобранные записи индекса архива
	std::vector <awh::honey::entry_t> parsed;
	// Целый индекс разбирается
	ASSERT_TRUE(awh::honey::parse(data, parsed));
	// Усечённый индекс
	std::vector <uint8_t> truncated(data.begin(), (data.end() - 1));
	// Усечённый индекс обязан быть отвергнут
	EXPECT_FALSE(awh::honey::parse(truncated, parsed));
	// Пустой индекс
	std::vector <uint8_t> empty;
	// Пустой индекс обязан быть отвергнут
	EXPECT_FALSE(awh::honey::parse(empty, parsed));
	// Текст сериализованного индекса
	const std::string text(data.begin(), data.end());
	// Позиция знака издания в тексте индекса
	const size_t version = (text.find(' ') + 1);
	// Текст индекса чужого издания
	std::string alienText = text;
	// Меняем издание индекса
	alienText[version] = '2';
	// Буфер индекса чужого издания
	const std::vector <uint8_t> alien(alienText.begin(), alienText.end());
	// Индекс чужого издания обязан быть отвергнут
	EXPECT_FALSE(awh::honey::parse(alien, parsed));
	// Позиция числа записей в тексте индекса
	const size_t counted = (text.find('\n') + 1);
	// Текст индекса с несошедшимся числом записей
	std::string countedText = text;
	// Меняем число записей индекса
	countedText[counted] = '2';
	// Буфер индекса с несошедшимся числом записей
	const std::vector <uint8_t> countedIndex(countedText.begin(), countedText.end());
	// Индекс с несошедшимся числом записей обязан быть отвергнут
	EXPECT_FALSE(awh::honey::parse(countedIndex, parsed));
	// Индекс с лишним полем
	// Позиция последнего перевода строки
	const size_t place = text.rfind('\n');
	// Индекс с лишним полем в последней записи
	const std::string extra = (text.substr(0, place) + "\tполе" + text.substr(place));
	// Буфер индекса с лишним полем
	const std::vector <uint8_t> widened(extra.begin(), extra.end());
	// Индекс с лишним полем обязан быть отвергнут
	EXPECT_FALSE(awh::honey::parse(widened, parsed));
	// Индекс с битым экранированием имени
	std::string broken = text;
	// Позиция имени записи в последней строке
	const size_t name = broken.rfind('\t');
	// Ломаем экранирование имени записи
	broken.insert(name + 1, "%");
	// Буфер индекса с битым экранированием
	const std::vector <uint8_t> escaped(broken.begin(), broken.end());
	// Индекс с битым экранированием обязан быть отвергнут
	EXPECT_FALSE(awh::honey::parse(escaped, parsed));
	// Индекс с неразборчивым числом
	std::string digits = text;
	// Позиция первого поля последней записи
	const size_t field = digits.rfind('\n', place - 1);
	// Ломаем порядковый номер записи
	digits[field + 1] = 'x';
	// Буфер индекса с неразборчивым числом
	const std::vector <uint8_t> numeric(digits.begin(), digits.end());
	// Индекс с неразборчивым числом обязан быть отвергнут
	EXPECT_FALSE(awh::honey::parse(numeric, parsed));
}
/**
 * @brief Проверка воспроизводимости корпуса имён
 *
 * @details При отсутствии пути корпус имён генерируется детерминированно: два сбора обязаны
 *          совпасть байт в байт вместе с привязкой модели к корпусу
 *
 */
TEST(HoneyArchive, NamesCorpusIsReproducible){
	// Первый сбор корпуса имён
	std::vector <uint8_t> first;
	// Привязка первого сбора
	uint64_t firstBinding = 0;
	// Второй сбор корпуса имён
	std::vector <uint8_t> second;
	// Привязка второго сбора
	uint64_t secondBinding = 0;
	// Собираем корпус имён первый раз
	ASSERT_TRUE(awh::honey::names("", first, firstBinding));
	// Собираем корпус имён второй раз
	ASSERT_TRUE(awh::honey::names("", second, secondBinding));
	// Корпус имён не должен быть пустым
	ASSERT_FALSE(first.empty());
	// Корпуса имён обязаны совпасть байт в байт
	EXPECT_EQ(first, second);
	// Привязки модели к корпусу обязаны совпасть
	EXPECT_EQ(firstBinding, secondBinding);
	// Привязка модели к корпусу не должна быть нулевой
	EXPECT_NE(firstBinding, 0);
}
/**
 * @brief Проверка сбора корпуса имён из каталога
 *
 * @details Имена берутся из записей текущего каталога и сортируются, поэтому повторный сбор
 *          того же каталога даёт тот же корпус
 *
 */
TEST(HoneyArchive, NamesCorpusReadsDirectory){
	// Первый сбор корпуса имён
	std::vector <uint8_t> first;
	// Привязка первого сбора
	uint64_t firstBinding = 0;
	// Второй сбор корпуса имён
	std::vector <uint8_t> second;
	// Привязка второго сбора
	uint64_t secondBinding = 0;
	// Собираем корпус имён из текущего каталога
	ASSERT_TRUE(awh::honey::names(".", first, firstBinding));
	// Собираем корпус имён из текущего каталога повторно
	ASSERT_TRUE(awh::honey::names(".", second, secondBinding));
	// Корпус имён не должен быть пустым
	ASSERT_FALSE(first.empty());
	// Корпуса имён обязаны совпасть байт в байт
	EXPECT_EQ(first, second);
	// Привязки модели к корпусу обязаны совпасть
	EXPECT_EQ(firstBinding, secondBinding);
}
/**
 * @brief Проверка кодирования индекса моделью имён
 *
 * @details Индекс кодируется текстовым профилем модели, обученной на корпусе имён, и читается
 *          обратно байт в байт
 *
 */
TEST(HoneyArchive, IndexSurvivesHoneyRoundTrip){
	// Записи индекса архива
	std::vector <awh::honey::entry_t> entries;
	// Добавляем каталог
	entries.push_back(::entryOf(1, true, "документы"));
	// Добавляем файл
	entries.push_back(::entryOf(2, false, "отчёт.txt"));
	// Расширенные атрибуты файла
	entries[1].xattrs.emplace_back("user.comment", "проверка");
	// Буфер сериализованного индекса
	std::vector <uint8_t> data;
	// Сериализуем индекс архива
	ASSERT_TRUE(awh::honey::index(entries, data));
	// Корпус имён
	std::vector <uint8_t> corpus;
	// Привязка модели к корпусу имён
	uint64_t binding = 0;
	// Собираем корпус имён
	ASSERT_TRUE(awh::honey::names("", corpus, binding));
	// Квантованная статистика модели имён
	awh::honey::model_t model;
	// Обучаем модель имён на корпусе
	ASSERT_TRUE(awh::honey::train(awh::honey::profile_t::TEXT, corpus, model));
	// Семя индекса архива
	std::vector <uint8_t> seed;
	// Кодируем индекс архива в семя
	ASSERT_TRUE(awh::honey::encode(awh::honey::profile_t::TEXT, model, data.data(), data.size(), seed, 16777216));
	// Декодированный индекс архива
	std::vector <uint8_t> back;
	// Декодируем семя обратно в индекс
	ASSERT_TRUE(awh::honey::decode(awh::honey::profile_t::TEXT, model, seed.data(), seed.size(), data.size(), 0, back));
	// Декодированный индекс обязан совпасть байт в байт
	EXPECT_EQ(back, data);
	// Разобранные записи индекса архива
	std::vector <awh::honey::entry_t> parsed;
	// Декодированный индекс обязан разбираться
	ASSERT_TRUE(awh::honey::parse(back, parsed));
	// Число записей обязано совпасть
	ASSERT_EQ(parsed.size(), entries.size());
	// Имя первой записи обязано совпасть
	EXPECT_EQ(parsed[0].name, entries[0].name);
	// Имя второй записи обязано совпасть
	EXPECT_EQ(parsed[1].name, entries[1].name);
}

/**
 * @brief Проверка числа чанков содержимого файла
 *
 * @details Пустое содержимое чанков не даёт, а граница чанка проходит по его размеру
 *
 */
TEST(HoneyArchive, ChunkCountFollowsSize){
	// Пустое содержимое чанков не даёт
	EXPECT_EQ(awh::honey::chunks(0), 0);
	// Один октет содержимого даёт один чанк
	EXPECT_EQ(awh::honey::chunks(1), 1);
	// Содержимое меньше чанка даёт один чанк
	EXPECT_EQ(awh::honey::chunks(awh::honey::CHUNK - 1), 1);
	// Содержимое ровно в чанк даёт один чанк
	EXPECT_EQ(awh::honey::chunks(awh::honey::CHUNK), 1);
	// Содержимое на октет больше чанка даёт два чанка
	EXPECT_EQ(awh::honey::chunks(awh::honey::CHUNK + 1), 2);
	// Содержимое ровно в два чанка даёт два чанка
	EXPECT_EQ(awh::honey::chunks(awh::honey::CHUNK * 2), 2);
	// Содержимое на октет больше двух чанков даёт три чанка
	EXPECT_EQ(awh::honey::chunks((awh::honey::CHUNK * 2) + 1), 3);
}
/**
 * @brief Проверка покрытия поля гаммой ключа архива
 *
 * @details Гамма обратима: повторное покрытие тем же ключом и на том же смещении возвращает поле
 *
 */
TEST(HoneyArchive, SessionCoversAndRestores){
	// Параметры вывода ключа
	const awh::honey::params_t params(8, 1, 1);
	// Пароль архива
	const std::string password = "пароль архива";
	// Соль архива
	uint8_t salt[16];
	// Заполняем соль архива
	::memset(salt, 0x5A, sizeof(salt));
	// Вид пароля архива
	const nts::view_t view(reinterpret_cast <const uint8_t *> (password.data()), password.size());
	// Вид соли архива
	const nts::view_t saltView(salt, sizeof(salt));
	// Открываем сессию архива
	ASSERT_TRUE(awh::honey::sessionOpen(params, view, saltView));
	// Поле архива
	std::vector <uint8_t> field(1024, 0x00);
	// Исходное поле архива
	const std::vector <uint8_t> origin = field;
	// Покрываем поле гаммой ключа архива
	ASSERT_TRUE(awh::honey::sessionCover(field.data(), field.size(), 0));
	// Покрытое поле обязано отличаться от исходного
	EXPECT_NE(field, origin);
	// Снимаем гамму повторным покрытием
	ASSERT_TRUE(awh::honey::sessionCover(field.data(), field.size(), 0));
	// Поле обязано вернуться к исходному
	EXPECT_EQ(field, origin);
	// Закрываем сессию архива
	awh::honey::sessionClose();
}
/**
 * @brief Проверка зависимости ключа файла от порядкового номера
 *
 * @details Ключ файла выводится из ключа архива по порядковому номеру: поля разных файлов
 *          покрываются разной гаммой, а поле того же файла гамму снимает
 *
 */
TEST(HoneyArchive, SessionFileKeyDependsOnOrdinal){
	// Параметры вывода ключа
	const awh::honey::params_t params(8, 1, 1);
	// Пароль архива
	const std::string password = "пароль архива";
	// Соль архива
	uint8_t salt[16];
	// Заполняем соль архива
	::memset(salt, 0x5A, sizeof(salt));
	// Вид пароля архива
	const nts::view_t view(reinterpret_cast <const uint8_t *> (password.data()), password.size());
	// Вид соли архива
	const nts::view_t saltView(salt, sizeof(salt));
	// Открываем сессию архива
	ASSERT_TRUE(awh::honey::sessionOpen(params, view, saltView));
	// Поле первого файла
	std::vector <uint8_t> first(512, 0x00);
	// Поле второго файла
	std::vector <uint8_t> second(512, 0x00);
	// Покрываем поле первого файла
	ASSERT_TRUE(awh::honey::sessionFile(1, first.data(), first.size(), 0));
	// Покрываем поле второго файла
	ASSERT_TRUE(awh::honey::sessionFile(2, second.data(), second.size(), 0));
	// Поля разных файлов обязаны отличаться
	EXPECT_NE(first, second);
	// Снимаем гамму с поля первого файла
	ASSERT_TRUE(awh::honey::sessionFile(1, first.data(), first.size(), 0));
	// Поле первого файла обязано вернуться к нулям
	EXPECT_EQ(first, std::vector <uint8_t> (512, 0x00));
	// Закрываем сессию архива
	awh::honey::sessionClose();
}
/**
 * @brief Проверка отказа покрытия без открытой сессии архива
 *
 * @details После закрытия сессии ключ архива со склада снят, поэтому покрытие невозможно
 *
 */
TEST(HoneyArchive, SessionRefusesWithoutOpen){
	// Сессия архива закрыта
	awh::honey::sessionClose();
	// Поле архива
	std::vector <uint8_t> field(64, 0x00);
	// Покрытие ключом архива обязано отказать
	EXPECT_FALSE(awh::honey::sessionCover(field.data(), field.size(), 0));
	// Покрытие ключом файла обязано отказать
	EXPECT_FALSE(awh::honey::sessionFile(1, field.data(), field.size(), 0));
}

/**
 * @brief Проверка обратимости сборки и разборки архива
 *
 * @details Архив собирается из каталога и файлов, покрывается ключами и читается обратно: записи
 *          индекса и содержимое файлов обязаны совпасть
 *
 */
TEST(HoneyArchive, ArchiveRoundTrip){
	// Модель имён
	const awh::honey::model_t names = ::namesModelOf();
	// Модель содержимого
	const awh::honey::model_t content = ::contentModelOf();
	// Параметры вывода ключа
	const awh::honey::params_t params(8, 1, 1);
	// Пароль архива
	const std::string password = "пароль архива";
	// Вид пароля архива
	const nts::view_t view(reinterpret_cast <const uint8_t *> (password.data()), password.size());
	// Записи индекса архива
	std::vector <awh::honey::entry_t> entries;
	// Содержимое файлов архива
	std::vector <std::vector <uint8_t>> contents;
	// Каталог архива
	entries.push_back(::entryOf(1, true, "документы"));
	// Содержимое каталога пусто
	contents.push_back(std::vector <uint8_t> ());
	// Небольшой файл архива
	entries.push_back(::entryOf(2, false, "заметка.txt"));
	// Содержимое небольшого файла
	contents.push_back(std::vector <uint8_t> (1000, 0x41));
	// Файл архива в два чанка
	entries.push_back(::entryOf(3, false, "снимок.bin"));
	// Содержимое файла в два чанка
	contents.push_back(std::vector <uint8_t> ((awh::honey::CHUNK + 100), 0x5A));
	/**
	 * Перебираем записи индекса архива
	 */
	for(size_t i = 0; i < entries.size(); i++){
		// Размер содержимого записи
		entries[i].size = contents[i].size();
		// Число чанков содержимого записи
		entries[i].chunks = awh::honey::chunks(contents[i].size());
	}
	// Буфер собранного архива
	std::vector <uint8_t> archive;
	// Собираем архив
	ASSERT_TRUE(awh::honey::pack(names, content, entries, contents, params, view, archive, awh::honey::CONTAINER_LIMIT, 0));
	// Архив не должен быть пустым
	ASSERT_FALSE(archive.empty());
	// Разобранные записи индекса архива
	std::vector <awh::honey::entry_t> parsed;
	// Разобранное содержимое файлов архива
	std::vector <std::vector <uint8_t>> back;
	// Разбираем архив
	ASSERT_TRUE(awh::honey::unpack(archive.data(), archive.size(), view, parsed, back));
	// Число записей обязано совпасть
	ASSERT_EQ(parsed.size(), entries.size());
	// Число файлов содержимого обязано совпасть
	ASSERT_EQ(back.size(), contents.size());
	/**
	 * Перебираем записи индекса архива
	 */
	for(size_t i = 0; i < entries.size(); i++){
		// Порядковый номер записи обязан совпасть
		EXPECT_EQ(parsed[i].ordinal, entries[i].ordinal);
		// Признак каталога обязан совпасть
		EXPECT_EQ(parsed[i].directory, entries[i].directory);
		// Имя записи обязано совпасть
		EXPECT_EQ(parsed[i].name, entries[i].name);
		// Права доступа обязаны совпасть
		EXPECT_EQ(parsed[i].mode, entries[i].mode);
		// Размер содержимого обязан совпасть
		EXPECT_EQ(parsed[i].size, entries[i].size);
		// Содержимое файла обязано совпасть байт в байт
		EXPECT_EQ(back[i], contents[i]);
	}
}
/**
 * @brief Проверка обманки при неверном пароле архива
 *
 * @details Неверный пароль отказа не даёт: архив отдаётся с тем же числом записей, а содержимое
 *          собирается по объявленным в заголовке размерам
 *
 */
TEST(HoneyArchive, WrongPasswordGivesDecoy){
	// Модель имён
	const awh::honey::model_t names = ::namesModelOf();
	// Модель содержимого
	const awh::honey::model_t content = ::contentModelOf();
	// Параметры вывода ключа
	const awh::honey::params_t params(8, 1, 1);
	// Верный пароль архива
	const std::string right = "верный пароль";
	// Неверный пароль архива
	const std::string wrong = "чужой пароль";
	// Вид верного пароля
	const nts::view_t rightView(reinterpret_cast <const uint8_t *> (right.data()), right.size());
	// Вид неверного пароля
	const nts::view_t wrongView(reinterpret_cast <const uint8_t *> (wrong.data()), wrong.size());
	// Записи индекса архива
	std::vector <awh::honey::entry_t> entries;
	// Содержимое файлов архива
	std::vector <std::vector <uint8_t>> contents;
	// Файл архива
	entries.push_back(::entryOf(1, false, "файл.bin"));
	// Содержимое файла архива
	contents.push_back(std::vector <uint8_t> (4096, 0x7F));
	// Размер содержимого записи
	entries[0].size = contents[0].size();
	// Число чанков содержимого записи
	entries[0].chunks = awh::honey::chunks(contents[0].size());
	// Буфер собранного архива
	std::vector <uint8_t> archive;
	// Собираем архив
	ASSERT_TRUE(awh::honey::pack(names, content, entries, contents, params, rightView, archive, awh::honey::CONTAINER_LIMIT, 0));
	// Разобранные записи индекса архива
	std::vector <awh::honey::entry_t> parsed;
	// Разобранное содержимое файлов архива
	std::vector <std::vector <uint8_t>> back;
	// Разбираем архив на неверном пароле
	ASSERT_TRUE(awh::honey::unpack(archive.data(), archive.size(), wrongView, parsed, back));
	// Число записей обманки обязано совпасть с числом записей архива
	ASSERT_EQ(parsed.size(), entries.size());
	// Число файлов содержимого обманки обязано совпасть
	ASSERT_EQ(back.size(), contents.size());
	// Содержимое обманки не обязано совпасть с настоящим
	EXPECT_NE(back[0], contents[0]);
	// Размер содержимого обманки обязан совпасть с размером записи
	EXPECT_EQ(back[0].size(), parsed[0].size);
}
/**
 * @brief Проверка отказа на битом архиве
 *
 * @details Отказ даётся только на структуре: магия, издание и размеры полей проверяются до вывода
 *          ключа, поэтому отказ одинаков при любом пароле
 *
 */
TEST(HoneyArchive, BrokenArchiveIsRefused){
	// Модель имён
	const awh::honey::model_t names = ::namesModelOf();
	// Модель содержимого
	const awh::honey::model_t content = ::contentModelOf();
	// Параметры вывода ключа
	const awh::honey::params_t params(8, 1, 1);
	// Пароль архива
	const std::string password = "пароль архива";
	// Вид пароля архива
	const nts::view_t view(reinterpret_cast <const uint8_t *> (password.data()), password.size());
	// Записи индекса архива
	std::vector <awh::honey::entry_t> entries;
	// Содержимое файлов архива
	std::vector <std::vector <uint8_t>> contents;
	// Файл архива
	entries.push_back(::entryOf(1, false, "файл.bin"));
	// Содержимое файла архива
	contents.push_back(std::vector <uint8_t> (2048, 0x11));
	// Размер содержимого записи
	entries[0].size = contents[0].size();
	// Число чанков содержимого записи
	entries[0].chunks = awh::honey::chunks(contents[0].size());
	// Буфер собранного архива
	std::vector <uint8_t> archive;
	// Собираем архив
	ASSERT_TRUE(awh::honey::pack(names, content, entries, contents, params, view, archive, awh::honey::CONTAINER_LIMIT, 0));
	// Разобранные записи индекса архива
	std::vector <awh::honey::entry_t> parsed;
	// Разобранное содержимое файлов архива
	std::vector <std::vector <uint8_t>> back;
	// Усечённый архив
	std::vector <uint8_t> truncated(archive.begin(), (archive.end() - 1));
	// Усечённый архив обязан быть отвергнут
	EXPECT_FALSE(awh::honey::unpack(truncated.data(), truncated.size(), view, parsed, back));
	// Архив с чужой магией
	std::vector <uint8_t> alien = archive;
	// Ломаем магию архива
	alien[0] = 'X';
	// Архив с чужой магией обязан быть отвергнут
	EXPECT_FALSE(awh::honey::unpack(alien.data(), alien.size(), view, parsed, back));
	// Архив чужого издания
	std::vector <uint8_t> version = archive;
	// Меняем издание архива
	version[awh::honey::OFFSET_ARCHIVE_VERSION] = 0x02;
	// Архив чужого издания обязан быть отвергнут
	EXPECT_FALSE(awh::honey::unpack(version.data(), version.size(), view, parsed, back));
	// Архив с несошедшимся размером полей чанков
	std::vector <uint8_t> sized = archive;
	// Меняем суммарный размер полей чанков
	sized[awh::honey::OFFSET_ARCHIVE_CHUNKS] = static_cast <uint8_t> (sized[awh::honey::OFFSET_ARCHIVE_CHUNKS] + 2);
	// Архив с несошедшимся размером обязан быть отвергнут
	EXPECT_FALSE(awh::honey::unpack(sized.data(), sized.size(), view, parsed, back));
	// Пустой архив
	std::vector <uint8_t> empty;
	// Пустой архив обязан быть отвергнут
	EXPECT_FALSE(awh::honey::unpack(empty.data(), empty.size(), view, parsed, back));
}
/**
 * @brief Проверка подписи архива
 *
 * @details Подписанный архив читается только с верным ключом проверки: без ключа и с чужим ключом
 *          отказ одинаков и случается до вывода ключа
 *
 */
TEST(HoneyArchive, SignedArchiveNeedsKey){
	// Модель имён
	const awh::honey::model_t names = ::namesModelOf();
	// Модель содержимого
	const awh::honey::model_t content = ::contentModelOf();
	// Параметры вывода ключа
	const awh::honey::params_t params(8, 1, 1);
	// Пароль архива
	const std::string password = "пароль архива";
	// Вид пароля архива
	const nts::view_t view(reinterpret_cast <const uint8_t *> (password.data()), password.size());
	// Модуль подписи
	nts::sign::ed25519_t signer;
	// Модуль чужой подписи
	nts::sign::ed25519_t alien;
	// Закрытый ключ подписи
	uint8_t secret[32];
	// Ключ проверки подписи
	uint8_t key[32];
	// Закрытый ключ чужой подписи
	uint8_t seed[32];
	// Ключ проверки чужой подписи
	uint8_t foreign[32];
	// Генерируем ключи подписи
	ASSERT_TRUE(signer.generate(secret, sizeof(secret)));
	// Получаем ключ проверки подписи
	ASSERT_TRUE(signer.key(key, sizeof(key)));
	// Генерируем ключи чужой подписи
	ASSERT_TRUE(alien.generate(seed, sizeof(seed)));
	// Получаем ключ проверки чужой подписи
	ASSERT_TRUE(alien.key(foreign, sizeof(foreign)));
	// Записи индекса архива
	std::vector <awh::honey::entry_t> entries;
	// Содержимое файлов архива
	std::vector <std::vector <uint8_t>> contents;
	// Файл архива
	entries.push_back(::entryOf(1, false, "файл.bin"));
	// Содержимое файла архива
	contents.push_back(std::vector <uint8_t> (512, 0x33));
	// Размер содержимого записи
	entries[0].size = contents[0].size();
	// Число чанков содержимого записи
	entries[0].chunks = awh::honey::chunks(contents[0].size());
	// Буфер собранного архива
	std::vector <uint8_t> archive;
	// Собираем подписанный архив
	ASSERT_TRUE(awh::honey::pack(names, content, entries, contents, params, view, archive, awh::honey::CONTAINER_LIMIT, 0, nts::view_t(secret, sizeof(secret))));
	// Разобранные записи индекса архива
	std::vector <awh::honey::entry_t> parsed;
	// Разобранное содержимое файлов архива
	std::vector <std::vector <uint8_t>> back;
	// Без ключа проверки подписи архив обязан быть отвергнут
	EXPECT_FALSE(awh::honey::unpack(archive.data(), archive.size(), view, parsed, back));
	// С чужим ключом проверки подписи архив обязан быть отвергнут
	EXPECT_FALSE(awh::honey::unpack(archive.data(), archive.size(), view, parsed, back, nts::view_t(foreign, sizeof(foreign))));
	// С верным ключом проверки подписи архив обязан читаться
	ASSERT_TRUE(awh::honey::unpack(archive.data(), archive.size(), view, parsed, back, nts::view_t(key, sizeof(key))));
	// Содержимое файла обязано совпасть
	EXPECT_EQ(back[0], contents[0]);
}
/**
 * @brief Проверка отказа по пределу размера архива
 *
 * @details Превышение предела — отказ, а не усечение: буфер архива остаётся пустым
 *
 */
TEST(HoneyArchive, LimitIsRefused){
	// Модель имён
	const awh::honey::model_t names = ::namesModelOf();
	// Модель содержимого
	const awh::honey::model_t content = ::contentModelOf();
	// Параметры вывода ключа
	const awh::honey::params_t params(8, 1, 1);
	// Пароль архива
	const std::string password = "пароль архива";
	// Вид пароля архива
	const nts::view_t view(reinterpret_cast <const uint8_t *> (password.data()), password.size());
	// Записи индекса архива
	std::vector <awh::honey::entry_t> entries;
	// Содержимое файлов архива
	std::vector <std::vector <uint8_t>> contents;
	// Файл архива
	entries.push_back(::entryOf(1, false, "файл.bin"));
	// Содержимое файла архива
	contents.push_back(std::vector <uint8_t> (4096, 0x22));
	// Размер содержимого записи
	entries[0].size = contents[0].size();
	// Число чанков содержимого записи
	entries[0].chunks = awh::honey::chunks(contents[0].size());
	// Буфер собранного архива
	std::vector <uint8_t> archive;
	// Собираем архив в заведомо малый предел
	EXPECT_FALSE(awh::honey::pack(names, content, entries, contents, params, view, archive, 1024, 0));
	// Буфер архива обязан остаться пустым
	EXPECT_TRUE(archive.empty());
	// Собираем архив в достаточный предел
	EXPECT_TRUE(awh::honey::pack(names, content, entries, contents, params, view, archive, awh::honey::CONTAINER_LIMIT, 0));
}
/**
 * @brief Проверка пустого архива
 *
 * @details Архив без записей собирается и читается: ни записей, ни содержимого
 *
 */
TEST(HoneyArchive, EmptyArchiveRoundTrip){
	// Модель имён
	const awh::honey::model_t names = ::namesModelOf();
	// Модель содержимого
	const awh::honey::model_t content = ::contentModelOf();
	// Параметры вывода ключа
	const awh::honey::params_t params(8, 1, 1);
	// Пароль архива
	const std::string password = "пароль архива";
	// Вид пароля архива
	const nts::view_t view(reinterpret_cast <const uint8_t *> (password.data()), password.size());
	// Записи индекса архива
	std::vector <awh::honey::entry_t> entries;
	// Содержимое файлов архива
	std::vector <std::vector <uint8_t>> contents;
	// Буфер собранного архива
	std::vector <uint8_t> archive;
	// Собираем пустой архив
	ASSERT_TRUE(awh::honey::pack(names, content, entries, contents, params, view, archive, awh::honey::CONTAINER_LIMIT, 0));
	// Разобранные записи индекса архива
	std::vector <awh::honey::entry_t> parsed;
	// Разобранное содержимое файлов архива
	std::vector <std::vector <uint8_t>> back;
	// Разбираем пустой архив
	ASSERT_TRUE(awh::honey::unpack(archive.data(), archive.size(), view, parsed, back));
	// Записей быть не должно
	EXPECT_TRUE(parsed.empty());
	// Содержимого быть не должно
	EXPECT_TRUE(back.empty());
}
/**
 * @brief Функция чтения беззнакового числа из октетов архива
 *
 * @param data   буфер чтения
 * @param offset смещение числа в буфере
 * @param size   размер числа в октетах
 * @return       прочитанное число
 *
 */
static uint64_t numberOf(const std::vector <uint8_t> & data, const size_t offset, const size_t size){
	// Прочитанное число
	uint64_t result = 0;
	/**
	 * Перебираем октеты числа от младшего к старшему
	 */
	for(size_t i = 0; i < size; i++)
		// Дописываем очередной октет в число
		result |= (static_cast <uint64_t> (data[offset + i]) << (i * 8));
	// Выводим прочитанное число
	return result;
}
/**
 * @brief Функция записи беззнакового числа в октеты архива
 *
 * @param data   буфер записи
 * @param offset смещение числа в буфере
 * @param value  записываемое число
 * @param size   размер числа в октетах
 *
 */
static void numberTo(std::vector <uint8_t> & data, const size_t offset, const uint64_t value, const size_t size){
	/**
	 * Перебираем октеты числа от младшего к старшему
	 */
	for(size_t i = 0; i < size; i++)
		// Записываем очередной октет числа
		data[offset + i] = static_cast <uint8_t> ((value >> (i * 8)) & 0xFF);
}
/**
 * @brief Проверка враждебного индекса архива
 *
 * @details Индекс приходит от постороннего: запись, у которой число чанков не совпадает с размером
 *          содержимого, настоящей не считается — архив отдаёт обманку и за пределы поля чанков не
 *          выходит. Отказа при этом нет: по отказу пароль проверить нельзя
 *
 */
TEST(HoneyArchive, HostileIndexIsNotAccepted){
	// Модель имён
	const awh::honey::model_t names = ::namesModelOf();
	// Модель содержимого
	const awh::honey::model_t content = ::contentModelOf();
	// Параметры вывода ключа
	const awh::honey::params_t params(8, 1, 1);
	// Пароль архива
	const std::string password = "пароль архива";
	// Вид пароля архива
	const nts::view_t view(reinterpret_cast <const uint8_t *> (password.data()), password.size());
	// Записи индекса архива
	std::vector <awh::honey::entry_t> entries;
	// Содержимое файлов архива
	std::vector <std::vector <uint8_t>> contents;
	// Файл архива
	entries.push_back(::entryOf(1, false, "файл.bin"));
	// Содержимое файла архива
	contents.push_back(std::vector <uint8_t> (10, 0x55));
	// Размер содержимого записи
	entries[0].size = contents[0].size();
	// Число чанков содержимого записи
	entries[0].chunks = awh::honey::chunks(contents[0].size());
	// Буфер собранного архива
	std::vector <uint8_t> archive;
	// Собираем архив
	ASSERT_TRUE(awh::honey::pack(names, content, entries, contents, params, view, archive, awh::honey::CONTAINER_LIMIT, 0));
	// Размер поля индекса собранного архива
	const size_t indexField = static_cast <size_t> (::numberOf(archive, awh::honey::OFFSET_ARCHIVE_INDEX, 8));
	// Суммарный размер полей чанков собранного архива
	const size_t chunkField = static_cast <size_t> (::numberOf(archive, awh::honey::OFFSET_ARCHIVE_CHUNKS, 8));
	// Размер таблиц моделей собранного архива
	const size_t tables = (archive.size() - awh::honey::ARCHIVE_HEADER - indexField - chunkField);
	// Враждебные записи индекса архива
	std::vector <awh::honey::entry_t> hostile;
	// Враждебная запись индекса архива
	hostile.push_back(::entryOf(1, false, "hostile.bin"));
	// Размер содержимого враждебной записи совпадает с настоящим
	hostile[0].size = contents[0].size();
	// Число чанков враждебной записи размер содержимого превышает
	hostile[0].chunks = 0xFFFFFFFF;
	// Сериализованный враждебный индекс архива
	std::vector <uint8_t> data;
	// Сериализуем враждебный индекс архива
	ASSERT_TRUE(awh::honey::index(hostile, data));
	// Поле семени враждебного индекса архива
	std::vector <uint8_t> seed;
	// Кодируем враждебный индекс архива
	ASSERT_TRUE(awh::honey::encode(awh::honey::profile_t::TEXT, names, data.data(), data.size(), seed, awh::honey::CONTAINER_LIMIT));
	// Размер поля семени враждебного индекса архива
	const size_t hostileField = awh::honey::field(data.size());
	// Семя враждебного индекса обязано поместиться в поле
	ASSERT_LE(seed.size(), hostileField);
	// Дополняем поле семени враждебного индекса до размера поля
	seed.resize(hostileField, 0x00);
	// Вид соли вывода ключа
	const nts::view_t saltView((archive.data() + awh::honey::OFFSET_ARCHIVE_SALT), awh::honey::SALT);
	// Открываем сессию архива
	ASSERT_TRUE(awh::honey::sessionOpen(params, view, saltView));
	// Кроем поле семени враждебного индекса ключом архива
	ASSERT_TRUE(awh::honey::sessionCover(seed.data(), seed.size(), 0));
	// Закрываем сессию архива
	awh::honey::sessionClose();
	// Буфер враждебного архива
	std::vector <uint8_t> forged;
	// Переносим заголовок собранного архива
	forged.assign(archive.begin(), (archive.begin() + awh::honey::ARCHIVE_HEADER));
	// Переносим таблицы моделей собранного архива
	forged.insert(forged.end(), (archive.begin() + awh::honey::ARCHIVE_HEADER), (archive.begin() + awh::honey::ARCHIVE_HEADER + tables));
	// Дописываем поле семени враждебного индекса
	forged.insert(forged.end(), seed.begin(), seed.end());
	// Дописываем поля чанков собранного архива
	forged.insert(forged.end(), (archive.end() - chunkField), archive.end());
	// Записываем размер поля индекса враждебного архива
	::numberTo(forged, awh::honey::OFFSET_ARCHIVE_INDEX, hostileField, 8);
	// Разобранные записи индекса архива
	std::vector <awh::honey::entry_t> parsed;
	// Разобранное содержимое файлов архива
	std::vector <std::vector <uint8_t>> back;
	// Разбираем враждебный архив
	ASSERT_TRUE(awh::honey::unpack(forged.data(), forged.size(), view, parsed, back));
	// Число записей обманки обязано совпасть с числом записей архива
	ASSERT_EQ(parsed.size(), entries.size());
	// Враждебный индекс настоящим считаться не должен
	EXPECT_NE(parsed[0].name, hostile[0].name);
}
/**
 * @brief Проверка отказа по пределу числа записей архива
 *
 * @details Число записей приходит из заголовка от постороннего и проверяется до вывода ключа:
 *          отказ одинаков при любом пароле
 *
 */
TEST(HoneyArchive, TooManyEntriesAreRefused){
	// Модель имён
	const awh::honey::model_t names = ::namesModelOf();
	// Модель содержимого
	const awh::honey::model_t content = ::contentModelOf();
	// Параметры вывода ключа
	const awh::honey::params_t params(8, 1, 1);
	// Верный пароль архива
	const std::string right = "верный пароль";
	// Неверный пароль архива
	const std::string wrong = "чужой пароль";
	// Вид верного пароля
	const nts::view_t rightView(reinterpret_cast <const uint8_t *> (right.data()), right.size());
	// Вид неверного пароля
	const nts::view_t wrongView(reinterpret_cast <const uint8_t *> (wrong.data()), wrong.size());
	// Записи индекса архива
	std::vector <awh::honey::entry_t> entries;
	// Содержимое файлов архива
	std::vector <std::vector <uint8_t>> contents;
	// Файл архива
	entries.push_back(::entryOf(1, false, "файл.bin"));
	// Содержимое файла архива
	contents.push_back(std::vector <uint8_t> (2048, 0x66));
	// Размер содержимого записи
	entries[0].size = contents[0].size();
	// Число чанков содержимого записи
	entries[0].chunks = awh::honey::chunks(contents[0].size());
	// Буфер собранного архива
	std::vector <uint8_t> archive;
	// Собираем архив
	ASSERT_TRUE(awh::honey::pack(names, content, entries, contents, params, rightView, archive, awh::honey::CONTAINER_LIMIT, 0));
	// Архив с числом записей сверх предела
	std::vector <uint8_t> hostile = archive;
	// Записываем число записей сверх предела архива
	::numberTo(hostile, awh::honey::OFFSET_ARCHIVE_ENTRIES, awh::honey::ARCHIVE_FILES, 8);
	// Разобранные записи индекса архива
	std::vector <awh::honey::entry_t> parsed;
	// Разобранное содержимое файлов архива
	std::vector <std::vector <uint8_t>> back;
	// На верном пароле архив с числом записей сверх предела обязан быть отвергнут
	EXPECT_FALSE(awh::honey::unpack(hostile.data(), hostile.size(), rightView, parsed, back));
	// На неверном пароле отказ обязан быть тем же
	EXPECT_FALSE(awh::honey::unpack(hostile.data(), hostile.size(), wrongView, parsed, back));
	// Собранный архив обязан читаться
	EXPECT_TRUE(awh::honey::unpack(archive.data(), archive.size(), rightView, parsed, back));
}
/**
 * @brief Проверка отказа по слишком короткому полю чанков
 *
 * @details Суммарное поле чанков либо пусто, либо не короче поля одного чанка: иначе обманка
 *          посчитала бы длину содержимого из разности, ушедшей в переполнение. Проверка идёт до
 *          вывода ключа, поэтому отказ одинаков при любом пароле
 *
 */
TEST(HoneyArchive, TooSmallChunkFieldIsRefused){
	// Модель имён
	const awh::honey::model_t names = ::namesModelOf();
	// Модель содержимого
	const awh::honey::model_t content = ::contentModelOf();
	// Параметры вывода ключа
	const awh::honey::params_t params(8, 1, 1);
	// Верный пароль архива
	const std::string right = "верный пароль";
	// Неверный пароль архива
	const std::string wrong = "чужой пароль";
	// Вид верного пароля
	const nts::view_t rightView(reinterpret_cast <const uint8_t *> (right.data()), right.size());
	// Вид неверного пароля
	const nts::view_t wrongView(reinterpret_cast <const uint8_t *> (wrong.data()), wrong.size());
	// Записи индекса архива
	std::vector <awh::honey::entry_t> entries;
	// Содержимое файлов архива
	std::vector <std::vector <uint8_t>> contents;
	// Файл архива
	entries.push_back(::entryOf(1, false, "файл.bin"));
	// Содержимое файла архива
	contents.push_back(std::vector <uint8_t> (2048, 0x66));
	// Размер содержимого записи
	entries[0].size = contents[0].size();
	// Число чанков содержимого записи
	entries[0].chunks = awh::honey::chunks(contents[0].size());
	// Буфер собранного архива
	std::vector <uint8_t> archive;
	// Собираем архив
	ASSERT_TRUE(awh::honey::pack(names, content, entries, contents, params, rightView, archive, awh::honey::CONTAINER_LIMIT, 0));
	// Размер поля индекса собранного архива
	const size_t indexField = static_cast <size_t> (::numberOf(archive, awh::honey::OFFSET_ARCHIVE_INDEX, 8));
	// Суммарный размер полей чанков собранного архива
	const size_t chunkField = static_cast <size_t> (::numberOf(archive, awh::honey::OFFSET_ARCHIVE_CHUNKS, 8));
	// Размер таблиц моделей собранного архива
	const size_t tables = (archive.size() - awh::honey::ARCHIVE_HEADER - indexField - chunkField);
	// Архив с полем чанков короче поля одного чанка
	std::vector <uint8_t> hostile(archive.begin(), (archive.begin() + awh::honey::ARCHIVE_HEADER + tables + indexField + 2));
	// Записываем суммарный размер полей чанков
	::numberTo(hostile, awh::honey::OFFSET_ARCHIVE_CHUNKS, 2, 8);
	// Разобранные записи индекса архива
	std::vector <awh::honey::entry_t> parsed;
	// Разобранное содержимое файлов архива
	std::vector <std::vector <uint8_t>> back;
	// На верном пароле архив со слишком коротким полем чанков обязан быть отвергнут
	EXPECT_FALSE(awh::honey::unpack(hostile.data(), hostile.size(), rightView, parsed, back));
	// На неверном пароле отказ обязан быть тем же
	EXPECT_FALSE(awh::honey::unpack(hostile.data(), hostile.size(), wrongView, parsed, back));
}
/**
 * @brief Функция проверки имени записи на выход за корень архива
 *
 * @param name имя записи архива
 * @return     признак того, что имя записи лежит внутри корня архива
 *
 */
static bool insideRoot(const std::string & name){
	// Очередная часть имени записи
	std::string part = "";
	// Признак имени внутри корня архива
	bool result = true;
	/**
	 * Перебираем знаки имени записи вместе с завершающим разделителем
	 */
	for(size_t i = 0; i <= name.size(); i++){
		// Если знак является разделителем либо имя закончилось
		if((i == name.size()) || (name[i] == '/') || (name[i] == '\\')){
			// Если часть имени пуста либо является точкой или двумя точками
			if(part.empty() || (part == ".") || (part == ".."))
				// Имя записи выходит за корень архива
				result = false;
			// Очищаем очередную часть имени
			part.clear();
		// Иначе знак относится к части имени
		} else
			// Дописываем знак в очередную часть имени
			part.push_back(name[i]);
	}
	// Выводим результат
	return result;
}
/**
 * @brief Проверка имён записей на выход за корень архива
 *
 * @details Имена приходят из индекса от постороннего: ни одна часть имени не должна быть точкой,
 *          двумя точками или пустой — ни по прямому, ни по обратному разделителю
 *
 */
TEST(HoneyArchive, NamesCannotEscapeRoot){
	// Модель имён
	const awh::honey::model_t names = ::namesModelOf();
	// Модель содержимого
	const awh::honey::model_t content = ::contentModelOf();
	// Параметры вывода ключа
	const awh::honey::params_t params(8, 1, 1);
	// Пароль архива
	const std::string password = "пароль архива";
	// Вид пароля архива
	const nts::view_t view(reinterpret_cast <const uint8_t *> (password.data()), password.size());
	// Враждебные имена записей архива
	const std::vector <std::string> hostile = {
		"../../evil.txt",
		"..\\..\\evil.txt",
		"/etc/passwd",
		"a/../../b.txt",
		"..",
		".",
		"a//b.txt",
		"..\\evil.txt",
		"a\\..\\b.txt"
	};
	// Записи индекса архива
	std::vector <awh::honey::entry_t> entries;
	// Содержимое файлов архива
	std::vector <std::vector <uint8_t>> contents;
	/**
	 * Перебираем враждебные имена записей архива
	 */
	for(size_t i = 0; i < hostile.size(); i++){
		// Запись индекса архива
		entries.push_back(::entryOf((i + 1), false, hostile[i]));
		// Содержимое файла архива
		contents.push_back(std::vector <uint8_t> (16, 0x2A));
		// Размер содержимого записи
		entries[i].size = contents[i].size();
		// Число чанков содержимого записи
		entries[i].chunks = awh::honey::chunks(contents[i].size());
	}
	// Буфер собранного архива
	std::vector <uint8_t> archive;
	// Собираем архив
	ASSERT_TRUE(awh::honey::pack(names, content, entries, contents, params, view, archive, awh::honey::CONTAINER_LIMIT, 0));
	// Разобранные записи индекса архива
	std::vector <awh::honey::entry_t> parsed;
	// Разобранное содержимое файлов архива
	std::vector <std::vector <uint8_t>> back;
	// Разбираем архив
	ASSERT_TRUE(awh::honey::unpack(archive.data(), archive.size(), view, parsed, back));
	// Число записей обязано совпасть
	ASSERT_EQ(parsed.size(), entries.size());
	/**
	 * Перебираем разобранные записи индекса архива
	 */
	for(const awh::honey::entry_t & entry : parsed)
		// Имя записи обязано лежать внутри корня архива
		EXPECT_TRUE(::insideRoot(entry.name));
}
/**
 * @brief Проверка сохранения имени с обратным разделителем
 *
 * @details Обратный разделитель в имени записи остаётся прежним, когда имя за корень архива не
 *          выходит: на системе, где он разделителем не служит, имя меняться не должно
 *
 */
TEST(HoneyArchive, BackslashNameSurvives){
	// Модель имён
	const awh::honey::model_t names = ::namesModelOf();
	// Модель содержимого
	const awh::honey::model_t content = ::contentModelOf();
	// Параметры вывода ключа
	const awh::honey::params_t params(8, 1, 1);
	// Пароль архива
	const std::string password = "пароль архива";
	// Вид пароля архива
	const nts::view_t view(reinterpret_cast <const uint8_t *> (password.data()), password.size());
	// Записи индекса архива
	std::vector <awh::honey::entry_t> entries;
	// Содержимое файлов архива
	std::vector <std::vector <uint8_t>> contents;
	// Файл архива с обратным разделителем в имени
	entries.push_back(::entryOf(1, false, "отчёт\\2026.txt"));
	// Содержимое файла архива
	contents.push_back(std::vector <uint8_t> (32, 0x3C));
	// Размер содержимого записи
	entries[0].size = contents[0].size();
	// Число чанков содержимого записи
	entries[0].chunks = awh::honey::chunks(contents[0].size());
	// Буфер собранного архива
	std::vector <uint8_t> archive;
	// Собираем архив
	ASSERT_TRUE(awh::honey::pack(names, content, entries, contents, params, view, archive, awh::honey::CONTAINER_LIMIT, 0));
	// Разобранные записи индекса архива
	std::vector <awh::honey::entry_t> parsed;
	// Разобранное содержимое файлов архива
	std::vector <std::vector <uint8_t>> back;
	// Разбираем архив
	ASSERT_TRUE(awh::honey::unpack(archive.data(), archive.size(), view, parsed, back));
	// Число записей обязано совпасть
	ASSERT_EQ(parsed.size(), entries.size());
	// Имя записи обязано остаться прежним
	EXPECT_EQ(parsed[0].name, entries[0].name);
}

/**
 * @brief Проверка сборки архива без единой записи
 *
 * @details Пустой перечень записей обязан собираться в архив с нулевым
 *          числом записей, читаемый обратно без записей
 *
 */
TEST(HoneyArchive, EmptyArchivePacksAndUnpacks){
	// Модель имён
	const awh::honey::model_t names = ::namesModelOf();
	// Модель содержимого
	const awh::honey::model_t content = ::contentModelOf();
	// Параметры вывода ключа
	const awh::honey::params_t params(8, 1, 1);
	// Пароль архива
	const std::string password = "пароль архива";
	// Вид пароля архива
	const nts::view_t view(reinterpret_cast <const uint8_t *> (password.data()), password.size());
	// Пустые записи индекса архива
	const std::vector <awh::honey::entry_t> entries;
	// Пустое содержимое файлов архива
	const std::vector <std::vector <uint8_t>> contents;
	// Буфер собранного пустого архива
	std::vector <uint8_t> archive;
	// Сборка пустого архива обязана пройти
	ASSERT_TRUE(awh::honey::pack(names, content, entries, contents, params, view, archive, awh::honey::CONTAINER_LIMIT, 0));
	// Собранный пустой архив обязан быть непустым как набор октетов
	ASSERT_FALSE(archive.empty());
	// Разобранные записи индекса архива
	std::vector <awh::honey::entry_t> parsed;
	// Разобранное содержимое файлов архива
	std::vector <std::vector <uint8_t>> back;
	// Разбор пустого архива обязан пройти
	ASSERT_TRUE(awh::honey::unpack(archive.data(), archive.size(), view, parsed, back));
	// Число записей пустого архива обязано быть нулевым
	ASSERT_EQ(parsed.size(), static_cast <size_t> (0));
	// Содержимое пустого архива обязано быть пустым
	ASSERT_TRUE(back.empty());
}

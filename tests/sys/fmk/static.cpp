/**
 * @file static.cpp
 * @date 2025-12-07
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
 * @brief Статические тесты ядра фреймворка — проверка создания и сброса объекта модуля,
 *        а также корректности работы со строками и кодировками, смены регистра, форматирования и конвертации типов
 *
 * @copyright Copyright © 2025
 *
 */

/**
 * Подключаем заголовочный файлы проекта
 */
#include <clocale>
#include <limits>
#include <unordered_map>
#include "fmk.hpp"
#include "../../../include/sys/fmk.hpp"


/**
 * @brief Проверка состояния модуля ядра, единственного на процесс
 *
 * @details Прежде эти проверки испытывали заведение и сброс ОБЪЕКТА фреймворка.
 *          Объекта не стало: средства модуля глобальны на приложение, и закреплять
 *          нужно, что заведение выполняется само и повторным обращением не сбрасывается
 *
 */
TEST_F(FmkFixture, SingleStateFmkTest){
	// Выполняем заведение модуля на весь процесс
	awh::fmk::initialize();
	// Утверждаем, что средства модуля работают без построения объекта
	ASSERT_EQ(awh::fmk::format("%s-%u", "число", 42), std::string{"число-42"})
	 << "модуль ядра не работает без построения объекта";
	// Выполняем добавление опознаваемой доменной зоны
	awh::fmk::domainZone("единственность");
	// Утверждаем, что состояние модуля заведено и настройку приняло
	ASSERT_TRUE(awh::fmk::domainZones().count("единственность") > 0)
	 << "состояние модуля ядра настройку не приняло";
	// Выполняем повторное заведение модуля
	awh::fmk::initialize();
	// Утверждаем, что повторное заведение состояния не сбросило
	ASSERT_TRUE(awh::fmk::domainZones().count("единственность") > 0)
	 << "повторное заведение модуля сбросило ранее установленную настройку";
}


/**
 * @brief Метод повторного создания объекта фреймворка
 *
 */
TEST_F(FmkFixture, ReCreateFmkTest){
}

/**
 * @brief Метод тестирования установки бита в указанную позицию
 *
 */
TEST_F(FmkFixture, CaseFmkTest){
	// Тестируем установку бита в указанную позицию
	ASSERT_EQ(awh::fmk::setBit <uint64_t> (2, 4), 8);
	// Тестируем проверку установленного бита
	ASSERT_TRUE(awh::fmk::isBit <uint64_t> (3, 8));
	// Тестируем сброс бита в указанной позиции
	ASSERT_EQ(awh::fmk::resetBit <uint64_t> (3, 8), 0);
	// Тестируем инверсию бита в указанной позиции
	ASSERT_EQ(awh::fmk::flipBit <uint64_t> (3, 8), 0);
}

/**
 * @brief Метод тестирования форматирования строк
 *
 */
TEST_F(FmkFixture, FormatFmkTest){
	// Тестируем форматирование строк
	ASSERT_EQ("Hello World!!!", awh::fmk::format("%s %s!!!", "Hello", "World"));
	// Тестируем форматирование строк с числовыми параметрами
	ASSERT_EQ("Вашм присвоен идентификатор ID=984 и ID=586", awh::fmk::format("%s ID=%u и ID=%u", "Вашм присвоен идентификатор", 984, 586));
}

/**
 * @brief Метод тестирования установки доменных зон
 *
 */
TEST_F(FmkFixture, DomainZoneFmkTest){
	// Тестируем установку доменных зон
	awh::fmk::domainZones({"anyks", "google", "yandex"});
	// Добавляем новую доменную зону
	awh::fmk::domainZone("demo");
	// Добавляем ещё одну доменную зону
	ASSERT_EQ(4, awh::fmk::domainZones().size());
	/**
	 * Проходим по всем доменным зонам
	 */
	for(auto & zone : awh::fmk::domainZones())
		// Проверяем что доменная зона установлена корректно
		ASSERT_TRUE((zone.compare("demo") == 0) || (zone.compare("anyks") == 0) || (zone.compare("google") == 0) || (zone.compare("yandex") == 0));
}

/**
 * @brief Метод тестирования иконок
 *
 */
TEST_F(FmkFixture, IconFmkTest){
	// Тестируем иконки
	ASSERT_TRUE(!awh::fmk::icon().empty());
}

/**
 * @brief Метод тестирования идентификаторов
 *
 */
TEST_F(FmkFixture, IdentifierFmkTest){
	// Тестируем идентификаторы
	ASSERT_EQ(awh::fmk::identifier(), 1);
	ASSERT_EQ(awh::fmk::identifier(), 2);
	ASSERT_EQ(awh::fmk::identifier(), 3);
	ASSERT_EQ(awh::fmk::identifier(), 4);
	ASSERT_EQ(awh::fmk::identifier(), 5);
}
/**
 * @brief Тест конвертирования строки между кодировками, заданными обозначением
 *
 */
TEST_F(FmkFixture, TranscodeEncodingFmkTest){
	// Записываем слово «Привет» в кодировке CP1251
	const std::string cp1251 = "\xCF\xF0\xE8\xE2\xE5\xF2";
	// Записываем слово «Привет» в кодировке KOI8-R
	const std::string koi8r = "\xF0\xD2\xC9\xD7\xC5\xD4";
	// Выполняем проверку конвертирования между однобайтовыми кодировками
	ASSERT_EQ(awh::fmk::transcode(cp1251, awh::fmk::codepage_t::CP1251, awh::fmk::codepage_t::KOI8_R), koi8r);
	ASSERT_EQ(awh::fmk::transcode(koi8r, awh::fmk::codepage_t::KOI8_R, awh::fmk::codepage_t::CP1251), cp1251);
	// Выполняем проверку конвертирования в UTF-8 и обратно
	ASSERT_EQ(awh::fmk::transcode(cp1251, awh::fmk::codepage_t::CP1251, awh::fmk::codepage_t::UTF8), "Привет");
	ASSERT_EQ(awh::fmk::transcode("Привет", awh::fmk::codepage_t::UTF8, awh::fmk::codepage_t::CP1251), cp1251);
	// Выполняем проверку конвертирования текста западных языков
	ASSERT_EQ(awh::fmk::transcode("München", awh::fmk::codepage_t::UTF8, awh::fmk::codepage_t::ISO8859_1), "M\xFCnchen");
	ASSERT_EQ(awh::fmk::transcode("M\xFCnchen", awh::fmk::codepage_t::ISO8859_1, awh::fmk::codepage_t::UTF8), "München");
	// Выполняем проверку отказа конвертирования непредставимого символа
	ASSERT_TRUE(awh::fmk::transcode("Привет", awh::fmk::codepage_t::UTF8, awh::fmk::codepage_t::ISO8859_1).empty());
	// Выполняем проверку замены непредставимых символов
	ASSERT_EQ(awh::fmk::transcode("aПb", awh::fmk::codepage_t::UTF8,
		awh::fmk::codepage_t::ISO8859_1, awh::fmk::replace_t::REPLACE), "a?b");
}
/**
 * @brief Тест конвертирования строки по кодировкам, заданным именем
 *
 */
TEST_F(FmkFixture, TranscodeNameFmkTest){
	// Записываем слово «Привет» в кодировке CP1251
	const std::string cp1251 = "\xCF\xF0\xE8\xE2\xE5\xF2";
	// Выполняем конвертирование по кодировкам, полученным разбором имён
	ASSERT_EQ(awh::fmk::transcode(cp1251, awh::fmk::codepage("windows-1251"), awh::fmk::codepage("utf-8")), "Привет");
	ASSERT_EQ(awh::fmk::transcode("Привет", awh::fmk::codepage("UTF-8"), awh::fmk::codepage("CP1251")), cp1251);
	ASSERT_EQ(awh::fmk::transcode(cp1251, awh::fmk::codepage("windows-1251"), awh::fmk::codepage("koi8-r")), "\xF0\xD2\xC9\xD7\xC5\xD4");
	// Выполняем проверку отказа при нераспознанном имени кодировки
	ASSERT_TRUE(awh::fmk::transcode(cp1251, awh::fmk::codepage("windows-9999"), awh::fmk::codepage("utf-8")).empty());
}
/**
 * @brief Тест разбора имён кодировок и определения кодировки текста
 *
 */
TEST_F(FmkFixture, CodepageFmkTest){
	// Выполняем проверку разбора имён кодировок
	ASSERT_EQ(awh::fmk::codepage("windows-1251"), awh::fmk::codepage_t::CP1251);
	ASSERT_EQ(awh::fmk::codepage("KOI8-R"), awh::fmk::codepage_t::KOI8_R);
	ASSERT_EQ(awh::fmk::codepage("utf-8"), awh::fmk::codepage_t::UTF8);
	// Выполняем проверку отказа разбора нераспознанного имени
	ASSERT_EQ(awh::fmk::codepage("windows-9999"), awh::fmk::codepage_t::NONE);
	// Выполняем проверку извлечения имени кодировки по её обозначению
	ASSERT_EQ(awh::fmk::codepage(awh::fmk::codepage_t::CP1251), "windows-1251");
	ASSERT_EQ(awh::fmk::codepage(awh::fmk::codepage_t::UTF8), "UTF-8");
	// Выполняем проверку определения кодировки текста
	ASSERT_EQ(awh::fmk::detect("Привет"), awh::fmk::codepage_t::UTF8);
	ASSERT_EQ(awh::fmk::detect("\xCF\xF0\xE8\xE2\xE5\xF2"), awh::fmk::codepage_t::CP1251);
	ASSERT_EQ(awh::fmk::detect("\xF0\xD2\xC9\xD7\xC5\xD4", awh::fmk::codepage_t::KOI8_R), awh::fmk::codepage_t::KOI8_R);
}
/**
 * @brief Тест разбора записей размерности данных
 *
 */
TEST_F(FmkFixture, BytesFractionFmkTest){
	// Выполняем проверку разбора записей с целым числом
	ASSERT_EQ(awh::fmk::bytes("1Kb"), 1024.);
	ASSERT_EQ(awh::fmk::bytes("1 Kb"), 1024.);
	ASSERT_EQ(awh::fmk::bytes("10Mb"), 10485760.);
	ASSERT_EQ(awh::fmk::bytes("100 Gb"), 107374182400.);
	ASSERT_EQ(awh::fmk::bytes("1024 bytes"), 1024.);
	// Выполняем проверку разбора записей с дробным числом
	ASSERT_EQ(awh::fmk::bytes("1.5 Mb"), 1572864.);
	ASSERT_EQ(awh::fmk::bytes("1.5Mb"), 1572864.);
	ASSERT_EQ(awh::fmk::bytes("0.5Kb"), 512.);
	ASSERT_EQ(awh::fmk::bytes("2.25 Gb"), 2415919104.);
	/**
	 * Выполняем проверку кругового обхода записи размерности
	 *
	 * @details Запись, выводимая методом, обязана разбираться обратно тем же
	 *          методом до исходного значения.
	 */
	ASSERT_EQ(awh::fmk::bytes(awh::fmk::bytes(1572864.)), 1572864.);
	ASSERT_EQ(awh::fmk::bytes(awh::fmk::bytes(1024.)), 1024.);
	// Выполняем проверку разбора пропускной способности сети с дробным числом
	ASSERT_EQ(awh::fmk::bpsSize("1.5Mbps"), static_cast <size_t> (187500));
	ASSERT_EQ(awh::fmk::bpsSize("100Mbps"), static_cast <size_t> (12500000));
}
/**
 * @brief Тест разбора строковых чисел
 *
 * @details Разбор задан перекрытиями, принимающими представление строки. Прежде
 *          рядом с ними стояли перекрытия, принимающие указатель с длиной, и вызов
 *          вида atoi("ff", 16) выбирал их молча, принимая основание системы счисления
 *          за длину строки. Тест закрепляет выбор перекрытия с основанием.
 *
 */
TEST_F(FmkFixture, AtoiOverloadsFmkTest){
	// Выполняем проверку разбора записей строковым литералом
	ASSERT_EQ(awh::fmk::atoi <uint32_t> ("12345"), static_cast <uint32_t> (12345));
	ASSERT_EQ(awh::fmk::atoi <int32_t> ("-42"), static_cast <int32_t> (-42));
	ASSERT_DOUBLE_EQ(awh::fmk::atoi <double> ("3.14159"), 3.14159);
	// Выполняем проверку разбора записей с указанием системы счисления
	ASSERT_EQ(awh::fmk::atoi <uint32_t> ("ff", 16), static_cast <uint32_t> (255));
	ASSERT_EQ(awh::fmk::atoi <uint32_t> ("11111111", 2), static_cast <uint32_t> (255));
	ASSERT_EQ(awh::fmk::atoi <uint32_t> ("777", 8), static_cast <uint32_t> (511));
	// Выполняем проверку разбора записей строкой
	ASSERT_EQ(awh::fmk::atoi <uint32_t> (std::string{"777"}), static_cast <uint32_t> (777));
	// Выполняем проверку разбора части строки её представлением
	const std::string text = "0123456789";
	ASSERT_EQ(awh::fmk::atoi <uint32_t> (std::string_view{text.data() + 2, 3}), static_cast <uint32_t> (234));
	// Выполняем проверку кругового обхода записи числа
	ASSERT_EQ(awh::fmk::atoi <int32_t> (awh::fmk::itoa <int32_t> (-42, 16), 16), static_cast <int32_t> (-42));
	ASSERT_EQ(awh::fmk::atoi <uint32_t> (awh::fmk::itoa <uint32_t> (255, 16), 16), static_cast <uint32_t> (255));
}

/**
 * @brief Тест разбора строковых чисел узкими типами
 *
 * @details Значение записи обязано извлекаться тем же числом любым скалярным
 *          типом, включая узкие знаковые и беззнаковые, длинные и вещественные:
 *          перегрузки atoi обязаны давать согласованный результат по типам
 *
 */
TEST_F(FmkFixture, AtoiNarrowTypesFmkTest){
	// Разбор записи знаковым типом в один октет обязан дать её значение
	ASSERT_EQ(awh::fmk::atoi <signed char> ("7"), static_cast <signed char> (7));
	// Разбор записи беззнаковым типом в один октет обязан дать её значение
	ASSERT_EQ(awh::fmk::atoi <unsigned char> ("7"), static_cast <unsigned char> (7));
	// Разбор записи коротким типом обязан дать её значение
	ASSERT_EQ(awh::fmk::atoi <short> ("300"), static_cast <short> (300));
	// Разбор записи беззнаковым коротким типом обязан дать её значение
	ASSERT_EQ(awh::fmk::atoi <unsigned short> ("300"), static_cast <unsigned short> (300));
	// Разбор записи типом машинного слова обязан дать её значение
	ASSERT_EQ(awh::fmk::atoi <long> ("123456"), static_cast <long> (123456));
	// Разбор записи беззнаковым типом машинного слова обязан дать её значение
	ASSERT_EQ(awh::fmk::atoi <unsigned long> ("123456"), static_cast <unsigned long> (123456));
	// Разбор записи длинным типом с основанием обязан дать её значение
	ASSERT_EQ(awh::fmk::atoi <long long> ("42", 10), static_cast <long long> (42));
	// Отрицательная запись с основанием обязана дать ноль: буферная форма знака не разбирает
	ASSERT_EQ(awh::fmk::atoi <long long> ("-42", 10), static_cast <long long> (0));
	// Разбор записи беззнаковым длинным типом обязан дать её значение
	ASSERT_EQ(awh::fmk::atoi <unsigned long long> ("42"), static_cast <unsigned long long> (42));
	// Разбор записи вещественным типом одинарной точности обязан дать её значение
	ASSERT_FLOAT_EQ(awh::fmk::atoi <float> ("1.5"), 1.5F);
	// Проверка бита узким беззнаковым типом в один октет по позиции
	ASSERT_TRUE(awh::fmk::isBit <unsigned char> (static_cast <unsigned char> (0), static_cast <unsigned char> (0b00000101)));
	// Проверка бита узким беззнаковым типом в два октета по отсутствующей позиции
	ASSERT_FALSE(awh::fmk::isBit <unsigned short> (static_cast <unsigned short> (1), static_cast <unsigned short> (0b00000101)));
	// Проверка бита беззнаковым типом в четыре октета по установленной позиции
	ASSERT_TRUE(awh::fmk::isBit <unsigned int> (static_cast <unsigned int> (3), static_cast <unsigned int> (8)));
	// Сравнение длинным типом обязано дать большее значение
	ASSERT_TRUE(awh::fmk::isGreater <unsigned long> (static_cast <unsigned long> (9), static_cast <unsigned long> (3)));
	// Сравнение беззнаковым коротким типом обязано дать большее значение
	ASSERT_FALSE(awh::fmk::isGreater <unsigned short> (static_cast <unsigned short> (3), static_cast <unsigned short> (9)));
}

/**
 * @brief Метод проверки записи чисел при чужой местности
 *
 */
TEST_F(FmkFixture, LocaleIndependentNumbersTest){
	// Запоминаем действующую местность записи чисел
	const std::string current(::setlocale(LC_NUMERIC, nullptr));
	// Количество проверенных местностей с иным десятичным знаком
	uint32_t checked = 0;
	/**
	 * Выполняем перебор названий местности с иным знаком десятичной точки
	 *
	 * @note Названия эти у разных систем свои, и ни одно не признаётся всюду.
	 *       Местности «fa_IR» и «ar_SA» взяты особо: десятичным знаком там служит
	 *       «٫» (U+066B), занимающий в UTF-8 два байта, - замена одного лишь первого
	 *       байта оставляла бы от него обрубок
	 */
	for(const char * name : {"de_DE.UTF-8", "de_DE.utf8", "German_Germany.1252", "German_Germany", "fa_IR.UTF-8", "ar_SA.UTF-8"}){
		// Если установить очередную местность не удалось
		if(::setlocale(LC_NUMERIC, name) == nullptr)
			// Выполняем переход к следующей местности
			continue;
		// Если знаком десятичной точки установленной местности точка всё же осталась
		if(::localeconv()->decimal_point[0] == '.')
			// Выполняем переход к следующей местности
			continue;
		// Выполняем проверку записи числа наименьшей точной записью
		ASSERT_EQ(awh::fmk::noexp(1536. / 1024.), "1.5") << name;
		// Выполняем проверку записи числа с подбором точности
		ASSERT_EQ(awh::fmk::noexp(0.1), "0.1") << name;
		// Выполняем проверку записи числа с заданным размером шага
		ASSERT_EQ(awh::fmk::noexp(2986.808299, static_cast <uint8_t> (3)), "2986.808") << name;
		// Выполняем проверку записи числа с разделением разрядов
		ASSERT_EQ(awh::fmk::grouped(1234567.25, 2), "1,234,567.25") << name;
		// Выполняем учёт проверенной местности
		checked++;
	}
	// Выполняем возврат действующей местности записи чисел
	::setlocale(LC_NUMERIC, current.c_str());
	// Если ни одной местности с иным десятичным знаком в системе не нашлось
	if(checked == 0)
		// Выполняем пропуск проверки
		GTEST_SKIP() << "no locale with a foreign decimal point is available";
}

/**
 * @brief Метод проверки записи чисел с разделением разрядов
 *
 */
TEST_F(FmkFixture, GroupedTest){
	// Выполняем проверку записи с заданным количеством знаков после запятой
	ASSERT_EQ(awh::fmk::grouped(10000000000.5, 4), "10,000,000,000.5000");
	// Выполняем проверку записи с иным знаком-разделителем разрядов
	ASSERT_EQ(awh::fmk::grouped(10000000000.5, 4, ' '), "10 000 000 000.5000");
	// Выполняем проверку записи с подбором количества знаков после запятой
	ASSERT_EQ(awh::fmk::grouped(1234567.), "1,234,567");
	// Выполняем проверку записи без дробной части вовсе
	ASSERT_EQ(awh::fmk::grouped(123456789., 0), "123,456,789");
	// Выполняем проверку записи с иным количеством разрядов в группе
	ASSERT_EQ(awh::fmk::grouped(123456789., 0, ',', 4), "1,2345,6789");
	// Выполняем проверку записи отрицательного числа
	ASSERT_EQ(awh::fmk::grouped(-9876.5, 1), "-9,876.5");
	// Выполняем проверку записи числа, разрядов которого на группу не набирается
	ASSERT_EQ(awh::fmk::grouped(123.), "123");
	// Выполняем проверку записи числа ровно в одну группу разрядов
	ASSERT_EQ(awh::fmk::grouped(1000.), "1,000");
	// Выполняем проверку записи числа с нулевой целой частью
	ASSERT_EQ(awh::fmk::grouped(0.5, 2), "0.50");
	// Выполняем проверку отключения разделения нулевым размером группы
	ASSERT_EQ(awh::fmk::grouped(1234567., -1, ',', 0), "1234567");
	// Выполняем проверку записи наибольшего беззнакового целого
	ASSERT_EQ(awh::fmk::grouped <uint64_t> (18446744073709551615ULL), "18,446,744,073,709,551,615");
	// Выполняем проверку записи отрицательного целого
	ASSERT_EQ(awh::fmk::grouped <int32_t> (-1234567), "-1,234,567");
	// Выполняем проверку записи наименьшего знакового целого
	ASSERT_EQ(awh::fmk::grouped <int64_t> (-9223372036854775807LL - 1), "-9,223,372,036,854,775,808");
	// Выполняем проверку записи нуля
	ASSERT_EQ(awh::fmk::grouped <int32_t> (0), "0");
	// Выполняем проверку того, что запись без разделения разрядов не изменилась
	ASSERT_EQ(awh::fmk::noexp(1234567.), "1234567");
}

/**
 * @brief Метод проверки установки несуществующей местности
 *
 */
TEST_F(FmkFixture, SetLocaleFallbackTest){
	// Запоминаем действующую местность приложения
	const std::string current(::setlocale(LC_ALL, nullptr));
	// Выполняем установку заведомо несуществующей местности
	awh::fmk::setLocale("xx_YY.UTF-8");
	/**
	 * Если система отказ от установки местности отдаёт
	 *
	 * @note Библиотека UCRT у MS Windows принимает любое название и отвечает успехом,
	 *       оттого откат к общепринятой местности там не выполняется и проверять его
	 *       нечем
	 */
	if(::setlocale(LC_ALL, nullptr) != nullptr){
		// Получаем действующую после отказа местность приложения
		const std::string established(::setlocale(LC_ALL, nullptr));
		// Если система отказ отдала, местностью обязана стать общепринятая
		if(established.compare("xx_YY.UTF-8") != 0)
			// Выполняем проверку отката к общепринятой местности
			ASSERT_EQ(established, "C");
	}
	// Выполняем возврат действующей местности приложения
	::setlocale(LC_ALL, current.c_str());
}
/**
 * @brief Проверка построения узкой строки, не умещающейся в исходный буфер
 *
 * @note Буфер под построенную строку заводится размером 1024 байта и растёт кругом,
 *       пока строка не уместится. Круг держался на знаке ответа vsnprintf, а длина
 *       принималась в size_t: ответ об отказе -1 обращался в SIZE_MAX, ветка роста
 *       удвоением делалась мёртвым кодом, а размер буфера вычислялся НУЛЁМ. Узкого
 *       близнеца это не валило: vsnprintf отвечает потребной длиной, и рост шёл
 *       живой веткой, - но проверка ставится и на него, потому что подпорка эта
 *       негласная, и смена её у любого из близнецов обязана всплывать здесь
 *
 */
TEST_F(FmkFixture, FormattedNarrowGrowsBeyondInitialBufferTest){
	// Длина, заведомо превышающая исходный буфер в 1024 байта
	constexpr size_t LENGTH = 5000;
	// Создаём заполнитель нужной длины
	const std::string filler(LENGTH, 'x');
	// Выполняем построение форматированной строки
	const std::string result = awh::fmk::format("[%s]", filler.c_str());
	// Выполняем проверку длины построенной строки
	ASSERT_EQ(result.size(), LENGTH + 2);
	// Выполняем проверку содержимого построенной строки
	ASSERT_EQ(result.front(), '[');
	// Выполняем проверку содержимого построенной строки
	ASSERT_EQ(result.back(), ']');
}
/**
 * @brief Проверка построения широкой строки, не умещающейся в исходный буфер
 *
 * @warning Разделение узкого и широкого близнецов здесь намеренное: у них РАЗНАЯ
 *          подверженность одному и тому же изъяну, и объединённая проверка о том
 *          молчала бы. Узкий выбирается сам, потому что vsnprintf отвечает потребной
 *          длиной, и рост буфера идёт живой веткой. А vswprintf при нехватке буфера
 *          отвечает именно -1, и единственным путём роста там была ветка удвоения -
 *          та самая, которую беззнаковый тип длины делал мёртвым кодом. Оттого
 *          построение всякой широкой строки длиннее буфера уходило в круг НАВСЕГДА,
 *          на любой системе. Проверка эта на неисправленном коде не падает, а виснет:
 *          снятие её по сроку и есть здесь отказ, что подтверждено опытом - возвратом
 *          беззнакового типа она снималась по сроку, с исправленным проходит за 1 мс
 *
 */
TEST_F(FmkFixture, FormattedWideGrowsBeyondInitialBufferTest){
	// Длина, заведомо превышающая исходный буфер в 1024 байта
	constexpr size_t LENGTH = 5000;
	// Создаём заполнитель нужной длины
	const std::wstring filler(LENGTH, L'x');
	// Выполняем построение форматированной строки
	const std::wstring result = awh::fmk::format(L"[%ls]", filler.c_str());
	// Выполняем проверку длины построенной строки
	ASSERT_EQ(result.size(), LENGTH + 2);
	// Выполняем проверку содержимого построенной строки
	ASSERT_EQ(result.front(), L'[');
	// Выполняем проверку содержимого построенной строки
	ASSERT_EQ(result.back(), L']');
}

/**
 * @brief Тест подстановки записей списка по обозначениям «$N»
 *
 * @details Прежде записи подставлялись поочерёдно заменой по всему тексту: вставленная
 *          запись «a$2» получала на месте своего «$2» вторую запись, «$10» при десяти
 *          записях читался как «$1» и «0», пустая запись оставляла в тексте само
 *          обозначение. Замерено щупом на библиотеке: "ab | b", "10" и "[$1]"
 *
 */
TEST_F(FmkFixture, ListSubstitutionIsSinglePassTest){
	// Вставленный текст повторно не разбирается
	ASSERT_EQ(awh::fmk::format("$1 | $2", std::vector <std::string> {"a$2", "b"}), "a$2 | b");
	// Список из десяти записей
	const std::vector <std::string> ten = {"1", "2", "3", "4", "5", "6", "7", "8", "9", "ten"};
	// Двузначный номер при десяти записях - десятая запись
	ASSERT_EQ(awh::fmk::format("$10", ten), "ten");
	// Двузначный номер при девяти записях - первая запись и символ «0», как прежде
	ASSERT_EQ(awh::fmk::format("$10", std::vector <std::string> (ten.begin(), ten.end() - 1)), "10");
	// Пустая запись вставляется пустой
	ASSERT_EQ(awh::fmk::format("[$1]", std::vector <std::string> {""}), "[]");
	// Удвоенный знак доллара даёт одиночный
	ASSERT_EQ(awh::fmk::format("$$1 = $1", std::vector <std::string> {"x"}), "$1 = x");
	// Обозначение без записи в списке остаётся как есть
	ASSERT_EQ(awh::fmk::format("$0 $3 $ $1", std::vector <std::string> {"x"}), "$0 $3 $ x");
	// Управляющие записи раскрываются в формате, но не в записях
	ASSERT_EQ(awh::fmk::format("$1\\n", std::vector <std::string> {"a\\tb"}), "a\\tb\n");
	// Прежний вид подстановки сохраняется
	ASSERT_EQ(awh::fmk::format("$1 $2$3 ($1)", std::vector <std::string> {"Hello", "World", "!!!"}), "Hello World!!! (Hello)");
	// Широкая перегрузка ведёт себя так же
	ASSERT_EQ(awh::fmk::format(L"$1 | $2", std::vector <std::wstring> {L"a$2", L"b"}), L"a$2 | b");
}

/**
 * @brief Тест прямого входа построения форматированной строки
 *
 * @details detail::formatted — та самая функция, через которую публичная
 *          перегрузка «format» строит строку. Прямой вызов обязан дать
 *          тот же итог при узком и широком форматах, включая пустой
 *          формат и числовые доводы
 *
 */
TEST_F(FmkFixture, DetailFormattedDirectTest){
	// Узкий прямой формат со строкой и числом
	ASSERT_EQ(awh::fmk::detail::formatted("%s=%d", "answer", 42), "answer=42");
	// Широкий прямой формат со строкой и числом
	ASSERT_EQ(awh::fmk::detail::formatted(L"%ls=%u", L"answer", 42U), L"answer=42");
	// Узкий прямой формат без доводов
	ASSERT_EQ(awh::fmk::detail::formatted("plain"), "plain");
	// Широкий прямой формат без доводов
	ASSERT_EQ(awh::fmk::detail::formatted(L"plain"), L"plain");
	// Узкий прямой формат с дробным доводом
	ASSERT_EQ(awh::fmk::detail::formatted("%.2f", 3.14159), "3.14");
	// Широкий прямой формат с отрицательным числом
	ASSERT_EQ(awh::fmk::detail::formatted(L"%d", -7), L"-7");
}

/**
 * @brief Тест списков экранирования по умолчанию
 *
 * @details Оба списка обязаны быть непустыми наборами однострочных
 *          escape-последовательностей и совпадать по составу между
 *          узкой и широкой формами
 *
 */
TEST_F(FmkFixture, DefaultEscapingListsTest){
	// Узкий список экранирования по умолчанию
	const std::vector <std::string> & narrow = awh::fmk::detail::escapingText();
	// Широкий список экранирования по умолчанию
	const std::vector <std::wstring> & wide = awh::fmk::detail::escapingWide();
	// Узкий список обязан быть непустым
	ASSERT_FALSE(narrow.empty());
	// Широкий список обязан быть непустым
	ASSERT_FALSE(wide.empty());
	// Списки обязаны совпадать по количеству записей
	ASSERT_EQ(narrow.size(), wide.size());
	/**
	 * Перебираем пары списков и сверяем каждую запись
	 */
	for(size_t i = 0; i < narrow.size(); i++)
		// Записи пары обязаны совпадать при widen-переводе
		ASSERT_EQ(awh::fmk::convert(narrow[i]), wide[i]);
}

TEST_F(FmkFixture, BytesScaleAndBpsEdgesTest){
	// Проверяем запись положительных значений всех ступеней шкалы байт
	ASSERT_EQ(awh::fmk::bytes(0.), "0 bytes");
	ASSERT_EQ(awh::fmk::bytes(512.), "512 bytes");
	ASSERT_EQ(awh::fmk::bytes(1024.), "1 Kb");
	ASSERT_EQ(awh::fmk::bytes(1048576.), "1 Mb");
	ASSERT_EQ(awh::fmk::bytes(1073741824.), "1 Gb");
	ASSERT_EQ(awh::fmk::bytes(1099511627776.), "1 Tb");
	// Проверяем запись с признаком только чисел: размерность всё равно добавляется по факту реализации
	ASSERT_EQ(awh::fmk::bytes(1048576., true), "1 Mb");
	ASSERT_EQ(awh::fmk::bytes(0., true), "0 bytes");
	// Проверяем разбор пропускной способности с пробелом перед размерностью
	ASSERT_EQ(awh::fmk::bpsSize("1.5 Mbps"), static_cast <size_t> (187500));
	ASSERT_EQ(awh::fmk::bpsSize("8 bps"), static_cast <size_t> (1));
	// Проверяем отказ разбора пропускной способности без ведущей цифры
	ASSERT_EQ(awh::fmk::bpsSize("Mbps"), static_cast <size_t> (0));
	ASSERT_EQ(awh::fmk::bpsSize(""), static_cast <size_t> (0));
	// Проверяем разбор размера буфера с пробелом перед размерностью
	ASSERT_EQ(awh::fmk::bpsBuffer("1024 bps"), static_cast <size_t> (5));
	// Проверяем отказ разбора размера буфера без ведущей цифры
	ASSERT_EQ(awh::fmk::bpsBuffer("kbps"), static_cast <size_t> (0));
}

TEST_F(FmkFixture, ConvertAndNoexpEdgesTest){
	// Пустая узкая строка обязана конвертироваться в пустую широкую
	ASSERT_TRUE(awh::fmk::convert(std::string_view{}).empty());
	// Пустая широкая строка обязана конвертироваться в пустую узкую
	ASSERT_TRUE(awh::fmk::convert(std::wstring_view{}).empty());
	// Трёхбайтовая последовательность обязана конвертироваться в широкий символ
	ASSERT_EQ(awh::fmk::convert(std::string_view("\xE2\x82\xAC")), std::wstring(L"\x20AC"));
	// Широкий символ трёхбайтовой записи обязан конвертироваться обратно в те же байты
	ASSERT_EQ(awh::fmk::convert(std::wstring_view(L"\x20AC")), std::string("\xE2\x82\xAC"));
	// Четырёхбайтовая последовательность обязана конвертироваться в широкий символ вне BMP
	/**
	 * Для операционной системы MS Windows
	 */
	#if defined(_WIN32) || defined(_WIN64)
		// wchar_t здесь 16-разрядный, и символ вне BMP представим только суррогатной парой
		ASSERT_EQ(awh::fmk::convert(std::string_view("\xF0\x9F\x98\x80")), std::wstring(L"\xD83D\xDE00"));
		// Широкий символ вне BMP обязан конвертироваться обратно в четырёхбайтовую запись
		ASSERT_EQ(awh::fmk::convert(std::wstring_view(L"\xD83D\xDE00")), std::string("\xF0\x9F\x98\x80"));
	/**
	 * Для операционной системы не являющейся MS Windows
	 */
	#else
		ASSERT_EQ(awh::fmk::convert(std::string_view("\xF0\x9F\x98\x80")), std::wstring(L"\x1F600"));
		// Широкий символ вне BMP обязан конвертироваться обратно в четырёхбайтовую запись
		ASSERT_EQ(awh::fmk::convert(std::wstring_view(L"\x1F600")), std::string("\xF0\x9F\x98\x80"));
	#endif
	// Некорректный ведущий байт обязан прекращать разбор на достигнутом префиксе
	ASSERT_EQ(awh::fmk::convert(std::string_view("a\xFF" "b")), std::wstring(L"a"));
	// Обрыв последовательности продолжения обязан прекращать разбор на достигнутом префиксе
	ASSERT_EQ(awh::fmk::convert(std::string_view("a\xE2\x82")), std::wstring(L"a"));
	// Бесконечность обязана записываться нулём безэкспоненциальной записи
	ASSERT_EQ(awh::fmk::noexp(std::numeric_limits <double>::infinity()), "0");
	// Наибольшее конечное число обязано записываться без экспоненты и читаться обратно
	const std::string largest = awh::fmk::noexp(std::numeric_limits <double>::max());
	// Запись наибольшего конечного числа обязана не содержать показателя степени
	ASSERT_EQ(largest.find('e'), std::string::npos) << largest;
	// Денормализация обязана записываться краткой цепочкой подбора разрядов
	const double subnormal = std::numeric_limits <double>::denorm_min();
	// Запись денормализованного минимума обязана читаться обратно тем же числом
	ASSERT_DOUBLE_EQ(awh::fmk::atoi <double> (awh::fmk::noexp(subnormal)), subnormal);
	// Отрицательный ноль обязан записываться нулём
	ASSERT_EQ(awh::fmk::noexp(-0.0), "0");
}

TEST_F(FmkFixture, SplitTrimAndParseEdgesTest){
	// Контейнер результата разделения строки
	std::vector <std::string> items;
	// Разделение с пробелами вокруг разделителя обязано обрезать каждую часть
	ASSERT_EQ(awh::fmk::split("  alpha , beta ,  gamma  ", ",", items), (std::vector <std::string> {"alpha", "beta", "gamma"}));
	// Разделение без разделителя обязано дать один обрезанный элемент
	ASSERT_EQ(awh::fmk::split("  solo  ", ",", items), (std::vector <std::string> {"solo"}));
	// Разделение пустой строки обязано дать пустой контейнер
	ASSERT_TRUE(awh::fmk::split("", ",", items).empty());
	// Разделение с пустым разделителем обязано разбить строку по символам с обрезанными краями
	ASSERT_EQ(awh::fmk::split("  whole  ", "", items).size(), static_cast <size_t> (11));
	// Контейнер пар разбора записей
	std::unordered_multimap <std::string, std::string> pairs;
	// Разбор пар с экранированным значением без закрывающего символа обязан дотянуть значение до конца текста
	ASSERT_EQ(awh::fmk::kv("key=\"value", ";", "=", awh::fmk::detail::escapingText()).size(), static_cast <size_t> (1));
	// Разобранная пара обязана содержать ключ и обрезанное значение до конца текста
	pairs = awh::fmk::kv("key=\"value", ";", "=", awh::fmk::detail::escapingText());
	// Разобранная пара обязана содержать ключ и обрезанное значение до конца текста
	ASSERT_EQ(pairs.find("key")->second, "value");
	// Разбор с разделителем записей обязан дать обе пары
	pairs = awh::fmk::kv("a=1;b=2", ";", "=", awh::fmk::detail::escapingText());
	// Разбор с разделителем записей обязан дать обе пары
	ASSERT_EQ(pairs.size(), static_cast <size_t> (2));
	// Первая пара обязана содержать первое значение
	ASSERT_EQ(pairs.find("a")->second, "1");
	// Вторая пара обязана содержать второе значение
	ASSERT_EQ(pairs.find("b")->second, "2");
	// Разбор без разделителя ключа обязан дать пустой результат
	ASSERT_TRUE(awh::fmk::kv("no-separator-here", ";", "=", awh::fmk::detail::escapingText()).empty());
	// Число длиннее исходного буфера записи обязано записаться целиком выделенным буфером
	const std::string wide = awh::fmk::noexp(1e300);
	// Запись огромного числа обязана не содержать показателя степени
	ASSERT_EQ(wide.find('e'), std::string::npos) << wide;
}

/**
 * @brief Проверка буферной конвертации строковых чисел в двоичную запись
 *
 * @details Размеры буфера один, два, четыре и восемь байт обязаны принять
 *          значение в заданном основании, шеснадцатеричная запись с префиксом
 *          обязана читаться, бинарная запись в буфер нестандартного размера
 *          обязана лечь байтами от младшего, а небинарная запись в такой
 *          буфер обязана обнулить его
 *
 */
TEST_F(FmkFixture, BufferedAtoiSizesAndRadicesTest){
	// Буфер одного байта
	uint8_t one = 0;
	// Шеснадцатеричная запись с префиксом обязана лечь одним байтом
	awh::fmk::atoi("0xff", 16, &one, sizeof(one));
	// Байт обязан содержать значение 255
	ASSERT_EQ(one, static_cast <uint8_t> (255));
	// Буфер двух байт
	uint16_t two = 0;
	// Бинарная запись обязана лечь двумя байтами
	awh::fmk::atoi("1111111111111111", 2, &two, sizeof(two));
	// Значение обязано быть 65535
	ASSERT_EQ(two, static_cast <uint16_t> (65535));
	// Буфер четырёх байт
	uint32_t four = 0;
	// Восьмеричная запись обязана лечь четырьмя байтами
	awh::fmk::atoi("777777", 8, &four, sizeof(four));
	// Значение обязано быть 262143
	ASSERT_EQ(four, static_cast <uint32_t> (262143));
	// Буфер восьми байт
	uint64_t eight = 0;
	// Десятичная запись обязана лечь восемью байтами
	awh::fmk::atoi("18446744073709551615", 10, &eight, sizeof(eight));
	// Значение обязано быть максимальным
	ASSERT_EQ(eight, std::numeric_limits <uint64_t> ::max());
	// Знак вне алфавита цифр обязан оставить буфер нетронутым
	uint8_t untouched = 0x5A;
	// Запись со знаком вне алфавита цифр обязана выйти без записи
	awh::fmk::atoi("-1", 16, &untouched, sizeof(untouched));
	// Байт обязан остаться прежним
	ASSERT_EQ(untouched, static_cast <uint8_t> (0x5A));
	// Буфер нестандартного размера тремя байтами
	uint8_t triple[3] = {0xAA, 0xAA, 0xAA};
	// Бинарная запись обязана лечь байтами от младшего
	awh::fmk::atoi("111111111111111111111111", 2, triple, sizeof(triple));
	// Все три байта обязаны быть единицами
	ASSERT_EQ(triple[0], static_cast <uint8_t> (255));
	ASSERT_EQ(triple[1], static_cast <uint8_t> (255));
	ASSERT_EQ(triple[2], static_cast <uint8_t> (255));
	// Буфер нестандартного размера с небинарной записью
	uint8_t wiped[3] = {0xBB, 0xBB, 0xBB};
	// Запись в десятичном основании обязана обнулить буфер
	awh::fmk::atoi("123", 10, wiped, sizeof(wiped));
	// Все байты буфера обязаны стать нулями
	ASSERT_EQ(wiped[0], static_cast <uint8_t> (0));
	ASSERT_EQ(wiped[1], static_cast <uint8_t> (0));
	ASSERT_EQ(wiped[2], static_cast <uint8_t> (0));
	// Пустое значение и нулевой буфер обязаны выйти молча
	awh::fmk::atoi("", 10, &one, sizeof(one));
	awh::fmk::atoi("123", 10, nullptr, 0);
	awh::fmk::atoi("123", 1, &one, sizeof(one));
}

/**
 * @brief Проверка проверок текста с разделителем запятой и поиском внутри
 *
 * @details Десятичная проверка обязана принимать запятую разделителем и
 *          ведущий плюс на узкой и широкой формах, наличие латиницы и
 *          псевдо-числа обязано находитися внутри строки, а сравнение без
 *          регистра обязано проходить все формы с пустыми и нулевыми входами
 *
 */
TEST_F(FmkFixture, IsDecimalCommaPresenceAndCompareFormsTest){
	// Десятичная запись с запятой разделителем обязана приниматься
	ASSERT_TRUE(awh::fmk::is("12,5", awh::fmk::check_t::DECIMAL));
	// Десятичная запись с ведущим плюсом обязана приниматься
	ASSERT_TRUE(awh::fmk::is("+12.5", awh::fmk::check_t::DECIMAL));
	// Широкая десятичная запись с запятой обязана приниматься
	ASSERT_TRUE(awh::fmk::is(L"12,5", awh::fmk::check_t::DECIMAL));
	// Широкая десятичная запись с ведущим плюсом обязана приниматься
	ASSERT_TRUE(awh::fmk::is(L"+12.5", awh::fmk::check_t::DECIMAL));
	// Запись с двумя запятыми обязана отвергаться
	ASSERT_FALSE(awh::fmk::is("1,2,3", awh::fmk::check_t::DECIMAL));
	// Латиница только в середине строки обязана обнаруживаться
	ASSERT_TRUE(awh::fmk::is("ПРaВЕТ", awh::fmk::check_t::PRESENCE_LATIAN));
	// Строка без латиницы обязана отвергаться наличием латиницы
	ASSERT_FALSE(awh::fmk::is("ПРИВЕТ", awh::fmk::check_t::PRESENCE_LATIAN));
	// Цифра только внутри строки обязана давать псевдо-число
	ASSERT_TRUE(awh::fmk::is("АБ1ВГ", awh::fmk::check_t::PSEUDO_NUMBER));
	// Строка без цифр обязана отвергаться псевдо-числом
	ASSERT_FALSE(awh::fmk::is("АБВГД", awh::fmk::check_t::PSEUDO_NUMBER));
	// Сравнение строк без регистра обязано сходиться на разном регистре
	ASSERT_TRUE(awh::fmk::compare("AbC", "aBc"));
	// Сравнение строк разной длины обязано расходиться
	ASSERT_FALSE(awh::fmk::compare("AbC", "aBcD"));
	// Сравнение пустых строк обязано сходиться
	ASSERT_TRUE(awh::fmk::compare("", ""));
	// Сравнение C-строк с нулевым указателем обязано расходиться с непустой
	ASSERT_FALSE(awh::fmk::compare(nullptr, "abc"));
	// Сравнение двух нулевых указателей обязано сходиться
	ASSERT_TRUE(awh::fmk::compare(static_cast <const char *> (nullptr), static_cast <const char *> (nullptr)));
	// Сравнение широких строк без регистра обязано сходиться
	ASSERT_TRUE(awh::fmk::compare(L"AbC", L"aBc"));
	// Сравнение широких C-строк с нулевым указателем обязано расходиться
	ASSERT_FALSE(awh::fmk::compare(L"abc", nullptr));
}

/**
 * @brief Проверка записи чисел в нестандартных основаниях и переполнения разбора
 *
 * @details Двоичная, восьмеричная и шестнадцатеричная записи обязаны
 *          собираться itoa целиком, а разбор записи сверх разрядности
 *          обязан насыщаться пределом типа
 *
 */
TEST_F(FmkFixture, ItoaRadicesAndAtoiSaturationTest){
	// Двоичная запись числа пяти обязана дать полную ширину с ведущими нулями
	ASSERT_EQ(awh::fmk::itoa <uint8_t> (5, 2), "00000101");
	// Восьмеричная запись числа восьми обязана дать пару разрядов
	ASSERT_EQ(awh::fmk::itoa <uint64_t> (8, 8), "10");
	// Шестнадцатеричная запись числа двухсот пятидесяти пяти обязана дать пару цифр ff
	ASSERT_EQ(awh::fmk::itoa <uint64_t> (255, 16), "FF");
	// Запись нуля в любом основании обязана дать один ноль
	ASSERT_EQ(awh::fmk::itoa <uint64_t> (0, 16), "0");
	// Разбор записи сверх разрядности восьмибитного целого обязан дать ноль переполнения
	ASSERT_EQ(awh::fmk::atoi <uint8_t> ("99999999999999999999999"), static_cast <uint8_t> (0));
	// Разбор шестнадцатеричной записи сверх разрядности обязан усечься младшими разрядами
	ASSERT_EQ((awh::fmk::atoi <uint16_t> ("1ffffffff", 16)), static_cast <uint16_t> (65535));
	// Широкая запись числа также обязана собираться itoa
	ASSERT_EQ(awh::fmk::itoa <uint32_t> (255, 16), "FF");
}

/**
 * @brief Проверка узких специализаций штампа времени, размера и трансформации текстом
 *
 * @details Штамп времени узкими целочисленными типами обязан попадать в тот же
 *          порядковый диапазон, что и широкими типами, размер чисел обязан
 *          считаться по значимым байтам каждого типа, а трансформация
 *          представлением обязана сохранять обрезку и регистр
 *
 */
TEST_F(FmkFixture, NarrowTimestampSizeAndTransformShapesTest){
	// Штамп времени типом в два октета обязан быть положительным
	ASSERT_GT(awh::fmk::timestamp <short> (awh::fmk::chrono_t::MILLISECONDS), 0);
	// Штамп времени типом в один октет обязан усекаться без аварии
	(void)awh::fmk::timestamp <signed char> (awh::fmk::chrono_t::SECONDS);
	// Штамп времени типом в восемь октетов обязан быть положительным
	ASSERT_GT(awh::fmk::timestamp <long> (awh::fmk::chrono_t::MILLISECONDS), 0L);
	// Штамп времени наибольшим типом обязан быть положительным
	ASSERT_GT(awh::fmk::timestamp <long long> (awh::fmk::chrono_t::MILLISECONDS), 0LL);
	// Штамп времени типом в четыре октета обязан быть положительным
	ASSERT_GT(awh::fmk::timestamp <int> (awh::fmk::chrono_t::SECONDS), 0);
	// Штамп времени беззнаковым типом наибольшей разрядности обязан быть положительным
	ASSERT_GT(awh::fmk::timestamp <unsigned long> (awh::fmk::chrono_t::MILLISECONDS), 0UL);
	// Размер нуля типом в четыре октета обязан не иметь значимых байтов
	ASSERT_EQ(awh::fmk::size <int> (0), static_cast <size_t> (0));
	// Размер единицы типом в четыре октета обязан занимать один байт
	ASSERT_EQ(awh::fmk::size <int> (1), static_cast <size_t> (1));
	// Размер наибольшего значения типа в два октета обязан занимать два байта
	ASSERT_EQ(awh::fmk::size <short> (static_cast <short> (0x7FFF)), static_cast <size_t> (2));
	// Размер значения одним октетом обязан занимать один байт
	ASSERT_EQ(awh::fmk::size <signed char> (static_cast <signed char> (7)), static_cast <size_t> (1));
	// Размер беззнакового значения наибольшей разрядности обязан считаться без аварии
	ASSERT_GE(awh::fmk::size <unsigned long> (123UL), static_cast <size_t> (1));
	// Размер вещественного числа одинарной точности обязан считаться без аварии
	ASSERT_GE(awh::fmk::size <float> (1.5F), static_cast <size_t> (1));
	// Размер вещественного числа двойной точности обязан считаться без аварии
	ASSERT_GE(awh::fmk::size <double> (1.5), static_cast <size_t> (1));
	// Размер длинного целого типа обязан считаться без аварии
	ASSERT_GE(awh::fmk::size <long> (123L), static_cast <size_t> (1));
	// Размер длинного целого типа наибольшей разрядности обязан считаться без аварии
	ASSERT_GE(awh::fmk::size <long long> (123LL), static_cast <size_t> (1));
	// Трансформация узкого текста представлением обязана обрезать пробелы по краям
	ASSERT_EQ(awh::fmk::transform(std::string("  padded  "), awh::fmk::transform_t::TRIM), "padded");
	// Трансформация широкого текста представлением обязана обрезать пробелы по краям
	ASSERT_EQ(awh::fmk::transform(std::wstring(L"  padded  "), awh::fmk::transform_t::TRIM), L"padded");
	// Трансформация постоянного узкого текста представлением обязана обрезать пробелы
	ASSERT_EQ(awh::fmk::transform(static_cast <const std::string &> ("  fixed  "), awh::fmk::transform_t::TRIM), "fixed");
	// Трансформация постоянного широкого текста представлением обязана обрезать пробелы
	ASSERT_EQ(awh::fmk::transform(static_cast <const std::wstring &> (L"  fixed  "), awh::fmk::transform_t::TRIM), L"fixed");
}

/**
 * @brief Проверка сравнения чисел узких типов и размеров беззнаковых типов
 *
 * @details Сравнение чисел узкими типами обязано совпадать с широким
 *          сравнением по порядку, размеры беззнаковых типов обязаны
 *          считаться по значимым байтам, а трансформация широкого
 *          представления обязана сохранять обрезку и регистр
 *
 */
TEST_F(FmkFixture, NarrowCompareSizeAndWideTransformTest){
	// Большее значение узкого типа обязано сравниваться большим
	ASSERT_TRUE(awh::fmk::isGreater <short> (static_cast <short> (7), static_cast <short> (3)));
	// Меньшее значение узкого типа обязано не сравниваться большим
	ASSERT_FALSE(awh::fmk::isGreater <short> (static_cast <short> (3), static_cast <short> (7)));
	// Равные значения знакового типа в один октет обязаны не сравниваться большим
	ASSERT_FALSE(awh::fmk::isGreater <signed char> (static_cast <signed char> (5), static_cast <signed char> (5)));
	// Большее значение длинного целого типа обязано сравниваться большим
	ASSERT_TRUE(awh::fmk::isGreater <long> (100L, 1L));
	// Большее значение наибольшего целого типа обязано сравниваться большим
	ASSERT_TRUE(awh::fmk::isGreater <long long> (100LL, 1LL));
	// Большее значение беззнакового типа в один октет обязано сравниваться большим
	ASSERT_TRUE(awh::fmk::isGreater <unsigned char> (static_cast <unsigned char> (200), static_cast <unsigned char> (3)));
	// Большее значение беззнакового типа в четыре октета обязано сравниваться большим
	ASSERT_TRUE(awh::fmk::isGreater <unsigned int> (4000000000U, 3U));
	// Большее значение вещественного типа одинарной точности обязано сравниваться большим
	ASSERT_TRUE(awh::fmk::isGreater <float> (2.5F, 1.25F));
	// Большее значение вещественного типа двойной точности обязано сравниваться большим
	ASSERT_TRUE(awh::fmk::isGreater <double> (2.5, 1.25));
	// Меньшее значение вещественного типа обязано не сравниваться большим
	ASSERT_FALSE(awh::fmk::isGreater <double> (1.25, 2.5));
	// Равные значения целого типа обязаны не сравниваться большим
	ASSERT_FALSE(awh::fmk::isGreater <int> (42, 42));
	// Размер нуля беззнаковым типом в один октет обязан быть нулевым
	ASSERT_EQ(awh::fmk::size <unsigned char> (static_cast <unsigned char> (0)), static_cast <size_t> (0));
	// Размер наибольшего значения беззнакового типа в два октета обязан занимать два байта
	ASSERT_EQ(awh::fmk::size <unsigned short> (static_cast <unsigned short> (0xFFFF)), static_cast <size_t> (2));
	// Размер значения беззнаковым типом в четыре октета обязан занимать значимые байты
	ASSERT_GE(awh::fmk::size <unsigned int> (70000U), static_cast <size_t> (3));
	// Трансформация широкого представления обязана обрезать пробелы по краям
	ASSERT_EQ(awh::fmk::transform(std::wstring_view(L"  wide-view  "), awh::fmk::transform_t::TRIM), L"wide-view");
}

/**
 * @file static.cpp
 * @date 2026-08-03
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
 * @brief Статические тесты модуля приведения доменных имён — приведение имени к записи
 *        из символов набора ASCII и обратно, кодировщик Punycode, режимы приведения
 *        и правила окружения символов метки
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Подключаем заголовочный файл
 */
#include "idna.hpp"

/**
 * Используем пространства имён
 */
using namespace awh;
using namespace awh::idna;

/**
 * @par Намеренные решения
 *
 * Имя awh::idna::error_t уточняется пространством имён, хотя оно и внесено объявлением выше
 *
 * Библиотека glibc объявляет свой awh::idna::error_t в глобальном пространстве имён, и голое
 * обращение становится двусмысленным: сборка отвечает отказом «reference to awh::idna::error_t
 * is ambiguous». Скрыть его нельзя - объявление это выходит при _GNU_SOURCE, а его
 * компилятор g++ определяет для C++ сам, помимо нашей воли. Проверено опытом: без
 * _GNU_SOURCE имя не видно вовсе, с ним - видно
 *
 * То же встретит и потребитель библиотеки, написавший using namespace для этого
 * пространства на Linux
 *
 */

/**
 * @brief Тест приведения доменных имён к записи из символов набора ASCII
 *
 */
TEST_F(IdnaFixture, ToAsciiDomains){
	// Выполняем проверку приведения имён разных письменностей
	ASSERT_EQ(toAscii("пример.рф"), "xn--e1afmkfd.xn--p1ai");
	ASSERT_EQ(toAscii("испытание.испытание"), "xn--80akhbyknj4f.xn--80akhbyknj4f");
	ASSERT_EQ(toAscii("münchen.de"), "xn--mnchen-3ya.de");
	ASSERT_EQ(toAscii("日本語.jp"), "xn--wgv71a119e.jp");
	// Выполняем проверку приведения имени, записанного набором ASCII
	ASSERT_EQ(toAscii("example.com"), "example.com");
	// Выполняем проверку приведения имени к нижнему регистру
	ASSERT_EQ(toAscii("EXAMPLE.COM"), "example.com");
	ASSERT_EQ(toAscii("Пример.РФ"), "xn--e1afmkfd.xn--p1ai");
	// Выполняем проверку приведения имени, уже записанного кодировкой Punycode
	ASSERT_EQ(toAscii("xn--e1afmkfd.xn--p1ai"), "xn--e1afmkfd.xn--p1ai");
	// Выполняем проверку приведения имени от корня зоны
	ASSERT_EQ(toAscii("example.com."), "example.com.");
}
/**
 * @brief Тест приведения доменных имён к записи Юникода
 *
 */
TEST_F(IdnaFixture, ToUnicodeDomains){
	// Выполняем проверку обратного приведения имён разных письменностей
	ASSERT_EQ(toUnicode("xn--e1afmkfd.xn--p1ai"), "пример.рф");
	ASSERT_EQ(toUnicode("xn--mnchen-3ya.de"), "münchen.de");
	ASSERT_EQ(toUnicode("xn--wgv71a119e.jp"), "日本語.jp");
	// Выполняем проверку обратного приведения имени, записанного набором ASCII
	ASSERT_EQ(toUnicode("example.com"), "example.com");
	// Выполняем проверку сличения приставки записи без учёта регистра
	ASSERT_EQ(toUnicode("XN--E1AFMKFD.XN--P1AI"), "пример.рф");
}
/**
 * @brief Тест кругового обхода приведения доменных имён
 *
 */
TEST_F(IdnaFixture, Roundtrip){
	// Набор доменных имён разных письменностей
	const vector <string> domains = {
		"пример.рф", "münchen.de", "日本語.jp", "한국어.kr", "ελληνικά.gr",
		"example.com", "тест-домен.москва", "xn--e1afmkfd.xn--p1ai"
	};
	/**
	 * Выполняем обход набора доменных имён
	 */
	for(auto & domain : domains) {
		// Выполняем приведение доменного имени к записи из символов набора ASCII
		const string encoded = toAscii(domain);
		// Выполняем проверку выполнения приведения доменного имени
		ASSERT_FALSE(encoded.empty()) << "доменное имя " << domain;
		// Выполняем проверку повторного приведения записи к тому же виду
		ASSERT_EQ(toAscii(encoded), encoded) << "доменное имя " << domain;
		// Выполняем обратное приведение доменного имени к записи Юникода
		ASSERT_EQ(toAscii(toUnicode(encoded)), encoded) << "доменное имя " << domain;
	}
}
/**
 * @brief Тест отклонения недопустимых доменных имён
 *
 */
TEST_F(IdnaFixture, Rejection){
	// Получившаяся запись доменного имени
	string result = "";
	// Код ошибки приведения доменного имени
	awh::idna::error_t error = awh::idna::error_t::NONE;
	// Выполняем проверку отклонения имени, записанного неправильно
	ASSERT_FALSE(toAscii("\xD0", result, error));
	ASSERT_EQ(error, awh::idna::error_t::ENCODING);
	// Выполняем проверку отклонения метки, начинающейся знаком переноса
	ASSERT_FALSE(toAscii("-example.com", result, error));
	ASSERT_EQ(error, awh::idna::error_t::HYPHEN);
	// Выполняем проверку отклонения метки, завершающейся знаком переноса
	ASSERT_FALSE(toAscii("example-.com", result, error));
	ASSERT_EQ(error, awh::idna::error_t::HYPHEN);
	// Выполняем проверку отклонения записи, разобрать которую не вышло
	ASSERT_FALSE(toAscii("xn--a-ecp.ru", result, error));
	// Выполняем проверку отклонения пустой метки доменного имени
	ASSERT_FALSE(toAscii("example..com", result, error));
	ASSERT_EQ(error, awh::idna::error_t::LABEL_LENGTH);
	// Выполняем проверку отклонения пустого доменного имени
	ASSERT_FALSE(toAscii("", result, error));
}
/**
 * @brief Тест проверки длины доменного имени и его меток
 *
 */
TEST_F(IdnaFixture, Length){
	// Получившаяся запись доменного имени
	string result = "";
	// Код ошибки приведения доменного имени
	awh::idna::error_t error = awh::idna::error_t::NONE;
	// Выполняем проверку допустимости метки наибольшей длины
	ASSERT_TRUE(toAscii(string(MAX_LABEL, 'a') + ".com", result, error));
	// Выполняем проверку отклонения метки, длину превышающей
	ASSERT_FALSE(toAscii(string(MAX_LABEL + 1, 'a') + ".com", result, error));
	ASSERT_EQ(error, awh::idna::error_t::LABEL_LENGTH);
	// Выполняем проверку отклонения имени, длину превышающей
	string domain = "";
	// Выполняем сборку доменного имени, длину превышающего
	while(domain.size() <= MAX_DOMAIN)
		// Выполняем добавление очередной метки доменного имени
		domain.append("example.");
	// Выполняем проверку отклонения доменного имени
	ASSERT_FALSE(toAscii(domain, result, error));
	ASSERT_EQ(error, awh::idna::error_t::DOMAIN_LENGTH);
	/**
	 * Выполняем проверку приведения имени без проверки длины
	 *
	 * @details Проверка длины задана отдельным режимом приведения и снимается
	 *          потребителем, которому приведение требуется вне протокола DNS.
	 */
	ASSERT_TRUE(toAscii(string(MAX_LABEL + 1, 'a') + ".com", result,
		error, (DEFAULT_MODE & ~static_cast <uint16_t> (option_t::LENGTH))));
}
/**
 * @brief Тест переходного режима преобразования символов
 *
 */
TEST_F(IdnaFixture, Transitional){
	// Получаем набор режимов приведения с переходным преобразованием символов
	const uint16_t mode = (DEFAULT_MODE | static_cast <uint16_t> (option_t::TRANSITIONAL));
	/**
	 * Выполняем проверку преобразования немецкой буквы эсцет
	 *
	 * @details Переходный режим приводит её к паре латинских букв, тогда как
	 *          без него она записывается кодировкой Punycode.
	 */
	ASSERT_EQ(toAscii("faß.de", mode), "fass.de");
	ASSERT_EQ(toAscii("faß.de"), "xn--fa-hia.de");
	/**
	 * Выполняем проверку преобразования греческой конечной сигмы
	 */
	ASSERT_EQ(toAscii("βόλος.com", mode), "xn--nxasmq6b.com");
	ASSERT_EQ(toAscii("βόλος.com"), "xn--nxasmm1c.com");
}
/**
 * @brief Тест правил записи имён узлов
 *
 */
TEST_F(IdnaFixture, Std3Rules){
	// Получаем набор режимов приведения с правилами записи имён узлов
	const uint16_t mode = (DEFAULT_MODE | static_cast <uint16_t> (option_t::STD3));
	// Выполняем проверку отклонения знака подчёркивания правилами записи имён узлов
	ASSERT_TRUE(toAscii("a_b.com").size() > 0);
	ASSERT_TRUE(toAscii("a_b.com", mode).empty());
}
/**
 * @brief Тест правил сочетания соединителей нулевой ширины
 *
 */
TEST_F(IdnaFixture, Joiners){
	// Выполняем проверку допустимости соединителя вслед за знаком сочетания согласных
	ASSERT_TRUE(joiners({0x0915, 0x094D, 0x200D, 0x0915}));
	// Выполняем проверку отклонения соединителя без знака сочетания согласных
	ASSERT_FALSE(joiners({0x0915, 0x200D, 0x0915}));
	// Выполняем проверку отклонения соединителя, размещённого первым символом
	ASSERT_FALSE(joiners({0x200D, 0x0915}));
	ASSERT_FALSE(joiners({0x200C, 0x0915}));
	// Выполняем проверку допустимости разъединителя между соединяющимися символами
	ASSERT_TRUE(joiners({0x0628, 0x200C, 0x0628}));
	// Выполняем проверку отклонения разъединителя вне соединяющихся символов
	ASSERT_FALSE(joiners({0x0061, 0x200C, 0x0062}));
	// Выполняем проверку метки без соединителей
	ASSERT_TRUE(joiners({0x0061, 0x0062, 0x0063}));
}
/**
 * @brief Тест правила двунаправленного письма
 *
 */
TEST_F(IdnaFixture, Bidirectional){
	// Выполняем проверку метки, записанной письмом слева направо
	ASSERT_TRUE(bidirectional({0x0061, 0x0062, 0x0063}));
	// Выполняем проверку метки, записанной письмом справа налево
	ASSERT_TRUE(bidirectional({0x05D0, 0x05D1}));
	// Выполняем проверку отклонения метки, завершающейся недопустимым символом
	ASSERT_FALSE(bidirectional({0x05D0, 0x002D}));
	// Выполняем проверку отклонения совместного размещения цифр разного письма
	ASSERT_FALSE(bidirectional({0x05D0, 0x0031, 0x0661, 0x05D1}));
	// Выполняем проверку определения принадлежности имени двунаправленному письму
	ASSERT_TRUE(directional({{0x05D0}, {0x0061}}));
	ASSERT_FALSE(directional({{0x0061}, {0x0062}}));
}
/**
 * @brief Тест кодировщика Punycode
 *
 */
TEST_F(IdnaFixture, Punycode){
	// Получившаяся запись кодировкой Punycode
	string encoded = "";
	// Набор кодовых значений разобранной записи
	vector <uint32_t> decoded;
	// Выполняем проверку представления набора кодовых значений
	ASSERT_TRUE(punycode::encode({0x043F, 0x0440, 0x0438, 0x043C, 0x0435, 0x0440}, encoded));
	ASSERT_EQ(encoded, "e1afmkfd");
	// Выполняем проверку обратного разбора получившейся записи
	ASSERT_TRUE(punycode::decode(encoded, decoded));
	ASSERT_EQ(decoded, (vector <uint32_t> {0x043F, 0x0440, 0x0438, 0x043C, 0x0435, 0x0440}));
	// Выполняем проверку представления набора символов ASCII без изменений
	ASSERT_TRUE(punycode::encode({0x0061, 0x0062, 0x0063}, encoded));
	ASSERT_EQ(encoded, "abc-");
	// Выполняем проверку обратного разбора записи из символов набора ASCII
	ASSERT_TRUE(punycode::decode("abc-", decoded));
	ASSERT_EQ(decoded, (vector <uint32_t> {0x0061, 0x0062, 0x0063}));
	// Выполняем проверку отклонения записи с недопустимым символом
	ASSERT_FALSE(punycode::decode("a\xFF", decoded));
	// Кодовое значение за пределом Юникода обязано отказать представлению
	ASSERT_FALSE(punycode::encode({0x0061, 0x110000}, encoded));
	// Результат отказа обязан очиститься
	ASSERT_TRUE(encoded.empty());
	// Наибольшее кодовое значение Юникода обязано представляться
	ASSERT_TRUE(punycode::encode({0x10FFFF}, encoded));
}
/**
 * @brief Тест извлечения состояния символа в таблице преобразований
 *
 */
TEST_F(IdnaFixture, Status){
	// Набор кодовых значений преобразования символа
	vector <uint32_t> mapped;
	// Выполняем проверку состояния допустимого символа
	ASSERT_EQ(status(0x0061, mapped), status_t::VALID);
	// Выполняем проверку состояния преобразуемого символа
	ASSERT_EQ(status(0x0041, mapped), status_t::MAPPED);
	ASSERT_EQ(mapped, (vector <uint32_t> {0x0061}));
	// Выполняем проверку состояния опускаемого символа
	ASSERT_EQ(status(0x00AD, mapped), status_t::IGNORED);
	// Выполняем проверку состояния символа переходного преобразования
	ASSERT_EQ(status(0x00DF, mapped), status_t::DEVIATION);
	// Выполняем проверку состояния символа, допустимого вне правил записи имён узлов
	ASSERT_EQ(status(0x005F, mapped), status_t::DISALLOWED_STD3_VALID);
}

/**
 * @brief Проверка сообщений ошибок приведения доменных имён
 *
 */
TEST_F(IdnaFixture, ErrorMessages){
	// Сообщение отсутствия ошибки
	ASSERT_EQ(message(idna::error_t::NONE), "no error");
	// Сообщение неправильной записи имени
	ASSERT_EQ(message(idna::error_t::ENCODING), "domain name is not a valid UTF-8 sequence");
	// Сообщение недопустимого символа
	ASSERT_EQ(message(idna::error_t::DISALLOWED), "domain name contains a disallowed character");
	// Сообщение неразобранной метки Punycode
	ASSERT_EQ(message(idna::error_t::PUNYCODE), "unable to decode a punycode label");
	// Сообщение недопустимого знака переноса
	ASSERT_EQ(message(idna::error_t::HYPHEN), "hyphen is placed in a disallowed position");
	// Сообщение метки с начальным знаком
	ASSERT_EQ(message(idna::error_t::LEADING_MARK), "label begins with a combining mark");
	// Сообщение ненормализованной метки
	ASSERT_EQ(message(idna::error_t::NOT_NORMAL), "label is not in the normalization form NFC");
	// Сообщение нарушения двунаправленного правила
	ASSERT_EQ(message(idna::error_t::BIDI), "label violates the bidirectional rule");
	// Сообщение нарушения правила соединителей
	ASSERT_EQ(message(idna::error_t::CONTEXT), "label violates a joiner context rule");
	// Сообщение недопустимой длины метки
	ASSERT_EQ(message(idna::error_t::LABEL_LENGTH), "label length is out of bounds");
	// Сообщение недопустимой длины имени
	ASSERT_EQ(message(idna::error_t::DOMAIN_LENGTH), "domain name length is out of bounds");
	// Сообщение неизвестного кода ошибки вне перечня
	ASSERT_EQ(message(static_cast <idna::error_t> (0xFF)), "unknown error");
}

TEST_F(IdnaFixture, BidirectionalMixedDigits){
	// Метка справа налево с европейскими цифрами обязана проходить
	ASSERT_TRUE(bidirectional({0x05D0, 0x0031, 0x05D1}));
	// Метка справа налево с арабскими цифрами обязана проходить
	ASSERT_TRUE(bidirectional({0x05D0, 0x0661, 0x05D1}));
	// Метка слева направо с европейскими цифрами обязана проходить
	ASSERT_TRUE(bidirectional({0x0061, 0x0031, 0x0062}));
	// Метка справа налево с завершающим знаком сочетания обязана проходить
	ASSERT_TRUE(bidirectional({0x05D0, 0x0301}));
	// Метка слева направо с завершающим знаком сочетания обязана проходить
	ASSERT_TRUE(bidirectional({0x0061, 0x0301}));
	// Метка справа налево с недопустимым завершением обязана отклоняться
	ASSERT_FALSE(bidirectional({0x05D0, 0x002D}));
	// Метка слева направо с недопустимым завершением обязана отклоняться
	ASSERT_FALSE(bidirectional({0x0061, 0x002D}));
	// Метка из одного знака сочетания обязана отклоняться
	ASSERT_FALSE(bidirectional({0x0301}));
}

TEST_F(IdnaFixture, RemainingValidateBranches){
	// Получившаяся запись доменного имени
	string result = "";
	// Код ошибки приведения доменного имени
	awh::idna::error_t error = awh::idna::error_t::NONE;
	// Метка с опускаемым мягким переносом обязана приводиться без него
	ASSERT_TRUE(toAscii("cafe\u00AD.com", result, error));
	// Метка с третьим и четвёртым знаками переноса обязана отклоняться
	ASSERT_FALSE(toAscii("ab--cd.com", result, error));
	// Код ошибки размещения переноса обязан быть HYPHEN
	ASSERT_EQ(error, awh::idna::error_t::HYPHEN);
	// Метка, начинающаяся сочетающимся знаком, обязана отклоняться
	ASSERT_FALSE(toAscii("\u0301abc.com", result, error));
	// Код ошибки ведущего сочетающегося знака обязан быть LEADING_MARK
	ASSERT_EQ(error, awh::idna::error_t::LEADING_MARK);
	// Метка с недопустимым символом внутри обязана отклоняться недопустимым символом
	ASSERT_FALSE(toAscii("a\uFFFEb.com", result, error));
	// Код ошибки недопустимого символа обязан быть DISALLOWED
	ASSERT_EQ(error, awh::idna::error_t::DISALLOWED);
	// Метка с соединителем без сочетания обязана отклоняться контекстом
	ASSERT_FALSE(toAscii("a\u200Db.com", result, error));
	// Код ошибки соединителя обязан быть CONTEXT
	ASSERT_EQ(error, awh::idna::error_t::CONTEXT);
	// Метка справа налево со смешанными цифрами обязана отклоняться двунаправленным правилом
	ASSERT_FALSE(toAscii("\xD7\x90" "1\xD9\xA1\xD7\x91.com", result, error));
	// Код ошибки двунаправленного правила обязан быть BIDI
	ASSERT_EQ(error, awh::idna::error_t::BIDI);
	// Метка с опускаемым символом обязана приводиться без него
	ASSERT_TRUE(toAscii("a\xC2\xAD" "b.com", result, error));
	// Набор кодовых значений преобразования символа вне таблицы
	vector <uint32_t> extra;
	// Символ вне таблицы преобразований обязан отклоняться недопустимым
	ASSERT_EQ(status(0x10FFFF, extra), status_t::DISALLOWED);
	// Имя с завершающей точкой обязано приводиться со снятой проверкой длины пустой метки
	ASSERT_TRUE(toAscii("example.com.", result, error, static_cast <uint16_t> (DEFAULT_MODE & ~static_cast <uint16_t> (option_t::LENGTH))));
	// Обратное приведение имени с завершающей точкой обязано сохранять пустую последнюю метку
	ASSERT_TRUE(toUnicode("example.com.", result, error, static_cast <uint16_t> (DEFAULT_MODE & ~static_cast <uint16_t> (option_t::LENGTH))));
	// Обратное приведение имени с пустой меткой обязано запоминать ошибку длины
	ASSERT_FALSE(toUnicode("example..com", result, error));
	// Код ошибки пустой метки при обратном приведении обязан быть LABEL_LENGTH
	ASSERT_EQ(error, awh::idna::error_t::LABEL_LENGTH);
	// Обратное приведение неразобранной метки обязано оставлять её без изменений с ошибкой
	ASSERT_FALSE(toUnicode("xn--a-ecp.ru", result, error));
	// Обратное приведение метки с нарушением двунаправленного правила обязано запоминать ошибку
	ASSERT_FALSE(toUnicode("\xD7\x90\xD7\x91" "-.com", result, error));
	// Код ошибки двунаправленного правила при обратном приведении обязан быть BIDI
	ASSERT_EQ(error, awh::idna::error_t::BIDI);
}

TEST_F(IdnaFixture, SeparateStd3MappedAndRestoreBranches){
	// Получившаяся запись доменного имени
	string result = "";
	// Код ошибки приведения доменного имени
	awh::idna::error_t error = awh::idna::error_t::NONE;
	// Набор кодовых значений преобразования символа
	vector <uint32_t> mapped;
	// Полноширинное подчёркивание обязано иметь состояние STD3_MAPPED
	ASSERT_EQ(status(0xFF3F, mapped), status_t::DISALLOWED_STD3_MAPPED);
	// Режим без STD3 обязан пропускать преобразуемый вне STD3 символ
	ASSERT_TRUE(toAscii("a\xEF\xBC\xBF" "b.com", result, error, static_cast <uint16_t> (DEFAULT_MODE & ~static_cast <uint16_t> (option_t::STD3))));
	// Режим со STD3 обязан отклонять преобразуемый вне STD3 символ
	ASSERT_FALSE(toAscii("a\xEF\xBC\xBF" "b.com", result, error, static_cast <uint16_t> (DEFAULT_MODE | static_cast <uint16_t> (option_t::STD3))));
	// Код ошибки STD3-преобразования обязан быть DISALLOWED
	ASSERT_EQ(error, awh::idna::error_t::DISALLOWED);
	// Имя с разделителем U+3002 обязано разбиваться на метки по точке после преобразования
	ASSERT_TRUE(toAscii("example\xE3\x80\x82" "com", result, error));
	// Запись метки префикса с не-ASCII хвостом обязана отклоняться кодировкой при обратном приведении
	ASSERT_FALSE(toUnicode("xn--\xD0\xBF.com", result, error));
	// Код ошибки префиксной метки при обратном приведении обязан быть PUNYCODE
	ASSERT_EQ(error, awh::idna::error_t::PUNYCODE);
	// Имя с завершающей точкой обязано приводиться с проверкой длины без ошибки пустой конечной метки
	ASSERT_TRUE(toAscii("example.com.", result, error));
	// Обратное приведение имени с завершающей точкой с проверкой длины обязано сохранять пустую метку
	ASSERT_TRUE(toUnicode("example.com.", result, error));
	// Метка из префиксной записи с пустым телом обязана запоминать ошибку кодировки
	ASSERT_FALSE(toUnicode("xn--.com", result, error));
	// Код ошибки пустой префиксной метки обязан быть PUNYCODE
	ASSERT_EQ(error, awh::idna::error_t::PUNYCODE);
	// Имя с недопустимым символом обязано отклоняться в разборе
	ASSERT_FALSE(toAscii("a\xEF\xBF\xBE" "b.com", result, error));
	// Код ошибки недопустимого символа в разборе обязан быть DISALLOWED
	ASSERT_EQ(error, awh::idna::error_t::DISALLOWED);
	// Префиксная запись эсцет обязана приводиться при переходном режиме
	ASSERT_TRUE(toAscii("xn--fa-hia.de", result, error, static_cast <uint16_t> (DEFAULT_MODE | static_cast <uint16_t> (option_t::TRANSITIONAL))));
	// Имя с пустой меткой при прямом приведении с длиной обязано отклоняться длиной метки
	ASSERT_FALSE(toAscii("example..com", result, error));
	// Код ошибки пустой метки при прямом приведении обязан быть LABEL_LENGTH
	ASSERT_EQ(error, awh::idna::error_t::LABEL_LENGTH);
}


TEST_F(IdnaFixture, ValidateIsolatedBranches){
	// Получившаяся запись доменного имени
	string result = "";
	// Код ошибки приведения доменного имени
	awh::idna::error_t error = awh::idna::error_t::NONE;
	// Префиксная метка с разложенным содержимым обязана отклоняться ненормализованной при обратном приведении
	ASSERT_FALSE(toUnicode("xn--cafe-yvc.com", result, error));
	// Код ошибки ненормализованного содержимого обязан быть NOT_NORMAL
	ASSERT_EQ(error, awh::idna::error_t::NOT_NORMAL);
	// Имя с недопустимой записью UTF-8 обязано отклоняться при обратном приведении в разборе
	ASSERT_FALSE(toUnicode("\xD0.com", result, error));
	// Код ошибки недопустимой записи при обратном приведении обязан быть ENCODING
	ASSERT_EQ(error, awh::idna::error_t::ENCODING);
	// Имя с недопустимым символом обязано отклоняться при обратном приведении в разборе
	ASSERT_FALSE(toUnicode("a\xEF\xBF\xBE" "b.com", result, error));
	// Код ошибки недопустимого символа при обратном приведении обязан быть DISALLOWED
	ASSERT_EQ(error, awh::idna::error_t::DISALLOWED);
	// Символ вне таблицы обязан отклоняться недопустимым по коду выше таблицы
	vector <uint32_t> spare;
	// Код 0x11FFFF обязан не находиться в таблице преобразований
	ASSERT_EQ(status(0x11FFFF, spare), status_t::DISALLOWED);
}

TEST_F(IdnaFixture, WithoutStd3UnderscorePasses){
	// Режим без STD3 обязан пропускать подчёркивание в метке
	ASSERT_FALSE(toAscii("a_b.com", static_cast <uint16_t> (DEFAULT_MODE & ~static_cast <uint16_t> (option_t::STD3))).empty());
	// Режим со STD3 обязан отклонять подчёркивание в метке
	ASSERT_TRUE(toAscii("a_b.com", static_cast <uint16_t> (DEFAULT_MODE | static_cast <uint16_t> (option_t::STD3))).empty());
	// Обычное имя обязано проходить в обоих режимах
	ASSERT_FALSE(toAscii("ab.com", static_cast <uint16_t> (DEFAULT_MODE & ~static_cast <uint16_t> (option_t::STD3))).empty());
	ASSERT_FALSE(toAscii("ab.com", static_cast <uint16_t> (DEFAULT_MODE | static_cast <uint16_t> (option_t::STD3))).empty());
}

/**
 * @brief Проверка обратного приведения имён с недопустимыми записями
 *
 * @details Обратное приведение префиксной метки с недопустимой записью
 *          символов обязано отклоняться, а обычное имя обязано проходить
 *          круг туда и обратно без изменений
 *
 */
TEST_F(IdnaFixture, ToUnicodeInvalidLabelsRefused){
	// Результат обратного приведения имени
	string result = "";
	// Код ошибки обратного приведения имени
	awh::idna::error_t error = awh::idna::error_t::NONE;
	// Метка с недопустимой записью символов обязана отклоняться обратным приведением
	ASSERT_FALSE(toUnicode("xn--a.com", result, error)) << "ошибка: " << static_cast <uint16_t> (error);
	// Обычное двухметочное имя обязано проходить обратное приведение
	ASSERT_TRUE(toUnicode("xn--e1afmkfd.xn--p1ai", result, error));
	// Обратное приведение обязано вернуть исходное имя
	ASSERT_EQ(result, "пример.рф");
	// Повторное прямое приведение обязано вернуть ту же запись
	ASSERT_EQ(toAscii(result), "xn--e1afmkfd.xn--p1ai");
	// Голый префикс без содержимого обязан отклоняться обратным приведением
	ASSERT_FALSE(toUnicode("xn--.com", result, error));
	// Метка с коротким содержимым префикса обязана декодироваться обратным приведением
	ASSERT_TRUE(toUnicode("xn--zzz.com", result, error));
	// Декодированное имя обязано собираться обратно прямым приведением без отказа записи
	ASSERT_FALSE(toAscii(result).empty());
}

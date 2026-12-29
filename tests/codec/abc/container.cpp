/**
 * @file container.cpp
 * @date 2026-08-19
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
 * @brief Проверки сборки бинарного контейнера ABC целиком — заголовок с чередой кадров,
 *        порог накопления, смена вида содержимого, поточная подача и сохранность
 *        накопленного при отказе укладки
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартные заголовочные файлы
 */
#include <vector>
#include <string>
#include <memory>
#include <cstdint>
#include <limits>

/**
 * Подключаем системные заголовочные файлы
 */
/**
 * Заголовок отображения памяти нужен лишь системам POSIX
 *
 * @note У MS Windows его нет вовсе, и подключение без заслона валило сборку ВСЕГО
 *       набора abc - под этой системой не шла ни одна его проверка. Участок памяти
 *       там запрашивается своим средством, VirtualAlloc
 *
 */
#if !defined(_WIN32) && !defined(_WIN64)
	#include <sys/mman.h>
	#include <sys/resource.h>
/**
 * Для операционной системы MS Windows
 */
#else
	/**
	 * Подключаем единую точку подключения системных заголовков MS Windows
	 *
	 * @note Прямое подключение windows.h здесь непригодно: оно затягивает макросы,
	 *       сталкивающиеся с именами членов перечислений модуля, и заголовок
	 *       кодека перестаёт разбираться вовсе. Единая точка и пара
	 *       suppress.hpp / restore.hpp заведены ровно для этого
	 *
	 */
	#include "../../../include/sys/macro/win32.hpp"

	/**
	 * Признак отказа выдачи участка памяти приводится к общему для систем виду
	 */
	#define MAP_FAILED (reinterpret_cast <void *> (-1))
#endif

/**
 * Подключаем заголовочные файлы проекта
 */
#include <gtest/gtest.h>
#include "../../../include/codec/abc/abc.hpp"

/**
 * Снимаем макросы MS Windows, сталкивающиеся с именами членов перечислений AWH
 *
 * @note Снятие идёт ПОСЛЕ всех подключений и возвращается в конце файла: макросы эти
 *       нужны самим заголовкам MS Windows, и снимать их прежде подключения нельзя
 *
 */
#include "../../../include/sys/macro/suppress.hpp"
#include "../../../include/sys/log.hpp"

/**
 * Используем стандартное пространство имён
 */
using namespace std;
/**
 * Подключаем пространство имён проекта AWH
 */
using namespace awh;
/**
 * Подключаем пространство имён кодека AWH
 */
using namespace awh::codec;

/**
 * @brief Пространство имён работ, доступных лишь этому файлу
 *
 */
namespace {
	/**
	 * @brief Класс опоры проверок сборки контейнера
	 *
	 * @details Модуль сжатия и модуль шифрования заводит потребитель, а не кодек: у них
	 *          свои зависимости, и кодек их за потребителя не заводит
	 *
	 */
	class ContainerFixture : public testing::Test {
		protected:
			// Объект сжатия данных
			unique_ptr <compressor::block_t> _compressor;
			// Объект шифрования данных
			unique_ptr <crypto_t> _crypto;
		public:
			/**
			 * @brief Метод заведения опоры проверок
			 *
			 */
			void SetUp() override {
				// Выполняем заведение объекта сжатия данных
				this->_compressor = make_unique <compressor::block_t> ();
				// Выполняем заведение объекта шифрования данных
				this->_crypto = make_unique <crypto_t> ();
				// Выполняем установку соли шифрования
				this->_crypto->salt("соль контейнера");
				// Выполняем установку пароля шифрования
				this->_crypto->password("пароль владельца");
			}
	};
	/**
	 * @brief Функция сборки записи из поданного текста
	 *
	 * @param text укладываемый в запись текст
	 * @return     собранная запись
	 *
	 */
	vector <uint8_t> record(const string & text) noexcept {
		// Выполняем сборку записи из поданного текста
		return abc::value_t(text).dump();
	}
	/**
	 * @brief Функция вычитывания содержимого всех кадров контейнера
	 *
	 * @param loader сниматель контейнера
	 * @param count  количество снятых кадров
	 * @return       собранное содержимое всех кадров
	 *
	 */
	vector <uint8_t> drain(abc::loader_t & loader, size_t & count) noexcept {
		// Собираемое содержимое всех кадров
		vector <uint8_t> result;
		// Содержимое очередного снятого кадра
		vector <uint8_t> payload;
		// Сведения об очередном снятом кадре
		abc::chunk_t chunk;
		// Выполняем сброс количества снятых кадров
		count = 0;
		/**
		 * Выполняем вычитывание всех кадров контейнера
		 */
		while(loader.next(payload, chunk)){
			// Выполняем увеличение количества снятых кадров
			count++;
			// Выполняем внесение содержимого снятого кадра
			result.insert(result.end(), payload.begin(), payload.end());
		}
		// Выводим собранное содержимое всех кадров
		return result;
	}
};

/**
 * @brief Проверка кругового обхода контейнера без сжатия и шифрования
 *
 */
TEST_F(ContainerFixture, PlainRoundtrip) {
	// Сборщик контейнера
	abc::assembler_t assembler;
	// Ожидаемое содержимое тела контейнера
	vector <uint8_t> expected;
	/**
	 * Выполняем внесение трёх записей в собираемый контейнер
	 */
	for(const string & text : {string{"первая запись"}, string{"вторая запись"}, string{"третья запись"}}){
		// Выполняем сборку очередной записи
		const vector <uint8_t> item = record(text);
		// Выполняем внесение очередной записи в собираемый контейнер
		ASSERT_TRUE(assembler.append(item.data(), item.size(), abc::payload_t::TEXT))
			<< "код отказа: " << abc::message(assembler.error());
		// Выполняем накопление ожидаемого содержимого тела контейнера
		expected.insert(expected.end(), item.begin(), item.end());
	}
	// Буфер собранного контейнера
	vector <uint8_t> buffer;
	// Выполняем завершение сборки контейнера
	ASSERT_TRUE(assembler.complete(buffer)) << "код отказа: " << abc::message(assembler.error());
	// Выполняем проверку опознания собранного контейнера до загрузки тела
	ASSERT_TRUE(abc::probe(buffer.data(), buffer.size()));
	// Сниматель контейнера
	abc::loader_t loader;
	// Выполняем подачу собранного контейнера снимателю
	ASSERT_TRUE(loader.feed(buffer.data(), buffer.size()));
	// Количество снятых кадров
	size_t count = 0;
	// Выполняем вычитывание содержимого всех кадров контейнера
	const vector <uint8_t> payload = drain(loader, count);
	// Выполняем проверку снятости заголовка опознания контейнера
	ASSERT_TRUE(loader.ready());
	// Выполняем проверку количества записей, объявленных заголовком
	ASSERT_EQ(loader.header().records, 3ull);
	/**
	 * Выполняем проверку того, что оглавление лежит сразу за телом контейнера:
	 * длиною тела оно не считается, оттого и смещение его равно концу тела
	 */
	ASSERT_EQ(loader.header().index, static_cast <uint64_t> (abc::HEADER_LENGTH) + loader.header().length);
	// Выполняем проверку того, что тело контейнера короче собранного контейнера
	ASSERT_LT(loader.header().length, static_cast <uint64_t> (buffer.size() - abc::HEADER_LENGTH));
	// Выполняем проверку количества снятых кадров
	ASSERT_EQ(count, 1ul);
	// Выполняем проверку содержимого снятых кадров
	ASSERT_EQ(payload, expected);
}
/**
 * @brief Проверка сохранности объявленных заголовком свойств контейнера
 *
 */
/**
 * @brief Проверка сброса состояния сборщика и снимателя контейнера
 *
 * @details Сборщик и сниматель заводятся дорого - у них свои укладчик кадров, дерево
 * свёрток да вместилища октетов, - и переиспользование их есть заявленный уклад. Сброс
 * обязан оставлять их ровно такими, какими они выходят из конструктора: остаток прежнего
 * контейнера в накопленном либо в оглавлении дал бы контейнер, несущий чужие записи, и
 * ни один сторож того не поймал бы - вышел бы он исправным
 *
 * @note Сличение идёт с контейнером, собранным СВЕЖИМ сборщиком: утверждать «второй
 * контейнер читается» мало - он читался бы и с чужими записями внутри
 *
 */
TEST_F(ContainerFixture, ResetForgetsEverything) {
	/**
	 * @brief Работа сборки контейнера объявленными записями
	 *
	 * @param assembler сборщик, каким собирается контейнер
	 * @param texts     собираемые записи контейнера
	 * @param result    буфер собранного контейнера
	 * @return          признак успешной сборки контейнера
	 *
	 */
	auto assemble = [](abc::assembler_t & assembler, const vector <string> & texts,
	 vector <uint8_t> & result) noexcept -> bool {
		/**
		 * Выполняем внесение всех записей в собираемый контейнер
		 */
		for(const string & text : texts){
			// Выполняем сборку очередной записи
			const vector <uint8_t> item = record(text);
			// Если внести очередную запись в собираемый контейнер не вышло
			if(!assembler.append(item.data(), item.size(), abc::payload_t::TEXT))
				// Выводим признак неудачной сборки контейнера
				return false;
		}
		// Выводим признак завершения сборки контейнера
		return assembler.complete(result);
	};
	// Сборщик, собирающий два контейнера подряд
	abc::assembler_t assembler;
	// Буфер первого собранного контейнера
	vector <uint8_t> first;
	// Выполняем сборку первого контейнера тремя записями
	ASSERT_TRUE(assemble(assembler, {"первая", "вторая", "третья"}, first))
		<< "код отказа: " << abc::message(assembler.error());
	// Выполняем сброс состояния сборщика контейнера
	assembler.reset();
	// Выполняем проверку того, что сброс снял и накопленные записи
	ASSERT_EQ(assembler.records(), static_cast <uint64_t> (0));
	// Буфер второго собранного контейнера
	vector <uint8_t> second;
	// Выполняем сборку второго контейнера двумя иными записями
	ASSERT_TRUE(assemble(assembler, {"иная", "вторая иная"}, second))
		<< "код отказа: " << abc::message(assembler.error());
	// Сборщик, заводимый свежим ради эталона
	abc::assembler_t pristine;
	// Буфер эталонного контейнера
	vector <uint8_t> sample;
	// Выполняем сборку эталонного контейнера теми же двумя записями
	ASSERT_TRUE(assemble(pristine, {"иная", "вторая иная"}, sample))
		<< "код отказа: " << abc::message(pristine.error());
	/**
	 * Контейнер, собранный после сброса, обязан сойтись с эталонным ОКТЕТ В ОКТЕТ
	 *
	 * @note Сличение полное, а не по числу записей: остаток прежнего контейнера осел бы
	 * в теле либо в оглавлении, а число записей при том сошлось бы
	 *
	 */
	ASSERT_EQ(second, sample);
	// Сниматель, снимающий два контейнера подряд
	abc::loader_t loader;
	// Выполняем подачу первого контейнера снимателю
	ASSERT_TRUE(loader.feed(first.data(), first.size()));
	// Количество снятых кадров контейнера
	size_t count = 0;
	// Выполняем вычитывание содержимого всех кадров первого контейнера
	(void) drain(loader, count);
	// Сниматель обязан объявить первый контейнер снятым целиком
	ASSERT_TRUE(loader.complete());
	// Выполняем проверку количества записей первого контейнера
	ASSERT_EQ(loader.header().records, static_cast <uint64_t> (3));
	// Выполняем сброс состояния снимателя контейнера
	loader.reset();
	// Сброшенный сниматель заголовка опознания не несёт
	ASSERT_FALSE(loader.ready());
	// Сброшенный сниматель контейнера снятым не объявляет
	ASSERT_FALSE(loader.complete());
	// Выполняем подачу второго контейнера сброшенному снимателю
	ASSERT_TRUE(loader.feed(second.data(), second.size()));
	// Выполняем вычитывание содержимого всех кадров второго контейнера
	const vector <uint8_t> payload = drain(loader, count);
	// Сниматель обязан объявить второй контейнер снятым целиком
	ASSERT_TRUE(loader.complete());
	// Выполняем проверку количества записей второго контейнера
	ASSERT_EQ(loader.header().records, static_cast <uint64_t> (2));
	// Собираемое ожидаемое содержимое тела второго контейнера
	vector <uint8_t> expected;
	/**
	 * Выполняем сборку ожидаемого содержимого тела второго контейнера
	 */
	for(const string & text : {string{"иная"}, string{"вторая иная"}}){
		// Выполняем сборку очередной записи
		const vector <uint8_t> item = record(text);
		// Выполняем накопление ожидаемого содержимого тела контейнера
		expected.insert(expected.end(), item.begin(), item.end());
	}
	// Снятое содержимое обязано отвечать записям второго контейнера
	ASSERT_EQ(payload, expected);
}
// Проверка того, что настройки сборщика и владельца уходят в свойства заголовка контейнера
TEST_F(ContainerFixture, HeaderProperties) {
	// Сборщик контейнера
	abc::assembler_t assembler;
	// Получаем настройки сборки контейнера
	abc::assembler_t::settings_t settings = assembler.settings();
	// Выполняем установку строгого вида записи
	settings.canonical = true;
	// Выполняем установку признака одного документа в теле контейнера
	settings.stream = false;
	// Выполняем установку вида содержимого контейнера
	settings.content = 0xA1B2C3D4;
	// Выполняем установку настроек сборки контейнера
	assembler.settings(settings);
	// Признак владельца собираемого контейнера
	const string owner = "ANYKS";
	// Выполняем установку признака владельца контейнера
	assembler.owner(owner.data(), owner.size());
	// Выполняем внесение записи в собираемый контейнер
	ASSERT_TRUE(assembler.append(abc::value_t(string{"значение"}), abc::payload_t::TEXT))
		<< "код отказа: " << abc::message(assembler.error());
	// Буфер собранного контейнера
	vector <uint8_t> buffer;
	// Выполняем завершение сборки контейнера
	ASSERT_TRUE(assembler.complete(buffer)) << "код отказа: " << abc::message(assembler.error());
	// Сниматель контейнера
	abc::loader_t loader;
	// Выполняем подачу собранного контейнера снимателю
	ASSERT_TRUE(loader.feed(buffer.data(), buffer.size()));
	// Количество снятых кадров
	size_t count = 0;
	// Выполняем вычитывание содержимого всех кадров контейнера
	const vector <uint8_t> payload = drain(loader, count);
	// Выполняем проверку вида содержимого контейнера
	ASSERT_EQ(loader.header().content, 0xA1B2C3D4u);
	// Выполняем проверку признака владельца контейнера
	ASSERT_EQ(::memcmp(loader.header().owner, owner.data(), owner.size()), 0);
	// Выполняем проверку объявления строгого вида записи
	ASSERT_TRUE(loader.header().is(abc::flag_t::CANONICAL));
	// Выполняем проверку того, что череда документов не объявлена
	ASSERT_FALSE(loader.header().is(abc::flag_t::STREAM));
	// Выполняем проверку того, что шифрование не объявлено
	ASSERT_FALSE(loader.header().is(abc::flag_t::ENCRYPTED));
	// Выполняем проверку снятого содержимого
	ASSERT_EQ(payload, abc::value_t(string{"значение"}).dump());
}
/**
 * @brief Проверка укладки кадров по порогу накопления записей
 *
 */
TEST_F(ContainerFixture, BlockThreshold) {
	// Сборщик контейнера
	abc::assembler_t assembler;
	// Получаем настройки сборки контейнера
	abc::assembler_t::settings_t settings = assembler.settings();
	// Выполняем установку порога накопления записей в один октет
	settings.block = 1;
	// Выполняем установку настроек сборки контейнера
	assembler.settings(settings);
	/**
	 * Выполняем внесение трёх записей в собираемый контейнер
	 */
	for(const string & text : {string{"раз"}, string{"два"}, string{"три"}}){
		// Выполняем внесение очередной записи в собираемый контейнер
		ASSERT_TRUE(assembler.append(abc::value_t(text), abc::payload_t::TEXT))
			<< "код отказа: " << abc::message(assembler.error());
		// Выполняем проверку того, что накопленное уложено кадром сразу
		ASSERT_EQ(assembler.pending(), 0ul);
	}
	// Буфер собранного контейнера
	vector <uint8_t> buffer;
	// Выполняем завершение сборки контейнера
	ASSERT_TRUE(assembler.complete(buffer)) << "код отказа: " << abc::message(assembler.error());
	// Сниматель контейнера
	abc::loader_t loader;
	// Выполняем подачу собранного контейнера снимателю
	ASSERT_TRUE(loader.feed(buffer.data(), buffer.size()));
	// Количество снятых кадров
	size_t count = 0;
	// Выполняем вычитывание содержимого всех кадров контейнера
	drain(loader, count);
	// Выполняем проверку того, что всякая запись легла своим кадром
	ASSERT_EQ(count, 3ul);
	// Выполняем проверку количества записей, объявленных заголовком
	ASSERT_EQ(loader.header().records, 3ull);
}
/**
 * @brief Проверка укладки накопленного при смене вида содержимого
 *
 * @details Кадр вперемешку отнял бы у подбора метода сжатия всякий смысл, оттого смена
 *          вида содержимого обязана укладывать накопленное, не дожидаясь порога
 *
 */
TEST_F(ContainerFixture, PayloadKindSwitch) {
	// Сборщик контейнера
	abc::assembler_t assembler;
	// Выполняем сборку записи знакового текста
	const vector <uint8_t> text = record("знаковый текст");
	// Выполняем внесение записи знакового текста
	ASSERT_TRUE(assembler.append(text.data(), text.size(), abc::payload_t::TEXT))
		<< "код отказа: " << abc::message(assembler.error());
	// Выполняем проверку того, что запись накоплена, а не уложена
	ASSERT_EQ(assembler.pending(), text.size());
	// Выполняем внесение записи сырых октетов
	ASSERT_TRUE(assembler.append(text.data(), text.size(), abc::payload_t::BINARY))
		<< "код отказа: " << abc::message(assembler.error());
	/**
	 * Выполняем проверку того, что смена вида содержимого уложила накопленное,
	 * оставив в накоплении лишь запись нового вида
	 */
	ASSERT_EQ(assembler.pending(), text.size());
	// Буфер собранного контейнера
	vector <uint8_t> buffer;
	// Выполняем завершение сборки контейнера
	ASSERT_TRUE(assembler.complete(buffer)) << "код отказа: " << abc::message(assembler.error());
	// Сниматель контейнера
	abc::loader_t loader;
	// Выполняем подачу собранного контейнера снимателю
	ASSERT_TRUE(loader.feed(buffer.data(), buffer.size()));
	// Количество снятых кадров
	size_t count = 0;
	// Выполняем вычитывание содержимого всех кадров контейнера
	drain(loader, count);
	// Выполняем проверку того, что вышло два кадра, а не один
	ASSERT_EQ(count, 2ul);
}
/**
 * @brief Проверка поточной подачи контейнера по одному октету
 *
 * @details Подача по октету ловит всякое место, где разбор решил бы, что октетов ему
 *          довольно: кадр, поданный не целиком, обязан дожидаться недостающих октетов,
 *          не сдвигая смещения разбора
 *
 */
TEST_F(ContainerFixture, StreamingFeed) {
	// Сборщик контейнера
	abc::assembler_t assembler;
	// Получаем настройки сборки контейнера
	abc::assembler_t::settings_t settings = assembler.settings();
	// Выполняем установку порога накопления записей в один октет
	settings.block = 1;
	// Выполняем установку настроек сборки контейнера
	assembler.settings(settings);
	// Ожидаемое содержимое тела контейнера
	vector <uint8_t> expected;
	/**
	 * Выполняем внесение четырёх записей в собираемый контейнер
	 */
	for(const string & text : {string{"один"}, string{"два"}, string{"три"}, string{"четыре"}}){
		// Выполняем сборку очередной записи
		const vector <uint8_t> item = record(text);
		// Выполняем внесение очередной записи в собираемый контейнер
		ASSERT_TRUE(assembler.append(item.data(), item.size(), abc::payload_t::TEXT))
			<< "код отказа: " << abc::message(assembler.error());
		// Выполняем накопление ожидаемого содержимого тела контейнера
		expected.insert(expected.end(), item.begin(), item.end());
	}
	// Буфер собранного контейнера
	vector <uint8_t> buffer;
	// Выполняем завершение сборки контейнера
	ASSERT_TRUE(assembler.complete(buffer)) << "код отказа: " << abc::message(assembler.error());
	// Сниматель контейнера
	abc::loader_t loader;
	// Собираемое содержимое всех кадров
	vector <uint8_t> payload;
	// Количество снятых кадров
	size_t count = 0;
	/**
	 * Выполняем подачу собранного контейнера по одному октету
	 */
	for(size_t i = 0; i < buffer.size(); i++){
		// Выполняем подачу очередного октета контейнера
		ASSERT_TRUE(loader.feed(buffer.data() + i, 1));
		// Содержимое очередного снятого кадра
		vector <uint8_t> chunked;
		// Сведения об очередном снятом кадре
		abc::chunk_t chunk;
		/**
		 * Выполняем вычитывание всех кадров, какие набрались подачей
		 */
		while(loader.next(chunked, chunk)){
			// Выполняем увеличение количества снятых кадров
			count++;
			// Выполняем внесение содержимого снятого кадра
			payload.insert(payload.end(), chunked.begin(), chunked.end());
		}
		/**
		 * Выполняем проверку того, что недостача октетов отвечена именно недостачей,
		 * а не отказом разбора: иначе поточная подача сорвалась бы на первом же кадре
		 */
		ASSERT_TRUE((loader.error() == abc::error_t::NONE) ||
		 (loader.error() == abc::error_t::TRUNCATED_HEADER) ||
		 (loader.error() == abc::error_t::TRUNCATED_CHUNK))
			<< "код отказа: " << abc::message(loader.error()) << " на октете " << i;
	}
	// Выполняем проверку количества снятых кадров
	ASSERT_EQ(count, 4ul);
	// Выполняем проверку содержимого снятых кадров
	ASSERT_EQ(payload, expected);
}
/**
 * @brief Проверка кругового обхода контейнера со сжатием и шифрованием
 *
 */
TEST_F(ContainerFixture, SecuredRoundtrip) {
	// Сборщик контейнера
	abc::assembler_t assembler;
	// Выполняем установку модуля сжатия сборщику контейнера
	assembler.compressor(this->_compressor.get());
	// Выполняем установку модуля шифрования сборщику контейнера
	assembler.crypto(this->_crypto.get());
	// Получаем настройки укладки кадра
	abc::packer_t::settings_t packing = assembler.packer().settings();
	// Выполняем установку признака шифрования содержимого кадра
	packing.encrypt = true;
	// Выполняем установку настроек укладки кадра
	assembler.packer().settings(packing);
	// Укладываемое содержимое записи
	string text;
	/**
	 * Выполняем сборку хорошо сжимаемого содержимого записи
	 */
	for(size_t i = 0; i < 64; i++)
		// Выполняем добавление очередного повторения
		text.append("повторяющийся текст, какой сожмётся отменно; ");
	// Выполняем сборку записи из собранного содержимого
	const vector <uint8_t> item = record(text);
	// Выполняем внесение записи в собираемый контейнер
	ASSERT_TRUE(assembler.append(item.data(), item.size(), abc::payload_t::TEXT))
		<< "код отказа: " << abc::message(assembler.error());
	// Буфер собранного контейнера
	vector <uint8_t> buffer;
	// Выполняем завершение сборки контейнера
	ASSERT_TRUE(assembler.complete(buffer)) << "код отказа: " << abc::message(assembler.error());
	/**
	 * Выполняем проверку того, что собранный контейнер вышел меньше записи:
	 * без сжатия он был бы больше её на заголовки
	 */
	ASSERT_LT(buffer.size(), item.size());
	// Сниматель контейнера
	abc::loader_t loader;
	// Выполняем установку модуля сжатия снимателю контейнера
	loader.compressor(this->_compressor.get());
	// Выполняем установку модуля шифрования снимателю контейнера
	loader.crypto(this->_crypto.get());
	// Выполняем подачу собранного контейнера снимателю
	ASSERT_TRUE(loader.feed(buffer.data(), buffer.size()));
	// Количество снятых кадров
	size_t count = 0;
	// Выполняем вычитывание содержимого всех кадров контейнера
	const vector <uint8_t> payload = drain(loader, count);
	// Выполняем проверку объявления сжатости тела контейнера
	ASSERT_TRUE(loader.header().is(abc::flag_t::COMPRESSED));
	// Выполняем проверку объявления зашифрованности тела контейнера
	ASSERT_TRUE(loader.header().is(abc::flag_t::ENCRYPTED));
	// Выполняем проверку количества снятых кадров
	ASSERT_EQ(count, 1ul);
	// Выполняем проверку снятого содержимого
	ASSERT_EQ(payload, item);
}
/**
 * @brief Проверка сохранности накопленного при отказе укладки
 *
 * @details Решение: отказ укладки накопленного не сбрасывает. Причина отказа может быть
 *          устранена, и следующая попытка обязана пройти по тем же данным
 *
 */
TEST_F(ContainerFixture, FailureKeepsPending) {
	// Сборщик контейнера
	abc::assembler_t assembler;
	// Получаем настройки укладки кадра
	abc::packer_t::settings_t packing = assembler.packer().settings();
	// Выполняем установку признака шифрования содержимого кадра
	packing.encrypt = true;
	/**
	 * Выполняем установку настроек укладки кадра, не отдав модуля шифрования:
	 * шифровать нечем, и укладка кадра обязана ответить отказом
	 */
	assembler.packer().settings(packing);
	// Выполняем сборку записи
	const vector <uint8_t> item = record("накопленная запись");
	// Выполняем внесение записи в собираемый контейнер
	ASSERT_TRUE(assembler.append(item.data(), item.size(), abc::payload_t::TEXT))
		<< "код отказа: " << abc::message(assembler.error());
	// Выполняем проверку отказа укладки накопленного кадром
	ASSERT_FALSE(assembler.flush());
	// Выполняем проверку кода отказа укладки кадра
	ASSERT_EQ(assembler.error(), abc::error_t::ENCRYPTION_FAILED);
	// Выполняем проверку того, что накопленное отказом не сброшено
	ASSERT_EQ(assembler.pending(), item.size());
	// Выполняем установку модуля шифрования сборщику контейнера
	assembler.crypto(this->_crypto.get());
	// Буфер собранного контейнера
	vector <uint8_t> buffer;
	/**
	 * Выполняем завершение сборки контейнера: причина отказа устранена, и
	 * накопленное обязано лечь кадром без потерь
	 */
	ASSERT_TRUE(assembler.complete(buffer)) << "код отказа: " << abc::message(assembler.error());
	// Сниматель контейнера
	abc::loader_t loader;
	// Выполняем установку модуля шифрования снимателю контейнера
	loader.crypto(this->_crypto.get());
	// Выполняем подачу собранного контейнера снимателю
	ASSERT_TRUE(loader.feed(buffer.data(), buffer.size()));
	// Количество снятых кадров
	size_t count = 0;
	// Выполняем вычитывание содержимого всех кадров контейнера
	const vector <uint8_t> payload = drain(loader, count);
	// Выполняем проверку количества снятых кадров
	ASSERT_EQ(count, 1ul);
	// Выполняем проверку снятого содержимого
	ASSERT_EQ(payload, item);
}
/**
 * @brief Проверка остановки снятия по объявленной заголовком длине тела
 *
 * @details За телом лягут оглавление и подпись, и снятие обязано остановиться по
 *          объявленной длине тела, а не по концу поданных октетов: иначе оглавление
 *          пошло бы в разбор кадром
 *
 */
TEST_F(ContainerFixture, BodyLengthStopsTaking) {
	// Сборщик контейнера
	abc::assembler_t assembler;
	// Выполняем сборку записи
	const vector <uint8_t> item = record("запись тела");
	// Выполняем внесение записи в собираемый контейнер
	ASSERT_TRUE(assembler.append(item.data(), item.size(), abc::payload_t::TEXT))
		<< "код отказа: " << abc::message(assembler.error());
	// Буфер собранного контейнера
	vector <uint8_t> buffer;
	// Выполняем завершение сборки контейнера
	ASSERT_TRUE(assembler.complete(buffer)) << "код отказа: " << abc::message(assembler.error());
	// Октеты, положенные за телом контейнера видом оглавления
	const vector <uint8_t> trailer(64, 0xA5);
	// Выполняем добавление октетов за телом собранного контейнера
	buffer.insert(buffer.end(), trailer.begin(), trailer.end());
	// Сниматель контейнера
	abc::loader_t loader;
	// Выполняем подачу собранного контейнера снимателю
	ASSERT_TRUE(loader.feed(buffer.data(), buffer.size()));
	// Количество снятых кадров
	size_t count = 0;
	// Выполняем вычитывание содержимого всех кадров контейнера
	const vector <uint8_t> payload = drain(loader, count);
	// Выполняем проверку того, что снят один кадр, а октеты за телом в разбор не пошли
	ASSERT_EQ(count, 1ul);
	// Выполняем проверку того, что снятие остановлено без отказа разбора
	ASSERT_EQ(loader.error(), abc::error_t::NONE);
	// Выполняем проверку снятого содержимого
	ASSERT_EQ(payload, item);
}
/**
 * @brief Проверка отказа снятия чужих октетов
 *
 */
TEST_F(ContainerFixture, ForeignOctets) {
	// Сниматель контейнера
	abc::loader_t loader;
	// Чужие октеты, поданные снимателю контейнера
	const string foreign = "это вовсе не контейнер, а обыкновенный текст, длиною поболее заголовка опознания";
	// Выполняем подачу чужих октетов снимателю
	ASSERT_TRUE(loader.feed(foreign.data(), foreign.size()));
	// Содержимое очередного снятого кадра
	vector <uint8_t> payload;
	// Сведения об очередном снятом кадре
	abc::chunk_t chunk;
	// Выполняем проверку отказа снятия чужих октетов
	ASSERT_FALSE(loader.next(payload, chunk));
	// Выполняем проверку кода отказа снятия чужих октетов
	ASSERT_EQ(loader.error(), abc::error_t::INVALID_MAGIC);
	// Выполняем проверку того, что заголовок опознания снятым не объявлен
	ASSERT_FALSE(loader.ready());
}
/**
 * @brief Проверка работы контейнера без сжатия и шифрования вовсе
 *
 * @details Решение: сжатие и шифрование суть настройки, а не обязательная часть работы.
 *          Контейнер, собранный без обоих модулей, обязан и собираться, и читаться, и
 *          выбираться по номеру - модулей ему не отдано вовсе
 *
 */
TEST_F(ContainerFixture, ModulesAreOptional) {
	// Сборщик контейнера, какому не отдано ни сжатия, ни шифрования
	abc::assembler_t assembler;
	// Получаем настройки сборки контейнера
	abc::assembler_t::settings_t settings = assembler.settings();
	// Выполняем установку порога накопления, дающего несколько кадров
	settings.block = 32;
	// Выполняем установку настроек сборки контейнера
	assembler.settings(settings);
	// Внесённые в контейнер записи
	vector <vector <uint8_t>> records;
	/**
	 * Выполняем внесение записей в собираемый контейнер
	 */
	for(size_t i = 0; i < 6; i++){
		// Выполняем сборку очередной записи
		const vector <uint8_t> item = record(string{"запись без сжатия и шифрования "} + to_string(i));
		// Выполняем внесение очередной записи в собираемый контейнер
		ASSERT_TRUE(assembler.append(item.data(), item.size(), abc::payload_t::TEXT))
			<< "код отказа: " << abc::message(assembler.error());
		// Выполняем накопление внесённой записи
		records.push_back(item);
	}
	// Буфер собранного контейнера
	vector <uint8_t> buffer;
	// Выполняем завершение сборки контейнера
	ASSERT_TRUE(assembler.complete(buffer)) << "код отказа: " << abc::message(assembler.error());
	// Сниматель контейнера, какому не отдано ни сжатия, ни шифрования
	abc::loader_t loader;
	// Выполняем подачу собранного контейнера снимателю
	ASSERT_TRUE(loader.feed(buffer.data(), buffer.size()));
	// Количество снятых кадров
	size_t count = 0;
	// Выполняем вычитывание содержимого всех кадров контейнера
	const vector <uint8_t> payload = drain(loader, count);
	// Выполняем проверку того, что сжатие контейнером не объявлено
	ASSERT_FALSE(loader.header().is(abc::flag_t::COMPRESSED));
	// Выполняем проверку того, что шифрование контейнером не объявлено
	ASSERT_FALSE(loader.header().is(abc::flag_t::ENCRYPTED));
	// Собираемое ожидаемое содержимое кадров контейнера
	vector <uint8_t> expected;
	/**
	 * Выполняем перебор всех внесённых записей
	 */
	for(const vector <uint8_t> & item : records)
		// Выполняем накопление ожидаемого содержимого кадров
		expected.insert(expected.end(), item.begin(), item.end());
	// Выполняем проверку содержимого снятых кадров
	ASSERT_EQ(payload, expected);
	// Выборщик записей контейнера, какому не отдано ни сжатия, ни шифрования
	abc::fetcher_t fetcher;
	// Выполняем открытие контейнера отданной работой чтения
	ASSERT_TRUE(fetcher.open([&buffer](const uint64_t offset, const size_t size, vector <uint8_t> & result) noexcept -> bool {
		// Если затребованные октеты за концом контейнера
		if((offset + size) > static_cast <uint64_t> (buffer.size()))
			// Выводим признак неудачного чтения октетов
			return false;
		// Выполняем выдачу затребованных октетов
		result.assign(buffer.begin() + static_cast <ptrdiff_t> (offset),
		 buffer.begin() + static_cast <ptrdiff_t> (offset + size));
		// Выводим признак успешного чтения октетов
		return true;
	})) << "код отказа: " << abc::message(fetcher.error());
	// Буфер выбранной записи контейнера
	vector <uint8_t> picked;
	// Выполняем выборку последней записи контейнера
	ASSERT_TRUE(fetcher.record(records.size() - 1, picked)) << "код отказа: " << abc::message(fetcher.error());
	// Выполняем проверку выбранной записи контейнера
	ASSERT_EQ(picked, records.back());
}
/**
 * @brief Проверка отказа снятия кадра, объявившего длину за телом контейнера
 *
 * @details Длина кадра сличается снимателем кадра лишь с поданными октетами, а тело
 *          контейнера кончается ранее их: за телом лежат оглавление и подпись. Кадр,
 *          объявивший длину сверх тела, вобрал бы оглавление содержимым записей, и
 *          потребитель принял бы его за содержимое контейнера
 *
 */
TEST_F(ContainerFixture, ChunkBeyondBody) {
	// Сборщик контейнера
	abc::assembler_t assembler;
	// Выполняем сборку записи
	const vector <uint8_t> item = record("запись тела контейнера");
	// Выполняем внесение записи в собираемый контейнер
	ASSERT_TRUE(assembler.append(item.data(), item.size(), abc::payload_t::TEXT))
		<< "код отказа: " << abc::message(assembler.error());
	// Буфер собранного контейнера
	vector <uint8_t> pristine;
	// Выполняем завершение сборки контейнера
	ASSERT_TRUE(assembler.complete(pristine)) << "код отказа: " << abc::message(assembler.error());
	// Снятый заголовок опознания контейнера
	abc::header_t header;
	// Код отказа снятия заголовка
	abc::error_t error = abc::error_t::NONE;
	// Выполняем снятие заголовка опознания контейнера
	ASSERT_TRUE(header.unpack(pristine.data(), pristine.size(), error))
		<< "код отказа: " << abc::message(error);
	/**
	 * Выполняем проверку того, что за телом контейнера лежат октеты оглавления:
	 * без них кадру нечего было бы вобрать, и проверка прошла бы вхолостую
	 */
	ASSERT_GT(pristine.size(), abc::HEADER_LENGTH + static_cast <size_t> (header.length));
	// Выполняем получение количества октетов, лежащих за телом контейнера
	const size_t trailer = pristine.size() - (abc::HEADER_LENGTH + static_cast <size_t> (header.length));
	// Выполняем проверку того, что тело содержит единый кадр
	ASSERT_EQ(static_cast <size_t> (header.length), abc::CHUNK_HEADER + (item.size()));
	// Октеты правимой записи контейнера
	vector <uint8_t> damaged = pristine;
	/**
	 * Выполняем удлинение объявленной длины единственного кадра тела на октеты,
	 * лежащие за телом контейнера
	 */
	{
		// Выполняем получение объявленной длины содержимого кадра
		const uint32_t length = static_cast <uint32_t> (item.size()) + static_cast <uint32_t> (trailer);
		/**
		 * Выполняем перебор всех октетов поля длины содержимого кадра
		 */
		for(size_t i = 0; i < 4; i++)
			// Выполняем укладку очередного октета поля
			damaged.at(abc::HEADER_LENGTH + 4 + i) = static_cast <uint8_t> ((length >> (i * 8)) & 0xFF);
		/**
		 * Выполняем удлинение объявленной длины исходного содержимого кадра: без
		 * этого кадр отвечался бы отказом опознания по расхождению длин
		 */
		for(size_t i = 0; i < 4; i++)
			// Выполняем укладку очередного октета поля
			damaged.at(abc::HEADER_LENGTH + 8 + i) = static_cast <uint8_t> ((length >> (i * 8)) & 0xFF);
		/**
		 * Выполняем обновление контрольной суммы правленого кадра
		 *
		 * @note Кадр несёт контрольную сумму, и сличается она ПРЕЖДЕ толкования длин его.
		 *       Проверка эта поверяет длину, за тело выходящую, а не сумму, оттого правка
		 *       обязана сумму обновить - иначе отказ придёт по сумме
		 *
		 * @note Сумма вырабатывается по ДЕЙСТВИТЕЛЬНОМУ размеру кадра на носителе, а не по
		 *       ДЕЙСТВИТЕЛЬНОМУ: снятие сличает сумму по объявленной длине, и вырабатывать
		 *       её приходится по ней же, иначе отказ придёт по сумме, а не по границе тела
		 *
		 */
		abc::fixed(damaged.data() + abc::HEADER_LENGTH + abc::CHUNK_DIGEST,
		 abc::digest(damaged.data() + abc::HEADER_LENGTH,
		  abc::CHUNK_HEADER + static_cast <size_t> (length)), 8);
	}
	// Сниматель контейнера
	abc::loader_t loader;
	// Выполняем подачу правленого контейнера снимателю
	ASSERT_TRUE(loader.feed(damaged.data(), damaged.size()));
	// Содержимое снятого кадра
	vector <uint8_t> payload;
	// Сведения о снятом кадре
	abc::chunk_t chunk;
	// Выполняем проверку отказа снятия кадра, объявившего длину за телом
	ASSERT_FALSE(loader.next(payload, chunk))
		<< "кадр вобрал октеты за телом контейнера, снято " << payload.size() << " при теле " << header.length;
	// Выполняем проверку кода отказа снятия кадра
	ASSERT_EQ(loader.error(), abc::error_t::INVALID_CHUNK);
	/**
	 * Выполняем проверку того, что нетронутый контейнер снимается по-прежнему
	 */
	{
		// Сниматель контейнера
		abc::loader_t loader;
		// Выполняем подачу нетронутого контейнера снимателю
		ASSERT_TRUE(loader.feed(pristine.data(), pristine.size()));
		// Количество снятых кадров
		size_t count = 0;
		// Выполняем вычитывание содержимого всех кадров контейнера
		const vector <uint8_t> payload = drain(loader, count);
		// Выполняем проверку количества снятых кадров
		ASSERT_EQ(count, 1ul);
		// Выполняем проверку снятого содержимого
		ASSERT_EQ(payload, item);
	}
}
/**
 * @brief Проверка отказа внесения записи, не вмещающейся в строку оглавления
 *
 * @details Смещение и длина записи ложатся в оглавление разрядностью 32, и приведение
 *          к ней усекает молча: строка указала бы не туда, а контейнер вышел бы с виду
 *          годным. Сторож стоит до накопления поданного, потому и доказывается он
 *          нетронутым отображением памяти: ни единой страницы оно не занимает
 *
 * @note Проверка эта запрашивает у системы 4 ГБ памяти отображением, но не касается
 *       его ни разу. Занятой памяти отсюда не прибывает: страницы заводятся при
 *       первом обращении, а отказ обязан прийти прежде всякого обращения
 *
 */
TEST_F(ContainerFixture, RecordBeyondEntryField) {
	/**
	 * Если разрядность размера системы полю строки оглавления не шире, усечению
	 * взяться неоткуда: сторож на такой сборке недостижим по устройству
	 */
	if(numeric_limits <size_t>::max() <= static_cast <size_t> (numeric_limits <uint32_t>::max())){
		// Выводим сообщение о недостижимости сторожа на этой сборке
		GTEST_SKIP() << "разрядность размера системы не шире поля строки оглавления";
		// Выходим из проверки
		return;
	}
	// Размер запрашиваемого отображения памяти
	const size_t size = (static_cast <size_t> (numeric_limits <uint32_t>::max()) + 1);
	/**
	 * Выполняем запрос отображения памяти у системы
	 *
	 * @note Средства разные, а требуемое одно: участок памяти свыше четырёх гигабайт,
	 *       доступный на чтение. У POSIX это безымянное отображение, заполняемое
	 *       нулями лениво; у MS Windows - VirtualAlloc, и плата за него берётся из
	 *       общего счёта памяти системы, оттого отказ там вероятнее. Отказ и там и
	 *       там ведёт к пропуску проверки, заведённому ниже
	 *
	 */
	#if !defined(_WIN32) && !defined(_WIN64)
		/**
		 * Выполняем поднятие мягкого предела памяти данных до жёсткого
		 *
		 * @details Отображение отвергается ПРЕДЕЛОМ, а не машиной: у OpenBSD 7.7 мягкий
		 *          предел данных стоит в 1.5 ГБ при жёстком в 128 ГБ и семнадцати
		 *          гигабайтах памяти, и проверка пропускалась там, НИЧЕГО НЕ ПОВЕРЯЯ.
		 *          Установлено щупом 31.08.2026: до поднятия отображение отвергается,
		 *          после - даётся, и хвост его читается
		 *
		 * @note Поднятие идёт до ЖЁСТКОГО предела, а не до желаемого размера: жёсткий есть
		 *       то, что позволено без прав надзирателя, и запрос свыше него был бы отвечен
		 *       отказом целиком. Отказ поднятия безвреден - следом идёт отображение, и
		 *       пропуск по его отказу остаётся на месте
		 *
		 * @note Правка предела живёт до конца процесса, а влияет на прочие проверки лишь
		 *       послаблением: предел поднимается, а не опускается
		 *
		 */
		{
			// Пределы памяти данных, отведённые процессу
			struct rlimit limits;
			/**
			 * Если пределы памяти данных получены и мягкий уступает жёсткому
			 */
			if((::getrlimit(RLIMIT_DATA, &limits) == 0) && (limits.rlim_cur < limits.rlim_max)){
				// Выполняем поднятие мягкого предела до жёсткого
				limits.rlim_cur = limits.rlim_max;
				// Выполняем установку поднятого предела памяти данных
				static_cast <void> (::setrlimit(RLIMIT_DATA, &limits));
			}
		}
		// Запрашиваем у системы анонимное отображение памяти свыше четырёх гигабайт
		void * buffer = ::mmap(nullptr, size, PROT_READ, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	/**
	 * Для операционной системы MS Windows
	 */
	#else
		// Запрашиваем у системы резервированный участок памяти свыше четырёх гигабайт через VirtualAlloc
		void * buffer = ::VirtualAlloc(nullptr, size, MEM_RESERVE | MEM_COMMIT, PAGE_READONLY);
		// Приводим признак отказа к общему для систем виду
		if(buffer == nullptr)
			// Отмечаем отказ выдачи участка памяти
			buffer = MAP_FAILED;
	#endif
	/**
	 * Если отображения памяти система не дала, проверить сторожа нечем
	 */
	if(buffer == MAP_FAILED){
		// Выводим сообщение об отказе системы в отображении памяти
		GTEST_SKIP() << "система не дала отображения памяти размером " << size << " октетов";
		// Выходим из проверки
		return;
	}
	// Сборщик контейнера
	abc::assembler_t assembler;
	// Выполняем проверку отказа внесения записи, не вмещающейся в строку оглавления
	const bool appended = assembler.append(buffer, size, abc::payload_t::BINARY);
	// Код отказа внесения записи
	const abc::error_t error = assembler.error();
	// Количество уложенных записей
	const uint64_t records = assembler.records();
	// Размер накопленных записей
	const size_t pending = assembler.pending();
	/**
	 * Выполняем возврат отображения памяти системе
	 */
	#if !defined(_WIN32) && !defined(_WIN64)
		::munmap(buffer, size);
	/**
	 * Для операционной системы MS Windows
	 */
	#else
		::VirtualFree(buffer, 0, MEM_RELEASE);
	#endif
	// Выполняем проверку отказа внесения записи
	ASSERT_FALSE(appended) << "запись длиною " << size << " внесена усечённою";
	// Выполняем проверку кода отказа внесения записи
	ASSERT_EQ(error, abc::error_t::INVALID_LENGTH);
	// Выполняем проверку того, что отказ ничего не накопил
	ASSERT_EQ(pending, 0ul);
	// Выполняем проверку того, что отказ записи не засчитал
	ASSERT_EQ(records, 0u);
}
/**
 * @brief Проверка того, что отказы контейнера доходят до журнала фреймворка
 *
 * @details Сторож этот равняется на `CodecAbcReader.FailureReachesLogger`, но берёт
 *          пути, чтецом не покрытые вовсе: отказ снимателя, отказ выборщика и отказ
 *          поверки подписи - свободной функции, своего кода отказа не имеющей.
 *          Отдельно поверяется, что отказ, ПРИНЯТЫЙ от нижнего слоя, записи не двоит
 *
 */
/**
 * @brief Проверка отказов поверки подписи на порченом устройстве контейнера
 *
 * @details Поверка подписи ходит по октетам контейнера, доверяя объявленным в них длинам,
 *          и объявления эти приходят от того, кто контейнер подал. Проверяется, что
 *          порча устройства отвечается ОТКАЗОМ С НАЗВАННОЙ ПРИЧИНОЙ, а не выходом за
 *          поданные октеты: заголовок несёт свою контрольную сумму и потому пересобирается
 *          заново на всякой порче, иначе отказ приходил бы по сумме, не доходя до разбора
 *
 */
TEST_F(ContainerFixture, VerifyRefusesBrokenLayout) {
	// Выполняем заведение ключа владельца контейнера
	ASSERT_TRUE(this->_crypto->generateKey("владелец", crypto_t::signature_t::ED25519));
	// Сборщик контейнера
	abc::assembler_t assembler;
	// Выполняем объявление подписи собираемого контейнера
	assembler.sign(this->_crypto.get(), "владелец");
	// Выполняем сборку записи для проверок
	const vector <uint8_t> item = record("подписанное содержимое контейнера");
	// Выполняем внесение записи в собираемый контейнер
	ASSERT_TRUE(assembler.append(item.data(), item.size(), abc::payload_t::TEXT))
		<< "код отказа: " << abc::message(assembler.error());
	// Буфер собранного контейнера
	vector <uint8_t> origin;
	// Выполняем завершение сборки контейнера
	ASSERT_TRUE(assembler.complete(origin)) << "код отказа: " << abc::message(assembler.error());
	// Код отказа поверки подписи владельца
	abc::error_t error = abc::error_t::NONE;
	// Выполняем проверку того, что подпись собранного контейнера сходится
	ASSERT_TRUE(abc::verify(* this->_crypto, "владелец", origin.data(), origin.size(), error))
		<< "код отказа: " << abc::message(error);
	// Заголовок опознания собранного контейнера
	abc::header_t header;
	// Выполняем снятие заголовка опознания собранного контейнера
	ASSERT_TRUE(header.unpack(origin.data(), origin.size(), error)) << "код отказа: " << abc::message(error);
	/**
	 * Выполняем проверку того, что место подписи заголовком объявлено.
	 *
	 * Сличается оно с ДЛИНОЙ ЗАГОЛОВКА, а не с нулём: ноль годится признаком
	 * отсутствия подписи по доводу «заголовок занимает первые `HEADER_LENGTH`
	 * октетов, и меньшим смещение быть не может», и поверять надобно сам довод.
	 * Сличение с нулём переживает подпись, объявленную внутри заголовка
	 */
	ASSERT_GE(header.signature, static_cast <uint64_t> (abc::HEADER_LENGTH));
	/**
	 * Выполняем проверку отказа поверки на пустых октетах
	 */
	{
		// Выполняем проверку отказа поверки подписи на пустых октетах
		ASSERT_FALSE(abc::verify(* this->_crypto, "владелец", nullptr, 0, error));
		// Выполняем проверку кода отказа поверки подписи
		ASSERT_EQ(error, abc::error_t::INTERNAL);
	}
	/**
	 * Выполняем проверку отказа поверки при месте подписи за поданными октетами
	 */
	{
		// Буфер порченого контейнера
		vector <uint8_t> broken = origin;
		// Заголовок порченого контейнера
		abc::header_t spiked = header;
		// Выполняем увод места подписи за поданные октеты
		spiked.signature = static_cast <uint64_t> (broken.size());
		// Буфер пересобранного заголовка порченого контейнера
		vector <uint8_t> record;
		// Выполняем пересборку заголовка с новой контрольной суммой
		spiked.pack(record);
		// Выполняем укладку пересобранного заголовка в порченый контейнер
		::memcpy(broken.data(), record.data(), record.size());
		// Выполняем проверку отказа поверки подписи порченого контейнера
		ASSERT_FALSE(abc::verify(* this->_crypto, "владелец", broken.data(), broken.size(), error));
		// Выполняем проверку кода отказа поверки подписи
		ASSERT_EQ(error, abc::error_t::TRUNCATED_SIGNATURE);
	}
	/**
	 * Выполняем проверку отказа поверки при усечении октетов на заголовке кадра подписи
	 */
	{
		// Буфер усечённого контейнера
		vector <uint8_t> cut = origin;
		// Выполняем усечение октетов посреди заголовка кадра записи подписи
		cut.resize(static_cast <size_t> (header.signature) + (abc::CHUNK_HEADER / 2));
		// Выполняем проверку отказа поверки подписи усечённого контейнера
		ASSERT_FALSE(abc::verify(* this->_crypto, "владелец", cut.data(), cut.size(), error));
		// Выполняем проверку кода отказа поверки подписи
		ASSERT_EQ(error, abc::error_t::TRUNCATED_SIGNATURE);
	}
	/**
	 * Выполняем проверку отказа поверки при длине кадра, уходящей за подпись
	 */
	{
		// Буфер порченого контейнера
		vector <uint8_t> broken = origin;
		/**
		 * Выполняем увод объявленной длины первого кадра тела за место подписи
		 *
		 * @note Контрольная сумма кадра здесь не пересобирается намеренно: поверка подписи
		 *       ходит по кадрам как по октетам и сумм их не сличает вовсе, - потому отказ
		 *       обязан прийти именно по устройству, а не по сумме
		 *
		 */
		for(uint8_t i = 0; i < 4; i++)
			// Выполняем укладку очередного октета объявленной длины кадра
			broken.at(abc::HEADER_LENGTH + 4 + i) = 0xFF;
		// Выполняем проверку отказа поверки подписи порченого контейнера
		ASSERT_FALSE(abc::verify(* this->_crypto, "владелец", broken.data(), broken.size(), error));
		// Выполняем проверку кода отказа поверки подписи
		ASSERT_EQ(error, abc::error_t::TRUNCATED_CHUNK);
	}
	/**
	 * Выполняем проверку отказа поверки при месте подписи посреди заголовка кадра
	 */
	{
		// Буфер порченого контейнера
		vector <uint8_t> broken = origin;
		// Заголовок порченого контейнера
		abc::header_t spiked = header;
		// Выполняем сдвиг места подписи внутрь заголовка первого кадра тела
		spiked.signature = (abc::HEADER_LENGTH + (abc::CHUNK_HEADER / 2));
		// Буфер пересобранного заголовка порченого контейнера
		vector <uint8_t> record;
		// Выполняем пересборку заголовка с новой контрольной суммой
		spiked.pack(record);
		// Выполняем укладку пересобранного заголовка в порченый контейнер
		::memcpy(broken.data(), record.data(), record.size());
		// Выполняем проверку отказа поверки подписи порченого контейнера
		ASSERT_FALSE(abc::verify(* this->_crypto, "владелец", broken.data(), broken.size(), error));
		// Выполняем проверку кода отказа поверки подписи
		ASSERT_EQ(error, abc::error_t::TRUNCATED_CHUNK);
	}
}
// Проверка того, что отказы снятия контейнера и поверки подписи доносятся журналу
TEST_F(ContainerFixture, FailuresReachLogger) {
	// Накопленные записи журнала
	vector <string> records;
	// Выполняем разрешение вывода записей в функцию обратного вызова
	awh::log::mode({awh::log::mode_t::DEFERRED});
	// Выполняем разрешение вывода всех видов записей
	awh::log::level(awh::log::level_t::ALL);
	// Выполняем подписку на получение записей журнала
	awh::log::subscribe([&records](const awh::log::flag_t flag, string_view text) noexcept -> void {
		// Выполняем накопление полученной записи журнала
		records.push_back(string(text));
		// Снимаем неиспользуемый вид записи
		(void) flag;
	});
	/**
	 * Выполняем проверку донесения об отказе снятия чужих октетов
	 */
	{
		// Сниматель контейнера с журналом проверки
		abc::loader_t loader;
		// Чужие октеты, поданные снимателю контейнера
		const string foreign = "это вовсе не контейнер, а обыкновенный текст, длиною поболее заголовка опознания";
		// Выполняем подачу чужих октетов снимателю
		ASSERT_TRUE(loader.feed(foreign.data(), foreign.size()));
		// Содержимое очередного снятого кадра
		vector <uint8_t> payload;
		// Сведения об очередном снятом кадре
		abc::chunk_t chunk;
		// Выполняем проверку отказа снятия чужих октетов
		ASSERT_FALSE(loader.next(payload, chunk));
		// Выполняем проверку того, что отказ дошёл до журнала
		ASSERT_FALSE(records.empty()) << "отказ снятия до журнала не дошёл";
		/**
		 * Выполняем проверку того, что запись ровно одна и несёт текст отказа.
		 *
		 * Счёт здесь существен: сброс кода отказа воронкою идти НЕ вправе, а идя,
		 * он оставлял бы запись «no error» на всякий успешный вызов. Дефект этот
		 * был заведён мною и пойман именно счётом
		 */
		ASSERT_EQ(records.size(), 1ul) << "записей журнала не одна, первая: " << records.front();
		// Выполняем проверку того, что запись несёт текст отказа
		ASSERT_NE(records.front().find(abc::message(loader.error())), string::npos)
			<< "запись журнала не несёт текста отказа: " << records.front();
	}
	/**
	 * Выполняем проверку донесения об отказе поверки подписи
	 */
	{
		// Выполняем очистку накопленных записей журнала
		records.clear();
		// Код отказа поверки подписи
		abc::error_t error = abc::error_t::NONE;
		// Октеты, контейнером не являющиеся вовсе
		const string foreign = "ни заголовка, ни подписи";
		// Выполняем проверку отказа поверки подписи
		ASSERT_FALSE(abc::verify(* this->_crypto, "владелец", foreign.data(), foreign.size(), error));
		// Выполняем проверку того, что отказ дошёл до журнала
		ASSERT_FALSE(records.empty()) << "отказ поверки подписи до журнала не дошёл";
		// Выполняем проверку того, что запись несёт текст отказа
		ASSERT_NE(records.front().find(abc::message(error)), string::npos)
			<< "запись журнала не несёт текста отказа: " << records.front();
	}
	/**
	 * Выполняем проверку того, что успешная работа записей не оставляет.
	 *
	 * Без этой половины сторож прошёл бы и при донесении обо всяком событии подряд:
	 * журнал заполнялся бы работою, а не отказами, и толку от него не стало бы
	 */
	{
		// Выполняем очистку накопленных записей журнала
		records.clear();
		// Сборщик контейнера с журналом проверки
		abc::assembler_t assembler;
		// Выполняем сборку записи
		const vector <uint8_t> item = record("запись без отказов");
		// Выполняем внесение записи в собираемый контейнер
		ASSERT_TRUE(assembler.append(item.data(), item.size(), abc::payload_t::TEXT));
		// Буфер собранного контейнера
		vector <uint8_t> buffer;
		// Выполняем завершение сборки контейнера
		ASSERT_TRUE(assembler.complete(buffer));
		// Сниматель контейнера с журналом проверки
		abc::loader_t loader;
		// Выполняем подачу собранного контейнера снимателю
		ASSERT_TRUE(loader.feed(buffer.data(), buffer.size()));
		// Количество снятых кадров
		size_t count = 0;
		// Выполняем вычитывание содержимого всех кадров контейнера
		const vector <uint8_t> payload = drain(loader, count);
		// Выполняем проверку снятого содержимого
		ASSERT_EQ(payload, item);
		// Выполняем проверку того, что записей журнала не появилось
		ASSERT_TRUE(records.empty()) << "успешная работа оставила запись: " << records.front();
	}
}

/**
 * @brief Проверка того, что оглавление и подпись лежат ЗА телом контейнера
 *
 * @details Заголовок объявляет длину тела, смещение оглавления и смещение подписи
 *          тремя ОТДЕЛЬНЫМИ полями, и связь их нигде не поверяется при снятии.
 *          Связь эта не свободна: довод поля `index` гласит «оглавление лежит ЗА
 *          телом», а выборка записи (`Fetcher::open`) на нём и стоит - длину кадра
 *          оглавления она поверяет полем `extent` заголовка, полагая, что кадр по
 *          смещению `index` и есть кадр оглавления. Проверка эта закрепляет довод
 *          на СБОРЩИКЕ: смещения обязаны сходиться в единую раскладку
 *
 * @note Сличение ведётся с выведенными смещениями, а не с числами: числа сложились
 *       бы из тех же полей и совпали бы при любой их порче
 *
 */
TEST_F(ContainerFixture, LayoutOffsetsFollowBody) {
	/**
	 * @brief Функция поверки раскладки собранного контейнера
	 *
	 * @param buffer октеты собранного контейнера
	 * @param signed_ признак подписанного контейнера
	 *
	 */
	const auto examine = [](const vector <uint8_t> & buffer, const bool signed_) noexcept -> void {
		// Заголовок опознания собранного контейнера
		abc::header_t header;
		// Код отказа снятия заголовка опознания
		abc::error_t error = abc::error_t::NONE;
		// Выполняем снятие заголовка опознания собранного контейнера
		ASSERT_TRUE(header.unpack(buffer.data(), buffer.size(), error))
			<< "код отказа: " << abc::message(error);
		/**
		 * Выполняем проверку того, что оглавление лежит СРАЗУ за телом контейнера
		 */
		ASSERT_EQ(header.index, static_cast <uint64_t> (abc::HEADER_LENGTH) + header.length)
			<< "оглавление легло не за телом контейнера";
		/**
		 * Выполняем проверку того, что кадр оглавления умещается в собранных октетах.
		 *
		 * Длина кадра складывается из заголовка кадра и объявленной заголовком
		 * контейнера длины содержимого его
		 */
		ASSERT_LE(header.index + static_cast <uint64_t> (abc::CHUNK_HEADER) +
		 static_cast <uint64_t> (header.extent), static_cast <uint64_t> (buffer.size()))
			<< "кадр оглавления вышел за собранные октеты";
		/**
		 * Если контейнер подписан, подпись обязана лечь СРАЗУ за кадром оглавления
		 */
		if(signed_){
			// Выполняем проверку того, что подпись лежит за кадром оглавления
			ASSERT_EQ(header.signature, header.index +
			 static_cast <uint64_t> (abc::CHUNK_HEADER) + static_cast <uint64_t> (header.extent))
				<< "подпись легла не за кадром оглавления";
			// Выполняем проверку того, что запись подписи умещается в собранных октетах
			ASSERT_LT(header.signature, static_cast <uint64_t> (buffer.size()))
				<< "запись подписи вышла за собранные октеты";
		/**
		 * Если контейнер не подписан, смещение подписи обязано быть снято
		 */
		} else {
			// Выполняем проверку того, что смещение подписи снято
			ASSERT_EQ(header.signature, 0u) << "неподписанный контейнер объявил место подписи";
			// Выполняем проверку того, что октеты кончаются кадром оглавления
			ASSERT_EQ(header.index + static_cast <uint64_t> (abc::CHUNK_HEADER) +
			 static_cast <uint64_t> (header.extent), static_cast <uint64_t> (buffer.size()))
				<< "за оглавлением неподписанного контейнера остались октеты";
		}
	};
	/**
	 * Выполняем поверку раскладки контейнера БЕЗ подписи
	 */
	{
		// Сборщик контейнера
		abc::assembler_t assembler;
		// Выполняем объявление сжатия собираемого контейнера
		assembler.compressor(this->_compressor.get());
		/**
		 * Выполняем внесение череды записей в собираемый контейнер
		 */
		for(size_t i = 0; i < 8; i++){
			// Выполняем сборку очередной записи
			const vector <uint8_t> item = record(string{"запись раскладки "} + to_string(i));
			// Выполняем внесение очередной записи в собираемый контейнер
			ASSERT_TRUE(assembler.append(item.data(), item.size(), abc::payload_t::TEXT))
				<< "код отказа: " << abc::message(assembler.error());
		}
		// Буфер собранного контейнера
		vector <uint8_t> buffer;
		// Выполняем завершение сборки контейнера
		ASSERT_TRUE(assembler.complete(buffer)) << "код отказа: " << abc::message(assembler.error());
		// Выполняем поверку раскладки собранного контейнера
		examine(buffer, false);
	}
	/**
	 * Выполняем поверку раскладки ПОДПИСАННОГО контейнера
	 */
	{
		// Выполняем заведение ключа владельца контейнера
		ASSERT_TRUE(this->_crypto->generateKey("владелец", crypto_t::signature_t::ED25519));
		// Сборщик контейнера
		abc::assembler_t assembler;
		// Выполняем объявление подписи собираемого контейнера
		assembler.sign(this->_crypto.get(), "владелец");
		/**
		 * Выполняем внесение череды записей в собираемый контейнер
		 */
		for(size_t i = 0; i < 8; i++){
			// Выполняем сборку очередной записи
			const vector <uint8_t> item = record(string{"подписанная запись раскладки "} + to_string(i));
			// Выполняем внесение очередной записи в собираемый контейнер
			ASSERT_TRUE(assembler.append(item.data(), item.size(), abc::payload_t::TEXT))
				<< "код отказа: " << abc::message(assembler.error());
		}
		// Буфер собранного контейнера
		vector <uint8_t> buffer;
		// Выполняем завершение сборки контейнера
		ASSERT_TRUE(assembler.complete(buffer)) << "код отказа: " << abc::message(assembler.error());
		// Выполняем поверку раскладки собранного контейнера
		examine(buffer, true);
	}
}

/**
 * Возвращаем снятые макросы MS Windows
 */
#include "../../../include/sys/macro/restore.hpp"


/**
 * @brief Проверка отказа внесения пустой записи в собираемый контейнер
 *
 * @details Записи у контейнера отделяются строкою оглавления, а строка о нуле октетов
 *          указывала бы в никуда: пустая запись и не запись вовсе. Отказ этот - решение,
 *          и причина у него своя
 *
 * @note Заведена находкой 05.09.2026, добытой сплошным щупом по местам отказа: обе двери
 *       заслона - указатель в никуда и нулевая длина - не стерёг НИКТО
 *
 */
TEST_F(ContainerFixture, EmptyRecordRefusedByTheAssembler) {
	// Сборщик контейнера
	abc::assembler_t assembler;
	// Собранная запись, годная сама по себе
	const vector <uint8_t> item = record("годная запись");
	// Выполняем проверку отказа внесения записи, поданной пустым указателем
	ASSERT_FALSE(assembler.append(nullptr, item.size(), abc::payload_t::TEXT));
	// Выполняем проверку названной причины отказа
	ASSERT_EQ(assembler.error(), abc::error_t::EMPTY_RECORD) << abc::message(assembler.error());
	// Выполняем проверку отказа внесения записи нулевой длины
	ASSERT_FALSE(assembler.append(item.data(), 0, abc::payload_t::TEXT));
	// Выполняем проверку названной причины отказа
	ASSERT_EQ(assembler.error(), abc::error_t::EMPTY_RECORD) << abc::message(assembler.error());
	/**
	 * Внесение записи годной при том работает: без этой половины проверка прошла бы и у
	 * сборщика, не принимающего ничего вовсе
	 */
	ASSERT_TRUE(assembler.append(item.data(), item.size(), abc::payload_t::TEXT))
	 << abc::message(assembler.error());
	// Выполняем проверку того, что отказа по внесении годной записи не объявлено
	ASSERT_EQ(assembler.error(), abc::error_t::NONE) << abc::message(assembler.error());
}

/**
 * @brief Проверка отказа подачи октетов, переданных пустым указателем
 *
 * @details Октеты, объявленные длиною при пустом указателе, суть ошибка ЗОВУЩЕГО, а не
 *          порча контейнера: отвечать на неё кодом порчи значило бы указать потребителю
 *          не туда. Пустой же указатель при НУЛЕВОЙ длине законен - подавать нечего
 *
 * @note Заведена находкой 05.09.2026, добытой щупом НУЖНОСТИ: щуп пути показал, что
 *       дорогу проходят 16 проверок, а снятие заслона не красит НИ ОДНОЙ. Место хожено,
 *       а порчу его не видел никто
 *
 */
TEST_F(ContainerFixture, FeedRefusesTheAbsentBuffer) {
	// Сниматель контейнера
	abc::loader_t loader;
	// Выполняем проверку отказа подачи октетов по пустому указателю при длине
	ASSERT_FALSE(loader.feed(nullptr, 64));
	// Выполняем проверку названной причины отказа
	ASSERT_EQ(loader.error(), abc::error_t::INTERNAL) << abc::message(loader.error());
	/**
	 * Пустой указатель при нулевой длине отказом не отвечается: подавать нечего, и это
	 * законный исход
	 */
	ASSERT_TRUE(loader.feed(nullptr, 0)) << abc::message(loader.error());
	// Выполняем проверку отсутствия отказа при нулевой длине
	ASSERT_EQ(loader.error(), abc::error_t::NONE) << abc::message(loader.error());
}
/**
 * @brief Проверка того, что отказ подписывателя назван причиною подписи
 *
 * @details Подписыватель контейнеру не принадлежит: его отдаёт зовущий вместе с ИМЕНЕМ
 *          владельца, и имя это ключа может не иметь вовсе. Сборка тогда доходит до
 *          выработки подписи и отвечается отказом - но лишь при завершении, ибо до него
 *          подписывателя не тревожат
 *
 * @note Заслон этот числился слепым наравне с четырьмя устьями отказа дерева свёрток, а
 *       он ИНОЙ: дерево свёрток здесь исправно и корень выдало, отказал подписыватель.
 *       Одна причина `SIGNING_FAILED` покрывает обе беды, и сличение причин их не
 *       различает - различает лишь достижимость (05.09.2026)
 *
 */
TEST_F(ContainerFixture, SignerRefusalNamesTheSigningCause) {
	// Выполняем заведение ключа владельца контейнера
	ASSERT_TRUE(this->_crypto->generateKey("владелец", crypto_t::signature_t::ED25519));
	// Выполняем сборку записи для проверок
	const vector <uint8_t> item = record("подписанное содержимое контейнера");
	{
		// Сборщик контейнера
		abc::assembler_t assembler;
		/**
		 * Выполняем объявление подписи от имени, ключа не имеющего: подписыватель отдан
		 * и исправен, а ключа под этим именем у него нет
		 */
		assembler.sign(this->_crypto.get(), "посторонний");
		// Выполняем внесение записи в собираемый контейнер
		ASSERT_TRUE(assembler.append(item.data(), item.size(), abc::payload_t::TEXT))
			<< "код отказа: " << abc::message(assembler.error());
		// Буфер собранного контейнера
		vector <uint8_t> data;
		// Выполняем проверку того, что завершение сборки отвечено отказом
		ASSERT_FALSE(assembler.complete(data));
		// Выполняем проверку того, что отказ объявлен неудачей подписи
		ASSERT_EQ(assembler.error(), abc::error_t::SIGNING_FAILED);
	}
	/**
	 * Выполняем проверку того, что отказ принадлежал ИМЕНИ, а не устройству проверки:
	 * то же содержимое от имени, ключ имеющего, собирается и подпись его сходится
	 */
	{
		// Сборщик контейнера
		abc::assembler_t assembler;
		// Выполняем объявление подписи от имени владельца контейнера
		assembler.sign(this->_crypto.get(), "владелец");
		// Выполняем внесение записи в собираемый контейнер
		ASSERT_TRUE(assembler.append(item.data(), item.size(), abc::payload_t::TEXT))
			<< "код отказа: " << abc::message(assembler.error());
		// Буфер собранного контейнера
		vector <uint8_t> data;
		// Выполняем завершение сборки контейнера
		ASSERT_TRUE(assembler.complete(data)) << "код отказа: " << abc::message(assembler.error());
		// Код отказа поверки подписи владельца
		abc::error_t error = abc::error_t::NONE;
		// Выполняем проверку того, что подпись собранного контейнера сходится
		ASSERT_TRUE(abc::verify(* this->_crypto, "владелец", data.data(), data.size(), error))
			<< "код отказа: " << abc::message(error);
	}
}
/**
 * @brief Проверка того, что отказ укладки оглавления назван причиною укладчика
 *
 * @details Оглавление укладывается кадром при ЗАВЕРШЕНИИ сборки, и укладка его подчинена
 *          тем же настройкам, что и укладка тела. Шифрование, заказанное без модуля
 *          шифрования, отвечается отказом, и причина переносится сборщику снизу
 *
 * @note Порядок здесь и есть довод: закажи шифрование ДО внесения записей - отказом
 *       ответится укладка тела, и до оглавления дело не дойдёт. Оттого настройка ставится
 *       после внесения, когда тело уже уложено. Замерено 05.09.2026, до того перенос
 *       причины здесь был не закреплён
 *
 */
TEST_F(ContainerFixture, IndexPackFailureCarriesThePackerCause) {
	// Выполняем сборку записи для проверок
	const vector <uint8_t> item = record("содержимое контейнера");
	{
		// Сборщик контейнера
		abc::assembler_t assembler;
		/**
		 * Выполняем установку порога накопления, укладывающего кадром всякую запись:
		 * без того тело копится и укладывается при ЗАВЕРШЕНИИ, отказом ответится оно, и
		 * до укладки оглавления дело не дойдёт вовсе. Разведено щупом переноса 05.09.2026,
		 * назвавшим сторожем устье тела, а не оглавления
		 */
		abc::assembler_t::settings_t rules = assembler.settings();
		// Выполняем установку порога накопления записей
		rules.block = 1;
		// Выполняем установку настроек сборки контейнера
		assembler.settings(rules);
		// Выполняем внесение записи в собираемый контейнер
		ASSERT_TRUE(assembler.append(item.data(), item.size(), abc::payload_t::TEXT))
			<< "код отказа: " << abc::message(assembler.error());
		// Получаем настройки укладчика кадров
		abc::packer_t::settings_t settings = assembler.packer().settings();
		/**
		 * Выполняем заказ шифрования без модуля шифрования: тело уже уложено, и отказом
		 * ответится укладка ОГЛАВЛЕНИЯ при завершении сборки
		 */
		settings.encrypt = true;
		// Выполняем установку настроек укладчика кадров
		assembler.packer().settings(settings);
		// Буфер собранного контейнера
		vector <uint8_t> data;
		// Выполняем проверку того, что завершение сборки отвечено отказом
		ASSERT_FALSE(assembler.complete(data));
		// Выполняем проверку того, что причина укладчика перенесена сборщику
		ASSERT_EQ(assembler.error(), abc::error_t::ENCRYPTION_FAILED);
	}
	/**
	 * Выполняем проверку того, что отказ принадлежал НЕДОСТАЮЩЕЙ ОСНАСТКЕ, а не самому
	 * заказу шифрования: с отданным модулем шифрования сборка проходит
	 */
	{
		// Выполняем установку соли шифрования
		this->_crypto->salt("соль контейнера");
		// Выполняем установку пароля шифрования
		this->_crypto->password("пароль владельца");
		// Сборщик контейнера
		abc::assembler_t assembler;
		// Выполняем установку модуля шифрования сборщику
		assembler.crypto(this->_crypto.get());
		// Выполняем внесение записи в собираемый контейнер
		ASSERT_TRUE(assembler.append(item.data(), item.size(), abc::payload_t::TEXT))
			<< "код отказа: " << abc::message(assembler.error());
		// Получаем настройки укладчика кадров
		abc::packer_t::settings_t settings = assembler.packer().settings();
		// Выполняем заказ шифрования при отданном модуле шифрования
		settings.encrypt = true;
		// Выполняем установку настроек укладчика кадров
		assembler.packer().settings(settings);
		// Буфер собранного контейнера
		vector <uint8_t> data;
		// Выполняем завершение сборки контейнера
		ASSERT_TRUE(assembler.complete(data)) << "код отказа: " << abc::message(assembler.error());
	}
}
/**
 * @brief Проверка того, что отказ сборщика записи доносится наружу причиною
 *
 * @details Сборщик СТРОИТ запись своим укладчиком, и отказ укладчика обязан дойти до
 *          зовущего причиною, а не одним лишь признаком неудачи. Место это щуп переноса
 *          06.09.2026 нашёл незакреплённым: подмена переноса постоянной не красила
 *          ничего, а значит, договор «причина укладчика доходит наверх» не держался ничем
 *
 * @note Отказ наводится ГЛУБИНОЙ, а не порчею октетов: укладчик берётся сборщиком свой,
 *       настройки его извне не задаются, и глубина - единственная дверь, отпираемая
 *       СОДЕРЖИМЫМ значения. Предел глубины `MAX_DEPTH` равен 0x400
 *
 */
TEST_F(ContainerFixture, ComposeFailureCarriesTheWriterCause){
	/**
	 * Выполняем сборку значения, вложенного ГЛУБЖЕ дозволенного: предел равен 0x400,
	 * и потому звеньев берётся на одно больше
	 */
	abc::value_t deep(string{"дно"});
	/**
	 * Выполняем обёртывание значения перечнями до превышения предела глубины
	 */
	for(size_t i = 0; i < 0x401; i++){
		// Очередное объемлющее звено перечня
		abc::value_t outer;
		// Выполняем укладку прежнего значения внутрь объемлющего звена
		ASSERT_TRUE(outer.push(deep)) << "вложить значение не удалось на звене " << i;
		// Выполняем замену собираемого значения объемлющим
		deep = outer;
	}
	// Сборщик контейнера
	abc::assembler_t assembler;
	/**
	 * Выполняем проверку того, что слишком глубокое значение отвергается
	 */
	ASSERT_FALSE(assembler.append(deep, abc::payload_t::TEXT)) << "глубокое значение принято";
	/**
	 * Выполняем проверку того, что названа причина УКЛАДЧИКА, а не общая неудача: без
	 * переноса здесь стояла бы `NONE` либо `INTERNAL`
	 */
	ASSERT_EQ(assembler.error(), abc::error_t::DEPTH_EXCEEDED) << abc::message(assembler.error());
	/**
	 * Выполняем проверку того, что мелкое значение тем же путём принимается: без этого
	 * проверка прошла бы и при сборщике, отвергающем всякое значение вовсе
	 */
	ASSERT_TRUE(assembler.append(abc::value_t(string{"мелкое значение"}), abc::payload_t::TEXT))
		<< "код отказа: " << abc::message(assembler.error());
}
/**
 * @brief Проверка того, что нулевой порог накопления приводится к наименьшему
 *
 * @details Порог накопления есть ПОЖЕЛАНИЕ, а не предел, и нулевое пожелание бессмысленно:
 *          при нём всякая запись легла бы своим кадром, а кадр несёт заголовок в тридцать
 *          два октета - расход вышел бы кратным числу записей. Оттого ноль приводится к
 *          единице самою установкою настроек. Решение это НАМЕРЕННОЕ, а стереглось оно
 *          лишь косвенно: щуп нужности 07.09.2026 обесточил приведение, и не покраснело
 *          ничего
 *
 */
TEST_F(ContainerFixture, ZeroBlockThresholdIsRaisedToTheSmallest) {
	// Сборщик контейнера
	abc::assembler_t assembler;
	// Настройки сборки контейнера
	abc::assembler_t::settings_t settings = assembler.settings();
	// Выполняем установку нулевого порога накопления записей
	settings.block = 0;
	// Выполняем установку настроек сборки контейнера
	assembler.settings(settings);
	/**
	 * Выполняем проверку того, что нулевой порог приведён к наименьшему: спрашивается
	 * САМ сборщик, а не поданные ему настройки - приведение живёт у него
	 */
	ASSERT_EQ(assembler.settings().block, static_cast <size_t> (1)) << "нулевой порог не приведён";
	/**
	 * Выполняем проверку того, что порог НЕнулевой остаётся как задан: без этой половины
	 * проверка прошла бы и у сборщика, ставящего единицу всякому порогу
	 */
	settings.block = 32;
	// Выполняем установку настроек сборки контейнера
	assembler.settings(settings);
	// Выполняем проверку того, что заданный порог сохранён
	ASSERT_EQ(assembler.settings().block, static_cast <size_t> (32)) << "заданный порог не сохранён";
	/**
	 * Выполняем проверку того, что сборка при приведённом пороге работает: приведение не
	 * должно ломать саму сборку
	 */
	settings.block = 0;
	// Выполняем установку настроек сборки контейнера
	assembler.settings(settings);
	// Собираемая запись контейнера
	const vector <uint8_t> item = abc::value_t(string{"запись"}).dump();
	// Выполняем внесение записи в собираемый контейнер
	ASSERT_TRUE(assembler.append(item.data(), item.size(), abc::payload_t::TEXT))
		<< "код отказа: " << abc::message(assembler.error());
	// Октеты собранного контейнера
	vector <uint8_t> data;
	// Выполняем завершение сборки контейнера
	ASSERT_TRUE(assembler.complete(data)) << "код отказа: " << abc::message(assembler.error());
	// Выполняем проверку того, что контейнер собран
	ASSERT_FALSE(data.empty()) << "контейнер при приведённом пороге не собрался";
}

/**
 * @brief Проверка завершения сборки пустого контейнера
 *
 * @details Сборщик без единой записи обязан завершаться успешно
 *          пустым контейнером как набором октетов сборки
 *
 */
TEST_F(ContainerFixture, EmptyAssemblerCompletesEmpty) {
	// Сборщик контейнера без единой записи
	abc::assembler_t assembler;
	// Октеты завершённого пустого контейнера
	vector <uint8_t> data;
	// Завершение сборки без записей обязано пройти успешно
	ASSERT_TRUE(assembler.complete(data)) << "код отказа: " << abc::message(assembler.error());
	// Собранный пустой контейнер обязан быть непустым как набор октетов
	ASSERT_FALSE(data.empty()) << "пустой контейнер не собран вовсе";
	// Повторное завершение той же пустой сборки обязано остаться успешным
	vector <uint8_t> again;
	// Повторная сборка пустого контейнера обязана пройти без отказа
	ASSERT_TRUE(assembler.complete(again)) << "код отказа: " << abc::message(assembler.error());
	// Повторный результат обязан совпасть с первым
	ASSERT_EQ(again, data);
}

/**
 * @brief Проверка упаковщика закрытого загрузчика ABC
 *
 * @details Загрузчик без открытия контейнера обязан отдавать упаковщик
 *          кадров без аварии многократно
 *
 */
TEST_F(ContainerFixture, ClosedLoaderPackerAccess) {
	// Загрузчик контейнера без открытия
	abc::loader_t loader;
	// Упаковщик закрытого загрузчика обязан читаться без аварии
	abc::packer_t & packer = loader.packer();
	// Повторный доступ к упаковщику обязан дать тот же объект
	ASSERT_EQ(&loader.packer(), &packer);
}

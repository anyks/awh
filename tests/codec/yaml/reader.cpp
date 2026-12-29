/**
 * @file reader.cpp
 * @date 2026-08-17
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
 * @brief Проверки потокового чтения текста YAML — разбор блочных построений стопою
 *        отступов, снятие ограды со значений и независимость выдачи от нарезки текста
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартные заголовочные файлы
 */
#include <chrono>
#include <string>
#include <vector>

/**
 * Подключаем заголовочные файлы проекта
 */
#include <gtest/gtest.h>
#include "../../../include/codec/yaml/yaml.hpp"
#include "../../../include/sys/log.hpp"

/**
 * @brief Пространство имён проверок этого файла
 *
 * @note Держится оно безымянным намеренно: проверки кодеков собираются одной
 *       программою, и одноимённые построения разных файлов иначе сходятся в
 *       одно, порождая порчу вдали от места её причины
 *
 */
namespace {
		/**
	 * @brief Ограда подписки на отчёты журнала
	 *
	 * @details Журнал с 13.09.2026 есть пространство ходов статических, и подписка живёт
	 *          в переменных ПРОЦЕССА, переживая ту область, где заведён её сборник. Отчёт,
	 *          пришедший по выходе из области, писал бы в память разрушенную
	 *
	 * @warning Снятие ведётся деструктором, а не зовом в конце проверки: `ASSERT_*`
	 *          выходит возвратом, и хвостовой зов при КРАСНОЙ проверке пропускается -
	 *          подписка оставалась бы висеть, и одна краснота плодила бы порчу у соседей
	 *
	 * @note Доказано щупом 13.09.2026: санитайзер даёт `stack-use-after-scope` на первом
	 *       же отчёте, поданном по выходе из области подписки
	 *
	 */
	class Subscription {
		public:
			/**
			 * @brief Конструктор класса "Subscription"
			 *
			 * @param callback функция приёма отчётов журнала
			 *
			 */
			explicit Subscription(::std::function <void (const awh::log::flag_t, ::std::string_view)> callback) noexcept {
				// Выполняем подписку на отчёты журнала
				awh::log::subscribe(::std::move(callback));
			}
			/**
			 * @brief Деструктор класса "Subscription"
			 *
			 */
			~Subscription() noexcept {
				// Выполняем снятие подписки на отчёты журнала
				awh::log::subscribe(nullptr);
			}
	};
}

/**
 * Используем стандартное пространство имён
 */
using namespace std;
/**
 * Используем пространство имён проекта
 */
using namespace awh;
/**
 * Используем пространство имён кодеков
 */
using namespace awh::codec;

/**
 * @brief Пространство имён помощников проверок потокового чтения
 *
 * @note Помощники объявлены безымянным пространством имён намеренно: проверки всех
 *       кодеков собираются одной программой, и одноимённые помощники двух кодеков
 *       нарушили бы правило одного определения
 *
 */
namespace {
	/**
	 * @brief Функция сборки ряда событий разбора подачей текста кусками
	 *
	 * @details Ряд собирается тем же способом, каким печатает его эталонный набор
	 *          `yaml-test-suite`: название события, а за ним содержимое скалярного
	 *          значения. Сличение с эталоном пойдёт по этой самой записи
	 *
	 * @param text  разбираемый текст
	 * @param chunk размер куска подачи
	 * @param ok    признак успешного разбора текста
	 * @return      собранный ряд событий разбора
	 *
	 */
	string events(const string & text, const size_t chunk, bool & ok) noexcept {
		// Объект потокового чтения текста
		yaml::reader_t reader;
		// Собираемый ряд событий разбора
		string result;
		// Запоминаем признак успешного разбора текста
		ok = true;
		// Смещение очередного подаваемого куска
		size_t offset = 0;
		/**
		 * @brief Функция вычитывания всех накопленных событий разбора
		 *
		 */
		const auto drain = [&reader, &result]() noexcept -> void {
			/**
			 * Выполняем перебор всех накопленных событий разбора
			 */
			while(reader.next()){
				// Выполняем запись названия очередного события
				result.append(yaml::name(reader.event()));
				/**
				 * Если событие несёт скалярное значение либо примечание
				 */
				if((reader.event() == yaml::event_t::SCALAR) || (reader.event() == yaml::event_t::COMMENT) ||
				   (reader.event() == yaml::event_t::ALIAS))
					// Выполняем запись содержимого события
					result.append(" «").append(reader.value().text).append("»");
				/**
				 * Если событию предпослана метка
				 */
				if(!reader.value().anchor.empty())
					// Выполняем запись имени метки события
					result.append(" &").append(reader.value().anchor);
				/**
				 * Если событию предпослана метка типа
				 */
				if(!reader.value().tag.empty())
					// Выполняем запись метки типа события
					result.append(" <").append(reader.value().tag).append(">");
				// Выполняем запись разделителя событий
				result.append("\n");
			}
		};
		/**
		 * Выполняем подачу текста до его окончания
		 */
		do {
			// Получаем размер очередного подаваемого куска
			const size_t size = (((offset + chunk) > text.size()) ? (text.size() - offset) : chunk);
			/**
			 * Если разобрать очередной кусок не удалось
			 */
			if(!reader.feed(text.data() + offset, size, ((offset + size) >= text.size()))){
				// Запоминаем признак неудачного разбора текста
				ok = false;
				// Выполняем вычитывание событий, собранных до отказа
				drain();
				// Выполняем запись описания отказа разбора
				result.append("ОТКАЗ ").append(yaml::message(reader.error()));
				// Выполняем запись строки, где отказ произошёл
				result.append(" строка ").append(to_string(reader.location().line));
				// Выполняем запись положения отказа в строке
				result.append(" знак ").append(to_string(reader.location().column)).append("\n");
				// Выводим собранный ряд событий разбора
				return result;
			}
			// Выполняем вычитывание накопленных событий разбора
			drain();
			// Выполняем переход к следующему куску текста
			offset += size;
		// Выполняем подачу до исчерпания текста
		} while(offset < text.size());
		// Выводим собранный ряд событий разбора
		return result;
	}
	/**
	 * @brief Функция сборки ряда событий разбора подачей текста целиком
	 *
	 * @param text разбираемый текст
	 * @return     собранный ряд событий разбора
	 *
	 */
	string events(const string & text) noexcept {
		// Признак успешного разбора текста
		bool ok = false;
		// Выводим собранный ряд событий разбора
		return events(text, text.size(), ok);
	}
}

/**
 * @brief Проверка разбора отображения пар
 *
 */
/**
 * @brief Проверка независимости исхода на негодной подаче от нарезки её на куски
 *
 */
TEST(CodecYamlReader, MalformedSequenceOutcomeIsIndependentOfTheChunking) {
	/**
	 * @note Отсев ведущих байт `C0`, `C1` и свыше `F4`, заведённый 08.09.2026, меняет МЕСТО
	 *       отказа у потокового приведения: прежде такой байт удерживался до следующего
	 *       куска и отвергался чтением значения, ныне отвергается сразу. Исход обязан
	 *       остаться тем же при всякой нарезке, и проверка эта то и сторожит
	 *
	 * @note Проверка независимости, стоявшая прежде, брала лишь ГОДНЫЕ тексты, и путь
	 *       удержания негодной последовательности не поверялся ею вовсе
	 *
	 * @note Судится ИСХОД разбора, а не возврат подачи: отказ по кодировке бывает отложен
	 *       до извлечения событий, и щуп, смотревший возврат `feed`, показывал семнадцать
	 *       ложных расхождений из восьмидесяти восьми
	 *
	 */
	/**
	 * @brief Способ снятия исхода разбора при заданной нарезке подачи
	 *
	 * @param text подаваемый текст настроек
	 * @param cut  место разреза подачи надвое, нулевое при подаче целиком
	 * @return     код исхода разбора
	 *
	 */
	const auto outcome = [](const string & text, const size_t cut) noexcept -> uint8_t {
		// Объект чтения текста настроек
		yaml::reader_t reader;
		/**
		 * Если подача ведётся целиком
		 */
		if(cut == 0){
			// Выполняем подачу текста настроек целиком
			reader.feed(text.data(), text.size(), true);
			/**
			 * Выполняем вычерпывание событий разбора
			 */
			while(reader.next());
		/**
		 * Если первый кусок подачи принят
		 */
		} else if(reader.feed(text.data(), cut, false)) {
			/**
			 * Выполняем вычерпывание событий первого куска
			 */
			while(reader.next());
			// Выполняем подачу второго куска
			reader.feed(text.data() + cut, (text.size() - cut), true);
			/**
			 * Выполняем вычерпывание событий второго куска
			 */
			while(reader.next());
		}
		// Выводим код исхода разбора
		return static_cast <uint8_t> (reader.error());
	};
	/**
	 * Выполняем перебор негодных последовательностей
	 */
	for(const string & sequence : {
		string("\xC0\x80"), string("\xC1\xBF"), string("\xF5\x80\x80\x80"),
		string("\xE2\x82"), string("\xE1\x41"), string("\xE0\x80\x80"), string("\xED\xA0\x80")
	}){
		/**
		 * Выполняем перебор подач: негодное в середине да негодное на самом конце
		 *
		 * @note Вторая подача отдельна от первой намеренно: у первой негодная
		 *       последовательность к концу куска всегда достраивается, отчего путь
		 *       удержания «оборвано, а подача кончилась» ею не задет ВОВСЕ. Доказано
		 *       порчею: обращение условия `end` в ложь на том пути проверку НЕ роняло,
		 *       покуда второй подачи здесь не было
		 *
		 */
		for(const string & text : {"k: a" + sequence + "b\n", "k: a" + sequence}){
			// Исход разбора подачею целиком
			const uint8_t whole = outcome(text, 0);
			// Выполняем проверку того, что негодная подача отвергнута
			ASSERT_NE(whole, static_cast <uint8_t> (yaml::error_t::NONE)) << text.size();
			/**
			 * Выполняем перебор всех мест разреза подачи надвое
			 */
			for(size_t cut = 1; cut < text.size(); cut++)
				// Выполняем проверку того, что исход нарезкою не изменился
				ASSERT_EQ(outcome(text, cut), whole) << cut;
		}
	}
}

TEST(CodecYamlReader, Mapping) {
	// Выполняем проверку разбора отображения из одной пары
	ASSERT_EQ(events("key: value\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\n"
		"SCALAR «key»\nSCALAR «value»\n"
		"MAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
	// Выполняем проверку разбора отображения из двух пар
	ASSERT_EQ(events("first: 1\nsecond: два\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\n"
		"SCALAR «first»\nSCALAR «1»\nSCALAR «second»\nSCALAR «два»\n"
		"MAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
	/**
	 * Выполняем проверку разбора пары, значения не несущей
	 *
	 * @note Пустое значение описанием дозволено, и выдать его надлежит событием, а не
	 *       молчанием: пара `ключ:` есть пара, а не отсутствие её
	 *
	 */
	ASSERT_EQ(events("empty:\nnext: 1\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\n"
		"SCALAR «empty»\nSCALAR «»\nSCALAR «next»\nSCALAR «1»\n"
		"MAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
}
/**
 * @brief Проверка разбора вложенных отображений
 *
 */
TEST(CodecYamlReader, Nesting) {
	// Выполняем проверку разбора вложенного отображения
	ASSERT_EQ(events("server:\n  host: localhost\n  port: 8080\nlevel: debug\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\n"
		"SCALAR «server»\nMAPPING_START\n"
		"SCALAR «host»\nSCALAR «localhost»\nSCALAR «port»\nSCALAR «8080»\n"
		"MAPPING_END\nSCALAR «level»\nSCALAR «debug»\n"
		"MAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
	// Выполняем проверку разбора вложенности в четыре уровня
	ASSERT_EQ(events("a:\n  b:\n    c:\n      d: 1\ne: 2\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\n"
		"SCALAR «a»\nMAPPING_START\nSCALAR «b»\nMAPPING_START\nSCALAR «c»\nMAPPING_START\n"
		"SCALAR «d»\nSCALAR «1»\n"
		"MAPPING_END\nMAPPING_END\nMAPPING_END\n"
		"SCALAR «e»\nSCALAR «2»\n"
		"MAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
}
/**
 * @brief Проверка разбора перечней значений
 *
 */
TEST(CodecYamlReader, Sequence) {
	// Выполняем проверку разбора перечня значений
	ASSERT_EQ(events("- один\n- два\n- 3\n"),
		"STREAM_START\nDOCUMENT_START\nSEQUENCE_START\n"
		"SCALAR «один»\nSCALAR «два»\nSCALAR «3»\n"
		"SEQUENCE_END\nDOCUMENT_END\nSTREAM_END\n");
	// Выполняем проверку разбора перечня отображений
	ASSERT_EQ(events("- name: первый\n  port: 1\n- name: второй\n  port: 2\n"),
		"STREAM_START\nDOCUMENT_START\nSEQUENCE_START\n"
		"MAPPING_START\nSCALAR «name»\nSCALAR «первый»\nSCALAR «port»\nSCALAR «1»\nMAPPING_END\n"
		"MAPPING_START\nSCALAR «name»\nSCALAR «второй»\nSCALAR «port»\nSCALAR «2»\nMAPPING_END\n"
		"SEQUENCE_END\nDOCUMENT_END\nSTREAM_END\n");
	// Выполняем проверку разбора перечня, стоящего значением пары с отступом
	ASSERT_EQ(events("hosts:\n  - alpha\n  - beta\nport: 80\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\n"
		"SCALAR «hosts»\nSEQUENCE_START\nSCALAR «alpha»\nSCALAR «beta»\nSEQUENCE_END\n"
		"SCALAR «port»\nSCALAR «80»\n"
		"MAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
}
/**
 * @brief Проверка разбора перечня, стоящего на отступе имени своей пары
 *
 * @details Построение это описанием дозволено и в обиходе встречается сплошь и рядом.
 * Закрытием по отступу такой перечень не снимается - отступ у него тот же, что у имён
 * отображения, - и снять его обязана следующая пара того же отображения
 *
 * @note Первое построение разбора его отвергало смешением перечня с отображением, и
 *       нашёл это щуп сличения нарезок, а не набор проверок
 *
 */
TEST(CodecYamlReader, ImpliedSequence) {
	// Выполняем проверку разбора перечня на отступе имени своей пары
	ASSERT_EQ(events("hosts:\n- alpha\n- beta\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\n"
		"SCALAR «hosts»\nSEQUENCE_START\nSCALAR «alpha»\nSCALAR «beta»\nSEQUENCE_END\n"
		"MAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
	// Выполняем проверку того, что следующая пара перечень закрывает
	ASSERT_EQ(events("hosts:\n- alpha\nport: 80\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\n"
		"SCALAR «hosts»\nSEQUENCE_START\nSCALAR «alpha»\nSEQUENCE_END\n"
		"SCALAR «port»\nSCALAR «80»\n"
		"MAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
	/**
	 * Выполняем проверку смешения перечня с отображением на одном уровне
	 *
	 * @note Перечень, значением пары не являющийся, на отступе отображения стоять не
	 *       вправе: это уже не построение, а ошибка
	 *
	 */
	ASSERT_EQ(events("port: 80\n- alpha\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\nSCALAR «port»\nSCALAR «80»\n"
		"ОТКАЗ a sequence and a mapping are mixed at the same level строка 2 знак 1\n");
}
/**
 * @brief Проверка выдачи пустоты на месте значения записи перечня
 *
 * @details Черта без содержимого за нею есть запись перечня с пустым значением, и выдать
 *          её надлежит именно так. Ожидание значения записи от ожидания значения пары
 *          отличается одним: черта на отступе ожидания есть для пары значение её, а для
 *          записи - запись следующая, и пустоту прежней надлежит выдать прежде неё
 *
 * @note Нашёл это ворошитель сличением перезаписи: пустая запись пропадала из выдачи
 *       вовсе, и дерево документа теряло её вместе с местом её в перечне
 *
 */
TEST(CodecYamlReader, EmptyEntries) {
	// Выполняем проверку выдачи пустоты первой записью перечня
	ASSERT_EQ(events("- \n- beta\n"),
		"STREAM_START\nDOCUMENT_START\nSEQUENCE_START\nSCALAR «»\nSCALAR «beta»\n"
		"SEQUENCE_END\nDOCUMENT_END\nSTREAM_END\n");
	// Выполняем проверку выдачи пустоты по черте без пробела за нею
	ASSERT_EQ(events("-\n- beta\n"),
		"STREAM_START\nDOCUMENT_START\nSEQUENCE_START\nSCALAR «»\nSCALAR «beta»\n"
		"SEQUENCE_END\nDOCUMENT_END\nSTREAM_END\n");
	// Выполняем проверку выдачи пустоты последней записью перечня
	ASSERT_EQ(events("- alpha\n- \n"),
		"STREAM_START\nDOCUMENT_START\nSEQUENCE_START\nSCALAR «alpha»\nSCALAR «»\n"
		"SEQUENCE_END\nDOCUMENT_END\nSTREAM_END\n");
	/**
	 * Выполняем проверку того, что содержимое строкою ниже пустотою не является
	 *
	 * @note Отступ глубже черты знаменует значение записи, а не пустоту вместо него
	 *
	 */
	ASSERT_EQ(events("- \n  alpha\n"),
		"STREAM_START\nDOCUMENT_START\nSEQUENCE_START\nSCALAR «alpha»\n"
		"SEQUENCE_END\nDOCUMENT_END\nSTREAM_END\n");
	// Выполняем проверку выдачи пустоты внутри вложенного перечня
	ASSERT_EQ(events("- \n  - \n  - beta\n"),
		"STREAM_START\nDOCUMENT_START\nSEQUENCE_START\nSEQUENCE_START\n"
		"SCALAR «»\nSCALAR «beta»\nSEQUENCE_END\nSEQUENCE_END\nDOCUMENT_END\nSTREAM_END\n");
	// Выполняем проверку того, что пустота записи закрывается следующей парой отображения
	ASSERT_EQ(events("hosts:\n- \nport: 80\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\nSCALAR «hosts»\n"
		"SEQUENCE_START\nSCALAR «»\nSEQUENCE_END\nSCALAR «port»\nSCALAR «80»\n"
		"MAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
}
/**
 * @brief Проверка снятия ограды со скалярных значений
 *
 */
TEST(CodecYamlReader, Quoting) {
	// Выполняем проверку снятия одинарной ограды
	ASSERT_EQ(events("text: 'одинарная'\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\nSCALAR «text»\nSCALAR «одинарная»\n"
		"MAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
	/**
	 * Выполняем проверку удвоения кавычки внутри одинарной ограды
	 *
	 * @note Отменяющих последовательностей одинарная ограда не знает вовсе, и кавычка
	 *       записывается в ней удвоением своим
	 *
	 */
	ASSERT_EQ(events("text: 'кавычка '' внутри'\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\nSCALAR «text»\nSCALAR «кавычка ' внутри»\n"
		"MAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
	// Выполняем проверку отменяющих последовательностей двойной ограды
	ASSERT_EQ(events("text: \"с\\tотменой\\nи \\\"кавычкой\\\"\"\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\nSCALAR «text»\nSCALAR «с\tотменой\nи \"кавычкой\"»\n"
		"MAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
	// Выполняем проверку записи знака Юникода отменяющей последовательностью
	ASSERT_EQ(events("text: \"\\u0417\\u043D\\u0430\\u043A\"\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\nSCALAR «text»\nSCALAR «Знак»\n"
		"MAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
	/**
	 * Выполняем проверку того, что ограда отменяет разрешение вида
	 *
	 * @note Ограда для того и ставится, чтобы `12` осталось строкой
	 *
	 */
	{
		// Объект потокового чтения текста
		yaml::reader_t reader;
		// Выполняем подачу текста с оградою вокруг числа
		ASSERT_TRUE(reader.feed("plain: 12\nquoted: '12'\n"));
		// Виды значений, разрешённые разбором
		vector <yaml::type_t> types;
		/**
		 * Выполняем перебор всех событий разбора
		 */
		while(reader.next()){
			/**
			 * Если событие несёт скалярное значение
			 */
			if(reader.event() == yaml::event_t::SCALAR)
				// Выполняем запоминание вида разрешённого значения
				types.emplace_back(reader.value().type);
		}
		// Выполняем проверку количества прочитанных значений
		ASSERT_EQ(types.size(), 4u);
		// Выполняем проверку того, что значение без ограды разрешено числом
		ASSERT_EQ(types.at(1), yaml::type_t::NUMBER);
		// Выполняем проверку того, что значение в ограде осталось строкой
		ASSERT_EQ(types.at(3), yaml::type_t::STRING);
	}
}
/**
 * @brief Проверка разбора потока из многих документов
 *
 */
TEST(CodecYamlReader, Documents) {
	// Выполняем проверку разбора потока из двух документов
	ASSERT_EQ(events("---\nfirst: 1\n---\nsecond: 2\n"),
		"STREAM_START\n"
		"DOCUMENT_START\nMAPPING_START\nSCALAR «first»\nSCALAR «1»\nMAPPING_END\nDOCUMENT_END\n"
		"DOCUMENT_START\nMAPPING_START\nSCALAR «second»\nSCALAR «2»\nMAPPING_END\nDOCUMENT_END\n"
		"STREAM_END\n");
	// Выполняем проверку явного объявления конца документа
	ASSERT_EQ(events("first: 1\n...\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\nSCALAR «first»\nSCALAR «1»\n"
		"MAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
	// Выполняем проверку разбора скалярного значения документом целиком
	ASSERT_EQ(events("просто строка\n"),
		"STREAM_START\nDOCUMENT_START\nSCALAR «просто строка»\nDOCUMENT_END\nSTREAM_END\n");
}
/**
 * @brief Проверка выдачи примечаний и пустых строк
 *
 */
TEST(CodecYamlReader, Comments) {
	/**
	 * Выполняем проверку того, что примечания молчанием отбрасываются
	 *
	 * @note Выдача их - настройка, а не умолчание: потребитель, дерево собирающий,
	 *       примечаний не ждёт вовсе
	 *
	 */
	ASSERT_EQ(events("# сверху\nkey: value # сбоку\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\nSCALAR «key»\nSCALAR «value»\n"
		"MAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
	// Настройки разбора текста с выдачей примечаний
	yaml::reader_t::settings_t settings;
	// Задаём выдачу примечаний отдельным событием
	settings.emitComments = true;
	// Задаём выдачу пустых строк отдельным событием
	settings.emitBlanks = true;
	// Объект потокового чтения текста
	yaml::reader_t reader(settings);
	// Выполняем подачу текста с примечаниями и пустой строкой
	ASSERT_TRUE(reader.feed("# сверху\nkey: value # сбоку\n\nnext: 1\n"));
	// Собираемый ряд событий разбора
	string result;
	/**
	 * Выполняем перебор всех событий разбора
	 */
	while(reader.next()){
		// Выполняем запись названия очередного события
		result.append(yaml::name(reader.event()));
		/**
		 * Если событие несёт скалярное значение либо примечание
		 */
		if((reader.event() == yaml::event_t::SCALAR) || (reader.event() == yaml::event_t::COMMENT))
			// Выполняем запись содержимого события
			result.append(" «").append(reader.value().text).append("»");
		// Выполняем запись разделителя событий
		result.append("\n");
	}
	// Выполняем проверку собранного ряда событий разбора
	ASSERT_EQ(result,
		"STREAM_START\nCOMMENT «сверху»\nDOCUMENT_START\nMAPPING_START\n"
		"SCALAR «key»\nSCALAR «value»\nCOMMENT «сбоку»\nBLANK\n"
		"SCALAR «next»\nSCALAR «1»\n"
		"MAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
}
/**
 * @brief Проверка отказов разбора
 *
 */
TEST(CodecYamlReader, Refusals) {
	/**
	 * Выполняем проверку знака горизонтальной подачи в отступе
	 *
	 * @note Описание запрещает его прямо: ширина его толкуется по-разному, и смысл
	 *       текста зависел бы от настроек показывающего его
	 *
	 */
	{
		// Объект потокового чтения текста
		yaml::reader_t reader;
		// Выполняем проверку отказа разбора отступа со знаком подачи
		ASSERT_FALSE(reader.feed("a:\n\tb: 1\n"));
		// Выполняем проверку кода ошибки разбора
		ASSERT_EQ(reader.error(), yaml::error_t::TAB_IN_INDENTATION);
		// Выполняем проверку строки, где отказ произошёл
		ASSERT_EQ(reader.location().line, 2u);
		// Выполняем проверку места обнаруженного отказа
		ASSERT_EQ(reader.errorLocation().line, 2u);
		// Выполняем проверку столбца обнаруженного отказа
		ASSERT_GT(reader.errorLocation().column, 0u);
		// Выполняем проверку состояния прекращения разбора
		ASSERT_EQ(reader.state(), yaml::state_t::FAILED);
		// Выполняем сброс потокового чтения
		reader.reset();
		// Выполняем проверку снятия места отказа при сбросе
		ASSERT_EQ(reader.errorLocation().offset, yaml::NO_OFFSET);
	}
	/**
	 * Выполняем проверку незакрытой ограды скалярного значения
	 */
	{
		// Объект потокового чтения текста
		yaml::reader_t reader;
		// Выполняем проверку отказа разбора незакрытой ограды
		ASSERT_FALSE(reader.feed("a: 'не закрыта\n"));
		// Выполняем проверку кода ошибки разбора
		ASSERT_EQ(reader.error(), yaml::error_t::UNTERMINATED_SCALAR);
	}
	/**
	 * Выполняем проверку неопознанной отменяющей последовательности
	 */
	{
		// Объект потокового чтения текста
		yaml::reader_t reader;
		// Выполняем проверку отказа разбора неопознанной последовательности
		ASSERT_FALSE(reader.feed("a: \"\\q\"\n"));
		// Выполняем проверку кода ошибки разбора
		ASSERT_EQ(reader.error(), yaml::error_t::INVALID_ESCAPE);
	}
	/**
	 * Выполняем проверку записи суррогата отменяющей последовательностью
	 *
	 * @note Записать суррогат последовательностью UTF-8 нельзя вовсе, и принять такую
	 *       запись значило бы выдать наружу битую последовательность
	 *
	 */
	{
		// Объект потокового чтения текста
		yaml::reader_t reader;
		// Выполняем проверку отказа разбора записи суррогата
		ASSERT_FALSE(reader.feed("a: \"\\uD800\"\n"));
		// Выполняем проверку кода ошибки разбора
		ASSERT_EQ(reader.error(), yaml::error_t::INVALID_UNICODE);
	}
}
/**
 * @brief Проверка независимости выдачи от нарезки текста на куски
 *
 * @details Проверка эта - главная у потокового чтения: исход разбора не вправе зависеть
 * от того, как текст нарезан при подаче. Нарезка перебирается всеми размерами куска, а
 * не одним, и сличается ряд событий целиком, а не итог его
 *
 * @note Первое построение разбора её не выдерживало: события выдавались по мере разбора
 *       строки, и отказ посреди строки оставлял потребителя с началом построения без
 *       конца его. Строка собирается теперь целиком и лишь затем переносится в очередь
 *       выдачи
 *
 */
TEST(CodecYamlReader, Chunking) {
	/**
	 * Образцы текстов, охватывающие все заведённые построения и отказы
	 */
	const vector <string> samples = {
		"key: value\n",
		"first: 1\nsecond: два\n",
		"server:\n  host: localhost\n  port: 8080\nlevel: debug\n",
		"- один\n- два\n- 3\n",
		"- name: первый\n  port: 1\n- name: второй\n  port: 2\n",
		"hosts:\n  - alpha\n  - beta\nport: 80\n",
		"hosts:\n- alpha\n- beta\n",
		"text: 'одинарная'\nother: \"двойная\\tс отменой\"\nplain: 12\n",
		"empty:\nnext: 1\n",
		"# сверху\nkey: value # сбоку\n",
		"---\nfirst: 1\n---\nsecond: 2\n...\n",
		"просто строка\n",
		"a:\n  b:\n    c:\n      d: 1\ne: 2\n",
		"текст без перевода строки в конце",
		"a:\n\tb: 1\n",
		"a: 'не закрыта\n",
		"a: [1, 2, три]\n",
		"a: {x: 1, y: два}\n",
		"a: [[1, 2], {k: v}]\n",
		"a: []\nb: {}\n",
		"text: |\n  первая\n  вторая\nnext: 1\n",
		"text: >\n  первая\n  вторая\n\n  третья\n",
		"text: |-\n  одна\n\nnext: 1\n",
		"text: |+\n  одна\n\n",
		"text: |2\n    два пробела\n",
		"- |\n  одна\n- две\n",
		"a: [1, 2\n",
		"a: [\n  1,\n  2\n]\n",
		"a: {\n  x: 1,\n  y: два\n}\nb: 3\n",
		"a: [\n  [1,\n   2],\n  {k: v}\n]\n",
		"a: [ # сбоку\n  1, # ещё\n  2\n]\n",
		"a: [&я 1, *я]\n",
		"a: [\n  1,\n  2\n",
		"key: длинное\n  продолжение\nnext: 1\n",
		"key:\n  первая\n  вторая\n",
		"key: первая\n\n  вторая\n",
		"- один\n  продолжение\n- два\n",
		"a:\n  - один\n    продолжение\n  - два\n",
		"key: первая\n  вторая # сбоку\nnext: 1\n",
		"просто строка\n  продолжение\n",
		"key: одна\n\n\nnext: 1\n",
		"key: первая\n  вторая: 1\n",
		"key: первая\n  - один\n",
		"a: &я 1\nb: *я\n",
		"a: &я\n  x: 1\nb: *я\n",
		"- &я один\n- *я\n",
		"a: !!str 12\nb: !!int 7\n",
		"a: !<tag:x,2000:mine> 12\n",
		"%YAML 1.1\n---\na: yes\n",
		"%TAG !e! tag:example.com,2000:\n---\na: !e!mine 1\n",
		"a: *нет\n",
		"a: !!int строка\n",
		"a: !e!mine 1\n",
		"%YAML 2.0\n---\na: 1\n",
		"%YAML 1.2\na: 1\n"
	};
	/**
	 * Выполняем перебор всех образцов текстов
	 */
	for(const string & text : samples){
		// Признак успешного разбора текста, поданного целиком
		bool whole = false;
		// Получаем ряд событий разбора текста, поданного целиком
		const string expected = events(text, text.size(), whole);
		/**
		 * Выполняем перебор всех размеров куска подачи
		 */
		for(size_t chunk = 1; chunk < text.size(); chunk++){
			// Признак успешного разбора текста, поданного кусками
			bool piece = false;
			// Получаем ряд событий разбора текста, поданного кусками
			const string result = events(text, chunk, piece);
			// Выполняем проверку того, что нарезка исход разбора не изменила
			ASSERT_EQ(result, expected) << "текст «" << text << "», кусок " << chunk;
			// Выполняем проверку того, что нарезка признак успеха не изменила
			ASSERT_EQ(piece, whole) << "текст «" << text << "», кусок " << chunk;
		}
	}
}
/**
 * @brief Проверка сброса состояния потокового чтения
 *
 */
TEST(CodecYamlReader, Cleared) {
	// Объект потокового чтения текста
	yaml::reader_t reader;
	// Выполняем подачу текста, разбор которого отказывает
	ASSERT_FALSE(reader.feed("a:\n\tb: 1\n"));
	// Выполняем проверку состояния прекращения разбора
	ASSERT_EQ(reader.state(), yaml::state_t::FAILED);
	// Выполняем сброс состояния потокового чтения
	reader.reset();
	// Выполняем проверку сброшенного состояния чтения
	ASSERT_EQ(reader.state(), yaml::state_t::READY);
	// Выполняем проверку сброшенного кода ошибки разбора
	ASSERT_EQ(reader.error(), yaml::error_t::NONE);
	/**
	 * Выполняем проверку того, что чтение годно к работе после сброса
	 *
	 * @note Круг разбора кодека TOML нашёл ровно такой дефект: указатель дерева сброс
	 *       переживал, и следующий разбор шёл на памяти прежнего
	 *
	 */
	ASSERT_TRUE(reader.feed("key: value\n"));
	// Собираемый ряд событий разбора
	string result;
	/**
	 * Выполняем перебор всех событий разбора
	 */
	while(reader.next()){
		// Выполняем запись названия очередного события
		result.append(yaml::name(reader.event()));
		/**
		 * Если событие несёт скалярное значение
		 */
		if(reader.event() == yaml::event_t::SCALAR)
			// Выполняем запись содержимого события
			result.append(" «").append(reader.value().text).append("»");
		// Выполняем запись разделителя событий
		result.append("\n");
	}
	// Выполняем проверку собранного ряда событий разбора
	ASSERT_EQ(result,
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\nSCALAR «key»\nSCALAR «value»\n"
		"MAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
	// Выполняем проверку состояния окончания разбора
	ASSERT_EQ(reader.state(), yaml::state_t::FINISHED);
}
/**
 * @brief Проверка разбора поточных построений
 *
 * @details Поточные построения записываются скобками, как в JSON, и правила окончания
 * значений внутри них иные, нежели в блочных: значение оканчивается запятой либо
 * закрывающей скобкой, а не одним лишь концом строки
 *
 */
TEST(CodecYamlReader, Flow) {
	// Выполняем проверку разбора поточного перечня
	ASSERT_EQ(events("a: [1, 2, три]\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\nSCALAR «a»\n"
		"SEQUENCE_START\nSCALAR «1»\nSCALAR «2»\nSCALAR «три»\nSEQUENCE_END\n"
		"MAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
	// Выполняем проверку разбора поточного отображения
	ASSERT_EQ(events("a: {x: 1, y: два}\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\nSCALAR «a»\n"
		"MAPPING_START\nSCALAR «x»\nSCALAR «1»\nSCALAR «y»\nSCALAR «два»\nMAPPING_END\n"
		"MAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
	// Выполняем проверку разбора вложенных поточных построений
	ASSERT_EQ(events("a: [[1, 2], {k: v}]\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\nSCALAR «a»\n"
		"SEQUENCE_START\nSEQUENCE_START\nSCALAR «1»\nSCALAR «2»\nSEQUENCE_END\n"
		"MAPPING_START\nSCALAR «k»\nSCALAR «v»\nMAPPING_END\nSEQUENCE_END\n"
		"MAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
	// Выполняем проверку разбора пустых поточных построений
	ASSERT_EQ(events("a: []\nb: {}\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\n"
		"SCALAR «a»\nSEQUENCE_START\nSEQUENCE_END\n"
		"SCALAR «b»\nMAPPING_START\nMAPPING_END\n"
		"MAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
	/**
	 * Выполняем проверку имени пары поточного отображения без значения
	 *
	 * @note Отображение `{a, b}` описанием дозволено: значения пар пусты, и выдать их
	 *       надлежит пустыми значениями, ибо пара без значения есть пара
	 *
	 */
	ASSERT_EQ(events("a: {x, y}\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\nSCALAR «a»\n"
		"MAPPING_START\nSCALAR «x»\nSCALAR «»\nSCALAR «y»\nSCALAR «»\nMAPPING_END\n"
		"MAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
	// Выполняем проверку ограды внутри поточного построения
	ASSERT_EQ(events("a: ['1', \"два, три\"]\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\nSCALAR «a»\n"
		"SEQUENCE_START\nSCALAR «1»\nSCALAR «два, три»\nSEQUENCE_END\n"
		"MAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
	/**
	 * Выполняем проверку незакрытого поточного построения
	 *
	 * @note Построение, на многие строки растянутое, заводится следующим этапом работ:
	 *       пока скобка обязана закрыться в той же строке, где открылась
	 *
	 */
	{
		// Объект потокового чтения текста
		yaml::reader_t reader;
		// Выполняем проверку отказа разбора незакрытого построения
		ASSERT_FALSE(reader.feed("a: [1, 2\n"));
		// Выполняем проверку кода ошибки разбора
		ASSERT_EQ(reader.error(), yaml::error_t::UNCLOSED_FLOW);
	}
	/**
	 * Выполняем проверку закрытия построения скобкой чужого вида
	 *
	 * @note Скобка чужого вида, стоя за значением, отвергается ожиданием запятой либо
	 *       своей закрывающей скобки: так место отказа названо точнее, нежели одним лишь
	 *       незакрытым построением
	 *
	 */
	{
		// Объект потокового чтения текста
		yaml::reader_t reader;
		// Выполняем проверку отказа разбора построения, закрытого чужой скобкой
		ASSERT_FALSE(reader.feed("a: [1, 2}\n"));
		// Выполняем проверку кода ошибки разбора
		ASSERT_EQ(reader.error(), yaml::error_t::EXPECTED_COMMA);
	}
}
/**
 * @brief Проверка разбора блочных значений
 *
 * @details Блочное значение собирается многими строками, и завершает его строка,
 * отступом не глубже заголовка. Оттого событие его выдаётся не там, где заголовок
 * прочитан, а там, где содержимое окончилось
 *
 */
TEST(CodecYamlReader, BlockScalars) {
	// Выполняем проверку дословного блочного значения
	ASSERT_EQ(events("text: |\n  первая\n  вторая\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\nSCALAR «text»\n"
		"SCALAR «первая\nвторая\n»\n"
		"MAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
	/**
	 * Выполняем проверку блочного значения со свёрткой строк
	 *
	 * @note Свёртка складывает строки пробелом, а последовательность переводов
	 *       уменьшает на один: `первая` и `вторая` складываются в одну, а два
	 *       перевода перед `третья` обращаются в один. Полностью правило это
	 *       закреплено проверкой `FoldedBreaks`
	 *
	 */
	ASSERT_EQ(events("text: >\n  первая\n  вторая\n\n  третья\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\nSCALAR «text»\n"
		"SCALAR «первая вторая\nтретья\n»\n"
		"MAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
	// Выполняем проверку усечения переводов строк
	ASSERT_EQ(events("text: |-\n  одна\n\nnext: 1\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\nSCALAR «text»\n"
		"SCALAR «одна»\nSCALAR «next»\nSCALAR «1»\n"
		"MAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
	// Выполняем проверку сохранения переводов строк
	ASSERT_EQ(events("text: |+\n  одна\n\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\nSCALAR «text»\n"
		"SCALAR «одна\n\n»\n"
		"MAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
	/**
	 * Выполняем проверку указателя отступа содержимого
	 *
	 * @note Указатель отсчитывается от отступа строки, заголовок несущей: при указателе
	 *       в два пробела содержимое `    два пробела` несёт два пробела своих
	 *
	 */
	ASSERT_EQ(events("text: |2\n    два пробела\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\nSCALAR «text»\n"
		"SCALAR «  два пробела\n»\n"
		"MAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
	// Выполняем проверку блочного значения внутри перечня
	ASSERT_EQ(events("- |\n  одна\n- две\n"),
		"STREAM_START\nDOCUMENT_START\nSEQUENCE_START\n"
		"SCALAR «одна\n»\nSCALAR «две»\n"
		"SEQUENCE_END\nDOCUMENT_END\nSTREAM_END\n");
	/**
	 * Выполняем проверку того, что блочное значение выдаётся строкой всегда
	 *
	 * @note Содержимое `12`, записанное блочным значением, есть строка: ограду ему
	 *       заменяет сам вид записи
	 *
	 */
	{
		// Объект потокового чтения текста
		yaml::reader_t reader;
		// Выполняем подачу текста с блочным значением из одних цифр
		ASSERT_TRUE(reader.feed("text: |\n  12\n"));
		// Вид значения, разрешённый разбором
		yaml::type_t type = yaml::type_t::UNDEFINED;
		// Вид записи значения в исходном тексте
		yaml::style_t style = yaml::style_t::PLAIN;
		/**
		 * Выполняем перебор всех событий разбора
		 */
		while(reader.next()){
			/**
			 * Если событие несёт скалярное значение с содержимым числа
			 */
			if((reader.event() == yaml::event_t::SCALAR) && (reader.value().text.compare("12\n") == 0)){
				// Запоминаем вид разрешённого значения
				type = reader.value().type;
				// Запоминаем вид записи значения
				style = reader.value().style;
			}
		}
		// Выполняем проверку того, что значение выдано строкой
		ASSERT_EQ(type, yaml::type_t::STRING);
		// Выполняем проверку того, что вид записи сохранён
		ASSERT_EQ(style, yaml::style_t::LITERAL);
	}
	/**
	 * Выполняем проверку ошибочного построения заголовка блочного значения
	 */
	{
		// Объект потокового чтения текста
		yaml::reader_t reader;
		// Выполняем проверку отказа разбора заголовка с двумя правилами усечения
		ASSERT_FALSE(reader.feed("text: |-+\n  одна\n"));
		// Выполняем проверку кода ошибки разбора
		ASSERT_EQ(reader.error(), yaml::error_t::INVALID_BLOCK_HEADER);
	}
}
/**
 * @brief Проверка разбора меток и ссылок на них
 *
 * @note Ссылки чтением не раскрываются: событие ссылки выдаётся как есть, а раскрытие
 *       её есть забота держащего документ целиком
 *
 */
TEST(CodecYamlReader, Anchors) {
	// Выполняем проверку метки над скалярным значением и ссылки на неё
	ASSERT_EQ(events("a: &я 1\nb: *я\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\n"
		"SCALAR «a»\nSCALAR «1» &я\nSCALAR «b»\nALIAS «я»\n"
		"MAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
	/**
	 * Выполняем проверку метки над построением
	 *
	 * @note Метка стоит строкою выше построения своего, и дожидается она его: событие
	 *       открытия отображения забирает её себе
	 *
	 */
	ASSERT_EQ(events("a: &я\n  x: 1\nb: *я\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\n"
		"SCALAR «a»\nMAPPING_START &я\nSCALAR «x»\nSCALAR «1»\nMAPPING_END\n"
		"SCALAR «b»\nALIAS «я»\n"
		"MAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
	// Выполняем проверку метки над значением перечня
	ASSERT_EQ(events("- &я один\n- *я\n"),
		"STREAM_START\nDOCUMENT_START\nSEQUENCE_START\n"
		"SCALAR «один» &я\nALIAS «я»\n"
		"SEQUENCE_END\nDOCUMENT_END\nSTREAM_END\n");
	/**
	 * Выполняем проверку имени метки со знаками, ей дозволенными
	 *
	 * @note Описание запрещает имени метки лишь пробельные знаки да знаки, поточные
	 *       построения размечающие: восклицательный знак ему дозволен, и `&я!!str` есть
	 *       имя целиком, а не метка со слитою меткой типа
	 *
	 */
	ASSERT_EQ(events("a: &я!!str 1\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\n"
		"SCALAR «a»\nSCALAR «1» &я!!str\n"
		"MAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
	/**
	 * Выполняем проверку отказа ссылки на метку, ещё не объявленную
	 */
	{
		// Объект потокового чтения текста
		yaml::reader_t reader;
		// Выполняем проверку отказа разбора ссылки вперёд объявления
		ASSERT_FALSE(reader.feed("a: *нет\n"));
		// Выполняем проверку кода ошибки разбора
		ASSERT_EQ(reader.error(), yaml::error_t::UNKNOWN_ALIAS);
	}
	/**
	 * Выполняем проверку отказа ссылки на метку другого документа
	 *
	 * @note Метка живёт ровно столько, сколько живёт документ, её объявивший: ссылка из
	 *       второго документа на метку первого описанием запрещена
	 *
	 */
	{
		// Объект потокового чтения текста
		yaml::reader_t reader;
		// Выполняем проверку отказа разбора ссылки через границу документа
		ASSERT_FALSE(reader.feed("---\na: &я 1\n---\nb: *я\n"));
		// Выполняем проверку кода ошибки разбора
		ASSERT_EQ(reader.error(), yaml::error_t::UNKNOWN_ALIAS);
	}
	/**
	 * Выполняем проверку отказа свойства узла над ссылкой
	 */
	{
		// Объект потокового чтения текста
		yaml::reader_t reader;
		// Выполняем проверку отказа разбора свойства над ссылкой
		ASSERT_FALSE(reader.feed("a: &я 1\nb: &б *я\n"));
		// Выполняем проверку кода ошибки разбора
		ASSERT_EQ(reader.error(), yaml::error_t::INVALID_CHARACTER);
	}
}
/**
 * @brief Проверка разбора меток типов
 *
 */
TEST(CodecYamlReader, Tags) {
	/**
	 * Выполняем проверку метки типа описания
	 *
	 * @note Сокращение `!!` раскрывается началом, описанием заданным, и наружу выдаётся
	 *       уже раскрытым: потребителю незачем знать, каким сокращением метка писана
	 *
	 */
	ASSERT_EQ(events("a: !!str 12\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\n"
		"SCALAR «a»\nSCALAR «12» <tag:yaml.org,2002:str>\n"
		"MAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
	// Выполняем проверку метки типа местной
	ASSERT_EQ(events("a: !mine 12\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\n"
		"SCALAR «a»\nSCALAR «12» <!mine>\n"
		"MAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
	// Выполняем проверку метки типа, записанной указателем дословно
	ASSERT_EQ(events("a: !<tag:x,2000:mine> 12\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\n"
		"SCALAR «a»\nSCALAR «12» <tag:x,2000:mine>\n"
		"MAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
	// Выполняем проверку метки типа вместе с меткой узла
	ASSERT_EQ(events("a: &я !!str 12\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\n"
		"SCALAR «a»\nSCALAR «12» &я <tag:yaml.org,2002:str>\n"
		"MAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
	/**
	 * Выполняем проверку перебивания схемы меткой типа
	 *
	 * @note Схема разрешает вид по записи значения и оттого лишь угадывает, а метка типа
	 *       сказывает вид прямо: `!!str 12` есть строка, схеме вопреки
	 *
	 */
	{
		// Объект потокового чтения текста
		yaml::reader_t reader;
		// Выполняем проверку разбора значения с меткой типа строки
		ASSERT_TRUE(reader.feed("a: !!str 12\n"));
		/**
		 * Выполняем перебор событий разбора до значения пары
		 */
		while(reader.next() && (reader.value().text.compare("12") != 0));
		// Выполняем проверку вида значения, меткой типа заданного
		ASSERT_EQ(reader.value().type, yaml::type_t::STRING);
	}
	/**
	 * Выполняем проверку отказа содержимого, метке типа не отвечающего
	 */
	{
		// Объект потокового чтения текста
		yaml::reader_t reader;
		// Выполняем проверку отказа разбора строки под меткой целого
		ASSERT_FALSE(reader.feed("a: !!int строка\n"));
		// Выполняем проверку кода ошибки разбора
		ASSERT_EQ(reader.error(), yaml::error_t::TAG_MISMATCH);
	}
	/**
	 * Выполняем проверку отказа скалярной метки типа над построением
	 */
	{
		// Объект потокового чтения текста
		yaml::reader_t reader;
		// Выполняем проверку отказа разбора отображения под меткой строки
		ASSERT_FALSE(reader.feed("a: !!str\n  x: 1\n"));
		// Выполняем проверку кода ошибки разбора
		ASSERT_EQ(reader.error(), yaml::error_t::TAG_MISMATCH);
	}
	/**
	 * Выполняем проверку отказа метки отображения над перечнем значений
	 *
	 * @note Метка `!!map` над перечнем есть расхождение объявленного с записанным ровно
	 *       так же, как `!!seq` над отображением: заход её отдельный, и проверка второй
	 *       первую не задевает вовсе
	 *
	 */
	{
		// Объект потокового чтения текста
		yaml::reader_t reader;
		// Выполняем проверку отказа разбора перечня под меткой отображения
		ASSERT_FALSE(reader.feed("a: !!map\n  - 1\n"));
		// Выполняем проверку кода ошибки разбора
		ASSERT_EQ(reader.error(), yaml::error_t::TAG_MISMATCH);
	}
	/**
	 * Выполняем проверку отказа метки вида над узлом пустым
	 *
	 * @note Документ, содержимого не получивший, узел свой всё же имеет - правило `e-node`
	 *       описания, - и метка вида на нём сличается наравне со всяким иным узлом
	 *
	 */
	{
		// Объект потокового чтения текста
		yaml::reader_t reader;
		// Выполняем проверку отказа разбора пустого узла под меткой логического значения
		ASSERT_FALSE(reader.feed("!!bool\n"));
		// Выполняем проверку кода ошибки разбора
		ASSERT_EQ(reader.error(), yaml::error_t::TAG_MISMATCH);
	}
	/**
	 * Выполняем проверку приятия метки пустоты над узлом пустым
	 *
	 * @note Заход этот стоит рядом нарочно: отказ, приходящий на всякую метку над пустым
	 *       узлом, отвечал бы тому же ожиданию
	 *
	 */
	{
		// Объект потокового чтения текста
		yaml::reader_t reader;
		// Выполняем проверку разбора пустого узла под меткой пустоты
		ASSERT_TRUE(reader.feed("!!null\n"));
		// Выполняем проверку того, что отказа разбор не дал
		ASSERT_EQ(reader.error(), yaml::error_t::NONE);
	}
	/**
	 * Выполняем проверку приятия метки отображения над отображением
	 *
	 * @note Заход этот стоит рядом нарочно: отказ, приходящий на всякую метку `!!map`,
	 *       отвечал бы тому же ожиданию, и порча сличения осталась бы незамечена
	 *
	 */
	{
		// Объект потокового чтения текста
		yaml::reader_t reader;
		// Выполняем проверку разбора отображения под меткой отображения
		ASSERT_TRUE(reader.feed("a: !!map\n  x: 1\n"));
		// Выполняем проверку того, что отказа разбор не дал
		ASSERT_EQ(reader.error(), yaml::error_t::NONE);
	}
	/**
	 * Выполняем проверку отказа необъявленного сокращения метки типа
	 */
	{
		// Объект потокового чтения текста
		yaml::reader_t reader;
		// Выполняем проверку отказа разбора необъявленного сокращения
		ASSERT_FALSE(reader.feed("a: !e!mine 1\n"));
		// Выполняем проверку кода ошибки разбора
		ASSERT_EQ(reader.error(), yaml::error_t::UNKNOWN_TAG_HANDLE);
	}
	/**
	 * Выполняем проверку отказа знака, записи метки типа не принадлежащего
	 */
	{
		// Объект потокового чтения текста
		yaml::reader_t reader;
		// Выполняем проверку отказа разбора метки типа с письмом иным
		ASSERT_FALSE(reader.feed("a: !своё 1\n"));
		// Выполняем проверку кода ошибки разбора
		ASSERT_EQ(reader.error(), yaml::error_t::INVALID_TAG);
	}
}
/**
 * @brief Проверка разбора директив, документу предпосланных
 *
 */
TEST(CodecYamlReader, Directives) {
	// Выполняем проверку директивы наречия текста
	ASSERT_EQ(events("%YAML 1.2\n---\na: 1\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\n"
		"SCALAR «a»\nSCALAR «1»\n"
		"MAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
	// Выполняем проверку раскрытия сокращения, директивой объявленного
	ASSERT_EQ(events("%TAG !e! tag:example.com,2000:\n---\na: !e!mine 1\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\n"
		"SCALAR «a»\nSCALAR «1» <tag:example.com,2000:mine>\n"
		"MAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
	/**
	 * Выполняем проверку правки схемы разрешения директивой наречия
	 *
	 * @details Наречие 1.1 разрешает виды иначе: `yes` там есть истина. Объявив наречие,
	 * текст сказал об этом прямо, и читать его схемою ядровой значило бы прочесть не то,
	 * что писано
	 *
	 */
	{
		// Объект потокового чтения текста
		yaml::reader_t reader;
		// Выполняем проверку разбора текста наречия 1.1
		ASSERT_TRUE(reader.feed("%YAML 1.1\n---\na: yes\n"));
		/**
		 * Выполняем перебор событий разбора до значения пары
		 */
		while(reader.next() && (reader.value().text.compare("yes") != 0));
		// Выполняем проверку вида значения, схемою наречия 1.1 разрешённого
		ASSERT_EQ(reader.value().type, yaml::type_t::BOOL);
	}
	/**
	 * Выполняем проверку возврата схемы разрешения по закрытии документа
	 *
	 * @note Наречие объявляется документом и живёт ровно столько, сколько живёт он сам:
	 *       второй документ читается схемою, настройками назначенной
	 *
	 */
	{
		// Объект потокового чтения текста
		yaml::reader_t reader;
		// Выполняем проверку разбора двух документов с разными наречиями
		ASSERT_TRUE(reader.feed("%YAML 1.1\n---\na: yes\n---\nb: yes\n"));
		/**
		 * Выполняем перебор событий разбора до значения второго документа
		 */
		while(reader.next() && (reader.value().text.compare("b") != 0));
		// Выполняем переход к значению второй пары
		ASSERT_TRUE(reader.next());
		// Выполняем проверку вида значения, схемою ядровой разрешённого
		ASSERT_EQ(reader.value().type, yaml::type_t::STRING);
	}
	/**
	 * Выполняем проверку отказа неподдерживаемого наречия текста
	 */
	{
		// Объект потокового чтения текста
		yaml::reader_t reader;
		// Выполняем проверку отказа разбора неподдерживаемого наречия
		ASSERT_FALSE(reader.feed("%YAML 2.0\n---\na: 1\n"));
		// Выполняем проверку кода ошибки разбора
		ASSERT_EQ(reader.error(), yaml::error_t::UNSUPPORTED_VERSION);
	}
	/**
	 * Выполняем проверку отказа документа с директивами, чертою не открытого
	 *
	 * @note Без черты неведомо, где кончаются директивы и начинается содержимое
	 *
	 */
	{
		// Объект потокового чтения текста
		yaml::reader_t reader;
		// Выполняем проверку отказа разбора директивы без черты за нею
		ASSERT_FALSE(reader.feed("%YAML 1.2\na: 1\n"));
		// Выполняем проверку кода ошибки разбора
		ASSERT_EQ(reader.error(), yaml::error_t::INVALID_DIRECTIVE);
	}
	/**
	 * Выполняем проверку отказа директивы посреди документа
	 */
	{
		// Объект потокового чтения текста
		yaml::reader_t reader;
		// Выполняем проверку отказа разбора директивы посреди документа
		ASSERT_FALSE(reader.feed("a: 1\n%YAML 1.2\n"));
		// Выполняем проверку кода ошибки разбора
		ASSERT_EQ(reader.error(), yaml::error_t::INVALID_DIRECTIVE);
	}
	/**
	 * Выполняем проверку отказа повторного объявления сокращения
	 */
	{
		// Объект потокового чтения текста
		yaml::reader_t reader;
		// Выполняем проверку отказа разбора повторного объявления сокращения
		ASSERT_FALSE(reader.feed("%TAG !e! tag:a\n%TAG !e! tag:b\n---\na: 1\n"));
		// Выполняем проверку кода ошибки разбора
		ASSERT_EQ(reader.error(), yaml::error_t::INVALID_DIRECTIVE);
	}
	/**
	 * Выполняем проверку пропуска директивы, чьё имя не опознано
	 *
	 * @note Описание велит пропускать такие без отказа: наречия последующие вправе завести
	 *       свои, и текст, ими писанный, читающему прежнему понятен остаётся
	 *
	 */
	ASSERT_EQ(events("%НЕВЕДОМО что\n---\na: 1\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\n"
		"SCALAR «a»\nSCALAR «1»\n"
		"MAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
}
/**
 * @brief Проверка разбора поточных построений, на многие строки растянутых
 *
 * @details Внутри скобок отступ не значит ничего, и строка, построению принадлежащая,
 * разбирается целиком им, а не отступом своим. Стопа открытых скобок держится полем
 * разбора, а не возвратностью вызовов: иначе прервать разбор концом строки и продолжить
 * его со следующей было бы нечем
 *
 */
TEST(CodecYamlReader, FlowLines) {
	// Выполняем проверку разбора перечня, на многие строки растянутого
	ASSERT_EQ(events("a: [\n  1,\n  2\n  ]\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\n"
		"SCALAR «a»\nSEQUENCE_START\nSCALAR «1»\nSCALAR «2»\nSEQUENCE_END\n"
		"MAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
	/**
	 * Выполняем проверку разбора отображения, на многие строки растянутого
	 *
	 * @note Строка за закрывающей скобкой разбирается вновь обычным порядком, и пара `b`
	 *       принадлежит тому же отображению, что и пара `a`
	 *
	 */
	ASSERT_EQ(events("a: {\n  x: 1,\n  y: два\n  }\nb: 3\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\n"
		"SCALAR «a»\nMAPPING_START\nSCALAR «x»\nSCALAR «1»\nSCALAR «y»\nSCALAR «два»\nMAPPING_END\n"
		"SCALAR «b»\nSCALAR «3»\n"
		"MAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
	// Выполняем проверку разбора вложенных построений, на многие строки растянутых
	ASSERT_EQ(events("a: [\n  [1,\n   2],\n  {k: v}\n  ]\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\n"
		"SCALAR «a»\nSEQUENCE_START\n"
		"SEQUENCE_START\nSCALAR «1»\nSCALAR «2»\nSEQUENCE_END\n"
		"MAPPING_START\nSCALAR «k»\nSCALAR «v»\nMAPPING_END\n"
		"SEQUENCE_END\nMAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
	/**
	 * Выполняем проверку примечаний внутри поточного построения
	 *
	 * @note Примечание внутри скобок дозволено, и оканчивается им строка: остаток её
	 *       содержимым построения не является
	 *
	 */
	{
		// Настройки разбора текста
		yaml::reader_t::settings_t settings;
		// Устанавливаем признак выдачи примечаний отдельным событием
		settings.emitComments = true;
		// Объект потокового чтения текста
		yaml::reader_t reader(settings);
		// Выполняем проверку разбора построения с примечаниями внутри
		ASSERT_TRUE(reader.feed("a: [ # сбоку\n  1\n  ]\n"));
		// Собираемый ряд названий событий разбора
		string result;
		/**
		 * Выполняем перебор всех собранных событий разбора
		 */
		while(reader.next()){
			// Выполняем запись названия очередного события
			result.append(yaml::name(reader.event()));
			/**
			 * Если событие несёт примечание
			 */
			if(reader.event() == yaml::event_t::COMMENT)
				// Выполняем запись содержимого примечания
				result.append(" «").append(reader.value().text).append("»");
			// Выполняем запись разделителя событий
			result.append("\n");
		}
		// Выполняем проверку выдачи примечания внутри построения
		ASSERT_NE(result.find("COMMENT «сбоку»"), string::npos) << result;
	}
	/**
	 * Выполняем проверку отказа построения, скобкой так и не закрытого
	 *
	 * @note Отказ объявляется концом текста, а не закрытием документа: закрытие выдало бы
	 *       события закрытия построений, которых текст не содержит
	 *
	 */
	{
		// Объект потокового чтения текста
		yaml::reader_t reader;
		// Выполняем проверку отказа разбора незакрытого построения
		ASSERT_FALSE(reader.feed("a: [\n  1,\n  2\n"));
		// Выполняем проверку кода ошибки разбора
		ASSERT_EQ(reader.error(), yaml::error_t::UNCLOSED_FLOW);
	}
	// Выполняем проверку метки и ссылки внутри поточного построения
	ASSERT_EQ(events("a: [&я 1, *я]\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\n"
		"SCALAR «a»\nSEQUENCE_START\nSCALAR «1» &я\nALIAS «я»\nSEQUENCE_END\n"
		"MAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
	// Выполняем проверку метки типа внутри поточного построения
	ASSERT_EQ(events("a: [!!str 1]\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\n"
		"SCALAR «a»\nSEQUENCE_START\nSCALAR «1» <tag:yaml.org,2002:str>\nSEQUENCE_END\n"
		"MAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
}
/**
 * @brief Проверка разбора простых значений, на многие строки растянутых
 *
 * @details Простое значение, добежавшее до конца строки, вправе продолжиться строкою
 * ниже, и знать о том по самой строке нечем: узнаётся это лишь отступом строки
 * следующей. Оттого выдача всякого такого значения откладывается до неё
 *
 * @note Отступ, продолжение задающий, берётся у построения, значение объемлющего, а не
 *       у строки, в которой значение началось: запись `ключ:` со значением строкою ниже
 *       ставит продолжение на тот же отступ, что и начало
 *
 */
TEST(CodecYamlReader, PlainLines) {
	// Выполняем проверку значения, продолженного строкою ниже
	ASSERT_EQ(events("key: длинное\n  продолжение\nnext: 1\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\n"
		"SCALAR «key»\nSCALAR «длинное продолжение»\nSCALAR «next»\nSCALAR «1»\n"
		"MAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
	// Выполняем проверку значения, целиком стоящего под именем своей пары
	ASSERT_EQ(events("key:\n  первая\n  вторая\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\n"
		"SCALAR «key»\nSCALAR «первая вторая»\n"
		"MAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
	/**
	 * Выполняем проверку пустой строки внутри значения
	 *
	 * @note Свёртка описанием задана так: перевод строки один обращается пробелом, а
	 *       каждый следующий остаётся переводом
	 *
	 */
	ASSERT_EQ(events("key: первая\n\n  вторая\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\n"
		"SCALAR «key»\nSCALAR «первая\nвторая»\n"
		"MAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
	/**
	 * Выполняем проверку хвостовых пустых строк значения
	 *
	 * @note Пустые строки, содержимого так и не дождавшиеся, пропадают: перевод строки
	 *       обращается содержимым лишь приходом содержимого за ним
	 *
	 */
	ASSERT_EQ(events("key: одна\n\n\nnext: 1\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\n"
		"SCALAR «key»\nSCALAR «одна»\nSCALAR «next»\nSCALAR «1»\n"
		"MAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
	// Выполняем проверку значения перечня, продолженного строкою ниже
	ASSERT_EQ(events("- один\n  продолжение\n- два\n"),
		"STREAM_START\nDOCUMENT_START\nSEQUENCE_START\n"
		"SCALAR «один продолжение»\nSCALAR «два»\n"
		"SEQUENCE_END\nDOCUMENT_END\nSTREAM_END\n");
	// Выполняем проверку значения вложенного перечня, продолженного строкою ниже
	ASSERT_EQ(events("a:\n  - один\n    продолжение\n  - два\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\n"
		"SCALAR «a»\nSEQUENCE_START\nSCALAR «один продолжение»\nSCALAR «два»\nSEQUENCE_END\n"
		"MAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
	// Выполняем проверку содержимого документа, продолженного строкою ниже
	ASSERT_EQ(events("просто строка\n  продолжение\n"),
		"STREAM_START\nDOCUMENT_START\n"
		"SCALAR «просто строка продолжение»\n"
		"DOCUMENT_END\nSTREAM_END\n");
	/**
	 * Выполняем проверку примечания, значение завершающего
	 *
	 * @note Примечание значение завершает: описание примечаний внутри значения не знает
	 *       вовсе. Выдаётся оно за значением, которым завершено
	 *
	 */
	{
		// Настройки разбора текста
		yaml::reader_t::settings_t settings;
		// Устанавливаем признак выдачи примечаний отдельным событием
		settings.emitComments = true;
		// Объект потокового чтения текста
		yaml::reader_t reader(settings);
		// Выполняем проверку разбора значения, примечанием завершённого
		ASSERT_TRUE(reader.feed("key: первая\n  вторая # сбоку\nnext: 1\n"));
		// Собираемый ряд названий событий разбора
		string result;
		/**
		 * Выполняем перебор всех собранных событий разбора
		 */
		while(reader.next()){
			// Выполняем запись названия очередного события
			result.append(yaml::name(reader.event()));
			/**
			 * Если событие несёт скалярное значение либо примечание
			 */
			if((reader.event() == yaml::event_t::SCALAR) || (reader.event() == yaml::event_t::COMMENT))
				// Выполняем запись содержимого события
				result.append(" «").append(reader.value().text).append("»");
			// Выполняем запись разделителя событий
			result.append("\n");
		}
		// Выполняем проверку выдачи значения прежде примечания, его завершившего
		ASSERT_EQ(result,
			"STREAM_START\nDOCUMENT_START\nMAPPING_START\n"
			"SCALAR «key»\nSCALAR «первая вторая»\nCOMMENT «сбоку»\nSCALAR «next»\nSCALAR «1»\n"
			"MAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
	}
	/**
	 * Выполняем проверку положения значения, на многие строки растянутого
	 *
	 * @note Событие ставится там, где значение окончилось, а стоит оно там, где началось:
	 *       потребителю указывать надлежит на начало записи, а не на конец её
	 *
	 */
	{
		// Объект потокового чтения текста
		yaml::reader_t reader;
		// Выполняем проверку разбора значения, на две строки растянутого
		ASSERT_TRUE(reader.feed("key: длинное\n  продолжение\n"));
		/**
		 * Выполняем перебор событий разбора до значения пары
		 */
		while(reader.next() && (reader.value().text.compare("длинное продолжение") != 0));
		// Выполняем проверку строки, где значение началось
		ASSERT_EQ(reader.value().location.line, 1u);
		// Выполняем проверку положения начала значения в строке
		ASSERT_EQ(reader.value().location.column, 6u);
	}
	/**
	 * Выполняем проверку отказа пары внутри простого значения
	 *
	 * @note Простое значение разделителя имени пары нести не вправе вовсе: неведомо, пара
	 *       ли это внутри значения либо значение с двоеточием
	 *
	 */
	{
		// Объект потокового чтения текста
		yaml::reader_t reader;
		// Выполняем проверку отказа разбора пары внутри значения
		ASSERT_FALSE(reader.feed("key: первая\n  вторая: 1\n"));
		// Выполняем проверку кода ошибки разбора
		ASSERT_EQ(reader.error(), yaml::error_t::INVALID_CHARACTER);
	}
	/**
	 * Выполняем проверку принятия черты записи перечня внутри простого значения
	 *
	 * @details Запрет черты касается лишь первого знака простого значения: описание
	 * ограничивает `ns-plain-first`, а строки последующие собираются знаками
	 * `ns-plain-char`, среди коих черта дозволена. Строка глубже отступа объемлющего
	 * построения записью перечня быть не может - записи стоят отступом своим
	 *
	 * @note Прежде тут стоял отказ с доводом, будто записи эти описанием запрещены
	 *       прямо. Довод проверки не выдержал: libyaml и libfyaml обе складывают такую
	 *       строку в значение. Двоеточие же внутри значения обе отвергают - оттого
	 *       проверка выше отказ свой и сохраняет
	 *
	 */
	ASSERT_EQ(events("key: первая\n  - один\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\nSCALAR «key»\nSCALAR «первая - один»\n"
		"MAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
}
/**
 * @brief Проверка отказа приведения кодировки посреди текста
 *
 * @details Приведение переносит в накопитель всё, что успело прочесть до битой
 * последовательности, и строки те разобрать надлежит прежде отказа: при подаче по байту
 * они разобраны были бы кусками прежними, и отказ пришёл бы уже за ними
 *
 * @note Расхождение это нашёл ворошитель нарезки: подача целиком выдавала одно событие,
 *       а подача по байту - тринадцать
 *
 */
TEST(CodecYamlReader, BrokenEncoding) {
	// Разбираемый текст с битой последовательностью посреди его
	const string text("a: 1\nb: 2\nc: \xE6\xBB\x64\n");
	// Объект потокового чтения текста
	yaml::reader_t reader;
	// Выполняем проверку отказа разбора битой последовательности
	ASSERT_FALSE(reader.feed(text));
	// Выполняем проверку кода ошибки разбора
	ASSERT_EQ(reader.error(), yaml::error_t::INVALID_ENCODING);
	// Собираемый ряд названий событий разбора
	string result;
	/**
	 * Выполняем перебор всех собранных событий разбора
	 */
	while(reader.next()){
		// Выполняем запись названия очередного события
		result.append(yaml::name(reader.event()));
		/**
		 * Если событие несёт скалярное значение
		 */
		if(reader.event() == yaml::event_t::SCALAR)
			// Выполняем запись содержимого события
			result.append(" «").append(reader.value().text).append("»");
		// Выполняем запись разделителя событий
		result.append("\n");
	}
	/**
	 * Выполняем проверку выдачи строк, прочитанных до битой последовательности
	 *
	 * @note Строка последняя, битую последовательность несущая, не выдаётся: прочитана
	 *       она не была. Не выдаются и события закрытия - текст окончен отказом, а не
	 *       концом своим, и закрывать построения было бы неправдой
	 *
	 * @note Значение `2` не выдаётся тоже, и это верно: простое значение, до конца строки
	 *       добежавшее, вправе прирасти строкою ниже, и выдача его отложена. Строка
	 *       следующая пришла битой, отложенное так и не выдано, а отказ выдать его не
	 *       вправе - неведомо, чем оно кончилось бы
	 *
	 */
	ASSERT_EQ(result,
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\n"
		"SCALAR «a»\nSCALAR «1»\nSCALAR «b»\n");
	// Признак успешного разбора текста, поданного по байту
	bool piece = false;
	// Выполняем проверку того, что нарезка исход разбора не изменила
	ASSERT_EQ(events(text, 1, piece), events(text, text.size(), piece));
}
/**
 * @brief Проверка отсчёта отступа блочного значения от объемлющего построения
 *
 * @details Содержимое блочного значения обязано стоять глубже объемлющего построения, а
 *          не глубже начала строки: написание `- имя: |` кладёт отображение на отступ два,
 *          строку же открывает черта на отступе ноль. Отсчёт от строки брал бы содержимым
 *          и следующую пару того же отображения. Указатель отступа заголовка отсчитывается
 *          оттуда же
 *
 * @note Нашёл это ворошитель сличением перезаписи: пара, за пустым блочным значением
 *       стоящая, уходила содержимым его, а указатель отступа съезжал круг от круга
 *
 */
TEST(CodecYamlReader, BlockOuterIndent) {
	// Выполняем проверку окончания пустого блочного значения парой того же отображения
	ASSERT_EQ(events("- b: |+\n  port: 1\n"),
		"STREAM_START\nDOCUMENT_START\nSEQUENCE_START\nMAPPING_START\n"
		"SCALAR «b»\nSCALAR «»\nSCALAR «port»\nSCALAR «1»\n"
		"MAPPING_END\nSEQUENCE_END\nDOCUMENT_END\nSTREAM_END\n");
	// Выполняем проверку окончания непустого блочного значения парой того же отображения
	ASSERT_EQ(events("- b: |\n    x\n  port: 1\n"),
		"STREAM_START\nDOCUMENT_START\nSEQUENCE_START\nMAPPING_START\n"
		"SCALAR «b»\nSCALAR «x\n»\nSCALAR «port»\nSCALAR «1»\n"
		"MAPPING_END\nSEQUENCE_END\nDOCUMENT_END\nSTREAM_END\n");
	/**
	 * Выполняем проверку отсчёта указателя отступа от объемлющего построения
	 *
	 * @note Отображение стоит на отступе два, указатель задаёт ещё два, и содержимое
	 *       начинается с отступа четыре: три пробела перед записью суть содержимое её
	 *
	 */
	ASSERT_EQ(events("- b: |2\n       99\n"),
		"STREAM_START\nDOCUMENT_START\nSEQUENCE_START\nMAPPING_START\n"
		"SCALAR «b»\nSCALAR «   99\n»\n"
		"MAPPING_END\nSEQUENCE_END\nDOCUMENT_END\nSTREAM_END\n");
}
/**
 * @brief Проверка отказа записи перечня в строке имени пары
 *
 * @details Перечень блочного построения строки имени своей пары не занимает: записи
 *          его отделяются переводом строки и стоят отступом своим
 *
 * @note Нашёл это ворошитель правкой дерева, а сличение подтвердило: libyaml отвечает
 *       отказом «block sequence entries are not allowed in this context», а чтение
 *       выдавало перечень, отступ какого исходному тексту не отвечает
 *
 */
TEST(CodecYamlReader, SequenceOnKeyLine) {
	// Выполняем проверку отказа черты записи перечня за именем пары
	ASSERT_EQ(events("key: - a\n"),
		"STREAM_START\n"
		"ОТКАЗ a sequence and a mapping are mixed at the same level строка 1 знак 6\n");
	// Выполняем проверку отказа одинокой черты за именем пары
	ASSERT_EQ(events("key: -\n"),
		"STREAM_START\n"
		"ОТКАЗ a sequence and a mapping are mixed at the same level строка 1 знак 6\n");
	/**
	 * Выполняем проверку принятия перечня строкою ниже имени пары
	 *
	 * @note Написание это описанием дозволено: перечень стоит на отступе имени своей
	 *       пары, и отказ обязан отделять его от черты в строке имени
	 *
	 */
	ASSERT_EQ(events("key:\n- a\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\nSCALAR «key»\nSEQUENCE_START\nSCALAR «a»\n"
		"SEQUENCE_END\nMAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
	/**
	 * Выполняем проверку принятия отрицательного числа значением пары
	 *
	 * @note Черта записи перечня отделяется пробелом, а черта числа - нет: отказ обязан
	 *       различать их, иначе всякое отрицательное число стало бы отказом
	 *
	 */
	ASSERT_EQ(events("key: -5\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\nSCALAR «key»\nSCALAR «-5»\n"
		"MAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
	/**
	 * Выполняем проверку принятия поточного перечня в строке имени пары
	 *
	 * @note Поточное построение строку имени занимать вправе: скобки отступом не ведают
	 *
	 */
	ASSERT_EQ(events("key: [1]\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\nSCALAR «key»\nSEQUENCE_START\nSCALAR «1»\n"
		"SEQUENCE_END\nMAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
	/**
	 * Выполняем проверку принятия сжатого написания записи перечня
	 *
	 * @note Черта за чертою дозволена: перечень внутри перечня строку делить вправе,
	 *       и запрет касается лишь строки имени пары
	 *
	 */
	ASSERT_EQ(events("- - a\n"),
		"STREAM_START\nDOCUMENT_START\nSEQUENCE_START\nSEQUENCE_START\nSCALAR «a»\n"
		"SEQUENCE_END\nSEQUENCE_END\nDOCUMENT_END\nSTREAM_END\n");
}
/**
 * @brief Проверка отказа значения на отступе открытого перечня
 *
 * @details Перечень несёт одни записи свои, чертою объявленные: значение, на отступе
 *          его стоящее и чертою не объявленное, ни записью перечня не является, ни
 *          объемлющему построению не принадлежит — отступ у него не тот
 *
 * @note Нашёл это ворошитель правкой дерева, а сличение подтвердило: libyaml отвечает
 *       отказом «could not find expected ':'», libfyaml — «invalid scalar at the end
 *       of block sequence», а чтение выдавало значение записью перечня молча
 *
 */
TEST(CodecYamlReader, SequenceScalar) {
	// Выполняем проверку отказа значения, чертою записи не объявленного
	ASSERT_EQ(events("a:\n  - x\n  y\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\nSCALAR «a»\nSEQUENCE_START\nSCALAR «x»\n"
		"ОТКАЗ the indentation fits none of the opened levels строка 3 знак 3\n");
	/**
	 * Выполняем проверку отказа значения, чертою открывающегося
	 *
	 * @note Черта, пробелом не отделённая, записи перечня не объявляет: `-e` есть
	 *       значение простое, и отказ обязан прийти ему наравне с прочими
	 *
	 */
	ASSERT_EQ(events("a:\n  - x\n  -e\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\nSCALAR «a»\nSEQUENCE_START\nSCALAR «x»\n"
		"ОТКАЗ the indentation fits none of the opened levels строка 3 знак 3\n");
	/**
	 * Выполняем проверку отказа значения глубже отступа перечня
	 *
	 * @note Отступ, ни одному уровню не отвечающий, libyaml отвергает отказом «did not
	 *       find expected '-' indicator»: значение глубже перечня есть либо значение
	 *       записи его, либо продолжение простого значения, а тут ни то, ни другое
	 *
	 */
	ASSERT_EQ(events("-\n  -\n 9\n"),
		"STREAM_START\nDOCUMENT_START\nSEQUENCE_START\nSEQUENCE_START\n"
		"ОТКАЗ the indentation fits none of the opened levels строка 3 знак 2\n");
	/**
	 * Выполняем проверку принятия значения записи перечня строкою ниже черты
	 *
	 * @note Значение это стоит глубже отступа перечня по праву: черта его объявила, и
	 *       отказ обязан отделять его от значения, чертою не объявленного
	 *
	 */
	ASSERT_EQ(events("-\n  x\n"),
		"STREAM_START\nDOCUMENT_START\nSEQUENCE_START\nSCALAR «x»\n"
		"SEQUENCE_END\nDOCUMENT_END\nSTREAM_END\n");
	/**
	 * Выполняем проверку принятия продолжения простого значения
	 *
	 * @note Простое значение вправе продолжиться строкою ниже, и отступ продолжения
	 *       глубже отступа перечня: отказ обязан отделять продолжение от значения,
	 *       чертою не объявленного
	 *
	 */
	ASSERT_EQ(events("a:\n  - x\n    y\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\nSCALAR «a»\nSEQUENCE_START\nSCALAR «x y»\n"
		"SEQUENCE_END\nMAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
	/**
	 * Выполняем проверку принятия пары с пустым именем внутри записи перечня
	 *
	 * @note Эталонные реализации тут расходятся: libfyaml запись принимает, libyaml
	 *       отвечает отказом «did not find expected key». Описание наречия 1.2 пару с
	 *       пустым именем дозволяет, и принимается она вслед за libfyaml
	 *
	 */
	ASSERT_EQ(events("a:\n  - :\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\nSCALAR «a»\nSEQUENCE_START\nMAPPING_START\n"
		"SCALAR «»\nSCALAR «»\nMAPPING_END\nSEQUENCE_END\nMAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
}
/**
 * @brief Проверка отказа записи, глубже завершённой пары стоящей
 *
 * @details Отображение глубже открытого построения заводится лишь значением пары,
 *          объявленной прежде: написание `имя:` со значением строкою ниже того и
 *          требует. Пара же, стоящая глубже уже завершённой пары, значением быть
 *          некому, и описание такое написание запрещает
 *
 * @note Нашёл это ворошитель правкой дерева, а сличение подтвердило: libyaml и
 *       libfyaml отвечают отказом «did not find expected key», а чтение выдумывало
 *       вложенное отображение молча - дерево выходило исходному тексту не отвечающим
 *
 */
TEST(CodecYamlReader, DeeperEntry) {
	// Выполняем проверку отказа пары глубже завершённой пары с поточным значением
	ASSERT_EQ(events("a:\n  b: {x: 1}\n      c: 2\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\nSCALAR «a»\nMAPPING_START\nSCALAR «b»\n"
		"MAPPING_START\nSCALAR «x»\nSCALAR «1»\nMAPPING_END\n"
		"ОТКАЗ the indentation fits none of the opened levels строка 3 знак 7\n");
	// Выполняем проверку отказа пары глубже завершённой пары через пустую строку
	ASSERT_EQ(events("a:\n  b: {x: 1}\n\n      c: 2\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\nSCALAR «a»\nMAPPING_START\nSCALAR «b»\n"
		"MAPPING_START\nSCALAR «x»\nSCALAR «1»\nMAPPING_END\n"
		"ОТКАЗ the indentation fits none of the opened levels строка 4 знак 7\n");
	// Выполняем проверку отказа пары глубже завершённой пары с перечнем значением
	ASSERT_EQ(events("a:\n  b: [1]\n    c: 2\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\nSCALAR «a»\nMAPPING_START\nSCALAR «b»\n"
		"SEQUENCE_START\nSCALAR «1»\nSEQUENCE_END\n"
		"ОТКАЗ the indentation fits none of the opened levels строка 3 знак 5\n");
	/**
	 * Выполняем проверку принятия вложенности в четыре уровня
	 *
	 * @note Отказ обязан отделять написание запрещённое от вложенности обыкновенной:
	 *       всякий уровень её стоит глубже прежнего, и запрет без этого разбора съел
	 *       бы вложенность целиком
	 *
	 */
	ASSERT_EQ(events("a:\n  b:\n    c: 1\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\nSCALAR «a»\nMAPPING_START\nSCALAR «b»\n"
		"MAPPING_START\nSCALAR «c»\nSCALAR «1»\n"
		"MAPPING_END\nMAPPING_END\nMAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
	// Выполняем проверку принятия пары внутри записи перечня
	ASSERT_EQ(events("- a: 1\n  b: 2\n"),
		"STREAM_START\nDOCUMENT_START\nSEQUENCE_START\nMAPPING_START\n"
		"SCALAR «a»\nSCALAR «1»\nSCALAR «b»\nSCALAR «2»\n"
		"MAPPING_END\nSEQUENCE_END\nDOCUMENT_END\nSTREAM_END\n");
}
/**
 * @brief Проверка свёртки переводов строк блочного значения
 *
 * @details Свёртка складывает строки пробелом, а последовательность переводов
 *          уменьшает на один. Применяется она лишь тогда, когда обе строки,
 *          переводом разделяемые, стоят ровно на отступе содержимого: строка,
 *          стоящая глубже, свёртке не подлежит ни собою, ни соседкой своей, и
 *          переводы вокруг неё сохраняются все до единого
 *
 * @note Нашлось это сличением со стендами соперников: выдача расходилась с libyaml
 *       и libfyaml, а те между собою сходились. Расхождение оказалось изъяном
 *       разбора - пустая строка давала два перевода вместо одного, а перевод за
 *       строкой, глубже стоящей, сворачивался пробелом, - и все шесть случаев,
 *       здесь закреплённых, сличены с выдачею обеих эталонных реализаций
 *
 */
TEST(CodecYamlReader, FoldedBreaks) {
	// Выполняем проверку свёртки одной пустой строки в один перевод
	ASSERT_EQ(events(">\n  a\n  b\n\n  c\n"),
		"STREAM_START\nDOCUMENT_START\nSCALAR «a b\nc\n»\nDOCUMENT_END\nSTREAM_END\n");
	// Выполняем проверку сохранения переводов вокруг строки, глубже стоящей
	ASSERT_EQ(events(">\n  a\n   b\n  c\n"),
		"STREAM_START\nDOCUMENT_START\nSCALAR «a\n b\nc\n»\nDOCUMENT_END\nSTREAM_END\n");
	// Выполняем проверку свёртки двух пустых строк в два перевода
	ASSERT_EQ(events(">\n  a\n\n\n  b\n"),
		"STREAM_START\nDOCUMENT_START\nSCALAR «a\n\nb\n»\nDOCUMENT_END\nSTREAM_END\n");
	// Выполняем проверку сохранения пустой строки между строками, глубже стоящими
	ASSERT_EQ(events(">\n  a\n   b\n\n   c\n"),
		"STREAM_START\nDOCUMENT_START\nSCALAR «a\n b\n\n c\n»\nDOCUMENT_END\nSTREAM_END\n");
	// Выполняем проверку свёртки при усечении переводов, содержимое завершающих
	ASSERT_EQ(events(">-\n  a\n\n  b\n"),
		"STREAM_START\nDOCUMENT_START\nSCALAR «a\nb»\nDOCUMENT_END\nSTREAM_END\n");
	// Выполняем проверку сохранения пустых строк, содержимому предпосланных
	ASSERT_EQ(events(">\n\n  a\n"),
		"STREAM_START\nDOCUMENT_START\nSCALAR «\na\n»\nDOCUMENT_END\nSTREAM_END\n");
	/**
	 * Выполняем проверку сохранения переводов у значения, переводы хранящего
	 *
	 * @note Свёртка вида этого не касается вовсе: переводы сохраняются все, и правка
	 *       свёртки обязана оставить их нетронутыми
	 *
	 */
	ASSERT_EQ(events("|\n  a\n\n  b\n"),
		"STREAM_START\nDOCUMENT_START\nSCALAR «a\n\nb\n»\nDOCUMENT_END\nSTREAM_END\n");
}
/**
 * @brief Проверка сличения метки типа с видом поточного построения
 *
 * @details Сличение это едино для построений блочных и поточных: метка `!!str` над
 *          перечнем есть расхождение объявленного с записанным где угодно
 *
 * @note Нашёл это ворошитель сличением перезаписи: поточное построение метку не сличало
 *       вовсе, и текст, чтением принятый, перезаписью отвергался
 *
 */
TEST(CodecYamlReader, FlowTags) {
	// Выполняем проверку отказа метки скалярного значения над поточным перечнем
	ASSERT_EQ(events("- !!str [ 1 ]\n"),
		"STREAM_START\n"
		"ОТКАЗ the content does not fit the type given by the tag строка 1 знак 9\n");
	// Выполняем проверку отказа метки перечня над поточным отображением
	ASSERT_EQ(events("- !!seq { a: 1 }\n"),
		"STREAM_START\n"
		"ОТКАЗ the content does not fit the type given by the tag строка 1 знак 9\n");
	// Выполняем проверку принятия метки перечня над поточным перечнем
	ASSERT_EQ(events("- !!seq [ 1 ]\n"),
		"STREAM_START\nDOCUMENT_START\nSEQUENCE_START\nSEQUENCE_START <tag:yaml.org,2002:seq>\nSCALAR «1»\n"
		"SEQUENCE_END\nSEQUENCE_END\nDOCUMENT_END\nSTREAM_END\n");
	// Выполняем проверку отказа метки скалярного значения над вложенным поточным перечнем
	ASSERT_EQ(events("- [ !!str [ 1 ] ]\n"),
		"STREAM_START\n"
		"ОТКАЗ the content does not fit the type given by the tag строка 1 знак 11\n");
}
/**
 * @brief Проверка отказа скалярного значения, парою отображения не объявленного
 *
 * @details Значение, на отступе открытого отображения стоящее и двоеточия за собою не
 *          имеющее, ни именем пары не является, ни значением её. Разбор ронял его молча,
 *          и строка пропадала из дерева бесследно. Отказ этот отвечает rapidyaml с
 *          libyaml: обе отвергают такое написание. Нашёл это ворошитель правкой дерева
 *
 */
TEST(CodecYamlReader, KeylessScalar) {
	// Объект дерева документа
	yaml::document_t doc;
	// Выполняем проверку отказа значения без имени под парою отображения
	ASSERT_FALSE(doc.parse("a: 1\nb\n"));
	// Выполняем проверку кода отказа разбора
	ASSERT_EQ(doc.error(), yaml::error_t::INVALID_INDENTATION);
	// Выполняем проверку отказа значения без имени внутри записи перечня
	ASSERT_FALSE(doc.parse("- a: 1\n  b\n"));
	// Выполняем проверку отказа значения без имени за вложенным отображением
	ASSERT_FALSE(doc.parse("- value:\n   имя: текст\n  о\n"));
	// Выполняем проверку того, что продолжение простого значения отказа не даёт
	ASSERT_TRUE(doc.parse("a: текст\n  продолжение\n"));
	// Выполняем проверку собранного простого значения
	ASSERT_EQ(doc.root().at("/a").text(), "текст продолжение");
	// Выполняем проверку того, что вложенное отображение отказа не даёт
	ASSERT_TRUE(doc.parse("a:\n  b: 1\n"));
	// Выполняем проверку того, что примечание между парами отказа не даёт
	ASSERT_TRUE(doc.parse("a: 1\n\n# примечание\nb: 2\n"));
}
/**
 * @brief Проверка строгости чтения, сличением с эталоном вскрытой
 *
 * @details Случаи эти взяты из набора yaml-test-suite: тексты негодные, какие чтение
 *          принимало молча. Ворошитель их не ловил и поймать не мог - он сличает нас с
 *          нами же, а тут мы неверно понимали стандарт
 *
 */
TEST(CodecYamlReader, Strictness) {
	// Объект дерева документа
	yaml::document_t doc;
	/**
	 * Выполняем проверку отказа содержимого за чертой конца документа
	 *
	 * @note Черта конца занимает строку свою целиком: описанием за нею дозволено одно
	 *       примечание. Прежде слово `invalid` пропадало из потока бесследно
	 *
	 */
	ASSERT_FALSE(doc.parse("---\nkey: value\n... invalid\n"));
	// Выполняем проверку того, что примечание за чертою конца дозволено
	ASSERT_TRUE(doc.parse("---\nkey: value\n... # примечание\n"));
	// Выполняем проверку того, что черта конца сама по себе дозволена
	ASSERT_TRUE(doc.parse("---\nkey: value\n...\n"));
	/**
	 * Выполняем проверку отказа примечания без пробела перед ним
	 *
	 * @note Знак примечания дозволен лишь за пробельным знаком либо с начала строки:
	 *       запись `]#invalid` примечания не открывает
	 *
	 */
	ASSERT_FALSE(doc.parse("---\n[ a, b, c, ]#invalid\n"));
	// Выполняем проверку того, что примечание за пробелом дозволено
	ASSERT_TRUE(doc.parse("---\n[ a, b, c, ] # примечание\n"));
	/**
	 * Выполняем проверку отказа значения, знаком примечания открытого
	 *
	 * @note Внутри построения знак этот значения не открывает, а примечанием там он
	 *       тоже не является - пробела перед ним нет
	 *
	 */
	ASSERT_FALSE(doc.parse("---\n[ a, b, c,#invalid\n]\n"));
	// Выполняем проверку того, что примечание внутри построения дозволено
	ASSERT_TRUE(doc.parse("---\n[ a, b, c, # примечание\n]\n"));
	/**
	 * Выполняем проверку того, что знак примечания внутри значения дозволен
	 *
	 * @note Запись `this is#not` есть простое значение целиком: примечания знак тот не
	 *       открывает, пробела перед ним нет
	 *
	 */
	ASSERT_TRUE(doc.parse("this is#not: a comment\n"));
	// Выполняем проверку собранного значения с знаком примечания внутри
	ASSERT_EQ(doc.root().at("/this is#not").text(), "a comment");
}
/**
 * @brief Проверка строгости поточных построений и директив
 *
 * @details Случаи взяты из набора yaml-test-suite и сверены с rapidyaml: тексты
 *          негодные, какие чтение принимало молча
 *
 */
TEST(CodecYamlReader, FlowStrictness) {
	// Объект дерева документа
	yaml::document_t doc;
	/**
	 * Выполняем проверку отказа пустой записи построения
	 *
	 * @note Разделитель отделяет записи друг от друга, и двум разделителям подряд
	 *       отделять нечего. Запятая перед скобкою закрывающей дозволена - она записи
	 *       не открывает, а закрывает последнюю
	 *
	 */
	ASSERT_FALSE(doc.parse("[ a, b, c, , ]\n"));
	// Выполняем проверку отказа построения об одной запятой
	ASSERT_FALSE(doc.parse("[ , ]\n"));
	// Выполняем проверку отказа пустой записи отображения
	ASSERT_FALSE(doc.parse("{ a: 1, , }\n"));
	// Выполняем проверку того, что запятая перед скобкою дозволена
	ASSERT_TRUE(doc.parse("[ a, b, c, ]\n"));
	// Выполняем проверку количества записей построения
	ASSERT_EQ(doc.root().size(), 3);
	/**
	 * Выполняем проверку отказа продолжения построения на отступе объемлющего
	 *
	 * @note Содержимое построения обязано стоять глубже построения блочного, его
	 *       объемлющего: иначе строка читалась бы и продолжением, и парою нового
	 *       отображения. Отвечает rapidyaml отказом «bad indentation»
	 *
	 */
	ASSERT_FALSE(doc.parse("flow: [a,\nb,\nc]\n"));
	// Выполняем проверку того, что продолжение глубже отступа дозволено
	ASSERT_TRUE(doc.parse("flow: [a,\n  b,\n  c]\n"));
	// Выполняем проверку количества записей построения
	ASSERT_EQ(doc.root().at("/flow").size(), 3);
	/**
	 * Выполняем проверку отказа черты документа внутри построения
	 *
	 * @note Черты эти внутри скобок содержимым не являются и построения не закрывают
	 *
	 */
	ASSERT_FALSE(doc.parse("[\n--- ,\n...\n]\n"));
	/**
	 * Выполняем проверку отказа директив без документа за ними
	 *
	 * @note Описание велит документу с директивами открываться чертою прямо
	 *
	 */
	ASSERT_FALSE(doc.parse("%YAML 1.2\n"));
	// Выполняем проверку отказа директивы с одною чертою конца за нею
	ASSERT_FALSE(doc.parse("%YAML 1.2\n...\n"));
	// Выполняем проверку того, что директива с чертою начала дозволена
	ASSERT_TRUE(doc.parse("%YAML 1.2\n---\n"));
}
/**
 * @brief Проверка строгости имён пар, примечаний и черт записей
 *
 * @details Случаи взяты из набора yaml-test-suite и сверены с rapidyaml
 *
 */
TEST(CodecYamlReader, ColonStrictness) {
	// Объект дерева документа
	yaml::document_t doc;
	/**
	 * Выполняем проверку отказа двух имён пар в одной строке
	 *
	 * @note Запись `a: b: c` двусмысленна: неведомо, пара ли это со значением `b: c`
	 *       либо отображение внутри пары. Отвечает rapidyaml отказом «two consecutive
	 *       keys»
	 *
	 */
	ASSERT_FALSE(doc.parse("a: b: c: d\n"));
	// Выполняем проверку отказа второго имени пары в ограде
	ASSERT_FALSE(doc.parse("---\na: 'b': c\n"));
	/**
	 * Выполняем проверку того, что двоеточие без пробела разделителем не является
	 */
	ASSERT_TRUE(doc.parse("время: 12:30\nадрес: http://example.com\n"));
	// Выполняем проверку собранного значения с двоеточием внутри
	ASSERT_EQ(doc.root().at("/адрес").text(), "http://example.com");
	// Выполняем проверку того, что пара внутри записи перечня дозволена
	ASSERT_TRUE(doc.parse("- a: b\n"));
	// Выполняем проверку того, что поточное отображение в строке имени дозволено
	ASSERT_TRUE(doc.parse("a: {b: c}\n"));
	/**
	 * Выполняем проверку отказа примечания без пробела за оградою значения
	 */
	ASSERT_FALSE(doc.parse("key: \"value\"# invalid\n"));
	// Выполняем проверку того, что примечание за пробелом дозволено
	ASSERT_TRUE(doc.parse("key: \"value\" # примечание\n"));
	/**
	 * Выполняем проверку отказа примечания, к заголовку блочного значения приклеенного
	 */
	ASSERT_FALSE(doc.parse("block: ># comment\n  scalar\n"));
	// Выполняем проверку того, что примечание за заголовком дозволено
	ASSERT_TRUE(doc.parse("block: > # примечание\n  scalar\n"));
	/**
	 * Выполняем проверку отказа одинокой черты записи внутри построения
	 *
	 * @note Внутри скобок черта смысла не имеет - записи там отделяет запятая, - а
	 *       простым значением она быть не вправе. Отвечает rapidyaml отказом «invalid
	 *       scalar»
	 *
	 */
	ASSERT_FALSE(doc.parse("[-]\n"));
	// Выполняем проверку отказа черт записей построения перечня
	ASSERT_FALSE(doc.parse("[-, -]\n"));
	// Выполняем проверку того, что отрицательное число под правило не подпадает
	ASSERT_TRUE(doc.parse("[a, -1]\n"));
	// Выполняем проверку собранного отрицательного числа
	ASSERT_EQ(doc.root()[1].text(), "-1");
}
/**
 * @brief Проверка строгости отступа пустых строк блочного значения
 *
 * @details Случаи взяты из набора yaml-test-suite (5LLU, S98Z, W9L4) и сверены с rapidyaml
 *
 */
TEST(CodecYamlReader, BlockPadding) {
	// Объект дерева документа
	yaml::document_t doc;
	/**
	 * Выполняем проверку отказа пустой строки, первой непустой строки глубже
	 *
	 * @note Отступ содержимого, заголовком не заданный, берётся по первой непустой
	 *       строке; строка пустая, её глубже стоящая, оказалась бы содержимым с
	 *       отступом, ничем не подтверждённым. Отвечает rapidyaml отказом «first
	 *       non-empty block line should have at least the original indentation»
	 *
	 */
	ASSERT_FALSE(doc.parse("block scalar: >\n \n  \n   \n invalid\n"));
	// Выполняем проверку отказа того же написания с примечанием содержимым
	ASSERT_FALSE(doc.parse("empty block scalar: >\n \n  \n   \n # comment\n"));
	// Выполняем проверку отказа того же написания у дословного блочного значения
	ASSERT_FALSE(doc.parse("---\nblock scalar: |\n     \n  more spaces\n  are invalid\n"));
	/**
	 * Выполняем проверку того, что пустая строка мельче содержимого дозволена
	 */
	ASSERT_TRUE(doc.parse("block: |\n\n  a\n\n  b\n"));
	// Выполняем проверку собранного содержимого с пустыми строками
	ASSERT_EQ(doc.root().at("/block").text(), "\na\n\nb\n");
	/**
	 * Выполняем проверку того, что правило не касается строк за содержимым
	 *
	 * @note Пустая строка, стоящая глубже содержимого, но за первою непустою строкой
	 *       его, отступа не задаёт и содержимому принадлежит пустотою своей
	 *
	 */
	ASSERT_TRUE(doc.parse("block: |\n  a\n      \n  b\n"));
	// Выполняем проверку того, что заданный заголовком отступ правилу не подлежит
	ASSERT_TRUE(doc.parse("block: |2\n   \n  a\n"));
}
/**
 * @brief Проверка строгости меток типа да строки черты начала документа
 *
 * @details Случаи взяты из набора yaml-test-suite (U99R, CXX2, 9KBC) и сверены с rapidyaml
 *
 */
TEST(CodecYamlReader, HeaderStrictness) {
	// Объект дерева документа
	yaml::document_t doc;
	/**
	 * Выполняем проверку отказа запятой в записи сокращения метки типа
	 *
	 * @note Знаки ограды поточных построений записи сокращения не принадлежат: вне
	 *       построения запятая свойству чужая
	 *
	 */
	ASSERT_FALSE(doc.parse("- !!str, xxx\n"));
	/**
	 * Выполняем проверку того, что внутри построения запятая метку типа завершает
	 */
	ASSERT_TRUE(doc.parse("[!!str, xxx]\n"));
	// Выполняем проверку того, что запись, одною меткою занятая, значением выдана
	ASSERT_EQ(doc.root().size(), 2);
	// Выполняем проверку пустоты значения, одною меткою занятого
	ASSERT_TRUE(doc.root()[0].text().empty());
	// Выполняем проверку второго значения построения
	ASSERT_EQ(doc.root()[1].text(), "xxx");
	// Выполняем проверку того, что метка перед скобкой закрывающей значение даёт
	ASSERT_TRUE(doc.parse("[a, !!str]\n"));
	// Выполняем проверку количества записей построения
	ASSERT_EQ(doc.root().size(), 2);
	/**
	 * Выполняем проверку отказа блочного отображения на строке черты начала документа
	 *
	 * @note Отступ построения отсчитывался бы от черты, а не от начала строки, и
	 *       продолжение строкою ниже читать нечем
	 *
	 */
	ASSERT_FALSE(doc.parse("--- key1: value1\n    key2: value2\n"));
	// Выполняем проверку отказа отображения на строке черты и без продолжения
	ASSERT_FALSE(doc.parse("--- a: b\n"));
	// Выполняем проверку отказа отображения с меткою на строке черты
	ASSERT_FALSE(doc.parse("--- &метка a: b\n"));
	// Выполняем проверку отказа записи перечня на строке черты
	ASSERT_FALSE(doc.parse("--- - a\n"));
	/**
	 * Выполняем проверку того, что простой скаляр на строке черты дозволен
	 */
	ASSERT_TRUE(doc.parse("--- простая\n"));
	// Выполняем проверку собранного скаляра
	ASSERT_EQ(doc.root().text(), "простая");
	// Выполняем проверку того, что поточное построение на строке черты дозволено
	ASSERT_TRUE(doc.parse("--- [a]\n"));
	// Выполняем проверку собранного построения
	ASSERT_EQ(doc.root()[0].text(), "a");
}
/**
 * @brief Проверка строгости свойств узла перед блочным построением
 *
 * @details Случаи взяты из набора yaml-test-suite (SY6V, GT5M)
 *
 */
TEST(CodecYamlReader, PropertyStrictness) {
	// Объект дерева документа
	yaml::document_t doc;
	/**
	 * Выполняем проверку отказа свойств узла в строке черты записи перечня
	 *
	 * @details Свойства блочного построения отделяются от него переводом строки: правило
	 * `s-l+block-collection` описания ставит между ними `s-l-comments`, а тот перевода
	 * строки требует
	 *
	 * @note Отвечает rapidyaml отказом. Написание `- &метка - запись` она принимает, чем
	 *       себе же и противоречит: правило описания места стояния не различает, и мы
	 *       отвергаем оба
	 *
	 */
	ASSERT_FALSE(doc.parse("&метка - запись перечня\n"));
	// Выполняем проверку отказа метки перед вложенным перечнем в той же строке
	ASSERT_FALSE(doc.parse("- &метка - запись\n"));
	// Выполняем проверку отказа метки типа перед чертою записи
	ASSERT_FALSE(doc.parse("!!seq - запись\n"));
	/**
	 * Выполняем проверку того, что свойства строкою выше черты дозволены
	 */
	ASSERT_TRUE(doc.parse("&метка\n- запись\n"));
	// Выполняем проверку собранной записи перечня
	ASSERT_EQ(doc.root()[0].text(), "запись");
	/**
	 * Выполняем проверку отказа свойств узла при уже открытом перечне
	 *
	 * @note Строка перечня на отступе его обязана открываться чертою записи, и свойства,
	 *       строку эту занявшие, узлу принадлежать не могут
	 *
	 */
	ASSERT_FALSE(doc.parse("- первая\n&метка\n- вторая\n"));
	/**
	 * Выполняем проверку того, что свойства строкою выше значения пары дозволены
	 *
	 * @note Строка, одними свойствами занятая, узла не несёт, и ожидание значения пары
	 *       обязано её пережить
	 *
	 */
	ASSERT_TRUE(doc.parse("имя:\n  &метка\n  - запись\n"));
	// Выполняем проверку собранного значения пары
	ASSERT_EQ(doc.root().at("/имя")[0].text(), "запись");
	// Выполняем проверку того, что свойства перед простым значением пары дозволены
	ASSERT_TRUE(doc.parse("имя:\n  &метка значение\n"));
	// Выполняем проверку собранного значения пары
	ASSERT_EQ(doc.root().at("/имя").text(), "значение");
}
/**
 * @brief Проверка строгости знака горизонтальной подачи в отступе
 *
 * @details Случаи взяты из набора yaml-test-suite (Y79Y)
 *
 */
TEST(CodecYamlReader, TabStrictness) {
	// Объект дерева документа
	yaml::document_t doc;
	/**
	 * Выполняем проверку отказа подачи прежде содержимого блочного значения
	 *
	 * @note Отступ строки описанием набирается пробелами, и подача пустою строку эту не
	 *       делает; содержимым же ей быть некем - стоит она не глубже заголовка
	 *
	 */
	ASSERT_FALSE(doc.parse("foo: |\n\t\nbar: 1\n"));
	/**
	 * Выполняем проверку того, что подача за отступом содержимым является
	 */
	ASSERT_TRUE(doc.parse("foo: |\n \t\nbar: 1\n"));
	// Выполняем проверку собранного содержимого блочного значения
	ASSERT_EQ(doc.root().at("/foo").text(), "\t\n");
	// Выполняем проверку того, что подача за собранным содержимым дозволена
	ASSERT_TRUE(doc.parse("foo: |\n  a\n\t\nbar: 1\n"));
	/**
	 * Выполняем проверку отказа подачи в отступе строки поточного построения
	 *
	 * @note Продолжение построения обязано стоять глубже построения блочного, а подача в
	 *       счёт отступа не идёт
	 *
	 */
	ASSERT_FALSE(doc.parse("- [\n\t\t\t\tfoo,\n foo\n ]\n"));
	// Выполняем проверку того, что строка из одних подач пустою является
	ASSERT_TRUE(doc.parse("- [\n\t\t\t\t\n foo\n ]\n"));
	// Выполняем проверку того, что пробел отступа подачу за собою дозволяет
	ASSERT_TRUE(doc.parse("- [\n \tfoo,\n foo\n ]\n"));
	// Выполняем проверку того, что построение без блочных уровней над собою вольно
	ASSERT_TRUE(doc.parse("[\n\tfoo\n]\n"));
	/**
	 * Выполняем проверку отказа подачи в отступе вложенного построения
	 *
	 * @note Отступ вложенного построения задан правилом `s-indent` описания, а тот
	 *       пробелами набирается
	 *
	 */
	ASSERT_FALSE(doc.parse("-\t\t\t-\n"));
	// Выполняем проверку отказа подачи за пробелом перед вложенным перечнем
	ASSERT_FALSE(doc.parse("- \t\t-\n"));
	// Выполняем проверку отказа подачи перед именем пары вложенного отображения
	ASSERT_FALSE(doc.parse("-\tимя: значение\n"));
	/**
	 * Выполняем проверку того, что скаляру подача дозволена
	 *
	 * @note Скаляр отступа не задаёт, и подача перед ним отделяет его от черты записи
	 *
	 */
	ASSERT_TRUE(doc.parse("-\t\t\t-1\n"));
	// Выполняем проверку собранного значения записи перечня
	ASSERT_EQ(doc.root()[0].text(), "-1");
	// Выполняем проверку того, что вложенный перечень за пробелом дозволен
	ASSERT_TRUE(doc.parse("- - x\n"));
	// Выполняем проверку собранного вложенного перечня
	ASSERT_EQ(doc.root()[0][0].text(), "x");
}
/**
 * @brief Проверка отступа, знаком горизонтальной подачи отделённого
 *
 * @details Случаи взяты из набора yaml-test-suite (DK95, 6CA3)
 *
 */
TEST(CodecYamlReader, TabSeparation) {
	// Объект дерева документа
	yaml::document_t doc;
	/**
	 * Выполняем проверку того, что подача за отступом скаляр от него отделяет
	 *
	 * @note Описание задаёт отступ правилом `s-indent`, пробелами набираемым, а отделять
	 *       им содержимое дозволяет правилом `s-separate-in-line`
	 *
	 */
	ASSERT_TRUE(doc.parse("foo:\n \tbar\n"));
	// Выполняем проверку собранного значения пары
	ASSERT_EQ(doc.root().at("/foo").text(), "bar");
	// Выполняем проверку того, что подача без пробелов отступа перед оградой дозволена
	ASSERT_TRUE(doc.parse("\t[\n\t]\n"));
	// Выполняем проверку собранного построения
	ASSERT_EQ(doc.root().size(), 0);
	/**
	 * Выполняем проверку отказа построения блочного за подачей
	 *
	 * @note Отступа подача не даёт, и построению взять его неоткуда
	 *
	 */
	ASSERT_FALSE(doc.parse("\tfoo: bar\n"));
	// Выполняем проверку отказа записи перечня за подачей
	ASSERT_FALSE(doc.parse("foo:\n  \t- x\n"));
	/**
	 * Выполняем проверку отказа метки порядка байтов в простом значении
	 *
	 * @details Описание изымает метку из знаков содержимого правилом `nb-char`: метка
	 * принадлежит тексту целиком, а не значению в нём. Без правила этого метка,
	 * значением проглоченная, при перезаписи выходила началом текста и обращалась
	 * меткой настоящей
	 *
	 * @note Нашёл это ворошитель
	 *
	 */
	ASSERT_FALSE(doc.parse("a: b\xEF\xBB\xBF" "c\n"));
	/**
	 * Выполняем проверку того, что внутри ограды метка дозволена
	 *
	 * @note Содержимое ограды строится правилом `nb-json`, метки не изымающим
	 *
	 */
	ASSERT_TRUE(doc.parse("a: \"b\xEF\xBB\xBF" "c\"\n"));
	// Выполняем проверку собранного значения с меткою внутри
	ASSERT_EQ(doc.root().at("/a").text(), "b\xEF\xBB\xBF" "c");
	// Выполняем проверку того, что метка началом текста дозволена
	ASSERT_TRUE(doc.parse("\xEF\xBB\xBF" "a: b\n"));
	// Выполняем проверку собранного значения за меткою начала текста
	ASSERT_EQ(doc.root().at("/a").text(), "b");
}
/**
 * @brief Проверка принадлежности свойств узла имени пары
 *
 * @details Случаи взяты из набора yaml-test-suite (74H7, 2SXE, 26DV)
 *
 */
TEST(CodecYamlReader, KeyProperties) {
	// Объект дерева документа
	yaml::document_t doc;
	/**
	 * Выполняем проверку метки типа, имени пары предпосланной
	 *
	 * @details Описание берёт имя пары правилом `ns-s-implicit-yaml-key`, а то есть узел
	 * со своими свойствами: метка принадлежит имени, а не отображению, им открываемому.
	 * Прежде метка типа сличалась с видом отображения и написание это отказ получало
	 *
	 */
	ASSERT_TRUE(doc.parse("!!str имя: значение\n"));
	// Выполняем проверку собранного значения пары
	ASSERT_EQ(doc.root().at("/имя").text(), "значение");
	// Выполняем проверку метки типа у значения пары
	ASSERT_TRUE(doc.parse("имя: !!int 42\n"));
	// Собранное числовое значение пары
	int64_t number = 0;
	// Выполняем получение числового значения пары
	ASSERT_TRUE(doc.root().at("/имя").value(number));
	// Выполняем проверку собранного значения пары
	ASSERT_EQ(number, 42);
	/**
	 * Выполняем проверку того, что отображение свойств имени не берёт
	 *
	 * @note Прежде написание `&метка имя: значение` метку отдавало отображению
	 *
	 */
	ASSERT_TRUE(doc.parse("&метка имя: значение\n"));
	/**
	 * @note Ссылка на метку имени пары дерева документа ещё не проходит: имя узлом
	 *       дерева не является, и объявить метку не на чем. Потоковое чтение выдаёт
	 *       метку при имени верно, а раскрытие ссылки на неё - работа отдельная
	 *
	 */
	/**
	 * Выполняем проверку того, что свойства строкою выше отображению принадлежат
	 *
	 * @note Отображение берёт свойства лишь тогда, когда они отделены от него переводом
	 *       строки: правило `s-l+block-collection` описания того и требует
	 *
	 */
	ASSERT_TRUE(doc.parse("&метка\nимя: значение\n"));
	// Выполняем проверку того, что ссылка указывает на отображение целиком
	ASSERT_TRUE(doc.parse("верх:\n  &метка\n  имя: значение\nниз: *метка\n"));
	// Выполняем проверку раскрытия ссылки на отображение
	ASSERT_EQ(doc.root().at("/низ").at("/имя").text(), "значение");
}
/**
 * @brief Проверка значения, стоящего содержимым документа целиком
 *
 * @details Случаи взяты из набора yaml-test-suite (9YRD, EX5H, HS5T, FP8R, DK3J)
 *
 */
TEST(CodecYamlReader, RootScalar) {
	// Объект дерева документа
	yaml::document_t doc;
	/**
	 * Выполняем проверку продолжения простого значения с начала строки
	 *
	 * @details Построений над значением корневым нет вовсе, и описание берёт правилом
	 * `s-l+block-node` отступ мельче нулевого: продолжение его вправе стоять с начала
	 * строки. Прежде написание это отказ получало
	 *
	 */
	ASSERT_TRUE(doc.parse("a\nb\n"));
	// Выполняем проверку собранного значения, свёрткою сложенного
	ASSERT_EQ(doc.root().text(), "a b");
	// Выполняем проверку свёртки с пустыми строками да отступами
	ASSERT_TRUE(doc.parse("a\nb  \n  c\nd\n\ne\n"));
	// Выполняем проверку собранного значения
	ASSERT_EQ(doc.root().text(), "a b c d\ne");
	// Выполняем проверку продолжения значения за чертою начала документа
	ASSERT_TRUE(doc.parse("---\na\nb\n"));
	// Выполняем проверку собранного значения
	ASSERT_EQ(doc.root().text(), "a b");
	/**
	 * Выполняем проверку того, что черта документа значения не продолжает
	 *
	 * @note Описание запрещает черты внутри содержимого правилом `c-forbidden`: без
	 *       правила этого значение проглатывало черту вместе с документом за нею
	 *
	 */
	ASSERT_TRUE(doc.parse("12\n...\n---\nимя: значение\n"));
	// Выполняем проверку количества собранных документов
	ASSERT_EQ(doc.documents(), 2);
	// Выполняем проверку собранного значения первого документа
	ASSERT_EQ(doc.root(0).text(), "12");
	// Выполняем проверку собранного значения второго документа
	ASSERT_EQ(doc.root(1).at("/имя").text(), "значение");
	/**
	 * Выполняем проверку содержимого блочного значения с начала строки
	 *
	 * @note Отступа блочному значению корневому взять неоткуда, и содержимое его вправе
	 *       стоять с начала строки
	 *
	 */
	ASSERT_TRUE(doc.parse("--- >\nline1\nline2\n"));
	// Выполняем проверку собранного содержимого, свёрткою сложенного
	ASSERT_EQ(doc.root().text(), "line1 line2\n");
	// Выполняем проверку блочного значения без черты начала документа
	ASSERT_TRUE(doc.parse(">\nline1\nline2\n"));
	// Выполняем проверку собранного содержимого
	ASSERT_EQ(doc.root().text(), "line1 line2\n");
	/**
	 * Выполняем проверку того, что черта документа блочное значение завершает
	 */
	ASSERT_TRUE(doc.parse("--- >\nline1\n--- >\nline2\n"));
	// Выполняем проверку количества собранных документов
	ASSERT_EQ(doc.documents(), 2);
	// Выполняем проверку собранного содержимого второго документа
	ASSERT_EQ(doc.root(1).text(), "line2\n");
}

/**
 * @brief Проверка огранённого значения, в несколько строк стоящего
 *
 * @details Описание дозволяет значению огранённому стоять в несколько строк, и переводы
 *          внутри него свёртке подлежат правилом `s-flow-folded`: пробельная обвязка по
 *          обе стороны перевода снимается, один перевод обращается пробелом, а каждый
 *          следующий остаётся переводом. Ограда двойная знает вдобавок отмену самого
 *          перевода обратною косой чертой
 *
 */
TEST(CodecYamlReader, StretchedScalar) {
	/**
	 * @brief Строение проверяемого случая
	 *
	 */
	struct Sample {
		// Разбираемый текст
		string text;
		// Ожидаемое содержимое значения
		string value;
	};
	// Перечень проверяемых случаев
	const vector <Sample> samples = {
		// Перевод строки один обращается пробелом
		{"имя: \"первая\n  вторая\"\n", "первая вторая"},
		// Пробельная обвязка по обе стороны перевода снимается
		{"имя: \"первая   \n     вторая\"\n", "первая вторая"},
		// Два перевода подряд дают один перевод
		{"имя: \"первая\n\n  вторая\"\n", "первая\nвторая"},
		// Три перевода подряд дают два перевода
		{"имя: \"первая\n\n\n  вторая\"\n", "первая\n\nвторая"},
		// Ограда одинарная свёртке подчиняется наравне с двойной
		{"имя: 'первая\n  вторая'\n", "первая вторая"},
		// Ограда одинарная удвоенную кавычку через строку держит
		{"имя: 'первая''я\n  вторая'\n", "первая'я вторая"},
		/**
		 * Отменяющая последовательность своё даёт, а перевод строки за нею - своё
		 *
		 * @note Запись `\\n` даёт перевод строки, а перевод строки следом за нею свёртке
		 *       подлежит и даёт пробел: два знака эти - разные, и складываются они оба
		 *
		 */
		{"имя: \"первая\\n\n  вторая\"\n", "первая\n вторая"},
		// Обратная косая черта перед переводом отменяет свёртку его
		{"имя: \"первая\\\n  вторая\"\n", "перваявторая"},
		// Черта удвоенная отменою перевода не является
		{"имя: \"первая\\\\\n  вторая\"\n", "первая\\ вторая"},
		// Значение в три строки свёртывается целиком
		{"имя: \"одна\n  две\n  три\"\n", "одна две три"},
		// Кавычка внутри простого значения ограды не открывает
		{"имя: не тронь don't\n", "не тронь don't"}
	};
	/**
	 * Выполняем перебор всех проверяемых случаев
	 */
	for(auto & sample : samples){
		// Объект дерева документа
		yaml::document_t doc;
		// Выполняем разбор текста в дерево документа
		ASSERT_TRUE(doc.parse(sample.text)) << "текст [" << sample.text << "]: " << yaml::message(doc.error());
		// Выполняем проверку собранного содержимого значения
		ASSERT_EQ(doc.root()["имя"].text(), sample.value) << "текст [" << sample.text << "]";
	}
	/**
	 * Выполняем проверку значения, содержимым документа целиком стоящего
	 *
	 * @note Построений над ним нет вовсе, и продолжению его дозволено стоять с начала
	 *       строки: правило `s-l+block-node` берёт там отступ мельче нулевого
	 *
	 */
	{
		// Объект дерева документа
		yaml::document_t doc;
		// Выполняем разбор текста в дерево документа
		ASSERT_TRUE(doc.parse("\"свёрнуто \nв пробел\"\n")) << yaml::message(doc.error());
		// Выполняем проверку собранного содержимого значения
		ASSERT_EQ(doc.root().text(), "свёрнуто в пробел");
	}
	/**
	 * Выполняем проверку огранённого значения внутри поточного построения
	 */
	{
		// Объект дерева документа
		yaml::document_t doc;
		// Выполняем разбор текста в дерево документа
		ASSERT_TRUE(doc.parse("- { \"в несколько\n  строк\": значение}\n")) << yaml::message(doc.error());
		// Выполняем проверку собранного имени пары
		ASSERT_EQ(doc.root()[0]["в несколько строк"].text(), "значение");
	}
}

/**
 * @brief Проверка строгости огранённого значения, в несколько строк стоящего
 *
 * @details Две ограды здесь. Первая: продолжение значения обязано стоять глубже
 *          построения, значение объемлющего, - описание берёт его правилом
 *          `s-flow-line-prefix`. Вторая: имя пары описание берёт правилом
 *          `ns-s-implicit-yaml-key`, а тому дозволена одна строка и только одна, - имя, в
 *          несколько строк стоящее, именем пары быть не вправе. Внутри скобок правило
 *          иное, и там многострочное имя дозволено
 *
 * @note Случаи QB6E, JKF3, 7LBH и D49Q набора yaml-test-suite
 *
 */
TEST(CodecYamlReader, StretchedStrictness) {
	// Перечень текстов, отказа заслуживающих
	const vector <string> samples = {
		// Продолжение стоит отступом объемлющего построения, а не глубже
		"---\nимя: \"а\nб\nв\"\n",
		// Продолжение стоит мельче отступа объемлющего построения
		"  имя: \"а\n б\"\n",
		// Продолжение вложенного перечня стоит с начала строки
		"- - \"а\nа\": х\n",
		// Имя пары стоит в несколько строк под оградою двойной
		"\"а\\nб\": 1\n\"в\n г\": 1\n",
		// Имя пары стоит в несколько строк под оградою одинарной
		"'а': 1\n'в\n г': 1\n",
		/**
		 * Продолжение отделено от начала строки одними подачами
		 *
		 * @note Знак горизонтальной подачи отступом не является вовсе - описание задаёт
		 *       отступ правилом `s-indent`, а тот пробелами набирается. Случай DK95
		 *       набора yaml-test-suite
		 *
		 */
		"имя: \"а\n\t\tб\"\n"
	};
	/**
	 * Выполняем перебор всех проверяемых текстов
	 */
	for(auto & sample : samples){
		// Объект дерева документа
		yaml::document_t doc;
		// Выполняем проверку отказа разбора текста
		ASSERT_FALSE(doc.parse(sample)) << "текст [" << sample << "]";
	}
	/**
	 * Выполняем проверку того, что имя пары внутри скобок многострочным быть вправе
	 */
	{
		// Объект дерева документа
		yaml::document_t doc;
		// Выполняем разбор текста в дерево документа
		ASSERT_TRUE(doc.parse("{ \"а\n  б\": 1 }\n")) << yaml::message(doc.error());
		// Выполняем проверку собранного значения пары
		ASSERT_EQ(doc.root()["а б"].text(), "1");
	}
}

/**
 * @brief Проверка имени пары, вопросом объявленного
 *
 * @details Имя, вопросом объявленное, есть узел наравне со значением своим: описание берёт
 *          его правилом `c-l-block-map-explicit-key`, а значение - правилом
 *          `c-l-block-map-explicit-value`, двоеточием на том же отступе объявленным.
 *          Событиями выдаётся оно так же, как имя обычной пары, оттого дерево держит его
 *          наравне с прочими
 *
 */
TEST(CodecYamlReader, ExplicitKey) {
	/**
	 * Выполняем проверку имени со значением, двоеточием объявленным
	 */
	{
		// Объект дерева документа
		yaml::document_t doc;
		// Выполняем разбор текста в дерево документа
		ASSERT_TRUE(doc.parse("? имя\n: значение\n")) << yaml::message(doc.error());
		// Выполняем проверку количества пар отображения
		ASSERT_EQ(doc.root().size(), 1u);
		// Выполняем проверку собранного значения пары
		ASSERT_EQ(doc.root()["имя"].text(), "значение");
	}
	/**
	 * Выполняем проверку имени, значения своего не дождавшегося
	 *
	 * @note Имя без значения пустоту получает: описание того дозволяет прямо, и запись
	 *       эта есть обычный способ записи множества
	 *
	 */
	{
		// Объект дерева документа
		yaml::document_t doc;
		// Выполняем разбор текста в дерево документа
		ASSERT_TRUE(doc.parse("? первое\n? второе\n")) << yaml::message(doc.error());
		// Выполняем проверку количества пар отображения
		ASSERT_EQ(doc.root().size(), 2u);
		// Выполняем проверку вида значения первой пары
		ASSERT_EQ(doc.root()["первое"].kind(), yaml::kind_t::NIL);
		// Выполняем проверку вида значения второй пары
		ASSERT_EQ(doc.root()["второе"].kind(), yaml::kind_t::NIL);
	}
	/**
	 * Выполняем проверку двоеточия, вопроса не дождавшегося
	 *
	 * @note Двоеточие без вопроса объявляет пару с именем пустым: описание того дозволяет,
	 *       и имя такое выдаётся пустым скалярным значением
	 *
	 */
	{
		// Объект дерева документа
		yaml::document_t doc;
		// Выполняем разбор текста в дерево документа
		ASSERT_TRUE(doc.parse(": значение\n")) << yaml::message(doc.error());
		// Выполняем проверку количества пар отображения
		ASSERT_EQ(doc.root().size(), 1u);
		// Выполняем проверку собранного значения пары с именем пустым
		ASSERT_EQ(doc.root()[""].text(), "значение");
	}
	/**
	 * Выполняем проверку значения, перечнем стоящего
	 */
	{
		// Объект дерева документа
		yaml::document_t doc;
		// Выполняем разбор текста в дерево документа
		ASSERT_TRUE(doc.parse("? имя\n: - один\n  - два\n")) << yaml::message(doc.error());
		// Выполняем проверку вида значения пары
		ASSERT_EQ(doc.root()["имя"].kind(), yaml::kind_t::SEQUENCE);
		// Выполняем проверку количества записей перечня
		ASSERT_EQ(doc.root()["имя"].size(), 2u);
		// Выполняем проверку первой записи перечня
		ASSERT_EQ(doc.root()["имя"][0].text(), "один");
	}
	/**
	 * Выполняем проверку смешения имён, вопросом объявленных, с именами обычными
	 */
	{
		// Объект дерева документа
		yaml::document_t doc;
		// Выполняем разбор текста в дерево документа
		ASSERT_TRUE(doc.parse("? один\n: раз\nдва: 2\n")) << yaml::message(doc.error());
		// Выполняем проверку количества пар отображения
		ASSERT_EQ(doc.root().size(), 2u);
		// Выполняем проверку значения пары, вопросом объявленной
		ASSERT_EQ(doc.root()["один"].text(), "раз");
		// Выполняем проверку значения пары обычной
		ASSERT_EQ(doc.root()["два"].text(), "2");
	}
	/**
	 * Выполняем проверку вопроса, за каким пробельного знака нет
	 *
	 * @note Вопрос составное имя объявляет лишь тогда, когда за ним стоит пробельный знак
	 *       либо конец строки: запись `?имя` есть простое значение целиком
	 *
	 */
	{
		// Объект дерева документа
		yaml::document_t doc;
		// Выполняем разбор текста в дерево документа
		ASSERT_TRUE(doc.parse("?имя: значение\n")) << yaml::message(doc.error());
		// Выполняем проверку собранного имени пары
		ASSERT_EQ(doc.root()["?имя"].text(), "значение");
	}
	/**
	 * Выполняем проверку строгости знака горизонтальной подачи за вопросом
	 *
	 * @note Подача отступом не является - описание задаёт отступ правилом `s-indent`, а
	 *       тот пробелами набирается. Случай Y79Y набора yaml-test-suite
	 *
	 */
	{
		// Перечень текстов, отказа заслуживающих
		const vector <string> samples = {"?\t-\n", "? -\n:\t-\n", "?\tимя:\n"};
		/**
		 * Выполняем перебор всех проверяемых текстов
		 */
		for(auto & sample : samples){
			// Объект дерева документа
			yaml::document_t doc;
			// Выполняем проверку отказа разбора текста
			ASSERT_FALSE(doc.parse(sample)) << "текст [" << sample << "]";
		}
	}
}

/**
 * @brief Проверка пустого узла документа, чертою открытого
 *
 * @details Документ, чертою начала открытый и содержимого не получивший, узел свой всё же
 *          имеет: описание берёт его правилом `e-node` - пустым узлом. Документ же, черты
 *          не имеющий, без содержимого не заводится вовсе
 *
 * @note Случаи 6XDY, ZYU8, PUW8 и W4TN набора yaml-test-suite
 *
 */
TEST(CodecYamlReader, EmptyDashedDocument) {
	/**
	 * Выполняем проверку одного документа, чертою открытого
	 */
	{
		// Объект дерева документа
		yaml::document_t doc;
		// Выполняем разбор текста в дерево документа
		ASSERT_TRUE(doc.parse("---\n")) << yaml::message(doc.error());
		// Выполняем проверку количества документов текста
		ASSERT_EQ(doc.documents(), 1u);
		// Выполняем проверку того, что корень документа действителен
		ASSERT_TRUE(doc.root().valid());
		// Выполняем проверку вида корня документа
		ASSERT_EQ(doc.root().kind(), yaml::kind_t::NIL);
	}
	/**
	 * Выполняем проверку двух документов подряд, оба чертою открыты
	 */
	{
		// Объект дерева документа
		yaml::document_t doc;
		// Выполняем разбор текста в дерево документа
		ASSERT_TRUE(doc.parse("---\n---\n")) << yaml::message(doc.error());
		// Выполняем проверку количества документов текста
		ASSERT_EQ(doc.documents(), 2u);
		// Выполняем проверку вида корня первого документа
		ASSERT_EQ(doc.root(0).kind(), yaml::kind_t::NIL);
		// Выполняем проверку вида корня второго документа
		ASSERT_EQ(doc.root(1).kind(), yaml::kind_t::NIL);
	}
	/**
	 * Выполняем проверку пустого документа за документом содержательным
	 */
	{
		// Объект дерева документа
		yaml::document_t doc;
		// Выполняем разбор текста в дерево документа
		ASSERT_TRUE(doc.parse("---\nимя: значение\n---\n")) << yaml::message(doc.error());
		// Выполняем проверку количества документов текста
		ASSERT_EQ(doc.documents(), 2u);
		// Выполняем проверку значения пары первого документа
		ASSERT_EQ(doc.root(0)["имя"].text(), "значение");
		// Выполняем проверку вида корня второго документа
		ASSERT_EQ(doc.root(1).kind(), yaml::kind_t::NIL);
	}
	/**
	 * Выполняем проверку того, что текст без черты документа не заводит
	 *
	 * @note Документ без черты и без содержимого не заводится вовсе: пустого узла ему
	 *       давать неоткуда, и поток остаётся без документов
	 *
	 */
	{
		// Объект дерева документа
		yaml::document_t doc;
		// Выполняем разбор текста, одними примечаниями занятого
		ASSERT_TRUE(doc.parse("# одно примечание\n# и другое\n")) << yaml::message(doc.error());
		// Выполняем проверку количества документов текста
		ASSERT_EQ(doc.documents(), 0u);
	}
}

/**
 * @brief Проверка пары внутри поточного построения
 *
 * @details Описание берёт запись `[ имя: значение ]` правилом `ns-flow-pair`: запись
 *          перечня там есть отображение, одну пару несущее. Скобок своих отображение это
 *          не имеет вовсе, и закрывается оно запятой либо скобкой перечня. Вопрос
 *          составного имени внутри скобок объявляет имя пары ровно так же, как объявляет
 *          он его построением блочным
 *
 */
TEST(CodecYamlReader, FlowPair) {
	/**
	 * Выполняем проверку пары внутри перечня
	 */
	{
		// Объект дерева документа
		yaml::document_t doc;
		// Выполняем разбор текста в дерево документа
		ASSERT_TRUE(doc.parse("- [ имя: значение ]\n")) << yaml::message(doc.error());
		// Выполняем проверку вида записи перечня
		ASSERT_EQ(doc.root()[0].kind(), yaml::kind_t::SEQUENCE);
		// Выполняем проверку вида записи вложенного перечня
		ASSERT_EQ(doc.root()[0][0].kind(), yaml::kind_t::MAPPING);
		// Выполняем проверку количества пар отображения
		ASSERT_EQ(doc.root()[0][0].size(), 1u);
		// Выполняем проверку собранного значения пары
		ASSERT_EQ(doc.root()[0][0]["имя"].text(), "значение");
	}
	/**
	 * Выполняем проверку двух пар внутри перечня
	 *
	 * @note Отображение закрывается запятой: каждая запись перечня несёт своё отображение,
	 *       а не одно на всех
	 *
	 */
	{
		// Объект дерева документа
		yaml::document_t doc;
		// Выполняем разбор текста в дерево документа
		ASSERT_TRUE(doc.parse("[ один: 1, два: 2 ]\n")) << yaml::message(doc.error());
		// Выполняем проверку количества записей перечня
		ASSERT_EQ(doc.root().size(), 2u);
		// Выполняем проверку значения первой записи перечня
		ASSERT_EQ(doc.root()[0]["один"].text(), "1");
		// Выполняем проверку значения второй записи перечня
		ASSERT_EQ(doc.root()[1]["два"].text(), "2");
	}
	/**
	 * Выполняем проверку пары с именем пустым внутри перечня
	 */
	{
		// Объект дерева документа
		yaml::document_t doc;
		// Выполняем разбор текста в дерево документа
		ASSERT_TRUE(doc.parse("[ : значение ]\n")) << yaml::message(doc.error());
		// Выполняем проверку вида записи перечня
		ASSERT_EQ(doc.root()[0].kind(), yaml::kind_t::MAPPING);
		// Выполняем проверку собранного значения пары с именем пустым
		ASSERT_EQ(doc.root()[0][""].text(), "значение");
	}
	/**
	 * Выполняем проверку вопроса составного имени внутри отображения
	 */
	{
		// Объект дерева документа
		yaml::document_t doc;
		// Выполняем разбор текста в дерево документа
		ASSERT_TRUE(doc.parse("{ ? имя: значение }\n")) << yaml::message(doc.error());
		// Выполняем проверку собранного значения пары
		ASSERT_EQ(doc.root()["имя"].text(), "значение");
	}
	/**
	 * Выполняем проверку вопроса составного имени внутри перечня
	 *
	 * @note Вопрос заводит отображение об одной паре наравне с двоеточием, и значение её
	 *       пусто: описание того дозволяет
	 *
	 */
	{
		// Объект дерева документа
		yaml::document_t doc;
		// Выполняем разбор текста в дерево документа
		ASSERT_TRUE(doc.parse("[ ? имя ]\n")) << yaml::message(doc.error());
		// Выполняем проверку вида записи перечня
		ASSERT_EQ(doc.root()[0].kind(), yaml::kind_t::MAPPING);
		// Выполняем проверку вида значения пары
		ASSERT_EQ(doc.root()[0]["имя"].kind(), yaml::kind_t::NIL);
	}
	/**
	 * Выполняем проверку записи, вложенным построением занятой
	 *
	 * @note Место начала записи запоминается у всякой записи, а не у одной скалярной:
	 *       место, у прошлой записи оставшееся, вставило бы открытие отображения невесть куда
	 *
	 */
	{
		// Объект дерева документа
		yaml::document_t doc;
		// Выполняем разбор текста в дерево документа
		ASSERT_TRUE(doc.parse("- [ [ вложенный ], имя: значение ]\n")) << yaml::message(doc.error());
		// Выполняем проверку вида первой записи перечня
		ASSERT_EQ(doc.root()[0][0].kind(), yaml::kind_t::SEQUENCE);
		// Выполняем проверку содержимого вложенного перечня
		ASSERT_EQ(doc.root()[0][0][0].text(), "вложенный");
		// Выполняем проверку вида второй записи перечня
		ASSERT_EQ(doc.root()[0][1].kind(), yaml::kind_t::MAPPING);
		// Выполняем проверку значения пары второй записи
		ASSERT_EQ(doc.root()[0][1]["имя"].text(), "значение");
	}
}

/**
 * @brief Проверка простого значения, в несколько строк внутри скобок стоящего
 *
 * @details Записи поточного построения строкою не отделены, и простое значение внутри
 *          скобок вправе стоять в несколько строк: обрывает его лишь запятая, скобка либо
 *          двоеточие. Переводы свёртываются правилом `s-flow-folded` наравне со значениями
 *          огранёнными
 *
 */
TEST(CodecYamlReader, FlowStretchedPlain) {
	/**
	 * @brief Строение проверяемого случая
	 *
	 */
	struct Sample {
		// Разбираемый текст
		string text;
		// Путь к проверяемому значению
		string path;
		// Ожидаемое содержимое значения
		string value;
	};
	// Перечень проверяемых случаев
	const vector <Sample> samples = {
		// Имя пары стоит в несколько строк, за ним запятая
		{"{ первая\n  вторая, имя: значение}\n", "/первая вторая", ""},
		// Имя пары стоит в несколько строк, за ним двоеточие
		{"{ первая\n  вторая: значение}\n", "/первая вторая", "значение"},
		// Значение пары стоит в несколько строк
		{"{ имя: первая\n  вторая}\n", "/имя", "первая вторая"},
		// Значение перечня стоит в несколько строк
		{"[ первая\n  вторая ]\n", "/0", "первая вторая"},
		// Пустая строка внутри значения даёт перевод строки
		{"[ первая\n\n  вторая ]\n", "/0", "первая\nвторая"},
		// Значение стоит в три строки
		{"[ одна\n  две\n  три ]\n", "/0", "одна две три"}
	};
	/**
	 * Выполняем перебор всех проверяемых случаев
	 */
	for(auto & sample : samples){
		// Объект дерева документа
		yaml::document_t doc;
		// Выполняем разбор текста в дерево документа
		ASSERT_TRUE(doc.parse(sample.text)) << "текст [" << sample.text << "]: " << yaml::message(doc.error());
		// Выполняем проверку собранного содержимого значения
		ASSERT_EQ(doc.root().at(sample.path).text(), sample.value) << "текст [" << sample.text << "]";
	}
	/**
	 * Выполняем проверку того, что значение не теряется скобкой строкою ниже
	 *
	 * @note Разделитель разбирает сам перебор знаков построения, и до разбора значения он
	 *       не доходит вовсе: без выдачи собранного запись теряла значение `2`
	 *
	 */
	{
		// Объект дерева документа
		yaml::document_t doc;
		// Выполняем разбор текста в дерево документа
		ASSERT_TRUE(doc.parse("a: [\n  1,\n  2\n  ]\n")) << yaml::message(doc.error());
		// Выполняем проверку количества записей перечня
		ASSERT_EQ(doc.root()["a"].size(), 2u);
		// Выполняем проверку второй записи перечня
		ASSERT_EQ(doc.root()["a"][1].text(), "2");
	}
	/**
	 * Выполняем проверку строгости имени пары внутри перечня
	 *
	 * @details Имя это принадлежит отображению об одной паре, а описание берёт его правилом
	 *          `ns-s-implicit-yaml-key` - тому дозволена одна строка. Внутри отображения
	 *          правило иное: имя от двоеточия отделяется правилом `s-separate`, а тому
	 *          перевод строки дозволен
	 *
	 * @note Случай DK4H набора yaml-test-suite, а обратные ему - 4MUZ и VJP3
	 *
	 */
	{
		// Объект дерева документа
		yaml::document_t doc;
		// Выполняем проверку отказа имени, в несколько строк стоящего, внутри перечня
		ASSERT_FALSE(doc.parse("---\n[ имя\n  : значение ]\n"));
		/**
		 * Выполняем проверку дозволенности того же имени внутри отображения
		 */
		{
			// Объект дерева документа
			yaml::document_t other;
			// Выполняем разбор текста в дерево документа
			ASSERT_TRUE(other.parse("{имя\n: значение}\n")) << yaml::message(other.error());
			// Выполняем проверку собранного значения пары
			ASSERT_EQ(other.root()["имя"].text(), "значение");
		}
	}
}

/**
 * @brief Проверка метки, вместилищу строкою выше предпосланной
 *
 * @details Свойства, узлу строкою выше предпосланные, принадлежат вместилищу, какое
 * строка нижняя открывает, а свойства той же строки - имени пары её. Написание
 * `top: &m` со строкою `&k имя: значение` ниже несёт метку вместилища и метку имени
 * разом, и держать их одним полем нельзя
 *
 * @note Строка, вместилища не открывшая, несёт узел один, и двух меток он не несёт:
 *       случай 4JVG набора yaml-test-suite отказа требует, а соседний 7BMT тем же
 *       написанием законен - разнятся они лишь тем, открывает ли нижняя строка
 *       отображение
 *
 */
TEST(CodecYamlReader, DelayedAnchor) {
	// Объект дерева документа
	yaml::document_t doc;
	// Получаем настройки разбора документа
	yaml::document_t::settings_t settings;
	// Устанавливаем удержание всех пар отображения
	settings.reader.duplicates = yaml::duplicate_t::KEEP;
	// Выполняем установку настроек разбора документа
	doc.settings(settings);
	// Выполняем проверку разбора метки вместилища вместе с меткой имени пары
	ASSERT_TRUE(doc.parse("top1: &node1\n  &k1 key1: one\n"));
	// Выполняем проверку разысканного значения вложенной пары
	ASSERT_EQ(doc.root()["top1"]["key1"].text(), "one");
	// Выполняем проверку разбора метки типа вместилища вместе с меткой имени пары
	ASSERT_TRUE(doc.parse("---\n&a4 !!map\n&a5 !!str key5: value4\n"));
	// Выполняем проверку разысканного значения пары
	ASSERT_EQ(doc.root()["key5"].text(), "value4");
	/**
	 * Выполняем проверку отказа двух меток одному простому значению
	 *
	 * @note Строка нижняя вместилища не открывает, и обе метки достались бы узлу одному
	 *
	 */
	ASSERT_FALSE(doc.parse("top2: &node2\n  &v2 val2\n"));
	// Выполняем проверку причины отказа разбора
	ASSERT_EQ(doc.error(), yaml::error_t::INVALID_CHARACTER);
	// Выполняем проверку отказа двух меток одному узлу в одной строке
	ASSERT_FALSE(doc.parse("---\n&one &two значение\n"));
	// Выполняем проверку причины отказа разбора
	ASSERT_EQ(doc.error(), yaml::error_t::INVALID_CHARACTER);
	// Выполняем проверку разбора метки вместилища строкою выше без метки имени
	ASSERT_TRUE(doc.parse("top3:\n  &node3\n  key3: three\n"));
	// Выполняем проверку разысканного значения вложенной пары
	ASSERT_EQ(doc.root()["top3"]["key3"].text(), "three");
}

/**
 * @brief Проверка отступа блочного значения, заголовком строкою ниже открытого
 *
 * @details Указатель отступа описанием отсчитывается от узла объемлющего, а не от строки,
 * заголовок несущей: написание `a:` со строкою `  >1` ниже кладёт содержимое на отступ
 * один. Прежде отсчёт шёл от самой строки, и содержимое ждали на отступе три
 *
 * @note Примечание, блочному значению не принадлежащее, вправе стоять на всяком отступе:
 *       примечание содержимым не является и уровня собою не задаёт. Случаи DWX9, T26H и
 *       M5C3 набора yaml-test-suite
 *
 */
TEST(CodecYamlReader, BlockHeaderIndent) {
	// Объект дерева документа
	yaml::document_t doc;
	// Выполняем проверку разбора заголовка, строкою ниже пары стоящего
	ASSERT_TRUE(doc.parse("a:\n  >1\n значение\n"));
	// Выполняем проверку собранного содержимого блочного значения
	ASSERT_EQ(doc.root()["a"].text(), "значение\n");
	// Выполняем проверку разбора заголовка вместе с меткой типа строкою выше
	ASSERT_TRUE(doc.parse("a:\n  !foo\n  >1\n значение\n"));
	// Выполняем проверку собранного содержимого блочного значения
	ASSERT_EQ(doc.root()["a"].text(), "значение\n");
	/**
	 * Выполняем проверку отсчёта от объемлющего построения, а не от строки
	 *
	 * @note Написание это отсчёт от строки принимал бы за содержимое и следующую пару
	 *       того же отображения
	 *
	 */
	ASSERT_TRUE(doc.parse("- имя: |\n    текст\n- второе: 1\n"));
	// Выполняем проверку количества записей перечня
	ASSERT_EQ(doc.root().size(), 2u);
	// Выполняем проверку собранного содержимого блочного значения
	ASSERT_EQ(doc.root()[0]["имя"].text(), "текст\n");
	/**
	 * Выполняем проверку примечания, отступом между заголовком и содержимым стоящего
	 */
	ASSERT_TRUE(doc.parse("a: |\n  текст\n # примечание\n"));
	// Выполняем проверку собранного содержимого блочного значения
	ASSERT_EQ(doc.root()["a"].text(), "текст\n");
	/**
	 * Выполняем проверку отказа строки, содержимым не являющейся
	 *
	 * @note Строка эта стоит глубже заголовка и мельче содержимого разом, и примечанием
	 *       не является: разобрать её нечем
	 *
	 */
	ASSERT_FALSE(doc.parse("a: |\n  текст\n значение\n"));
	// Выполняем проверку причины отказа разбора
	ASSERT_EQ(doc.error(), yaml::error_t::INVALID_INDENTATION);
}

/**
 * @brief Проверка имени пары, записью составною являющегося
 *
 * @details Именем пары описание дозволяет быть и построению поточному, и ссылке на
 * метку: правило `ns-s-implicit-yaml-key` требует от такого имени лишь одной строки.
 * Потоковое чтение читает его событиями своими, а дерево держать его не может вовсе -
 * имя пары там записью хранится, а не поддеревом, - и отвечает отказом
 *
 * @note Разделение это не выбор наш, а расхождение слоёв: событие имени выразимо, а
 *       запись его в дерево - нет. Случаи LX3P, Q9WF и E76Z набора yaml-test-suite
 *
 */
TEST(CodecYamlReader, CompositeKey) {
	/**
	 * Выполняем проверку чтения имени, построением поточным являющегося
	 */
	{
		// Объект потокового чтения
		yaml::reader_t reader;
		// Выполняем проверку разбора текста с именем, перечнем являющимся
		ASSERT_TRUE(reader.feed("[поток]: значение\n"));
		// Перечень выданных событий разбора
		vector <yaml::event_t> events;
		/**
		 * Выполняем перебор всех выданных событий разбора
		 */
		while(reader.next())
			// Добавляем очередное событие к перечню
			events.push_back(reader.event());
		// Выполняем проверку количества выданных событий
		ASSERT_EQ(events.size(), 10u);
		// Выполняем проверку того, что отображение открыто прежде имени своего
		ASSERT_EQ(events.at(2), yaml::event_t::MAPPING_START);
		// Выполняем проверку того, что имя пары перечнем и является
		ASSERT_EQ(events.at(3), yaml::event_t::SEQUENCE_START);
	}
	/**
	 * Выполняем проверку чтения имени, ссылкою на метку являющегося
	 */
	{
		// Объект потокового чтения
		yaml::reader_t reader;
		// Выполняем проверку разбора текста с именем, ссылкою являющимся
		ASSERT_TRUE(reader.feed("&м имя: один\n*м : два\n"));
	}
	/**
	 * Выполняем проверку отказа дерева на имя составное
	 *
	 * @note Отказ поставлен вместо молчаливой порчи: прежде имя такое становилось
	 *       пустым, а построение его - значением пары, и настоящее значение пропадало
	 *
	 * @note Ссылка именем пары раскрывается, когда метка её разрешается СКАЛЯРОМ:
	 *       запись имени та же, какую держит всякое простое имя. Прежде отказ стоял
	 *       на всякой ссылке именем, скалярной в том числе, и два случая набора
	 *       (26DV, E76Z) отказывали на тексте, договору отвечающем
	 *
	 */
	{
		// Объект дерева документа
		yaml::document_t doc;
		// Выполняем проверку отказа дерева на имя, перечнем являющееся
		ASSERT_FALSE(doc.parse("[поток]: значение\n"));
		// Выполняем проверку причины отказа разбора
		ASSERT_EQ(doc.error(), yaml::error_t::COMPLEX_KEY);
		// Выполняем проверку раскрытия ссылки именем пары, меткою скалярного значения объявленной
		ASSERT_TRUE(doc.parse("имя: &м один\n*м : два\n")) << yaml::message(doc.error());
		// Выполняем проверку того, что имя простое по-прежнему читается
		ASSERT_EQ(doc.root()["имя"].text(), "один");
		// Выполняем проверку того, что ссылка именем раскрыта записью значения метки
		ASSERT_EQ(doc.root()["один"].text(), "два");
		/**
		 * Выполняем проверку раскрытия ссылки именем пары, меткою имени объявленной
		 *
		 * @note Метка стоит при имени пары ПЕРВОГО отображения, а ссылка именем — во
		 *       втором: раскрытие даёт имя, во втором отображении ещё не бывшее.
		 *       Метка на имени и ссылка в том же отображении дали бы повтор имени,
		 *       и отказ был бы верным
		 *
		 */
		ASSERT_TRUE(doc.parse("первое:\n  &м имя: один\nвторое:\n  *м : два\n")) << yaml::message(doc.error());
		// Выполняем проверку того, что имя первого отображения читается
		ASSERT_EQ(doc.root()["первое"]["имя"].text(), "один");
		// Выполняем проверку того, что ссылка именем раскрыта записью имени метки
		ASSERT_EQ(doc.root()["второе"]["имя"].text(), "два");
		// Собранный текст документа со ссылкой именем пары
		const string written = doc.dump();
		// Объект дерева документа для обратного разбора
		yaml::document_t back;
		// Выполняем проверку того, что перезапись ссылки именем читается обратно
		ASSERT_TRUE(back.parse(written)) << yaml::message(back.error()) << written;
		// Выполняем проверку того, что обратное чтение даёт то же раскрытое имя
		ASSERT_EQ(back.root()["второе"]["имя"].text(), "два") << written;
		// Выполняем проверку отказа дерева на имя, ссылкой на вместилище являющееся
		ASSERT_FALSE(doc.parse("список: &м [один, два]\n*м : три\n"));
		// Выполняем проверку причины отказа разбора
		ASSERT_EQ(doc.error(), yaml::error_t::COMPLEX_KEY);
		// Выполняем проверку отказа дерева на имя, ссылкой на необъявленную метку являющееся
		ASSERT_FALSE(doc.parse("*м : два\n"));
		// Выполняем проверку причины отказа разбора
		ASSERT_EQ(doc.error(), yaml::error_t::UNKNOWN_ALIAS);
		// Выполняем проверку отказа дерева на имя, вопросом объявленное и перечнем являющееся
		ASSERT_FALSE(doc.parse("? - один\n: значение\n"));
		// Выполняем проверку причины отказа разбора
		ASSERT_EQ(doc.error(), yaml::error_t::COMPLEX_KEY);
		// Выполняем проверку того, что имя простое отказа не получает
		ASSERT_TRUE(doc.parse("имя: значение\n"));
	}
}

/**
 * @brief Проверка знаков, значение открывающих лишь по соседу своему
 *
 * @details Два знака описанием читаются по тому, что стоит рядом с ними, а не сами по
 * себе: знак примечания открывает примечание лишь за пробельным знаком либо с начала
 * строки, а вопрос объявляет составное имя лишь тогда, когда за ним стоит пробельный
 * знак либо конец записи
 *
 * @note Прежде оба отвергались всюду, где стояли в начале содержимого, и вместе с
 *       записями негодными отвергались законные. Случаи W42U и 652Z набора
 *       yaml-test-suite
 *
 */
TEST(CodecYamlReader, NeighbourIndicators) {
	// Объект дерева документа
	yaml::document_t doc;
	/**
	 * Выполняем проверку записи перечня, одним примечанием заполненной
	 *
	 * @note Значение записи такой пусто, а примечание стоит за нею
	 *
	 */
	ASSERT_TRUE(doc.parse("- # пусто\n- один\n"));
	// Выполняем проверку количества записей перечня
	ASSERT_EQ(doc.root().size(), 2u);
	// Выполняем проверку пустоты первой записи перечня
	ASSERT_TRUE(doc.root()[0].is(yaml::type_t::NIL));
	// Выполняем проверку второй записи перечня
	ASSERT_EQ(doc.root()[1].text(), "один");
	/**
	 * Выполняем проверку простого значения, вопросом открытого
	 *
	 * @note Правило `ns-plain-first` вопрос простому значению дозволяет, коль скоро за
	 *       ним стоит знак непробельный
	 *
	 */
	ASSERT_TRUE(doc.parse("{ ?имя: значение }\n"));
	// Выполняем проверку имени пары, вопросом открытого
	ASSERT_EQ(doc.root()["?имя"].text(), "значение");
	/**
	 * Выполняем проверку отказа знака примечания без пробела перед ним
	 *
	 * @note Запись `[ a,#негодное ]` примечания не открывает - пробела перед знаком
	 *       нет, - а простым значением он тоже не является
	 *
	 */
	ASSERT_FALSE(doc.parse("[ a,#негодное ]\n"));
	// Выполняем проверку причины отказа разбора
	ASSERT_EQ(doc.error(), yaml::error_t::INVALID_CHARACTER);
}

/**
 * @brief Проверка пустых значений внутри поточного построения
 *
 * @details Пара, двоеточие несущая, значение своё вправе не иметь вовсе: правило `e-node`
 * пустоту значением признаёт. Запись `{ имя:, }` тем и разнится с записью `[ a, , b ]`,
 * что там запятая стоит на месте значения объявленной пары, а здесь - на месте целой
 * записи
 *
 * @note Запятая перед скобкою закрывающей запись закрывает, а новой не открывает: прежде
 *       скобка за нею рождала лишнюю пустую пару, ибо признак наполнения объявлял, что
 *       построение значения несло когда-либо, а нужно было знать, начата ли запись сейчас.
 *       Случаи 4ABK и FRK4 набора yaml-test-suite
 *
 */
TEST(CodecYamlReader, FlowEmptyValues) {
	// Количество событий, чтением выданных
	const auto counting = [](const string & text) noexcept -> size_t {
		// Объект потокового чтения
		yaml::reader_t reader;
		/**
		 * Если разобрать текст не удалось
		 */
		if(!reader.feed(text))
			// Выводим нулевое количество событий
			return 0;
		// Количество выданных событий разбора
		size_t result = 0;
		/**
		 * Выполняем перебор всех выданных событий разбора
		 */
		while(reader.next())
			// Выполняем учёт очередного события разбора
			result++;
		// Выводим количество выданных событий разбора
		return result;
	};
	/**
	 * Выполняем проверку пустого значения пары перед разделителем записей
	 *
	 * @note Событий здесь восемь: поток, документ, отображение, две пары и закрытия их
	 *
	 */
	ASSERT_EQ(counting("{ имя:, второе: 1 }\n"), 10u);
	// Выполняем проверку того, что запятая перед скобкой пары не рождает
	ASSERT_EQ(counting("{ имя: значение, }\n"), 8u);
	// Выполняем проверку того, что имя без значения пустое значение получает
	ASSERT_EQ(counting("{ имя }\n"), 8u);
	/**
	 * Выполняем проверку отказа запятой на месте целой записи
	 *
	 * @note Разделитель отделяет записи друг от друга, и двум разделителям подряд
	 *       отделять нечего
	 *
	 */
	{
		// Объект потокового чтения
		yaml::reader_t reader;
		// Выполняем проверку отказа разбора двух разделителей подряд
		ASSERT_FALSE(reader.feed("[ a, , b ]\n"));
		// Выполняем проверку причины отказа разбора
		ASSERT_EQ(reader.error(), yaml::error_t::EXPECTED_VALUE);
	}
}

/**
 * @brief Проверка свойств узла, строкою между именем пары и значением её стоящих
 *
 * @details Свойства, строку свою целиком занявшие, ожидание значения пары переносят с
 * одного признака на другой: имя объявило ожидание, строка свойств перевела его в подачу,
 * а перечень, вровень с именем стоящий, ждал ожидания и получал отказ смешения построений
 *
 * @note Метка типа при том достаётся имени пары, а не отображению, её несущему: написание
 *       `!!null : a` метку отдаёт имени пустому, и пустота метке этой отвечает. Случаи
 *       SKE5 и FH7J набора yaml-test-suite
 *
 */
TEST(CodecYamlReader, PendingValueProperties) {
	// Объект дерева документа
	yaml::document_t doc;
	// Выполняем проверку перечня, вровень с именем пары стоящего
	ASSERT_TRUE(doc.parse("seq:\n- a\n- b\n"));
	// Выполняем проверку количества записей перечня
	ASSERT_EQ(doc.root()["seq"].size(), 2u);
	// Выполняем проверку перечня, метку строкою выше себя несущего
	ASSERT_TRUE(doc.parse("seq:\n &м\n- a\n- b\n"));
	// Выполняем проверку количества записей перечня
	ASSERT_EQ(doc.root()["seq"].size(), 2u);
	// Выполняем проверку первой записи перечня
	ASSERT_EQ(doc.root()["seq"][0].text(), "a");
	/**
	 * Выполняем проверку метки типа, имени пары пустому предпосланной
	 */
	{
		// Объект потокового чтения
		yaml::reader_t reader;
		// Выполняем проверку разбора метки типа у имени пустого
		ASSERT_TRUE(reader.feed("!!null : a\n"));
	}
	/**
	 * Выполняем проверку наречия, младшим числом наше превышающего
	 *
	 * @note Описание велит читать такой текст наречием последним известным, а отвергать
	 *       лишь наречие с иным старшим числом: устройство языка там иное. Случай BEC7
	 *
	 */
	ASSERT_TRUE(doc.parse("%YAML 1.3\n---\n\"foo\"\n"));
	// Выполняем проверку разобранного значения документа
	ASSERT_EQ(doc.root().text(), "foo");
	// Выполняем проверку отказа наречия с иным старшим числом
	ASSERT_FALSE(doc.parse("%YAML 2.0\n---\n\"foo\"\n"));
	// Выполняем проверку причины отказа разбора
	ASSERT_EQ(doc.error(), yaml::error_t::UNSUPPORTED_VERSION);
}

/**
 * @brief Проверка строки блочного значения, одними пробелами набранной
 *
 * @details Строка такая пуста лишь до отступа содержимого: пробелы за ним суть содержимое
 * её, а не отступ. Описание берёт правилом `l-nb-literal-text` отступ ровно заданной
 * ширины, а всё за ним - знаками содержимого, пробел то будет либо иной знак
 *
 * @note Прежде строка выдавалась пустою целиком, и пробелы её пропадали. Случаи DWX9,
 *       T26H, 6FWR, H2RW и L24T набора yaml-test-suite
 *
 */
TEST(CodecYamlReader, BlockBlankIndent) {
	// Объект дерева документа
	yaml::document_t doc;
	/**
	 * Выполняем проверку строки, отступ содержимого пробелами превысившей
	 *
	 * @note Отступ содержимого здесь два пробела, а строка несёт три: третий пробел
	 *       есть содержимое строки
	 *
	 */
	ASSERT_TRUE(doc.parse("a: |\n  текст\n   \n  ещё\n"));
	// Выполняем проверку собранного содержимого блочного значения
	ASSERT_EQ(doc.root()["a"].text(), "текст\n \nещё\n");
	/**
	 * Выполняем проверку строки, отступа содержимого не достигшей
	 *
	 * @note Строка такая пуста целиком: пробелов за отступом у неё нет вовсе
	 *
	 */
	ASSERT_TRUE(doc.parse("a: |\n  текст\n \n  ещё\n"));
	// Выполняем проверку собранного содержимого блочного значения
	ASSERT_EQ(doc.root()["a"].text(), "текст\n\nещё\n");
	// Выполняем проверку строки, отступу содержимого равной
	ASSERT_TRUE(doc.parse("a: |\n  текст\n  \n  ещё\n"));
	// Выполняем проверку собранного содержимого блочного значения
	ASSERT_EQ(doc.root()["a"].text(), "текст\n\nещё\n");
}

/**
 * @brief Проверка подачи горизонтальной в продолжении простого значения
 *
 * @details Отступ описанием набирается одними пробелами, а за ним правило
 * `s-flow-line-prefix` дозволяет отделитель `s-separate-in-line` - пробелы вместе с
 * подачами. Оттого подача, продолжение значения открывающая, есть отделитель, а не
 * содержимое, и строка, одними подачами набранная, пуста
 *
 * @note Считаются они порознь: отступ сличается с отступом построения, и подача в счёт
 *       его не идёт. Случаи HS5T, NB6Z и UV7Q набора yaml-test-suite
 *
 */
TEST(CodecYamlReader, PlainContinuationTab) {
	// Объект дерева документа
	yaml::document_t doc;
	// Выполняем проверку подачи, продолжение значения открывающей
	ASSERT_TRUE(doc.parse("ключ:\n  первая\n  \tвторая\n"));
	// Выполняем проверку собранного значения
	ASSERT_EQ(doc.root()["ключ"].text(), "первая вторая");
	/**
	 * Выполняем проверку строки, одними подачами набранной
	 *
	 * @note Строка такая пуста: подачи суть отделитель, и содержимого за ними нет
	 *
	 */
	ASSERT_TRUE(doc.parse("ключ:\n  первая\n  \t\n  вторая\n"));
	// Выполняем проверку собранного значения
	ASSERT_EQ(doc.root()["ключ"].text(), "первая\nвторая");
	// Выполняем проверку пробельной обвязки в конце строки
	ASSERT_TRUE(doc.parse("ключ:\n  первая  \n  вторая\n"));
	// Выполняем проверку собранного значения
	ASSERT_EQ(doc.root()["ключ"].text(), "первая вторая");
}

/**
 * @brief Проверка недостающих пустот пары внутри поточного построения
 *
 * @details Пустот у пары недостаёт трояко, и все три дают событие своё: имя без двоеточия
 * вовсе - запись `{a}` - даёт пустоту значения; двоеточие без значения за ним - запись
 * `{a:}` - даёт её же; а вопрос, содержимого за собою не имеющий, даёт пару из ДВУХ
 * пустот, имени и значения
 *
 * @note Прежде сличался лишь первый случай: `{a:}` терял значение пары молча, а вопрос
 *       пустой давал одну пустоту вместо двух. Случаи C2DT и DFF7 набора yaml-test-suite
 *
 */
TEST(CodecYamlReader, FlowMissingPairs) {
	// Количество событий, чтением выданных
	const auto counting = [](const string & text) noexcept -> size_t {
		// Объект потокового чтения
		yaml::reader_t reader;
		/**
		 * Если разобрать текст не удалось
		 */
		if(!reader.feed(text))
			// Выводим нулевое количество событий
			return 0;
		// Количество выданных событий разбора
		size_t result = 0;
		/**
		 * Выполняем перебор всех выданных событий разбора
		 */
		while(reader.next())
			// Выполняем учёт очередного события разбора
			result++;
		// Выводим количество выданных событий разбора
		return result;
	};
	// Выполняем проверку имени без двоеточия вовсе
	ASSERT_EQ(counting("{ имя }\n"), 8u);
	// Выполняем проверку двоеточия без значения за ним
	ASSERT_EQ(counting("{ имя: }\n"), 8u);
	/**
	 * Выполняем проверку вопроса, содержимого за собою не имеющего
	 *
	 * @note Событий здесь восемь: поток, документ, отображение, две пустоты и закрытия их
	 *
	 */
	ASSERT_EQ(counting("{ ? }\n"), 8u);
	// Выполняем проверку пары полной для сличения
	ASSERT_EQ(counting("{ имя: значение }\n"), 8u);
	/**
	 * Выполняем проверку пустот у пары последней перед скобкой
	 */
	{
		// Объект потокового чтения
		yaml::reader_t reader;
		// Выполняем проверку разбора двоеточия без значения перед скобкой
		ASSERT_TRUE(reader.feed("{\n\"a\":значение,\n\"пусто\":\n}\n"));
		// Перечень записей выданных значений
		vector <string> records;
		/**
		 * Выполняем перебор всех выданных событий разбора
		 */
		while(reader.next()){
			/**
			 * Если событие несёт скалярное значение
			 */
			if(reader.event() == yaml::event_t::SCALAR)
				// Добавляем запись значения к перечню
				records.push_back(string(reader.value().text));
		}
		// Выполняем проверку количества выданных значений
		ASSERT_EQ(records.size(), 4u);
		// Выполняем проверку того, что значение последней пары пусто
		ASSERT_TRUE(records.back().empty());
	}
}

/**
 * @brief Проверка подачи горизонтальной в блочных и огранённых значениях
 *
 * @details Подача решает трояко, и всякий раз по месту своему: у свёрнутого значения
 * строка, содержимое какой открывается пробельным знаком, свёртке не подлежит вовсе -
 * описание берёт правилом `s-nb-folded-text` строку, знаком непробельным начинающуюся, -
 * а у огранённого значения подача, обратною косой чертой отменённая, есть содержимое, а
 * не обвязка
 *
 * @note Подача при том в счёт отступа не идёт ни там, ни там. Случаи MJS9, R4YG и DE56
 *       набора yaml-test-suite
 *
 */
TEST(CodecYamlReader, ScalarTabHandling) {
	// Объект дерева документа
	yaml::document_t doc;
	/**
	 * Выполняем проверку строки свёрнутого значения, подачей открытой
	 *
	 * @note Строка такая свёртке не подлежит, и переводы вокруг неё сохраняются все
	 *
	 */
	ASSERT_TRUE(doc.parse(">\n  foo\n  \tbar\n  baz\n"));
	// Выполняем проверку собранного содержимого свёрнутого значения
	ASSERT_EQ(doc.root().text(), "foo\n\tbar\nbaz\n");
	/**
	 * Выполняем проверку строк свёрнутого значения, знаком непробельным открытых
	 *
	 * @note Они свёртке подлежат и складываются пробелом
	 *
	 */
	ASSERT_TRUE(doc.parse(">\n  foo\n  bar\n"));
	// Выполняем проверку собранного содержимого свёрнутого значения
	ASSERT_EQ(doc.root().text(), "foo bar\n");
	/**
	 * Выполняем проверку подачи, обратною косой чертой отменённой
	 *
	 * @note Подача эта есть содержимое: снятие её теряло бы записанное, а черта отмены
	 *       при том оставалась бы отменять перевод строки
	 *
	 */
	ASSERT_TRUE(doc.parse("\"держим\\\t\n  дальше\"\n"));
	// Выполняем проверку собранного содержимого огранённого значения
	ASSERT_EQ(doc.root().text(), "держим\t дальше");
	/**
	 * Выполняем проверку отмены самого перевода строки
	 *
	 * @note Черта, переводу строки предшествующая, отменяет его, и пробельная обвязка
	 *       перед нею есть содержимое
	 *
	 */
	ASSERT_TRUE(doc.parse("\"держим\\\n  дальше\"\n"));
	// Выполняем проверку собранного содержимого огранённого значения
	ASSERT_EQ(doc.root().text(), "держимдальше");
}

/**
 * @brief Проверка имени пары, вопросом объявленного и построением являющегося
 *
 * @details Имя такое стоит на отступе самого вопроса, и закрыть его отступом нельзя -
 * отступ у имени и у двоеточия один. Закрывается оно счётом уровней: двоеточие снимает
 * всё, что открылось за вопросом его
 *
 * @note Прежде перечень имени и перечень значения сливались в один: записи второго
 *       дописывались к первому, и пара выходила об одном перечне из четырёх записей.
 *       Случай 6PBE набора yaml-test-suite
 *
 */
TEST(CodecYamlReader, QuestionedKeyLevels) {
	// Объект потокового чтения
	yaml::reader_t reader;
	// Выполняем проверку разбора имени и значения, перечнями являющихся
	ASSERT_TRUE(reader.feed("---\n?\n- a\n- b\n:\n- c\n- d\n"));
	// Перечень выданных событий разбора
	vector <yaml::event_t> events;
	/**
	 * Выполняем перебор всех выданных событий разбора
	 */
	while(reader.next())
		// Добавляем очередное событие к перечню
		events.push_back(reader.event());
	// Количество открытых перечней значений
	size_t opened = 0;
	/**
	 * Выполняем перебор всех выданных событий разбора
	 */
	for(auto & event : events){
		/**
		 * Если событие открывает перечень значений
		 */
		if(event == yaml::event_t::SEQUENCE_START)
			// Выполняем учёт открытого перечня значений
			opened++;
	}
	// Выполняем проверку количества перечней: имя и значение суть перечни разные
	ASSERT_EQ(opened, 2u);
	// Выполняем проверку того, что первый перечень закрыт прежде второго
	ASSERT_EQ(events.at(6), yaml::event_t::SEQUENCE_END);
	// Выполняем проверку открытия второго перечня за закрытием первого
	ASSERT_EQ(events.at(7), yaml::event_t::SEQUENCE_START);
}

/**
 * @brief Проверка окончания пары, вопросом объявленной
 *
 * @details Пара обычная, вопросом не объявленная, пару вопроса заканчивает: имя его
 * пустоту своего значения уже получило, и держать признак дальше значило бы выдать ему
 * пустоту вторично - концом текста. Сличается при том отступ: пара, глубже вопроса
 * стоящая, есть часть имени его, а не соседка ему
 *
 * @note Написание `? имя: значение` кладёт отображение именем пары, и сброс без сличения
 *       отступа терял имя составное. Случаи ZWK4 и V9D5 набора yaml-test-suite
 *
 */
TEST(CodecYamlReader, QuestionedPairEnding) {
	// Перечень записей значений, чтением выданных
	const auto records = [](const string & text) noexcept -> vector <string> {
		// Объект потокового чтения
		yaml::reader_t reader;
		// Собираемый перечень записей значений
		vector <string> result;
		/**
		 * Если разобрать текст не удалось
		 */
		if(!reader.feed(text))
			// Выводим пустой перечень записей
			return result;
		/**
		 * Выполняем перебор всех выданных событий разбора
		 */
		while(reader.next()){
			/**
			 * Если событие несёт скалярное значение
			 */
			if(reader.event() == yaml::event_t::SCALAR)
				// Добавляем запись значения к перечню
				result.push_back(string(reader.value().text));
		}
		// Выводим собранный перечень записей значений
		return result;
	};
	/**
	 * Выполняем проверку пары обычной за парою вопроса
	 *
	 * @note Значений здесь шесть: имя и пустота вопроса, имя и значение пары обычной
	 *
	 */
	const vector <string> ending = records("---\na: 1\n? b\nc: 3\n");
	// Выполняем проверку количества выданных значений
	ASSERT_EQ(ending.size(), 6u);
	// Выполняем проверку пустоты значения имени, вопросом объявленного
	ASSERT_TRUE(ending.at(3).empty());
	// Выполняем проверку значения пары обычной
	ASSERT_EQ(ending.at(5), "3");
	/**
	 * Выполняем проверку пары, именем вопроса являющейся
	 *
	 * @note Пара эта стоит глубже вопроса и частью имени его является: сброс здесь
	 *       потерял бы имя составное вовсе
	 *
	 */
	const vector <string> nested = records("- ? earth: blue\n  : moon: white\n");
	// Выполняем проверку количества выданных значений
	ASSERT_EQ(nested.size(), 4u);
	/**
	 * Выполняем проверку того, что пустот среди значений нет вовсе
	 */
	for(auto & record : nested)
		// Выполняем проверку непустоты очередного значения
		ASSERT_FALSE(record.empty());
}

/**
 * @brief Проверка документа, одними свойствами узла составленного
 *
 * @details Запись `!` без содержимого есть узел пустой с меткою типа: описание берёт его
 * правилом `e-node`, и потребитель, по узлам обходящий, обязан застать его наравне с
 * прочими. Документ же, ни черты, ни свойств не имеющий, без содержимого не заводится
 * вовсе - пустого узла ему давать неоткуда
 *
 * @note Прежде свойства такие пропадали вместе с узлом своим, и разбор отвечал успехом
 *       при пустом потоке событий. Случай UKK6 набора yaml-test-suite
 *
 */
TEST(CodecYamlReader, BarePropertiesDocument) {
	/**
	 * Выполняем проверку метки типа, содержимого не имеющей
	 */
	{
		// Объект потокового чтения
		yaml::reader_t reader;
		// Выполняем проверку разбора метки типа одинокой
		ASSERT_TRUE(reader.feed("!\n"));
		// Признак того, что пустой узел с меткою типа выдан
		bool found = false;
		/**
		 * Выполняем перебор всех выданных событий разбора
		 */
		while(reader.next()){
			/**
			 * Если событие несёт скалярное значение
			 */
			if(reader.event() == yaml::event_t::SCALAR){
				// Запоминаем признак выдачи пустого узла
				found = true;
				// Выполняем проверку пустоты выданного значения
				ASSERT_TRUE(reader.value().text.empty());
				// Выполняем проверку метки типа, узлу предпосланной
				ASSERT_EQ(reader.value().tag, "!");
			}
		}
		// Выполняем проверку того, что пустой узел выдан
		ASSERT_TRUE(found);
	}
	/**
	 * Выполняем проверку метки узла, содержимого не имеющей
	 */
	{
		// Объект потокового чтения
		yaml::reader_t reader;
		// Выполняем проверку разбора метки узла одинокой
		ASSERT_TRUE(reader.feed("&метка\n"));
		// Количество выданных скалярных значений
		size_t counted = 0;
		/**
		 * Выполняем перебор всех выданных событий разбора
		 */
		while(reader.next()){
			/**
			 * Если событие несёт скалярное значение
			 */
			if(reader.event() == yaml::event_t::SCALAR)
				// Выполняем учёт выданного скалярного значения
				counted++;
		}
		// Выполняем проверку того, что пустой узел выдан один
		ASSERT_EQ(counted, 1u);
	}
	/**
	 * Выполняем проверку текста, ни черты, ни свойств не имеющего
	 *
	 * @note Документ такой не заводится вовсе: пустого узла ему давать неоткуда
	 *
	 */
	{
		// Объект потокового чтения
		yaml::reader_t reader;
		// Выполняем проверку разбора текста из одного примечания
		ASSERT_TRUE(reader.feed("# одно примечание\n"));
		// Количество выданных скалярных значений
		size_t counted = 0;
		/**
		 * Выполняем перебор всех выданных событий разбора
		 */
		while(reader.next()){
			/**
			 * Если событие несёт скалярное значение
			 */
			if(reader.event() == yaml::event_t::SCALAR)
				// Выполняем учёт выданного скалярного значения
				counted++;
		}
		// Выполняем проверку того, что узлов не выдано вовсе
		ASSERT_EQ(counted, 0u);
	}
}

/**
 * @brief Проверка построения, именем вопроса являющегося
 *
 * @details Имя, вопросом объявленное, вправе быть построением, и построение это стоит
 * отступом глубже вопроса своего. Пустота значения, вопросу причитающаяся, принадлежит
 * отображению вопроса, а не построению имени его: выданная прежде закрытия уровней, она
 * ложится записью перечня имени либо парою отображения его
 *
 * @note Двоеточие ответа сличается отступом с вопросом: двоеточие глубже вопроса ответом
 * ему не является вовсе - оно открывает пару вложенную, и пара эта есть часть имени
 * составного. Случаи KK5P и M2N8 набора yaml-test-suite
 *
 */
TEST(CodecYamlReader, QuestionedKeyNesting) {
	/**
	 * Выполняем проверку перечня, именем вопроса являющегося
	 *
	 * @note Пустота вопроса стоит за закрытием перечня, а не записью его
	 *
	 */
	ASSERT_EQ(events("outer:\n  ? - a\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\nSCALAR «outer»\n"
		"MAPPING_START\nSEQUENCE_START\nSCALAR «a»\nSEQUENCE_END\nSCALAR «»\n"
		"MAPPING_END\nMAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
	/**
	 * Выполняем проверку двоеточия, глубже вопроса стоящего
	 *
	 * @note Двоеточие это открывает пару с именем пустым, и пара эта есть имя вопроса
	 *
	 */
	ASSERT_EQ(events("- ? : x\n"),
		"STREAM_START\nDOCUMENT_START\nSEQUENCE_START\nMAPPING_START\n"
		"MAPPING_START\nSCALAR «»\nSCALAR «x»\nMAPPING_END\nSCALAR «»\n"
		"MAPPING_END\nSEQUENCE_END\nDOCUMENT_END\nSTREAM_END\n");
	/**
	 * Выполняем проверку поточного построения, именем вопроса являющегося
	 *
	 * @note Имя здесь есть пара целиком, и отображение своё она заводит сама
	 *
	 */
	ASSERT_EQ(events("? []: x\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\n"
		"MAPPING_START\nSEQUENCE_START\nSEQUENCE_END\nSCALAR «x»\nMAPPING_END\n"
		"SCALAR «»\nMAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
	/**
	 * Выполняем проверку двоеточия ответа на отступе вопроса
	 *
	 * @note Здесь двоеточие ответом является, и пустоты за именем не выдаётся вовсе
	 *
	 */
	ASSERT_EQ(events("? - a\n: b\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\n"
		"SEQUENCE_START\nSCALAR «a»\nSEQUENCE_END\nSCALAR «b»\n"
		"MAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
}

/**
 * @brief Проверка свойств узла, вместилищу отложенных
 *
 * @details Метка, строкою выше объявленная, принадлежит вместилищу, какое строка ниже
 * открывает, а не имени пары её. Имя же пары вправе быть чем угодно - записью простой,
 * поточным построением либо ссылкою, - и возврат отложенного обязан работать у всякого
 * из них
 *
 * @note Не дождавшись вместилища своего, отложенное оборачивается отказом: строка,
 * вместилища не открывшая, несёт узел один, и двух меток он не несёт. Случаи 26DV, 6BFJ
 * и 4JVG набора yaml-test-suite
 *
 */
TEST(CodecYamlReader, DelayedContainerProperties) {
	/**
	 * Выполняем проверку метки у имени, поточным построением являющегося
	 */
	ASSERT_EQ(events("&mapping\n&key [a]: value\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START &mapping\n"
		"SEQUENCE_START &key\nSCALAR «a»\nSEQUENCE_END\nSCALAR «value»\n"
		"MAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
	/**
	 * Выполняем проверку метки у имени, ссылкою являющегося
	 *
	 * @note Ссылка своих свойств иметь не вправе, и метка эта достаётся отображению,
	 *       ссылкою открытому
	 *
	 */
	ASSERT_EQ(events("first: &a v\ntop: &node\n  *a : scalar\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\nSCALAR «first»\nSCALAR «v» &a\n"
		"SCALAR «top»\nMAPPING_START &node\nALIAS «a»\nSCALAR «scalar»\nMAPPING_END\n"
		"MAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
	/**
	 * Выполняем проверку ссылки, вместилища за собою не открывшей
	 *
	 * @note Метка здесь вместилища своего не дождалась, и написание это есть отказ
	 *
	 */
	ASSERT_NE(events("first: &a v\ntop: &node\n  *a\n").find("ОТКАЗ"), string::npos);
}

/**
 * @brief Проверка имени вопроса, одною меткою составленного
 *
 * @details Ожидание у имени и у значения его один признак несёт, и различить их
 * надлежит: пустота имени принадлежит отображению вопроса прямо, а пустота значения
 * приходит за закрытием построения имени. Написание `? &метка` есть пара из имени
 * пустого с меткою и значения пустого без неё - двух пустот, а не одной
 *
 * @note Двоеточие ответа пустоту значения откладывает, а пустоту имени выдать обязано:
 * иначе метка, имени предпосланная, узла своего не получает вовсе. Случай PW8X набора
 * yaml-test-suite
 *
 */
TEST(CodecYamlReader, QuestionedEmptyKeyAnchor) {
	/**
	 * Выполняем проверку вопроса, одною меткою составленного
	 */
	ASSERT_EQ(events("? &d\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\n"
		"SCALAR «» &d\nSCALAR «»\nMAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
	/**
	 * Выполняем проверку вопроса с меткою и ответом за ним
	 *
	 * @note Пустот здесь по-прежнему две, но вторая приходит от двоеточия ответа
	 *
	 */
	ASSERT_EQ(events("? &e\n: &a\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\n"
		"SCALAR «» &e\nSCALAR «» &a\nMAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
	/**
	 * Выполняем проверку вопроса с меткою и строкою, ожидание обрывающей
	 */
	ASSERT_EQ(events("? &d\nx: 1\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\n"
		"SCALAR «» &d\nSCALAR «»\nSCALAR «x»\nSCALAR «1»\n"
		"MAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
}

/**
 * @brief Проверка долевых записей знаков в метке типа
 *
 * @details Метка типа есть единообразный указатель, и знаки, перечню его не
 * принадлежащие, записываются в ней долею с точкою кода. Раскрытие это дело чтения, а
 * не потребителя: наружу выдаётся указатель сам по себе, а не запись его
 *
 * @note Доля без двух разрядов за нею записи указателя не принадлежит вовсе и есть
 * отказ. Случай 6CK3 набора yaml-test-suite
 *
 */
TEST(CodecYamlReader, TagPercentEscapes) {
	/**
	 * Выполняем проверку доли в окончании метки, сокращением объявленной
	 */
	ASSERT_EQ(events("%TAG !e! tag:example.com,2000:app/\n---\n- !e!tag%21 baz\n"),
		"STREAM_START\nDOCUMENT_START\nSEQUENCE_START\n"
		"SCALAR «baz» <tag:example.com,2000:app/tag!>\n"
		"SEQUENCE_END\nDOCUMENT_END\nSTREAM_END\n");
	/**
	 * Выполняем проверку доли в дословной записи метки типа
	 */
	ASSERT_EQ(events("!<tag:a.com,2000:x%2Fy> v\n"),
		"STREAM_START\nDOCUMENT_START\n"
		"SCALAR «v» <tag:a.com,2000:x/y>\nDOCUMENT_END\nSTREAM_END\n");
	/**
	 * Выполняем проверку доли, разрядов за собою не имеющей
	 */
	ASSERT_NE(events("!e%2 v\n").find("ОТКАЗ"), string::npos);
	/**
	 * Выполняем проверку знака вне ASCII, долями записанного
	 *
	 * @note Раскрывается запись побайтно: знак записан двумя долями подряд
	 *
	 */
	ASSERT_EQ(events("!<tag:a.com,2000:%D0%B0> v\n"),
		"STREAM_START\nDOCUMENT_START\n"
		"SCALAR «v» <tag:a.com,2000:а>\nDOCUMENT_END\nSTREAM_END\n");
}

/**
 * @brief Проверка отказа приведения кодировки при незакрытой ограде
 *
 * @details Склейка строк, ограду незакрытую закрывающая, выходила из подачи с успехом,
 * не найдя следующей строки. Судила она признак, несущий разом окончание текста и удачу
 * приведения кодировки, - и провал приведения выглядел там ожиданием следующего куска:
 * подача отвечала удачей, отказ оставался невыданным, а текст за битою
 * последовательностью пропадал молча. Дерево выходило оттого недостроенным: вместилища
 * объявляли детей, каких размахом не накрывали
 *
 * @note Нашёл это ворошитель поверкою состоявшегося сноса - снос узла внутри такого
 *       вместилища пропадал из записи. Место указал щуп в подаче
 *
 */
TEST(CodecYamlReader, UnclosedQuoteWithBrokenEncoding) {
	// Настройки потокового чтения текста
	yaml::reader_t::settings_t settings;
	// Объект потокового чтения текста
	yaml::reader_t reader(settings);
	/**
	 * Текст с незакрытою оградой и битою последовательностью UTF-8
	 *
	 * @note Байт `D0` открывает последовательность в два байта, а `78` продолжением ей не
	 *       является: последовательность негодна
	 *
	 */
	const string text("-'\n  '\xD0x': 1\n");
	/**
	 * Выполняем проверку отказа подачи текста
	 *
	 * @note Ровно это и терялось: подача отвечала успехом, событий выдавала меньше, а
	 *       ошибки не несла вовсе
	 *
	 */
	ASSERT_FALSE(reader.feed(text));
	// Выполняем проверку того, что отказ подачи объявлен
	ASSERT_NE(reader.error(), yaml::error_t::NONE);
	// Объект потокового чтения текста, тот же текст кусками принимающего
	yaml::reader_t chunked(settings);
	// Признак успешной подачи текста кусками
	bool fed = true;
	/**
	 * Выполняем подачу текста кусками по одному байту
	 *
	 * @note Исход разбора от нарезки текста зависеть не вправе: отказ обязан прийти и
	 *       здесь, а не обернуться вечным ожиданием следующего куска
	 *
	 */
	for(size_t i = 0; fed && (i < text.size()); i++)
		// Выполняем подачу очередного байта текста
		fed = chunked.feed(text.data() + i, 1, ((i + 1) == text.size()));
	// Выполняем проверку отказа подачи текста кусками
	ASSERT_FALSE(fed);
	// Выполняем проверку того, что отказ подачи кусками объявлен
	ASSERT_NE(chunked.error(), yaml::error_t::NONE);
}

/**
 * @brief Проверка закрытия пары без значения скобкой перечня
 *
 * @details Запись перечня, двоеточие несущая, есть отображение об одной паре: скобок
 * своих оно не имеет вовсе и закрывается запятой либо скобкой перечня. Ветка закрытия
 * скобкою в ожидании очередной записи разбирала один лишь случай отображения, а перечень
 * с парою открытою уходил со стопы: событие закрытия перечня выдавалось прежде закрытия
 * пары, и поток событий выходил перекрещенным. Значение пары притом пропадало вовсе
 *
 * @note Строитель дерева снимал тогда не тот уровень, размах корня оставался единицею, и
 *       перезапись выдавала пустое отображение вместо всего документа. Нашёл это
 *       ворошитель длинным прогоном
 *
 */
TEST(CodecYamlReader, FlowEntryPairClosedByBracket) {
	/**
	 * Выполняем проверку пары с пустым значением, скобкой перечня закрытой
	 *
	 * @note Ровно это и терялось: значение пары не выдавалось вовсе, а закрытие перечня
	 *       выходило прежде закрытия пары
	 *
	 */
	ASSERT_EQ(events("a: [ x:]\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\nSCALAR «a»\n"
		"SEQUENCE_START\nMAPPING_START\nSCALAR «x»\nSCALAR «»\nMAPPING_END\n"
		"SEQUENCE_END\nMAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
	/**
	 * Выполняем проверку пары, пустой и именем и значением
	 */
	ASSERT_EQ(events("a: [ :]\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\nSCALAR «a»\n"
		"SEQUENCE_START\nMAPPING_START\nSCALAR «»\nSCALAR «»\nMAPPING_END\n"
		"SEQUENCE_END\nMAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
	/**
	 * Выполняем проверку пары со значением своим
	 *
	 * @note Случай этот работал и прежде: закрывается он веткою иною, значение уже
	 *       прочитавшею
	 *
	 */
	ASSERT_EQ(events("a: [ x: 1]\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\nSCALAR «a»\n"
		"SEQUENCE_START\nMAPPING_START\nSCALAR «x»\nSCALAR «1»\nMAPPING_END\n"
		"SEQUENCE_END\nMAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
	/**
	 * Выполняем проверку записи перечня, парою не являющейся
	 *
	 * @note Отображения тут нет вовсе, и закрывать нечего
	 *
	 */
	ASSERT_EQ(events("a: [ x]\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\nSCALAR «a»\n"
		"SEQUENCE_START\nSCALAR «x»\n"
		"SEQUENCE_END\nMAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
}

/**
 * @brief Проверка отказа пробельного знака в дословной записи метки типа
 *
 * @details Описание дозволяет в записи этой одни лишь знаки URI: знак пробельный да знак
 * управляющий среди них не значатся. Прежде бралось всё, что стоит между скобками, и
 * метка с табуляцией принималась молча - а учёт границ записей сбивался на ней: правка
 * узла оставляла запись его прежнюю в тексте, дописывая значение новое соседом ей
 *
 * @note Знаки не-ASCII не трогаются: описание велит записывать их долями вида `%D0%B0`,
 *       но запись дословная их принимает, и сужать её здесь значило бы ломать то, что
 *       работает. Нашёл это ворошитель длинным прогоном
 *
 */
TEST(CodecYamlReader, VerboseTagRejectsBlanks) {
	// Выполняем проверку того, что метка дословная без пробельных знаков принимается
	ASSERT_EQ(events("!<tag:x,2000:mine> v\n"),
		"STREAM_START\nDOCUMENT_START\n"
		"SCALAR «v» <tag:x,2000:mine>\nDOCUMENT_END\nSTREAM_END\n");
	// Выполняем проверку отказа метки дословной с пробелом
	ASSERT_NE(events("!<tag:x,2000:m ine> v\n").find("ОТКАЗ"), string::npos);
	/**
	 * Выполняем проверку отказа метки дословной с табуляцией
	 *
	 * @note Ровно она и принималась молча
	 *
	 */
	ASSERT_NE(events("!<tag:x,2000:m\tine> v\n").find("ОТКАЗ"), string::npos);
	// Выполняем проверку отказа метки дословной с управляющим знаком
	ASSERT_NE(events("!<tag:x,2000:m\x01ine> v\n").find("ОТКАЗ"), string::npos);
	/**
	 * Выполняем проверку того, что знак вне ASCII, долями записанный, принимается
	 *
	 * @note Отказ обязан лечь на знаки пробельные да управляющие и только на них
	 *
	 */
	ASSERT_EQ(events("!<tag:a.com,2000:%D0%B0> v\n"),
		"STREAM_START\nDOCUMENT_START\n"
		"SCALAR «v» <tag:a.com,2000:а>\nDOCUMENT_END\nSTREAM_END\n");
}

/**
 * @brief Проверка выдачи отказа разбора в журнал
 *
 * @details Отказ разбора выдаётся двояко: кодом через error() да сообщением в журнал.
 * Код нужен потребителю, решение принимающему, а журнал - тому, кто сводит сообщения
 * всего фреймворка в одну точку, и одно другого не заменяет
 *
 * @note Проверка эта заводит собственный журнал с перехватом в функцию обратного вызова:
 *       журнал общий проверок вывод держит отключённым, дабы наведённые отказы выдачу
 *       не засоряли
 *
 */
TEST(CodecYamlReader, FailureReachesTheLog) {
	// Перехваченное сообщение об отказе
	string caught;
	// Перехваченный вид сообщения
	awh::log::flag_t flag = awh::log::flag_t::NONE;
	// Выполняем разрешение выдачи логов в функцию обратного вызова
	awh::log::mode({awh::log::mode_t::DEFERRED});
	// Выполняем установку функции перехвата сообщений журнала
	const Subscription subscription1([&caught, &flag](const awh::log::flag_t received, string_view text) noexcept -> void {
		// Запоминаем вид полученного сообщения
		flag = received;
		// Запоминаем полученное сообщение
		caught.assign(text.begin(), text.end());
	});
	// Объект потокового чтения текста
	yaml::reader_t reader;
	// Выполняем разбор заведомо неверного текста
	reader.feed("!<tag:x,2000:m ine> v\n");
	// Выполняем проверку того, что отказ разбора выдан кодом
	ASSERT_NE(reader.error(), yaml::error_t::NONE);
	// Выполняем проверку того, что отказ разбора дошёл до журнала
	ASSERT_FALSE(caught.empty());
	// Выполняем проверку того, что отказ выдан предупреждением, а не бедой
	ASSERT_EQ(flag, awh::log::flag_t::WARNING);
	// Выполняем проверку того, что сообщение несёт место отказа
	ASSERT_NE(caught.find("line"), string::npos);
}

/**
 * @brief Проверка выдачи пустых строк за простым значением
 *
 * @details Пустая строка, за простым значением стоящая, выдавалась событием лишь тогда,
 * когда значение продолжения не ждало: за закавыченным значением она выдавалась, а за
 * простым пропадала. Простое значение продолжения ждёт и строку эту съедало, а
 * потребитель о том не спрашивал вовсе - выдача пустых строк есть настройка, а не
 * свойство оформления соседа
 *
 * @note Нашёл это образец: он держал в тексте пустую строку, а событием её не получал
 *
 */
TEST(CodecYamlReader, BlanksAfterPlainScalar) {
	// Настройки разбора текста с выдачей пустых строк
	yaml::reader_t::settings_t settings;
	// Задаём выдачу пустых строк отдельным событием
	settings.emitBlanks = true;
	/**
	 * @brief Функция сбора ряда событий разбора
	 *
	 * @param text разбираемый текст
	 * @return     собранный ряд событий разбора
	 *
	 */
	const auto collect = [&settings](const string & text) noexcept -> string {
		// Объект потокового чтения текста
		yaml::reader_t reader(settings);
		// Собираемый ряд событий разбора
		string result;
		// Выполняем подачу разбираемого текста
		reader.feed(text.data(), text.length(), true);
		/**
		 * Выполняем перебор всех событий разбора
		 */
		while(reader.next())
			// Выполняем запись названия очередного события
			result.append(yaml::name(reader.event())).append("\n");
		// Выводим собранный ряд событий разбора
		return result;
	};
	// Выполняем проверку пустой строки за простым значением
	ASSERT_EQ(collect("key: 1\n\nnext: 2\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\nSCALAR\nSCALAR\nBLANK\n"
		"SCALAR\nSCALAR\nMAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
	/**
	 * Выполняем проверку того, что за закавыченным значением выдача та же
	 *
	 * @note Ровно этим сличением расхождение и вскрылось
	 *
	 */
	ASSERT_EQ(collect("key: \"1\"\n\nnext: 2\n"), collect("key: 1\n\nnext: 2\n"));
	// Выполняем проверку двух пустых строк подряд
	ASSERT_EQ(collect("key: 1\n\n\nnext: 2\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\nSCALAR\nSCALAR\nBLANK\nBLANK\n"
		"SCALAR\nSCALAR\nMAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
	// Выполняем проверку пустой строки между записями перечня
	ASSERT_EQ(collect("- 1\n\n- 2\n"),
		"STREAM_START\nDOCUMENT_START\nSEQUENCE_START\nSCALAR\nBLANK\nSCALAR\n"
		"SEQUENCE_END\nDOCUMENT_END\nSTREAM_END\n");
	/**
	 * Выполняем проверку того, что пустые строки, содержимого дождавшиеся, значению
	 * принадлежат и событиями не выдаются
	 *
	 * @note Описание велит им лечь переводами строк в собранное содержимое
	 *
	 */
	ASSERT_EQ(collect("key: первая\n\n  вторая\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\nSCALAR\nSCALAR\n"
		"MAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
}
/**
 * @brief Проверка чтения метки, скобкой поточного построения оборванной
 *
 * @note Внутри скобок метка вправе оборваться знаком построения: `{a: !}` есть пара со
 *       значением пустым, меткою помеченным. Прежде разбор отвергал такую запись, а
 *       записывающий её порождал - текст выходил своим же разбором не читаемым
 *
 */
TEST(CodecYamlReader, FlowTagEndedByBracket) {
	// Выполняем проверку чтения метки, закрывающей скобкой оборванной
	// Выполняем проверку чтения метки, закрывающей скобкой оборванной
	ASSERT_EQ(events("{a: !}\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\n"
		"SCALAR «a»\nSCALAR «» <!>\n"
		"MAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
	// Выполняем проверку чтения метки, запятою оборванной
	ASSERT_EQ(events("[!, 1]\n"),
		"STREAM_START\nDOCUMENT_START\nSEQUENCE_START\n"
		"SCALAR «» <!>\nSCALAR «1»\n"
		"SEQUENCE_END\nDOCUMENT_END\nSTREAM_END\n");
}
/**
 * @brief Проверка отменяющих последовательностей записи в кавычках двойных
 *
 * @details Язык числит два десятка отменяющих последовательностей, и всякая обязана
 *          давать свои байты. Собраны они одной проверкой намеренно: перебор таблицы
 *          заходов сличением по одному оставлял бы редкие заходы без надзора
 *
 * @note Половина кругового хода обязательна: последовательность, разбором понятая
 *       верно, но записью обратно потерянная, прошла бы сличение содержимого молча.
 *       Заходы `\N`, `\_`, `\L` и `\P` дают знаки, каких запись обязана вернуть
 *       либо байтами их, либо последовательностью той же
 *
 */
TEST(CodecYamlReader, QuotedEscapeTable) {
	/**
	 * @brief Описание проверяемой отменяющей последовательности
	 *
	 */
	struct escape_t {
		// Запись отменяющей последовательности
		const char * record;
		// Байты, последовательностью задаваемые
		string expected;
	};
	// Таблица проверяемых отменяющих последовательностей
	const vector <escape_t> escapes = {
		{"\\0", string(1, '\0')}, {"\\a", "\a"}, {"\\b", "\b"}, {"\\t", "\t"},
		{"\\n", "\n"}, {"\\v", "\v"}, {"\\f", "\f"}, {"\\r", "\r"},
		{"\\e", "\x1b"}, {"\\ ", " "}, {"\\\"", "\""}, {"\\/", "/"},
		{"\\\\", "\\"}, {"\\N", "\xC2\x85"}, {"\\_", "\xC2\xA0"},
		{"\\L", "\xE2\x80\xA8"}, {"\\P", "\xE2\x80\xA9"},
		{"\\x41", "A"}, {"\\u0416", "\xD0\x96"}, {"\\U0001F600", "\xF0\x9F\x98\x80"}
	};
	/**
	 * Выполняем перебор таблицы проверяемых отменяющих последовательностей
	 */
	for(auto & escape : escapes){
		// Собираем текст документа с проверяемой последовательностью
		const string text = string("ключ: \"") + escape.record + "\"\n";
		// Дерево документа, текст разбирающее
		yaml::document_t document;
		// Выполняем проверку успешности разбора собранного текста
		ASSERT_TRUE(document.parse(text)) << escape.record << ": " << yaml::message(document.error());
		// Выполняем проверку байтов, последовательностью заданных
		ASSERT_EQ(string(document.root().at("/ключ").text()), escape.expected) << escape.record;
		// Дерево документа, перезапись разбирающее
		yaml::document_t back;
		// Выполняем проверку успешности разбора перезаписи
		ASSERT_TRUE(back.parse(document.dump())) << escape.record << ": " << yaml::message(back.error());
		// Выполняем проверку того, что байты круговой ход пережили
		ASSERT_EQ(string(back.root().at("/ключ").text()), escape.expected) << escape.record << ": " << document.dump();
	}
	// Дерево документа, негодную последовательность разбирающее
	yaml::document_t refused;
	/**
	 * Выполняем проверку отказа разбора последовательности неопознанной
	 *
	 * @note Половина эта обязательна: разбор, принимающий всякую последовательность
	 *       переносом знака её, прошёл бы таблицу выше целиком
	 *
	 */
	ASSERT_FALSE(refused.parse("ключ: \"\\q\"\n"));
	// Выполняем проверку того, что отказ назван причиною своею
	ASSERT_EQ(refused.error(), yaml::error_t::INVALID_ESCAPE);
}
/**
 * @brief Проверка того, что кавычка внутри простого значения оградою не является
 *
 * @details Простое значение, в несколько строк огранённое, кавычку числит знаком
 *          содержимого: ограда открывается лишь на месте значения. Склейка строк,
 *          кавычку эту оградою сочтя, глотала строку следующую и валила разбор
 *
 * @note Исход разбора проверяется ДВОЯКО - с хвостовым переводом строки и без него.
 *       Половина эта обязательна: порок склейки на строке последней, перевода не
 *       имеющей, не проявлялся вовсе, и проверка одного написания прошла бы молча
 *
 * @warning Зависимость исхода от хвостового перевода строки есть отдельный порок сама
 *          по себе: описание языка о переводе том не говорит ничего, и текст, разбором
 *          принятый, обязан приниматься и с переводом
 *
 */
TEST(CodecYamlReader, QuoteInsidePlainScalar) {
	// Разбираемый текст с кавычкой внутри простого значения
	const string text("a: x\n \"\nb: 1");
	/**
	 * Выполняем перебор написаний текста - без хвостового перевода строки и с ним
	 */
	for(uint8_t i = 0; i < 2; i++){
		// Собираем очередное написание разбираемого текста
		const string record = (i > 0 ? (text + "\n") : text);
		// Дерево документа, текст разбирающее
		yaml::document_t document;
		// Выполняем проверку успешности разбора собранного написания
		ASSERT_TRUE(document.parse(record)) << static_cast <uint32_t> (i) << ": " << yaml::message(document.error());
		// Выполняем проверку количества полей разобранного отображения
		ASSERT_EQ(document.root().size(), 2u) << static_cast <uint32_t> (i);
		// Выполняем проверку содержимого простого значения, в две строки огранённого
		ASSERT_EQ(document.root().at("/a").text(), "x \"") << static_cast <uint32_t> (i);
		// Выполняем проверку того, что строка следующая склейкою не проглочена
		ASSERT_EQ(document.root().at("/b").text(), "1") << static_cast <uint32_t> (i);
	}
	/**
	 * Выполняем проверку того, что значение, кавычкою огранённое, склейке подлежит
	 *
	 * @note Половина эта обязательна: склейка, отменённая всякий раз, как собирается
	 *       простое значение, разорвала бы значение огранённое надвое - имя пары новой
	 *       собирается ровно тогда, когда простое значение пары прежней ещё открыто
	 *
	 */
	{
		// Дерево документа, значение огранённое разбирающее
		yaml::document_t document;
		// Выполняем проверку успешности разбора текста со значением огранённым
		ASSERT_TRUE(document.parse("a: 1\nb: \"х\n у\"\nc: 2\n")) << yaml::message(document.error());
		// Выполняем проверку того, что значение огранённое собрано целиком
		ASSERT_EQ(document.root().at("/b").text(), "х у");
		// Выполняем проверку того, что пара следующая склейкою не проглочена
		ASSERT_EQ(document.root().at("/c").text(), "2");
	}
}
/**
 * @brief Проверка того, где склейка строк место значения числит
 *
 * @details Кавычка оградою является лишь НА МЕСТЕ значения. Место это открывают знаки
 *          `,`, `[` и `{` вплотную, знаки `-`, `?` и `:` - пробельным знаком за собою,
 *          а свойства значения и черта документа его не закрывают вовсе. Всякое из
 *          правил этих собрано здесь заходом своим
 *
 * @note Исход всякого захода проверяется ДВОЯКО - с хвостовым переводом строки и без
 *       него. Половина эта обязательна: строка последняя, перевода не имеющая, склейке
 *       не подлежит вовсе, и пороки склейки на ней не проявлялись. Найдены все три
 *       ровно этим сличением
 *
 */
TEST(CodecYamlReader, ValuePlaceForQuoting) {
	/**
	 * @brief Описание проверяемого захода
	 *
	 */
	struct place_t {
		// Разбираемый текст захода
		const char * record;
		// Путь к проверяемому узлу дерева
		const char * path;
		// Ожидаемое содержимое узла
		const char * expected;
	};
	// Набор проверяемых заходов
	const vector <place_t> places = {
		// Кавычка за простым значением строкою начатым есть знак содержимого
		{"P \"\n", "", "P \""},
		// Черта, пробельного знака за собою не имеющая, значению принадлежит
		{"-\"\n", "", "-\""},
		// Черта внутри простого значения членом перечня не является
		{"P- \"обрыв\n", "", "P- \"обрыв"},
		// Кавычка за свойством значения оградою является, и склейка строк ей нужна
		{"ключ: !!str \"два\n слова\"\n", "/ключ", "два слова"},
		// Кавычка за чертою документа оградою является, и склейка строк ей нужна
		{"--- \"два\n слова\"\n", "", "два слова"},
		// Кавычка за двоеточием поточного построения оградою является
		{"{\"а\":\"два\n слова\"}\n", "/а", "два слова"}
	};
	/**
	 * Выполняем перебор проверяемых заходов
	 */
	for(auto & place : places){
		/**
		 * Выполняем перебор написаний текста - как писан и с хвостовым переводом строки
		 */
		for(uint8_t i = 0; i < 2; i++){
			// Собираем очередное написание разбираемого текста
			const string record = (i > 0 ? (string(place.record) + "\n") : string(place.record));
			// Дерево документа, написание разбирающее
			yaml::document_t document;
			// Выполняем проверку успешности разбора собранного написания
			ASSERT_TRUE(document.parse(record)) << place.record << " [" << static_cast <uint32_t> (i) << "]: "
			 << yaml::message(document.error());
			// Получаем узел дерева, заходом проверяемый
			const auto node = (string(place.path).empty() ? document.root() : document.root().at(place.path));
			// Выполняем проверку содержимого проверяемого узла
			ASSERT_EQ(string(node.text()), string(place.expected)) << place.record << " [" << static_cast <uint32_t> (i) << "]";
		}
	}
}
/**
 * @brief Проверка меток типа и отказов заголовков, набором не взятых
 *
 * @details Метка отметки времени, метка дробного над целым, отказ содержимого метке
 *          пустого значения, предел длины имени метки узла, пустое начало метки в
 *          директиве и второй указатель отступа в заголовке блочного значения - места
 *          эти лежали в стороне от всех трёх прогонов сразу
 *
 * @note Отметка времени признаётся наречием 1.1, а меткою прямою берётся и вне его:
 *       метка сказана прямо, и разрешение идёт под неё, а не схемою умолчания
 *
 * @warning Порчею доказаны все пять мест: метка отметки времени, отказ метке пустого
 *          значения, обращение целого в дробное, предел длины имени метки и второй
 *          указатель отступа - обращение всякого из них проверку валит. Охват смерен
 *          прежде порчи, и мера эта сняла одно место с довода: страж пустого начала
 *          метки в директиве недостижим, а отказ приходит от разделителя
 *
 */
TEST(CodecYamlReader, TagsAndHeaderRefusals) {
	/**
	 * Выполняем проверку метки отметки времени
	 */
	{
		// Объект потокового чтения текста
		yaml::reader_t reader;
		// Выполняем проверку успешности разбора отметки времени под меткою своею
		ASSERT_TRUE(reader.feed("a: !!timestamp 2026-08-29\n"));
		/**
		 * Выполняем перебор событий разбора до значения пары
		 */
		while(reader.next() && (reader.value().text.compare("2026-08-29") != 0));
		// Выполняем проверку вида значения, меткой типа заданного
		ASSERT_EQ(reader.value().type, yaml::type_t::STAMP);
	}
	/**
	 * Выполняем проверку метки дробного числа над целым
	 */
	{
		// Объект потокового чтения текста
		yaml::reader_t reader;
		// Выполняем проверку успешности разбора целого под меткою дробного
		ASSERT_TRUE(reader.feed("a: !!float 1\n"));
		/**
		 * Выполняем перебор событий разбора до значения пары
		 */
		while(reader.next() && (reader.value().text.compare("1") != 0));
		// Выполняем проверку того, что целое под меткою дробным и стало
		ASSERT_EQ(reader.value().type, yaml::type_t::REAL);
	}
	/**
	 * Выполняем проверку отказа содержимого, метке пустого значения не отвечающего
	 */
	{
		// Объект потокового чтения текста
		yaml::reader_t reader;
		// Выполняем проверку отказа разбора числа под меткою пустого значения
		ASSERT_FALSE(reader.feed("a: !!null 5\n"));
		// Выполняем проверку кода ошибки разбора
		ASSERT_EQ(reader.error(), yaml::error_t::TAG_MISMATCH);
	}
	/**
	 * Выполняем проверку предела длины имени метки узла
	 */
	{
		// Имя метки узла длиною ровно в предел допустимый
		const string anchor(static_cast <size_t> (yaml::MAX_ANCHOR), 'a');
		/**
		 * Выполняем проверку принятия имени метки длиною в предел
		 */
		{
			// Объект потокового чтения текста
			yaml::reader_t reader;
			// Выполняем проверку успешности разбора метки длиною в предел
			ASSERT_TRUE(reader.feed("a: &" + anchor + " 1\n"));
		}
		/**
		 * Выполняем проверку отказа имени метки длиною сверх предела
		 */
		{
			// Объект потокового чтения текста
			yaml::reader_t reader;
			// Выполняем проверку отказа разбора метки длиною сверх предела
			ASSERT_FALSE(reader.feed("a: &" + anchor + "a 1\n"));
			// Выполняем проверку кода ошибки разбора
			ASSERT_EQ(reader.error(), yaml::error_t::ANCHOR_TOO_LONG);
		}
	}
	/**
	 * Выполняем проверку отказа директивы без начала метки типа
	 *
	 * @note Отказ этот ставит разделитель, а не пустота начала: обвязка пробельная с
	 *       записи снимается прежде разбора, и запись `%TAG !e!` разделителя не несёт
	 *       вовсе. Страж пустого начала, за разделителем стоящий, тем и затенён -
	 *       снятие обвязки пустым начало оставить не может
	 *
	 */
	{
		// Объект потокового чтения текста
		yaml::reader_t reader;
		// Выполняем проверку отказа разбора директивы без начала метки типа
		ASSERT_FALSE(reader.feed("%TAG !e! \n---\na: 1\n"));
		// Выполняем проверку кода ошибки разбора
		ASSERT_EQ(reader.error(), yaml::error_t::INVALID_DIRECTIVE);
	}
	/**
	 * Выполняем проверку отказа второго указателя отступа в заголовке блочного значения
	 */
	{
		// Объект потокового чтения текста
		yaml::reader_t reader;
		// Выполняем проверку отказа разбора заголовка о двух указателях отступа
		ASSERT_FALSE(reader.feed("a: |23\n  x\n"));
		// Выполняем проверку кода ошибки разбора
		ASSERT_EQ(reader.error(), yaml::error_t::INVALID_BLOCK_HEADER);
	}
}
/**
 * @brief Проверка отказа смешения перечня с отображением на одном уровне
 *
 * @details Уровень несёт либо записи перечня, либо пары отображения, но не то и другое
 *          разом: имя пары, на отступе открытого перечня стоящее, ни записью его не
 *          является, ни парою уровня нового - деть его некуда, и разбор отвечает отказом
 *
 * @note Отказ этот стоит в разборе пятью местами, и два из них лежали в стороне от
 *       всех трёх прогонов сразу: имя, вопросом объявленное, и пара с именем пустым.
 *       Корпус yaml-test-suite смешения такого не несёт, а ворошитель дерева негодного
 *       не собирает вовсе
 *
 * @warning Проверка охвата снята прежде порчи, и первое написание её оказалось мимо:
 *          имя пары обычной уходит в место, прогонами уже взятое, а место, взять
 *          которое надлежало, требует строки, двоеточием открытой. Оба слепых места
 *          доказаны порчею: снятие всякого из них проверку валит. Первый случай
 *          оставлен как есть - он берёт написание, потребителю привычное
 *
 */
TEST(CodecYamlReader, MixedCollectionRefusal) {
	/**
	 * Выполняем проверку отказа имени пары обычной на отступе перечня
	 */
	{
		// Объект потокового чтения текста
		yaml::reader_t reader;
		// Выполняем проверку отказа разбора имени пары на отступе перечня
		ASSERT_FALSE(reader.feed("- a\nb: 1\n"));
		// Выполняем проверку кода ошибки разбора
		ASSERT_EQ(reader.error(), yaml::error_t::MIXED_COLLECTION);
	}
	/**
	 * Выполняем проверку отказа имени, вопросом объявленного, на отступе перечня
	 */
	{
		// Объект потокового чтения текста
		yaml::reader_t reader;
		// Выполняем проверку отказа разбора имени составного на отступе перечня
		ASSERT_FALSE(reader.feed("- a\n? b\n: 1\n"));
		// Выполняем проверку кода ошибки разбора
		ASSERT_EQ(reader.error(), yaml::error_t::MIXED_COLLECTION);
	}
	/**
	 * Выполняем проверку отказа значения при имени пустом на отступе перечня
	 *
	 * @note Строка, двоеточием открытая, объявляет пару с именем пустым, а вопросом
	 *       имя это не объявлялось вовсе: место разбора тут своё, отдельное и от имени
	 *       обычного, и от имени составного
	 *
	 */
	{
		// Объект потокового чтения текста
		yaml::reader_t reader;
		// Выполняем проверку отказа разбора пары с именем пустым на отступе перечня
		ASSERT_FALSE(reader.feed("- a\n: 1\n"));
		// Выполняем проверку кода ошибки разбора
		ASSERT_EQ(reader.error(), yaml::error_t::MIXED_COLLECTION);
	}
}
/**
 * @brief Проверка отказов меток типа по видам и выдачи настроек чтения
 *
 * @details Метка построения над скалярным значением, метка логического над числом и
 *          метка дробного над записью нечисловою отвергаются всякая своим местом
 *          разбора; долевая запись знаков метки, раскрытию не поддающаяся, отвергается
 *          построением метки; содержимое же за ссылкой на метку отвергается знаками за
 *          окончанием записи
 *
 * @note Места эти лежали в стороне от всех трёх прогонов сразу. Выдача настроек чтения
 *       туда же попала целиком: потребитель их читает, а набор проверок звал лишь
 *       установку
 *
 * @warning Порчею взяты три отказа: метка построения над скаляром, раскрытие долевой
 *          записи метки и содержимое за окончанием записи - снятие всякого проверку
 *          валит. Две последних порчи задели по нескольку мест разом (образец их в теле
 *          разбора не одинок), и потому доказывают они место не порознь, а семьёю.
 *          Отказы меток логического и дробного порознь не доказаны: они того же вида и
 *          держатся утверждениями теми же
 *
 */
TEST(CodecYamlReader, TagKindRefusalsAndSettings) {
	/**
	 * Отвергаемые написания вместе с кодами отказа их
	 */
	const pair <const char *, yaml::error_t> samples[] = {
		// Метка перечня над скалярным значением
		{"a: !!seq 1\n", yaml::error_t::TAG_MISMATCH},
		// Метка отображения над скалярным значением
		{"a: !!map 1\n", yaml::error_t::TAG_MISMATCH},
		// Метка логического значения над числом
		{"a: !!bool 5\n", yaml::error_t::TAG_MISMATCH},
		// Метка дробного числа над записью нечисловою
		{"a: !!float строка\n", yaml::error_t::TAG_MISMATCH},
		// Долевая запись знаков метки, раскрытию не поддающаяся
		{"a: !<tag:%zz> 1\n", yaml::error_t::INVALID_TAG},
		// Содержимое за ссылкой на объявленную метку
		{"a: &x 1\nb: *x y\n", yaml::error_t::TRAILING_CHARACTERS}
	};
	/**
	 * Выполняем перебор отвергаемых написаний
	 */
	for(auto & sample : samples){
		// Объект потокового чтения текста
		yaml::reader_t reader;
		// Выполняем проверку отказа разбора написания
		ASSERT_FALSE(reader.feed(sample.first)) << sample.first;
		// Выполняем проверку кода ошибки разбора
		ASSERT_EQ(reader.error(), sample.second) << sample.first;
	}
	/**
	 * Выполняем проверку выдачи настроек чтения
	 *
	 * @note Выдача эта потребителю нужна: настройки ставятся врозь, и прочесть
	 *       действующие иначе неоткуда
	 *
	 */
	{
		// Настройки чтения текста
		yaml::reader_t::settings_t settings;
		// Устанавливаем схему наречия 1.1 разбору
		settings.schema = yaml::schema_t::LEGACY;
		// Объект потокового чтения текста
		yaml::reader_t reader(settings);
		// Выполняем проверку того, что выданные настройки поставленным отвечают
		ASSERT_EQ(reader.settings().schema, yaml::schema_t::LEGACY);
	}
}
/**
 * @brief Проверка отказа пустого значения под меткой типа
 *
 * @details Значение, метку типа получившее, но записи своей не имеющее, метке той не
 *          отвечает: пустота есть пустое значение, а не число да не признак истины.
 *          Отказ этот проходит через постановку события пустого значения, и мест таких
 *          в разборе полтора десятка - всякое написание, где пустота ставится вместо
 *          значения, ведёт своим
 *
 * @note Отказ постановки события пустого значения лежал в стороне от всех трёх прогонов
 *       сразу: разбор доводит до него лишь метка типа, пустоте противная, а такого
 *       написания не несут ни корпус yaml-test-suite, ни ворошитель - оба ставят метки
 *       над содержимым
 *
 * @warning Мера охвата показала: четыре написания задевают три места семьи из
 *          четырнадцати. Прочие одиннадцать ждут написаний иных и слепыми остаются -
 *          заводить под всякое из них свой случай я не стал, ибо отказ у них один и
 *          тот же. Порча взята семьёю: обращение всех четырнадцати мест успехом
 *          проверку валит, и стало быть, отказ и вправду через них проходит
 *
 */
TEST(CodecYamlReader, EmptyValueUnderTagRefused) {
	/**
	 * Написания, пустоту под меткой типа несущие
	 */
	const char * const samples[] = {
		// Пустое значение пары под меткой целого числа
		"a: !!int\n",
		// Пустое значение пары под меткой логического значения
		"a: !!bool\n",
		// Пустая запись перечня под меткой целого числа
		"- !!int\n- 1\n",
		// Пустое значение пары внутри поточного отображения
		"{a: !!int}\n"
	};
	/**
	 * Выполняем перебор проверяемых написаний
	 */
	for(const char * const sample : samples){
		// Объект потокового чтения текста
		yaml::reader_t reader;
		// Выполняем проверку отказа разбора пустоты под меткой типа
		ASSERT_FALSE(reader.feed(sample)) << sample;
		// Выполняем проверку кода ошибки разбора
		ASSERT_EQ(reader.error(), yaml::error_t::TAG_MISMATCH) << sample;
	}
	/**
	 * Выполняем проверку принятия пустоты под меткой, пустоте отвечающей
	 *
	 * @note Метка пустого значения пустоте отвечает, и отказа тут быть не должно:
	 *       проверка держит границу отказа, а не отказ на всякую метку подряд
	 *
	 */
	{
		// Объект потокового чтения текста
		yaml::reader_t reader;
		// Выполняем проверку успешности разбора пустоты под меткой пустого значения
		ASSERT_TRUE(reader.feed("a: !!null\n"));
	}
}
/**
 * @brief Проверка пределов вложенности и длины значения, потребителем назначаемых
 *
 * @details Оба предела ставятся настройками чтения и служат защитою потребителя от
 *          текста враждебного: вложенность съедает стек, а длинное значение - память.
 *          Нуль снимает предел, оставляя умолчание рамки
 *
 * @note Пределы эти не брались набором проверок вовсе: розыск по нему не дал ни
 *       одного случая, где они назначались бы
 *
 * @warning Мера охвата показала, что новых строк проверка эта не закрывает: сами отказы
 *          прогоны задевают и без неё. Держит она иное - ГРАНИЦУ: значение длиною ровно
 *          в предел принимается, а длиннее на знак отвергается; вложенность ровно в
 *          предел принимается, а глубже на уровень отвергается. Порчею доказано:
 *          сдвиг всякой из двух границ на единицу проверку валит. Случай этот стоит
 *          знать - охват строк тут ничего не говорит, а поведение стеречь надо
 *
 */
TEST(CodecYamlReader, ConsumerLimits) {
	/**
	 * Выполняем проверку предела вложенности у отображений
	 */
	{
		// Настройки чтения текста
		yaml::reader_t::settings_t settings;
		// Устанавливаем предел вложенности в три уровня
		settings.maxDepth = 3;
		/**
		 * Выполняем проверку принятия вложенности, пределу отвечающей
		 */
		{
			// Объект потокового чтения текста
			yaml::reader_t reader(settings);
			// Выполняем проверку успешности разбора трёх уровней вложенности
			ASSERT_TRUE(reader.feed("a:\n  b:\n    c: 1\n"));
		}
		/**
		 * Выполняем проверку отказа вложенности, предел превышающей
		 */
		{
			// Объект потокового чтения текста
			yaml::reader_t reader(settings);
			// Выполняем проверку отказа разбора четырёх уровней вложенности
			ASSERT_FALSE(reader.feed("a:\n  b:\n    c:\n      d: 1\n"));
			// Выполняем проверку кода ошибки разбора
			ASSERT_EQ(reader.error(), yaml::error_t::DEPTH_EXCEEDED);
		}
	}
	/**
	 * Выполняем проверку предела вложенности у перечней
	 */
	{
		// Настройки чтения текста
		yaml::reader_t::settings_t settings;
		// Устанавливаем предел вложенности в два уровня
		settings.maxDepth = 2;
		// Объект потокового чтения текста
		yaml::reader_t reader(settings);
		// Выполняем проверку отказа разбора трёх уровней перечней
		ASSERT_FALSE(reader.feed("- - - 1\n"));
		// Выполняем проверку кода ошибки разбора
		ASSERT_EQ(reader.error(), yaml::error_t::DEPTH_EXCEEDED);
	}
	/**
	 * Выполняем проверку предела длины скалярного значения
	 */
	{
		// Настройки чтения текста
		yaml::reader_t::settings_t settings;
		// Устанавливаем предел длины значения в пять знаков
		settings.maxScalar = 5;
		/**
		 * Выполняем проверку принятия значения, пределу отвечающего
		 */
		{
			// Объект потокового чтения текста
			yaml::reader_t reader(settings);
			// Выполняем проверку успешности разбора значения длиною в предел
			ASSERT_TRUE(reader.feed("a: 12345\n"));
		}
		/**
		 * Выполняем проверку отказа значения, предел превышающего
		 */
		{
			// Объект потокового чтения текста
			yaml::reader_t reader(settings);
			// Выполняем проверку отказа разбора значения длиннее предела
			ASSERT_FALSE(reader.feed("a: 123456\n"));
			// Выполняем проверку кода ошибки разбора
			ASSERT_EQ(reader.error(), yaml::error_t::SCALAR_TOO_LONG);
		}
	}
}
/**
 * @brief Проверка выдачи наречия, над разбором действующего
 *
 * @details Наречие ставится не только настройками: директива `%YAML 1.1` объявляет его
 *          в самом тексте, и разбор обязан перейти на схему наречия 1.1, не спросив
 *          настроек. Потребителю выдаётся и само наречие, и признак того, объявлено ли
 *          оно директивой
 *
 * @note Оба способа не звались набором проверок ни разу - розыск по объявленным наружу
 *       не дал ни одного случая. Взяты они договором наружу, а не картою охвата
 *
 */
TEST(CodecYamlReader, DialectExposure) {
	/**
	 * Выполняем проверку выдачи наречия при директиве наречия 1.1
	 */
	{
		// Объект потокового чтения текста
		yaml::reader_t reader;
		// Выполняем проверку успешности разбора текста с директивой наречия 1.1
		ASSERT_TRUE(reader.feed("%YAML 1.1\n---\na: 1\n"));
		// Выполняем проверку признака объявления наречия директивой
		ASSERT_TRUE(reader.declared());
		// Выполняем проверку того, что действует схема наречия 1.1
		ASSERT_EQ(reader.dialect(), yaml::schema_t::LEGACY);
	}
	/**
	 * Выполняем проверку выдачи наречия при директиве наречия 1.2
	 */
	{
		// Объект потокового чтения текста
		yaml::reader_t reader;
		// Выполняем проверку успешности разбора текста с директивой наречия 1.2
		ASSERT_TRUE(reader.feed("%YAML 1.2\n---\na: 1\n"));
		// Выполняем проверку признака объявления наречия директивой
		ASSERT_TRUE(reader.declared());
		// Выполняем проверку того, что действует схема ядровая
		ASSERT_EQ(reader.dialect(), yaml::schema_t::CORE);
	}
	/**
	 * Выполняем проверку выдачи наречия при тексте без директивы
	 *
	 * @note Проверка держит границу: признак объявления ставится директивою, а не всяким
	 *       разбором подряд
	 *
	 */
	{
		// Объект потокового чтения текста
		yaml::reader_t reader;
		// Выполняем проверку успешности разбора текста без директивы наречия
		ASSERT_TRUE(reader.feed("a: 1\n"));
		// Выполняем проверку того, что наречие директивой не объявлялось
		ASSERT_FALSE(reader.declared());
	}
}
/**
 * @brief Проверка примечания сразу за вопросом, двоеточием и ссылкой
 *
 * @details Примечание в YAML стоит где угодно, и разбор ставит его событием тремя
 *          разными заходами: за одиноким вопросом составного имени, за
 *          одиноким двоеточием значения его и за ссылкой на метку узла. Пересечение прогона проверок с прогоном
 *          ворошителя числило все три непройденными: примечание приходило лишь
 *          отдельной строкою либо за скалярным значением
 *
 * @note Судится тут ряд событий разбора, а не перезапись: дерево документа
 *       примечаний не хранит вовсе и ссылку на метку узла разрешает значением, и
 *       перезаписью заходы эти не наблюдаются никак. Оказалось это дознанием моим,
 *       а не дефектом кодека
 *
 */
TEST(CodecYamlReader, RemarkAfterQuestionColonAndAlias) {
	/**
	 * Записи текста вместе с ожидаемым содержимым примечания
	 */
	for(const auto & sample : {
		// Примечание сразу за вопросом составного имени
		make_pair(string("? # вопрос\n  ключ\n: значение\n"), string("вопрос")),
		// Примечание сразу за двоеточием значения
		make_pair(string("? ключ\n: # двоеточие\n  значение\n"), string("двоеточие")),
		// Примечание сразу за ссылкой на метку узла
		make_pair(string("a: &я значение\nb: *я # ссылка\n"), string("ссылка"))
	}){
		// Настройки чтения текста
		yaml::reader_t::settings_t settings;
		// Задаём выдачу примечаний отдельным событием
		settings.emitComments = true;
		// Объект потокового чтения текста
		yaml::reader_t reader(settings);
		// Выполняем проверку успешности разбора текста
		ASSERT_TRUE(reader.feed(sample.first.data(), sample.first.size(), true)) << sample.second;
		// Собираемое содержимое примечаний разбора
		string remarks;
		/**
		 * Выполняем перебор всех событий разбора
		 */
		while(reader.next()){
			/**
			 * Если событие примечанием является
			 */
			if(reader.event() == yaml::event_t::COMMENT)
				// Выполняем запись содержимого примечания
				remarks.append(reader.value().text);
		}
		// Выполняем проверку того, что примечание событием поставлено
		ASSERT_EQ(remarks, sample.second) << sample.second;
	}
}
/**
 * @brief Проверка непринятия настроек разбора посреди текста
 *
 * @details Смена правил разбора посреди текста развела бы начало его с концом: первая
 *          половина оказалась бы прочитана одними правилами, вторая иными. Оттого
 *          чтение, разбор начавшее, настроек больше не принимает, и строку этого
 *          отказа пересечение трёх прогонов числило слепой - настройки задавались
 *          лишь до подачи текста
 *
 */
TEST(CodecYamlReader, SettingsRefusedWhileParsing) {
	// Объект чтения текста документа
	yaml::reader_t reader;
	// Настройки разбора текста
	yaml::reader_t::settings_t settings;
	// Выполняем проверку принятия настроек до подачи текста
	ASSERT_TRUE(reader.settings(settings));
	// Первый кусок текста документа
	const string first = "первый: 1\n";
	// Выполняем подачу первого куска текста, концом текста не объявленного
	ASSERT_TRUE(reader.feed(first.data(), first.size(), false));
	// Выполняем проверку непринятия настроек посреди разбора
	ASSERT_FALSE(reader.settings(settings));
	// Второй кусок текста документа
	const string second = "второй: 2\n";
	// Выполняем подачу второго куска текста концом текста
	ASSERT_TRUE(reader.feed(second.data(), second.size(), true));
	/**
	 * @note Прежде здесь утверждалось `NONE`, и утверждалась тем самым НЕМОТА: отвергнутая
	 *       смена настроек кода не ставила, и потребитель получал отсутствие отказа при
	 *       отказе. Ныне код назван: смена КОДИРОВКИ берёт общий код семьи, смена прочих
	 *       полей - свой
	 *
	 */
	// Выполняем проверку того, что отвергнутая смена настроек назвала причину свою
	ASSERT_EQ(reader.error(), yaml::error_t::ENCODING_ALREADY_CHOSEN) << yaml::message(reader.error());
	/**
	 * Выполняем снятие событий разбора
	 */
	while(reader.next());
	// Выполняем сброс чтения в исходное состояние
	reader.reset();
	// Выполняем проверку принятия настроек по сбросе чтения
	ASSERT_TRUE(reader.settings(settings));
}
/**
 * @brief Проверка сличения метки вида у пустот построений поточных
 *
 * @details Пустоты эти построения поточные выдают своими заходами - недостающая пара,
 *          имя без значения, запятая за именем, - и метка вида, к пустоте предпосланная,
 *          сличается у каждого из них отдельно
 *
 */
TEST(CodecYamlReader, FlowEmptiesMatchTag) {
	// Набор проверяемых записей построений поточных
	static const char * const PROBES[] = {
		"{a: !!bool}\n", "[!!bool]\n", "{!!bool}\n", "{a: !!bool, b: 1}\n",
		"? !!bool\n", "{? !!bool}\n", "[!!bool, 1]\n", "{a: !!bool,}\n",
		"[1, !!bool]\n", "{a: 1, b: !!bool}\n"
	};
	/**
	 * Выполняем перебор проверяемых записей
	 */
	for(auto & probe : PROBES){
		// Объект потокового чтения текста
		yaml::reader_t reader;
		// Выполняем проверку отказа разбора очередной записи
		EXPECT_FALSE(reader.feed(probe)) << probe;
		// Выполняем проверку кода отказа разбора очередной записи
		EXPECT_EQ(reader.error(), yaml::error_t::TAG_MISMATCH) << probe;
	}
	/**
	 * Выполняем проверку приятия тех же построений с меткою пустоты
	 *
	 * @note Заход этот стоит рядом нарочно: отказ, приходящий на всякую метку у пустоты,
	 *       отвечал бы тому же ожиданию, и порча сличения осталась бы незамечена
	 *
	 */
	/**
	 * Набор проверяемых записей построений поточных, строкою разорванных
	 *
	 * @note Разрыв строки значим: метка, строку заканчивающая, ждёт значения строкою ниже,
	 *       и пустоту ей ставит уже иной заход разбора
	 *
	 */
	static const char * const BROKEN[] = {
		"{a: !!bool\n}\n", "[!!bool\n]\n", "{a: !!bool\n, b: 1}\n", "[!!bool\n, 1]\n",
		"{? !!bool\n}\n", "{a: 1,\n b: !!bool\n}\n"
	};
	/**
	 * Выполняем перебор записей, строкою разорванных
	 */
	for(auto & probe : BROKEN){
		// Объект потокового чтения текста
		yaml::reader_t reader;
		// Выполняем проверку отказа разбора очередной записи
		EXPECT_FALSE(reader.feed(probe)) << probe;
		// Выполняем проверку кода отказа разбора очередной записи
		EXPECT_EQ(reader.error(), yaml::error_t::TAG_MISMATCH) << probe;
	}
	// Набор исправных записей с меткою пустоты, разбор которых обязан пройти
	static const char * const SOUND[] = {
		"{a: !!null}\n", "[!!null]\n", "{!!null}\n", "{a: !!null, b: 1}\n",
		"? !!null\n", "{? !!null}\n", "[!!null, 1]\n", "{a: !!null,}\n",
		"[1, !!null]\n", "{a: 1, b: !!null}\n"
	};
	/**
	 * Выполняем перебор проверяемых записей с меткою пустоты
	 */
	for(auto & probe : SOUND){
		// Объект потокового чтения текста
		yaml::reader_t reader;
		// Выполняем проверку разбора очередной записи
		EXPECT_TRUE(reader.feed(probe)) << probe;
		// Выполняем проверку того, что отказа разбор не дал
		EXPECT_EQ(reader.error(), yaml::error_t::NONE) << probe;
	}
}
/**
 * @brief Проверка отказа предела вложенности у всех заходов открытия уровня
 *
 * @details Уровень вложенности открывается тремя заходами разбора - отображением
 *          блочным, перечнем блочным и отображением, именем пары открываемым, - и предел
 *          вложенности сличается у каждого из них порознь
 *
 */
TEST(CodecYamlReader, DepthLimitAtEveryExpand) {
	// Настройки разбора текста
	yaml::reader_t::settings_t settings;
	/**
	 * Устанавливаем предел вложенности разбора
	 *
	 * @note Предел берётся малым нарочно: устройством своим предел составляет 1024
	 *       уровня, и текста такой глубины ни корпус наречий, ни ворошитель не подают
	 *
	 */
	settings.maxDepth = 2;
	// Набор проверяемых записей, предел вложенности превышающих
	static const char * const PROBES[] = {
		"a:\n  b:\n    c:\n      d: 1\n",
		"a:\n  - - 1\n",
		"- - - 1\n",
		"a:\n  b:\n    - 1\n",
		"- a:\n    b:\n      c: 1\n",
		"{a: {b: {c: 1}}}\n",
		"a: {b: {c: {d: 1}}}\n"
	};
	/**
	 * Выполняем перебор проверяемых записей
	 */
	for(auto & probe : PROBES){
		// Объект потокового чтения текста
		yaml::reader_t reader;
		// Выполняем установку настроек разбора
		reader.settings(settings);
		// Выполняем проверку отказа разбора очередной записи
		EXPECT_FALSE(reader.feed(probe)) << probe;
		// Выполняем проверку кода отказа разбора очередной записи
		EXPECT_EQ(reader.error(), yaml::error_t::DEPTH_EXCEEDED) << probe;
	}
	/**
	 * Выполняем проверку разбора тех же записей в пределе дозволенном
	 *
	 * @note Заход этот стоит рядом нарочно: отказ, приходящий на всякую вложенность,
	 *       отвечал бы тому же ожиданию, и порча сличения осталась бы незамечена
	 *
	 */
	for(auto & probe : PROBES){
		// Объект потокового чтения текста
		yaml::reader_t reader;
		// Выполняем проверку разбора очередной записи пределом умолчания
		EXPECT_TRUE(reader.feed(probe)) << probe;
		// Выполняем проверку того, что отказа разбор не дал
		EXPECT_EQ(reader.error(), yaml::error_t::NONE) << probe;
	}
}
/**
 * @brief Проверка ограды, отменяющим знаком не закрываемой
 *
 * @details Отменяющий знак перед кавычкою кавычку эту отменяет, а не закрывает оградою:
 *          значение остаётся незакрытым до конца строки
 *
 * @note Проверка эта держит довод недостижимости у снятия ограды: одинокая косая черта
 *       концом содержимого невозможна, покуда ограда закрывается лишь кавычкой
 *       неотменённой
 *
 */
TEST(CodecYamlReader, TrailingEscapeLeavesScalarUnterminated) {
	/**
	 * @brief Описание проверяемой записи значения
	 *
	 */
	struct probe_t {
		// Разбираемая запись текста
		const char * text;
		// Признак успешности разбора записи
		bool parsed;
	};
	// Набор проверяемых записей значения
	static const probe_t PROBES[] = {
		{"a: \"x\\\"\n", false},
		{"{a: \"x\\\"}\n", false},
		{"a: \"x\\\"\"\n", true},
		{"a: \'x\\\'\n", true}
	};
	/**
	 * Выполняем перебор проверяемых записей значения
	 */
	for(auto & probe : PROBES){
		// Объект потокового чтения текста
		yaml::reader_t reader;
		// Выполняем проверку разбора очередной записи
		EXPECT_EQ(reader.feed(probe.text), probe.parsed) << probe.text;
		/**
		 * Если запись разбору не поддалась
		 */
		if(!probe.parsed)
			// Выполняем проверку кода отказа разбора
			EXPECT_EQ(reader.error(), yaml::error_t::UNTERMINATED_SCALAR) << probe.text;
	}
}
/**
 * @brief Проверка заходов разбора, до сих пор ни одним прогоном не взятых
 *
 * @details Записи эти найдены перебором: четыреста пятьдесят семь тысяч сочетаний из
 *          четырёх лексем наречия прогнаны через разбор, и отобраны те, что берут заходы,
 *          слепые по всем трём прогонам - набору проверок, ворошителю и корпусу
 *          yaml-test-suite
 *
 * @note Записи выглядят вздорными, и это верно: они и есть вздорные - разбор обязан
 *       отвечать на них внятным отказом, а не заходом неисполненным. Отбирались они не
 *       красотою, а тем, какой заход берут
 *
 */
TEST(CodecYamlReader, ShapesNeverTakenBefore) {
	/**
	 * @brief Описание проверяемой записи текста
	 *
	 */
	struct probe_t {
		// Разбираемая запись текста
		const char * text;
		// Признак успешности разбора записи
		bool parsed;
		// Ожидаемый код отказа разбора
		yaml::error_t error;
	};
	// Набор проверяемых записей текста
	static const probe_t PROBES[] = {
		{"a: ? !!str ? \n", false, yaml::error_t::TAG_MISMATCH},
		{"&m !!str \n: \n",  false, yaml::error_t::TAG_MISMATCH},
		{"a: [a: ? \n",      false, yaml::error_t::INVALID_CHARACTER},
		{"{b\n: \n",         false, yaml::error_t::UNCLOSED_FLOW},
		{"{}: *m\n",         false, yaml::error_t::UNKNOWN_ALIAS},
		{"{}: a: \n",        true,  yaml::error_t::NONE},
		{"{}: # c\n",        true,  yaml::error_t::NONE},
		{"&m {b\n: \n",      false, yaml::error_t::UNCLOSED_FLOW},
		{"[1,#c]\n",         false, yaml::error_t::INVALID_CHARACTER},
		{"{a: b,#c}\n",      false, yaml::error_t::INVALID_CHARACTER},
		{"\"\\q\": 1\n",       false, yaml::error_t::INVALID_ESCAPE},
		{"\"\\u00zz\": 1\n",   false, yaml::error_t::INVALID_UNICODE},
		{"&m k: 1\n*m : 2\n", true,  yaml::error_t::NONE},
		{"[1,\n2]\n",        true,  yaml::error_t::NONE},
		{"a: [1,\n2]\n",     false, yaml::error_t::INVALID_INDENTATION},
		{"!!bool\n---\n",    false, yaml::error_t::TAG_MISMATCH},
		{"!!bool\n...\n",    false, yaml::error_t::TAG_MISMATCH},
		{"[1] x\n",          false, yaml::error_t::TRAILING_CHARACTERS},
		{"!!map\n!t [a]: v\n", true, yaml::error_t::NONE},
		{"{a\n: 1}\n",       true,  yaml::error_t::NONE},
		{"[a\n: 1]\n",       false, yaml::error_t::INVALID_CHARACTER},
		{"{a: b\n: 1}\n",    false, yaml::error_t::INVALID_CHARACTER},
		{"{a:}\n",           true,  yaml::error_t::NONE},
		{"[a:]\n",           true,  yaml::error_t::NONE},
		{"{a:,b: 1}\n",      true,  yaml::error_t::NONE},
		{"[a:,1]\n",         true,  yaml::error_t::NONE}
	};
	/**
	 * Выполняем перебор проверяемых записей текста
	 */
	for(auto & probe : PROBES){
		// Объект потокового чтения текста
		yaml::reader_t reader;
		// Выполняем проверку разбора очередной записи
		EXPECT_EQ(reader.feed(probe.text), probe.parsed) << probe.text;
		// Выполняем проверку кода отказа разбора очередной записи
		EXPECT_EQ(reader.error(), probe.error) << probe.text;
	}
	/**
	 * Выполняем проверку заходов, пределом длины скалярного значения открываемых
	 *
	 * @details Предел этот настройкою задаётся, а умолчанием снят вовсе: оттого заходы,
	 *          его сличающие, не берутся ни ворошителем, ни корпусом наречий - оба гонят
	 *          разбор настройками умолчания
	 *
	 */
	{
		// Настройки разбора текста
		yaml::reader_t::settings_t settings;
		// Устанавливаем предел длины скалярного значения
		settings.maxScalar = 2;
		// Набор проверяемых записей текста
		static const char * const LIMITED[] = {
			"b\n- # c\n", "{b\na: \n", "{---\n: \n"
		};
		/**
		 * Выполняем перебор проверяемых записей текста
		 */
		for(auto & probe : LIMITED){
			// Объект потокового чтения текста
			yaml::reader_t reader;
			// Выполняем установку настроек разбора
			reader.settings(settings);
			// Выполняем проверку отказа разбора очередной записи
			EXPECT_FALSE(reader.feed(probe)) << probe;
			// Выполняем проверку кода отказа разбора очередной записи
			EXPECT_EQ(reader.error(), yaml::error_t::SCALAR_TOO_LONG) << probe;
		}
	}
}
/**
 * @brief Проверка договора подачи после отказа и после окончания текста
 *
 * @details Разбор, отказом прекращённый, продолжения не принимает вовсе, а разбор,
 *          текст окончивший, отвечает на продолжение отказом содержимого за завершённой
 *          записью: без того потребитель, кода отказа не сверивший, доливал бы в чтение
 *          куски и получал дерево, собранное наполовину
 *
 */
TEST(CodecYamlReader, FeedRefusedAfterFailureAndEnd) {
	/**
	 * Выполняем проверку отказа подачи за отказом разбора
	 */
	{
		// Разбираемая запись текста, ссылку нераскрытую несущая
		const string first("a: *m\n");
		// Объект потокового чтения текста
		yaml::reader_t reader;
		// Выполняем проверку отказа разбора записи со ссылкой нераскрытой
		ASSERT_FALSE(reader.feed(first.data(), first.size(), false));
		// Выполняем проверку выданного кода отказа разбора
		ASSERT_EQ(reader.error(), yaml::error_t::UNKNOWN_ALIAS);
		// Продолжение текста, за отказом поданное
		const string second("b: 1\n");
		// Выполняем проверку отказа подачи продолжения за отказом разбора
		ASSERT_FALSE(reader.feed(second.data(), second.size(), true));
		/**
		 * Выполняем проверку того, что код отказа прежним остался
		 *
		 * @note Код отвечает за причину прекращения разбора, а не за последнюю подачу:
		 *       подмена его отправила бы потребителя искать причину не там
		 *
		 */
		ASSERT_EQ(reader.error(), yaml::error_t::UNKNOWN_ALIAS);
	}
	/**
	 * Выполняем проверку отказа подачи за окончанием текста
	 */
	{
		// Разбираемая запись текста
		const string first("a: 1\n");
		// Объект потокового чтения текста
		yaml::reader_t reader;
		// Выполняем проверку разбора записи текста целиком
		ASSERT_TRUE(reader.feed(first.data(), first.size(), true));
		// Продолжение текста, за окончанием поданное
		const string second("b: 2\n");
		// Выполняем проверку отказа подачи продолжения за окончанием текста
		ASSERT_FALSE(reader.feed(second.data(), second.size(), true));
		/**
		 * @note Код `TEXT_ALREADY_ENDED`, а не `TRAILING_CHARACTERS`: лишних знаков в тексте
		 *       не было вовсе - лишним был ВЫЗОВ у потребителя, уже объявившего конец
		 *
		 */
		// Выполняем проверку выданного кода отказа разбора
		ASSERT_EQ(reader.error(), yaml::error_t::TEXT_ALREADY_ENDED) << yaml::message(reader.error());
	}
}

/**
 * @brief Проверка пустого содержимого под стандартной меткой типа
 *
 * @details Пустота есть УМОЛЧАНИЕ вида, и метке типа она уступает: написание
 * «foo: !!str» есть по описанию пустая СТРОКА, а не пустое значение. Назначение пустоты
 * стояло десятью местами поверх разрешения по метке и метку затирало: набор сверки давал
 * «{"foo": ""}», а дерево - «{"foo": null}». Метка же СВОЯ вида не задаёт, и пустота под
 * нею остаётся пустотою. Нашло это сличение дерева с эталонным деревом набора: поток
 * событий метку нёс верно, и сличение по событиям порока не видело
 *
 */
TEST(CodecYamlReader, EmptyContentUnderTag) {
	// Объект дерева документа
	yaml::document_t standard;
	// Выполняем проверку разбора пустоты под стандартной меткой строки
	ASSERT_TRUE(standard.parse("foo: !!str\n"));
	// Выполняем проверку того, что значение строкою является
	ASSERT_TRUE(yaml::value_t(standard.root())["foo"].is(yaml::type_t::STRING));
	// Выполняем проверку того, что значение пустым не является
	ASSERT_FALSE(yaml::value_t(standard.root())["foo"].is(yaml::type_t::NIL));
	// Объект дерева документа поточного построения
	yaml::document_t flowing;
	// Выполняем проверку разбора пустоты под меткой внутри поточного построения
	ASSERT_TRUE(flowing.parse("{ foo : !!str, bar: 1 }\n"));
	// Выполняем проверку того, что значение строкою является
	ASSERT_TRUE(yaml::value_t(flowing.root())["foo"].is(yaml::type_t::STRING));
	// Объект дерева документа со своей меткой типа
	yaml::document_t custom;
	// Выполняем проверку разбора пустоты под своей меткой типа
	ASSERT_TRUE(custom.parse("foo: !<tag:x,2000:mine>\n"));
	/**
	 * Выполняем проверку того, что пустота под своей меткой пустотою осталась
	 *
	 * @note Метка своя вида не задаёт: разрешать её читающему нечем
	 *
	 */
	ASSERT_TRUE(yaml::value_t(custom.root())["foo"].is(yaml::type_t::NIL));
}

/**
 * @brief Проверка ссылки, именем пары отображения выступающей
 *
 * @details Описание дозволяет имени метки всякий знак, кроме пробельных и размечающих
 *          поточное построение: двоеточие в имя метки входит, и оттого `*метка: 1` есть
 *          ссылка на метку `метка:`, а не пара с именем-ссылкою. Разделяет их пробел
 *          перед двоеточием - ровно так записан случай E76Z набора yaml-test-suite
 *
 * @note Проверка держит две ветви разбора, доселе ни одним написанием не взятые: выдачу
 *       отказа имени-ссылки и открытие уровня отображения на нём. Взять их иначе нельзя -
 *       без пробела разбор до них не доходит вовсе
 *
 */
TEST(CodecYamlReader, AliasAsMappingKey) {
	// Выполняем проверку ссылки, именем пары на верхнем уровне выступающей
	ASSERT_EQ(events("&я имя: 1\n*я : 2\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\n"
		"SCALAR «имя» &я\nSCALAR «1»\nALIAS «я»\nSCALAR «2»\n"
		"MAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
	// Выполняем проверку ссылки, именем пары вложенного отображения выступающей
	ASSERT_EQ(events("a: &я 1\nb:\n  *я : 2\n"),
		"STREAM_START\nDOCUMENT_START\nMAPPING_START\n"
		"SCALAR «a»\nSCALAR «1» &я\nSCALAR «b»\nMAPPING_START\n"
		"ALIAS «я»\nSCALAR «2»\n"
		"MAPPING_END\nMAPPING_END\nDOCUMENT_END\nSTREAM_END\n");
	/**
	 * Выполняем проверку отказа предела глубины на имени-ссылке
	 */
	{
		// Настройки разбора текста
		yaml::reader_t::settings_t settings;
		// Устанавливаем предел глубины вложенности
		settings.maxDepth = 1;
		// Объект потокового чтения текста
		yaml::reader_t reader(settings);
		// Разбираемая запись текста
		const string text("a: &я 1\nb:\n  *я : 2\n");
		// Выполняем проверку отказа разбора записи текста
		ASSERT_FALSE(reader.feed(text.data(), text.size(), true));
		// Выполняем проверку выданного кода отказа разбора
		ASSERT_EQ(reader.error(), yaml::error_t::DEPTH_EXCEEDED);
	}
	// Выполняем проверку ссылки на метку с двоеточием, пробелом не отделённым
	{
		// Объект потокового чтения текста
		yaml::reader_t reader;
		// Разбираемая запись текста
		const string text("a: &я 1\n*я: 2\n");
		// Выполняем проверку отказа разбора записи текста
		ASSERT_FALSE(reader.feed(text.data(), text.size(), true));
		// Выполняем проверку выданного кода отказа разбора
		ASSERT_EQ(reader.error(), yaml::error_t::UNKNOWN_ALIAS);
	}
}

/**
 * @brief Проверка возврата каретки одинокого концом строки
 *
 * @details Описание YAML 1.2 правилом `b-char` числит концом строки три написания: перевод
 * строки, возврат каретки с переводом за ним и возврат каретки одинокий. Чтение прежде
 * искало один лишь перевод, и возврат одинокий содержимым уходил в значение либо в имя
 * метки: написание «- \r\r\n» отдавало запись со значением «\r», а метка «&ab\ru» вбирала
 * возврат в имя своё
 *
 * @note Проверяется и независимость разбора от нарезки текста на куски: возврат, последним
 *       знаком накопителя стоящий, решения не принимает, покуда текст не окончен - за ним
 *       вправе прийти перевод строки, и тогда возврат одиноким не является вовсе
 *
 * @note Проверка эта доказана порчею: розыск одного лишь перевода строки в помощнике
 *       `terminator` роняет её обеими половинами - и деревом, и сличением нарезок
 *
 */
TEST(CodecYamlReader, LonelyCarriageReturnBreaksLine) {
	/**
	 * Проверяемые написания текста с возвратом каретки одиноким
	 */
	const vector <string> texts = {
		"a: 1\rb: 2\n", "a: 1\rb: 2", "- \r- \r\n", "&ab\ru\n", "a: 1\r\nb: 2\r", "\r\r\r"
	};
	/**
	 * Выполняем перебор всех проверяемых написаний текста
	 */
	for(const string & text : texts){
		// Перечень событий, поданных текстом целиком
		vector <yaml::event_t> whole;
		// Объект потокового чтения текста, поданного целиком
		yaml::reader_t reader;
		// Выполняем подачу текста целиком
		reader.feed(text.data(), text.size(), true);
		/**
		 * Выполняем перебор всех выданных разбором событий
		 */
		while(reader.next())
			// Выполняем набор очередного выданного события
			whole.push_back(reader.event());
		/**
		 * Выполняем перебор всех проверяемых размеров куска подачи
		 */
		for(const size_t chunk : {static_cast <size_t> (1), static_cast <size_t> (2), static_cast <size_t> (3)}){
			// Перечень событий, поданных текстом по кускам
			vector <yaml::event_t> parted;
			// Объект потокового чтения текста, поданного кусками
			yaml::reader_t divided;
			/**
			 * Выполняем подачу текста кусками заданного размера
			 */
			for(size_t i = 0; i < text.size(); i += chunk){
				// Получаем длину очередного подаваемого куска
				const size_t length = std::min(chunk, (text.size() - i));
				// Выполняем подачу очередного куска текста
				divided.feed(text.data() + i, length, ((i + length) >= text.size()));
				/**
				 * Выполняем перебор всех выданных разбором событий
				 */
				while(divided.next())
					// Выполняем набор очередного выданного события
					parted.push_back(divided.event());
			}
			// Выполняем проверку независимости разбора от нарезки текста на куски
			ASSERT_EQ(whole, parted) << text << " кусками по " << chunk;
		}
	}
	/**
	 * Выполняем проверку того, что возврат одинокий строки разделяет
	 */
	{
		// Объект дерева документа, текст разбирающего
		yaml::document_t document;
		// Выполняем разбор текста с возвратом каретки одиноким
		ASSERT_TRUE(document.parse("a: 1\rb: 2\n"));
		// Выполняем проверку количества пар отображения
		ASSERT_EQ(document.root().size(), static_cast <size_t> (2));
		// Выполняем проверку значения первой пары отображения
		ASSERT_EQ(document.root().at("a").text(), "1");
		// Выполняем проверку значения второй пары отображения
		ASSERT_EQ(document.root().at("b").text(), "2");
	}
}

/**
 * @brief Проверка независимости содержимого простого значения от хвостового перевода строки
 *
 * @details Склейка сводит несколько строк исходных в одну логическую, когда первая из них
 * ограду значения открывает и не закрывает. Ограда эта внутри простого значения оградою не
 * является вовсе - кавычка значаща лишь на месте значения, - и присоединение склеенного
 * дословно клало перевод строки внутрь значения сырым
 *
 * @warning Порок обнаруживался ХВОСТОВЫМ переводом строки: строка последняя, перевода не
 *          имеющая, склейке не подлежит вовсе, и написание «l\n- "\n-» без перевода давало
 *          значение «l - " -», а с переводом - значение «l - "\n-». Перевод в конце текста
 *          менял тем содержимое значения, много выше него стоящего
 *
 * @note Проверка эта доказана порчею: возврат дословного присоединения склеенной строки в
 *       `Reader::plaining` роняет её расхождением содержимого
 *
 */
TEST(CodecYamlReader, TrailingBreakDoesNotChangePlainScalar) {
	/**
	 * Проверяемые написания текста, склейке подлежащие
	 */
	const vector <string> texts = {"l\n- \"\n-", "a\n \"\nb", "x\n'\ny\nz"};
	/**
	 * Выполняем перебор всех проверяемых написаний текста
	 */
	for(const string & text : texts){
		// Объект дерева документа, написание без хвостового перевода разбирающего
		yaml::document_t bare;
		// Объект дерева документа, написание с хвостовым переводом разбирающего
		yaml::document_t tailed;
		// Признак успешного разбора написания без хвостового перевода
		const bool first = bare.parse(text);
		// Признак успешного разбора написания с хвостовым переводом
		const bool second = tailed.parse(text + "\n");
		// Выполняем проверку согласия исходов разбора обоих написаний
		ASSERT_EQ(first, second) << text;
		/**
		 * Если разбор обоих написаний удался
		 */
		if(first)
			// Выполняем проверку согласия деревьев обоих написаний
			ASSERT_EQ(bare.dump(), tailed.dump()) << text;
	}
}

/**
 * @brief Проверка отказа блочного значения именем пары
 *
 * @details Описание YAML 1.2 берёт имя пары правилом `ns-s-implicit-yaml-key`, а тому
 * дозволено одно лишь скалярное значение поточного написания в одну строку: значение
 * блочное именем пары быть не вправе вовсе. Разделитель, за блоком стоящий, именно это и
 * означает - блок обращается именем пары
 *
 * @warning Написание `x:\n! |\n a\n: b` принималось прежде: событие блочного значения
 *          ставилось закрытием блока, разбор строки выдавал за ним свою пару, и дерево
 *          складывало их вкривь - именем пары становилось содержимое блока, а значение
 *          `b` пропадало вовсе. В одиночку то же написание отвергалось отказом отступа, а
 *          не правилом имени, и порок держался лишь там, где блоку предшествует пара
 *
 * @note Имя ЯВНОЕ под правило не подпадает: черта `?` объявляет имя пары отдельно, и
 *       описание правилом `c-l-block-map-explicit-key` дозволяет ему всякое значение,
 *       блочное включая. Случаи 5WE3 и KK5P набора yaml-test-suite тому порукой
 *
 * @note Проверка эта доказана порчею: снятие правила роняет её первою половиной, а снятие
 *       оговорки о явном имени - второю
 *
 */
TEST(CodecYamlReader, BlockScalarIsNotAnImplicitKey){
	/**
	 * Проверяемые написания текста с блочным значением на месте имени пары
	 */
	const vector <string> refused = {"x:\n  ! |\n   a\n: b\n", "- |\n  a\n: b\n", "x:\n  >\n   a\n: b\n"};
	/**
	 * Выполняем перебор всех отвергаемых написаний текста
	 */
	for(const string & text : refused){
		// Объект дерева документа, написание разбирающего
		yaml::document_t document;
		// Выполняем проверку отказа разбора написания
		ASSERT_FALSE(document.parse(text)) << text << " -> " << document.dump();
		// Выполняем проверку названной причины отказа
		ASSERT_EQ(document.error(), yaml::error_t::INVALID_CHARACTER) << text;
	}
	/**
	 * Написания, где заголовок блока стоит НЕ ГЛУБЖЕ отступа вместилища
	 *
	 * @details Отказ им выносит правило отступа, а не правило имени пары, и выносит его
	 * РАНЬШЕ - на самой строке заголовка, а не на строке разделителя ниже. Причина тому
	 * та же, по какой отвергается всякое значение на отступе открытого вместилища:
	 * значение пары стоит либо в строке имени её, либо глубже имени, и заголовок на
	 * отступе самого вместилища ни значением не является, ни записью его
	 *
	 * @note Прежде написания эти стояли выше, среди отвергаемых правилом имени пары.
	 *       Разведены они замером: правило имени осталось живым и ловит заголовок,
	 *       глубже отступа стоящий, а отступ ловит тот, что стоит не глубже
	 *
	 */
	const vector <string> shallow = {"x:\n! |\n a\n: b\n", "x: 1\n|\n a\n: b\n", "x:\n>\n a\n: b\n"};
	/**
	 * Выполняем перебор всех написаний с заголовком на отступе вместилища
	 */
	for(const string & text : shallow){
		// Объект дерева документа, написание разбирающего
		yaml::document_t document;
		// Выполняем проверку отказа разбора написания
		ASSERT_FALSE(document.parse(text)) << text << " -> " << document.dump();
		// Выполняем проверку названной причины отказа
		ASSERT_EQ(document.error(), yaml::error_t::INVALID_INDENTATION) << text;
	}
	/**
	 * Выполняем проверку того, что имя явное блочным значением остаётся годным
	 */
	{
		// Объект дерева документа, написание с именем явным разбирающего
		yaml::document_t document;
		// Выполняем разбор написания с блочным значением именем явным
		ASSERT_TRUE(document.parse("? |\n  block key\n: value\n")) << yaml::message(document.error());
		// Выполняем проверку количества пар отображения
		ASSERT_EQ(document.root().size(), static_cast <size_t> (1));
		// Выполняем проверку значения пары с именем явным
		ASSERT_EQ(document.root().begin().text(), "value");
	}
}

/**
 * @brief Проверка имени пары пустого, меткою типа помеченного
 *
 * @details Описание берёт двоеточие знаком записи метки типа правилом `ns-tag-char` - оно
 * значится среди знаков `ns-uri-char`. Двоеточие же, за каким стоит пробельный знак либо
 * конец строки, есть разделитель имени пары. Розыск метки, двоеточие поглощавший, обращал
 * написание `!t: v` в скаляр `v` с меткою `t:`, а пара пропадала вовсе
 *
 * @warning Порок этот не был бы виден одним лишь тем написанием: он сбивал разбивку на
 *          пары у ВСЕГО отображения. Имя пары события своего не получало, и всякая пара
 *          ниже сдвигалась на одну - значение соседа снизу становилось именем её. Написание
 *          `port:\n!t: |-\n  a\nz: 1` давало отображение с нечётным числом скаляров, чего у
 *          отображения быть не может вовсе
 *
 * @note Метка `!t:x`, двоеточие внутри записи несущая, остаётся меткою целиком: описание
 *       двоеточие в записи метки дозволяет, а разделителем его делает лишь пробельный знак
 *       за ним
 *
 * @note Проверка эта доказана порчею: снятие остановки розыска метки на разделителе роняет
 *       её обеими половинами - и числом пар, и содержимым метки
 *
 */
TEST(CodecYamlReader, TagOnlyKeyKeepsPairing){
	/**
	 * Выполняем проверку разбивки на пары у отображения с именем пустым
	 */
	{
		// Объект дерева документа, написание разбирающего
		yaml::document_t document;
		// Выполняем разбор написания с именем пустым, меткою помеченным
		ASSERT_TRUE(document.parse("port:\n!t: |-\n  a\nz: 1\n")) << yaml::message(document.error());
		// Выполняем проверку количества пар отображения
		ASSERT_EQ(document.root().size(), static_cast <size_t> (3));
		// Выполняем проверку значения последней пары отображения
		ASSERT_EQ(document.root().at("z").text(), "1");
		/**
		 * Выполняем проверку имён и значений всех пар отображения по порядку
		 *
		 * @note Сличается порядок целиком: порок сдвигал пары на одну, и сличение одной
		 *       лишь пары его пропустило бы
		 *
		 */
		{
			// Собираемое описание пар отображения
			string collected;
			/**
			 * Выполняем перебор всех пар отображения
			 */
			for(yaml::document_t::value_t child = document.root().begin(); child.valid(); child = child.next())
				// Выполняем добавление имени и значения очередной пары
				collected.append("[").append(child.name()).append("=").append(child.text()).append("]");
			// Выполняем проверку собранного описания пар отображения
			ASSERT_EQ(collected, "[port=][=a][z=1]");
		}
	}
	/**
	 * Выполняем проверку того, что двоеточие внутри записи метки её не обрывает
	 */
	{
		// Объект дерева документа, написание разбирающего
		yaml::document_t document;
		// Выполняем разбор написания с меткою, двоеточие внутри несущей
		ASSERT_TRUE(document.parse("k: !t:x значение\n")) << yaml::message(document.error());
		// Выполняем проверку количества пар отображения
		ASSERT_EQ(document.root().size(), static_cast <size_t> (1));
		// Выполняем проверку метки типа значения пары
		ASSERT_EQ(document.root().at("k").tag(), "!t:x");
	}
}

/**
 * @brief Проверка закрытия перечня, отступа своего не имеющего, парой с именем пустым
 *
 * @details Перечень, значением пары стоящий, вправе держаться отступа самой пары: написание
 * `a:\n- x\nb: 1` описанию отвечает, и пара `b` есть сестра паре `a`, а не запись перечня.
 * Закрытие такого уровня стояло лишь у пары ИМЕНОВАННОЙ, а у пары с именем пустым его не
 * было вовсе: написание `a:\n- x\n: 1` отвергалось отказом «перечень и отображение смешаны
 * на одном уровне», хотя от принимаемого отличается одним лишь именем
 *
 * @warning Всплыло это перезаписью, а не разбором: запись обращает поточный перечень
 *          блочным, и текст, ею собранный, обратно уже не читался - круг «чтение - запись -
 *          чтение» рвался на написании, какое чтение приняло
 *
 * @note Проверка эта доказана порчею: снятие закрытия роняет её отказом разбора
 *
 */
TEST(CodecYamlReader, EmptyKeyClosesIndentlessSequence){
	/**
	 * Проверяемые написания текста с перечнем без своего отступа
	 */
	const vector <pair <string, size_t>> texts = {
		{"a:\n- x\nb: 1\n", 2}, {"a:\n- x\n: 1\n", 2}, {"a:\n- x\n: v\n0: z\n", 3}
	};
	/**
	 * Выполняем перебор всех проверяемых написаний текста
	 */
	for(const auto & probe : texts){
		// Объект дерева документа, написание разбирающего
		yaml::document_t document;
		// Выполняем разбор проверяемого написания текста
		ASSERT_TRUE(document.parse(probe.first)) << probe.first << ": " << yaml::message(document.error());
		// Выполняем проверку количества пар отображения
		ASSERT_EQ(document.root().size(), probe.second) << probe.first;
		// Выполняем проверку значения первой пары отображения
		ASSERT_EQ(document.root().at("a").size(), static_cast <size_t> (1)) << probe.first;
	}
}

/**
 * @brief Проверка полноты сброса состояния чтения
 *
 * @details Чтение, один текст уже прочитавшее, обязано по сбросу прочесть следующий ровно
 * так же, как прочло бы его чтение свежее: стопа открытых построений, метки, наречие,
 * опознанная кодировка - остаток всего этого обязан быть сброшен целиком
 *
 * @warning Дефект такого рода прогоном свежего чтения не воспроизводится НИ РАЗУ: он виден
 *          лишь тогда, когда одно и то же чтение читает череду текстов. Оттого проверка
 *          гоняет всякий текст дважды - свежим чтением и чтением, всеми прежними текстами
 *          занятым, - и сличает исход, код отказа и перечень событий
 *
 * @warning Проверка эта порчею НЕ ДОКАЗАНА, и вот почему: остаток требует ЧЕРЕДЫ текстов,
 *          а не пары. Сличение всех пар из 351 текста набора соответствия при снятых
 *          шестнадцати сбросах, какие `clear()` обходил стороною, расхождений не дало ни
 *          одного - парою его не поймать. Ворошитель же ловит его чтением, живущим от
 *          прохода к проходу: без сбросов правило «сброшенное чтение равно свежему»
 *          валится, со сбросами проходит, а поток тот же самый - обе кампании прошли
 *          ровно 500 000 ходов с одинаковым числом событий
 *
 * @note Проверка оттого стережёт заставою: череду, ворошителем найденную, ею не
 *       воспроизвести, а согласие свежего чтения со сброшенным она держит на текстах,
 *       состояние чтения нагружающих
 *
 */
TEST(CodecYamlReader, ResetClearsEveryTraceOfPreviousText){
	/**
	 * Проверяемые написания текста, состояние чтения нагружающие
	 */
	const vector <string> texts = {
		"a: |2\n   x\n", "? имя\n: значение\n", "- !t &m x\n", "---\n", "a:\n\t- x\n",
		"\"с оградой\": [ { b: {}, имя: b#c}\t, 92", "%YAML 1.1\n---\non: 1\n",
		">-\n  сложенное\n", "- - - глубоко\n", "{a: [1, {b: 2}]}\n", "a: 1\n...\n",
		"? |\n  block key\n: value\n", "!t: v\n", "a:\n- x\n: 1\n"
	};
	// Объект потокового чтения, всеми прежними текстами занятого
	yaml::reader_t reused;
	/**
	 * Выполняем перебор всех проверяемых написаний текста
	 */
	for(const string & text : texts){
		// Перечень событий, свежим чтением выданных
		vector <yaml::event_t> first;
		// Перечень событий, чтением сброшенным выданных
		vector <yaml::event_t> second;
		// Объект потокового чтения свежего
		yaml::reader_t fresh;
		// Выполняем подачу текста свежему чтению
		const bool passed = fresh.feed(text.data(), text.size(), true);
		/**
		 * Выполняем перебор всех событий свежего чтения
		 */
		while(fresh.next())
			// Выполняем набор очередного выданного события
			first.push_back(fresh.event());
		// Выполняем сброс состояния чтения, прежними текстами занятого
		reused.reset();
		// Выполняем подачу текста чтению сброшенному
		const bool repeated = reused.feed(text.data(), text.size(), true);
		/**
		 * Выполняем перебор всех событий чтения сброшенного
		 */
		while(reused.next())
			// Выполняем набор очередного выданного события
			second.push_back(reused.event());
		// Выполняем проверку согласия исходов подачи
		ASSERT_EQ(passed, repeated) << text;
		// Выполняем проверку согласия кодов отказа
		ASSERT_EQ(fresh.error(), reused.error()) << text;
		// Выполняем проверку согласия перечней выданных событий
		ASSERT_EQ(first, second) << text;
	}
}

/**
 * @brief Проверка продолжения простого значения, корнем документа стоящего
 *
 * @details Продолжение простого значения обязано стоять глубже построения, значение
 * объемлющего. Значение же, корнем документа стоящее, построений над собою не имеет, и
 * продолжению его дозволен отступ нулевой - тот же, что у самого значения. Склейка строк
 * сличала отступ строго и там, отчего числила продолжение строкою чужой
 *
 * @warning Всплывало это хвостовым переводом строки: строка последняя, перевода не имеющая,
 *          склейке не подлежит вовсе. Написание `b\n"в #\n-` без перевода отвергалось
 *          верно, а с переводом склейка сводила вторую строку с третьей, примечание рубило
 *          сведённое, и строка `-` пропадала молча - текст принимался
 *
 * @note Проверка эта доказана порчею: возврат строгого сличения отступа роняет её
 *       расхождением исходов
 *
 */
TEST(CodecYamlReader, RootPlainScalarContinuesAtZeroIndent){
	/**
	 * Проверяемые написания текста с продолжением на нулевом отступе
	 */
	const vector <string> texts = {"b\n\"в #\n-", "b\n\"в\n-", "b\n'x #\n- y"};
	/**
	 * Выполняем перебор всех проверяемых написаний текста
	 */
	for(const string & text : texts){
		// Объект дерева документа, написание без хвостового перевода разбирающего
		yaml::document_t bare;
		// Объект дерева документа, написание с хвостовым переводом разбирающего
		yaml::document_t tailed;
		// Признак успешного разбора написания без хвостового перевода
		const bool first = bare.parse(text);
		// Признак успешного разбора написания с хвостовым переводом
		const bool second = tailed.parse(text + "\n");
		// Выполняем проверку согласия исходов разбора обоих написаний
		ASSERT_EQ(first, second) << text;
		// Выполняем проверку согласия кодов отказа обоих написаний
		ASSERT_EQ(bare.error(), tailed.error()) << text;
	}
}

/**
 * @brief Проверка свёртки логической строки, склейкой собранной
 *
 * @details Склейка сводит несколько строк исходных в одну логическую, когда первая из них
 * ограду значения открывает и не закрывает. Свёртка собранного обязана дать то же, что даёт
 * путь непрерывный: перевод один обращается пробелом, каждый следующий остаётся переводом,
 * а хвостовые содержимым не являются вовсе
 *
 * @warning Всякий порок этого рода виден лишь ХВОСТОВЫМ переводом строки: строка последняя,
 *          перевода не имеющая, склейке не подлежит вовсе, и один и тот же текст читался
 *          по-разному в зависимости от того, окончен он переводом или нет
 *
 * @note Проверка эта доказана порчею поштучно: снятие свёртки отделителя роняет её на
 *       написании с подачею, возврат сброса счётчика за свёртку - на написании с пустою
 *       строкой, а сброс признака начатого значения скобкою безусловно - на написании
 *       `: o["`
 *
 */
TEST(CodecYamlReader, FoldedLogicalLineMatchesContinuousPath){
	/**
	 * Проверяемые написания текста, склейке подлежащие
	 */
	const vector <string> texts = {
		"o[\"\n ", "o[\"\n\t-", "o[\"\n\n-", ": o[\"\n-", "l\n- \"\n-", "a\n \"\nb"
	};
	/**
	 * Выполняем перебор всех проверяемых написаний текста
	 */
	for(const string & text : texts){
		// Объект дерева документа, написание без хвостового перевода разбирающего
		yaml::document_t bare;
		// Объект дерева документа, написание с хвостовым переводом разбирающего
		yaml::document_t tailed;
		// Признак успешного разбора написания без хвостового перевода
		const bool first = bare.parse(text);
		// Признак успешного разбора написания с хвостовым переводом
		const bool second = tailed.parse(text + "\n");
		// Выполняем проверку согласия исходов разбора обоих написаний
		ASSERT_EQ(first, second) << text;
		/**
		 * Если разбор обоих написаний удался
		 */
		if(first)
			// Выполняем проверку согласия деревьев обоих написаний
			ASSERT_EQ(bare.dump(), tailed.dump()) << text;
		// Если разбор обоих написаний отвергнут
		else ASSERT_EQ(bare.error(), tailed.error()) << text;
	}
}
/**
 * @brief Проверка запятой, местом значения вне поточного построения не являющейся
 *
 * @details Склейка строк опознаёт ограду значения местом кавычки: оградою кавычка
 * является, лишь стоя НА МЕСТЕ значения. Запятая место значения открывает только
 * внутри поточного построения - вне его она есть знак содержимого простого значения.
 * Признак начатого простого значения сбрасывался ею безусловно, и кавычка в записи
 * `a: ,"` числилась оградою: склейка глотала строку следующую, обращая её в
 * содержимое значения
 *
 * @note Порок опознаётся зависимостью исхода от хвостового перевода строки: строка
 *       последняя, перевода не имеющая, склейке не подлежит вовсе, и написание без
 *       перевода отвергалось, а с переводом принималось. Нашёл это ворошитель
 *
 */
/**
 * @brief Проверка склейки строк внутри построения, строкою прежней открытого
 *
 * @note Предпросмотр склейки видит одну телесную строку, и глубину поточных построений
 *       обязан брать от стопы читающего, а не с нуля: скобка, оставшаяся строкою выше,
 *       иначе теряется, запятая числится знаком содержимого, и ограда за нею оградою не
 *       признаётся вовсе. Случай 8UDB набора yaml-test-suite
 *
 */
TEST(CodecYamlReader, FlowOpenedOnEarlierLineKeepsCommaAValuePlace){
	// Объект дерева документа, текст разбирающего
	yaml::document_t document;
	// Выполняем разбор поточного перечня, скобкою на своей строке открытого
	ASSERT_TRUE(document.parse("[\nx, \"a\nb\"\n]\n")) << yaml::message(document.error());
	// Значение, склейкою собранное
	string value;
	// Выполняем чтение значения второго члена поточного перечня
	ASSERT_TRUE(document.root()[1].value(value));
	// Выполняем проверку того, что склейка перевод строки свернула пробелом
	ASSERT_EQ(value, string("a b"));
}
/**
 * @brief Проверка свойств узла, узла своего не дождавшихся
 *
 * @note Свойства держат ожидание значения пары ради узла, что придёт строкою глубже.
 *       Строка отступом имени пары пару эту закрывает, и значением её остаётся пустота,
 *       свойства несущая: переживая пару свою, свойства прилипали к имени пары следующей,
 *       а значение той пропадало молча
 *
 */
TEST(CodecYamlReader, PropertiesWithoutNodeYieldEmptyValue){
	// Объект дерева документа, текст разбирающего
	yaml::document_t document;
	// Выполняем разбор отображения, где свойства узла своего не дождались
	ASSERT_TRUE(document.parse("k:\n  !!str\nj: v\n")) << yaml::message(document.error());
	// Выполняем проверку количества пар отображения
	ASSERT_EQ(document.root().size(), 2u);
	// Значение пары, свойствами исчерпанной
	string value;
	// Выполняем чтение значения пары, свойствами исчерпанной
	ASSERT_TRUE(document.root()["k"].value(value));
	// Выполняем проверку пустоты значения пары
	ASSERT_TRUE(value.empty());
	// Выполняем чтение значения пары следующей
	ASSERT_TRUE(document.root()["j"].value(value));
	// Выполняем проверку сохранности значения пары следующей
	ASSERT_EQ(value, string("v"));
}
/**
 * @brief Проверка свойств узла, стоящих глубже отступа перечня
 *
 * @note Правило случая GT5M отвергает свойства, СТРОКУ ПЕРЕЧНЯ занявшие: записи своей у
 *       них там нет. Свойства же, стоящие глубже, принадлежат узлу члена предыдущего по
 *       праву, и сличать правилу надлежит отступ строки, свойства несшей, а не отступ
 *       строки черты
 *
 */
TEST(CodecYamlReader, NodePropertiesDeeperThanSequenceBelongToTheItem){
	// Объект дерева документа, текст разбирающего
	yaml::document_t document;
	// Выполняем разбор перечня, где свойства узла стоят глубже отступа его
	ASSERT_TRUE(document.parse("- item1\n  &node\n- item2\n")) << yaml::message(document.error());
	// Выполняем проверку количества членов перечня
	ASSERT_EQ(document.root().size(), 2u);
	// Объект дерева документа, узел одними свойствами несущего
	yaml::document_t empty;
	/**
	 * Выполняем разбор перечня, где член первый одними свойствами исчерпан
	 *
	 * @note Форма эта и нашлась ворошителем: без соседа тот же текст читался, а с
	 *       соседом отвергался
	 *
	 */
	ASSERT_TRUE(empty.parse("-\n  !!str\n- item2\n")) << yaml::message(empty.error());
	// Выполняем проверку количества членов перечня
	ASSERT_EQ(empty.root().size(), 2u);
	// Объект дерева документа, свойства на отступе перечня несущего
	yaml::document_t refused;
	/**
	 * Выполняем проверку отказа разбора свойств, строку перечня занявших
	 *
	 * @note Случай GT5M набора yaml-test-suite: правило снятию не подлежит
	 *
	 */
	ASSERT_FALSE(refused.parse("- item1\n&node\n- item2\n"));
}
/**
 * @brief Проверка директивы, отступом предварённой
 *
 * @details Отступ директиве описанием НЕ ДОЗВОЛЕН: правило `l-directive` ставит знак `%`
 * в начало строки. Принимая директиву с отступом, чтение расходилось с удержанием
 * исходного текста, где начало документа берётся вместе с директивами его и только с
 * начала строки, - и перезапись правленого дерева отвергалась своим же чтением
 *
 * @note Строка с отступом уходит разбору содержимого: наречие ею не назначается, и
 *       поток выходит о двух документах, а не об одном
 *
 */
TEST(CodecYamlReader, IndentedDirectiveIsNotDirective){
	// Объект дерева документа, текст разбирающего
	yaml::document_t document;
	// Выполняем разбор потока, где директива предварена пробелом
	ASSERT_TRUE(document.parse(" %YAML 1.2\n---\na: 1\n")) << yaml::message(document.error());
	/**
	 * Выполняем проверку количества документов потока
	 *
	 * @note Директива документа своего не открывает, и поток об одном документе выходит
	 *       лишь тогда, когда она директивой и признана. Здесь их два: скалярное значение
	 *       да отображение за чертою
	 *
	 */
	ASSERT_EQ(document.documents(), static_cast <size_t> (2));
	// Значение первого документа потока
	string value;
	// Выполняем чтение значения первого документа потока
	ASSERT_TRUE(document.root(0).value(value));
	// Выполняем проверку того, что запись директивы стала содержимым
	ASSERT_EQ(value, string("%YAML 1.2"));
	// Объект дерева документа, директиву с подачей разбирающего
	yaml::document_t tabbed;
	// Выполняем разбор потока, где директива предварена подачей
	ASSERT_TRUE(tabbed.parse("\t%YAML 1.2\n---\na: 1\n")) << yaml::message(tabbed.error());
	// Выполняем проверку количества документов потока
	ASSERT_EQ(tabbed.documents(), static_cast <size_t> (2));
	// Объект дерева документа, директиву с начала строки разбирающего
	yaml::document_t plain;
	/**
	 * Выполняем разбор потока, где директива стоит с начала строки
	 *
	 * @note Правило снятию не подлежит: директива с начала строки директивой и остаётся,
	 *       и поток выходит об ОДНОМ документе
	 *
	 */
	ASSERT_TRUE(plain.parse("%YAML 1.2\n---\na: 1\n")) << yaml::message(plain.error());
	// Выполняем проверку количества документов потока
	ASSERT_EQ(plain.documents(), static_cast <size_t> (1));
}
TEST(CodecYamlReader, CommaOutsideFlowIsNotValuePlace){
	// Объект дерева документа, текст разбирающего
	yaml::document_t document;
	/**
	 * Выполняем проверку отказа разбора текста с хвостовым переводом строки
	 *
	 * @note Строка `b` стоит отступом нуль, а продолжению простого значения описание
	 *       языка велит стоять глубже своей пары: текст этот негоден
	 *
	 */
	ASSERT_FALSE(document.parse("a: ,\"\nb\n"));
	// Объект дерева документа, текст без хвостового перевода разбирающего
	yaml::document_t tailless;
	// Выполняем проверку того, что исход не зависит от хвостового перевода строки
	ASSERT_FALSE(tailless.parse("a: ,\"\nb"));
	/**
	 * Выполняем проверку склейки строк внутри поточного построения
	 *
	 * @note Внутри построения запятая место значения открывает по праву, и значение
	 *       огранённое вправе тянуться на строки ниже: склейку здесь снимать нельзя
	 *
	 */
	{
		// Объект дерева документа, поточное построение разбирающего
		yaml::document_t flowing;
		// Выполняем разбор поточного перечня с огранённым значением в две строки
		ASSERT_TRUE(flowing.parse("a: [1, \"x\ny\"]\n")) << yaml::message(flowing.error());
		// Значение, склейкою собранное
		string value;
		// Выполняем чтение значения второго члена поточного перечня
		ASSERT_TRUE(flowing.root()["a"][1].value(value));
		// Выполняем проверку того, что склейка перевод строки свернула пробелом
		ASSERT_EQ(value, string("x y"));
	}
}
/**
 * @brief Проверка заголовка блочного значения на отступе открытого вместилища
 *
 * @details Значение пары стоит либо в строке имени её, либо ГЛУБЖЕ имени. Заголовок
 * блочного значения, на отступе самого вместилища стоящий, ни значением пары не
 * является, ни записью его - разобрать его нечем. Развилка заголовка, однако, уходила
 * возвратом ПРЕЖДЕ правила, отвергающего всякое значение на отступе вместилища, и
 * заслон её не касался вовсе
 *
 * @note Написание `a:` со строкою `>` под ним давало пару с именем ПУСТЫМ, содержимым
 *       какой становилась строка следующая: текст `a:\n>\nb:` читался деревом о двух
 *       парах, где второй в тексте нет вовсе. Написание же `a:\n>\n b` роняло
 *       содержимое молча. Нашёл это ворошитель правкой дерева: правка ставила новую
 *       пару за строкою заголовка, а обратное чтение обращало её содержимым блока
 *
 */
TEST(CodecYamlReader, BlockHeaderAtCollectionIndentIsRefused){
	/**
	 * Проверяемые написания с заголовком блока на отступе вместилища
	 */
	const vector <string> refused = {"a:\n>\nb:\n", "a:\n>\n b\n", "a:\n|\nb:\n", "- x\n>\n y\n"};
	/**
	 * Выполняем перебор всех отвергаемых написаний текста
	 */
	for(const string & text : refused){
		// Объект дерева документа, написание разбирающего
		yaml::document_t document;
		// Выполняем проверку отказа разбора написания
		ASSERT_FALSE(document.parse(text)) << text << " -> " << document.dump();
		// Выполняем проверку названной причины отказа
		ASSERT_EQ(document.error(), yaml::error_t::INVALID_INDENTATION) << text;
	}
	/**
	 * Проверяемые написания годные, отказу не подлежащие
	 *
	 * @note Заголовок в строке имени пары, заголовок глубже имени, заголовок за чертою
	 *       записи перечня и заголовок корневой - все четыре стоят по праву, и заслон
	 *       их касаться не должен
	 *
	 */
	const vector <string> taken = {"a: >\n b\n", "a:\n  >\n  b\n", "- >\n  b\n", ">\nb\n"};
	/**
	 * Выполняем перебор всех годных написаний текста
	 */
	for(const string & text : taken){
		// Объект дерева документа, написание разбирающего
		yaml::document_t document;
		// Выполняем проверку успешного разбора написания
		ASSERT_TRUE(document.parse(text)) << text << ": " << yaml::message(document.error());
	}
}

/**
 * @brief Проверка того, что отказы разбора называют СВОЮ причину
 *
 * @details Судится не отказ, а код его: отказ сам по себе честен всегда и оттого всегда
 * молчалив, а код уходит потребителю причиною - и подмена его увела бы потребителя
 * править не то. Записи подобраны так, чтобы каждая доходила до СВОЕГО места отказа
 *
 * @note Заведено щупом слепоты: всякое место `fail(error_t::X)` подменялось порознь на
 *       причину иную, и печатались места, которых набор не заметил. По 120 местам YAML
 *       вышло 57 без сторожа, из них 46 достижимых
 *
 * @note Записей с кодом INVALID_CHARACTER взято двадцать разных: мест у этой причины
 *       девятнадцать, и одна запись закрывает ровно одно из них - охрана меряется
 *       щупом до и после, а не числом написанных строк
 *
 */
TEST(CodecYamlReader, RefusalsNameTheirOwnCause) {
	/**
	 * @brief Описание проверяемого отказа
	 *
	 */
	struct probe_t {
		// Разбираемая запись текста документа
		const char * source;
		// Ожидаемый код отказа разбора
		yaml::error_t error;
	};
	/**
	 * Проверяемые отказы разбора
	 */
	const probe_t probes[] = {
		{"%YAML\n---\na: 1\n", yaml::error_t::INVALID_DIRECTIVE},
		{"%YAML 1\n---\na: 1\n", yaml::error_t::INVALID_DIRECTIVE},
		{"%YAML 1.2.3\n---\na: 1\n", yaml::error_t::INVALID_DIRECTIVE},
		{"%TAG\n---\na: 1\n", yaml::error_t::INVALID_DIRECTIVE},
		{"%TAG !e!\n---\na: 1\n", yaml::error_t::INVALID_DIRECTIVE},
		{"%YAML 1.2\n%YAML 1.2\n---\na: 1\n", yaml::error_t::INVALID_DIRECTIVE},
		{"%YAML 3.0\n---\na: 1\n", yaml::error_t::UNSUPPORTED_VERSION},
		{"a: 1\n\tb: 2\n", yaml::error_t::TAB_IN_INDENTATION},
		{"\ta: 1\n", yaml::error_t::TAB_IN_INDENTATION},
		{"a: |9\n  x\n", yaml::error_t::INVALID_INDENTATION},
		{"a: 1\n b: 2\n", yaml::error_t::INVALID_CHARACTER},
		{"a:\n  b: 1\n   c: 2\n", yaml::error_t::INVALID_CHARACTER},
		{"a: |0\n  x\n", yaml::error_t::INVALID_BLOCK_HEADER},
		{"a: [1}\n", yaml::error_t::EXPECTED_COMMA},
		{"a: [1, 2\n", yaml::error_t::UNCLOSED_FLOW},
		{"a: {b: 1\n", yaml::error_t::UNCLOSED_FLOW},
		{"a: *\xd0\xbd\xd0\xb5\xd1\x82\n", yaml::error_t::UNKNOWN_ALIAS},
		{"a: !<> 1\n", yaml::error_t::INVALID_TAG},
		{"a: !e!x 1\n", yaml::error_t::UNKNOWN_TAG_HANDLE},
		{"a: \"\xd1\x80\xd0\xb0\xd0\xb7\"\xd0\xbb\xd0\xb8\xd1\x88\n", yaml::error_t::TRAILING_CHARACTERS},
		{"a: '\xd1\x80\xd0\xb0\xd0\xb7'\xd0\xbb\xd0\xb8\xd1\x88\n", yaml::error_t::TRAILING_CHARACTERS},
		{"a: [1] \xd0\xbb\xd0\xb8\xd1\x88\n", yaml::error_t::TRAILING_CHARACTERS},
		{"a: {b: 1} \xd0\xbb\xd0\xb8\xd1\x88\n", yaml::error_t::TRAILING_CHARACTERS},
		{"a: \x01" "\n", yaml::error_t::INVALID_CHARACTER},
		{"\x01" ": 1\n", yaml::error_t::INVALID_CHARACTER},
		{"a: \"\x01" "\"\n", yaml::error_t::INVALID_CHARACTER},
		{"[1, \x01" "]\n", yaml::error_t::INVALID_CHARACTER},
		{"a: |\n  \x01" "\n", yaml::error_t::INVALID_CHARACTER},
		{"&\x01" " a: 1\n", yaml::error_t::INVALID_CHARACTER},
		{"!\x01" " a: 1\n", yaml::error_t::INVALID_CHARACTER},
		{"a: 1\n\x01" "\n", yaml::error_t::INVALID_CHARACTER},
		{"? \x01" "\n: 1\n", yaml::error_t::INVALID_CHARACTER},
		{"a: [\x01" "]\n", yaml::error_t::INVALID_CHARACTER},
		{"a: {\x01" ": 1}\n", yaml::error_t::INVALID_CHARACTER},
		{"a: >\n  \x01" "\n", yaml::error_t::INVALID_CHARACTER},
		{"*\x01" "\n", yaml::error_t::INVALID_CHARACTER},
		{"a:\n- \x01" "\n", yaml::error_t::INVALID_CHARACTER},
		{"---\x01" "\n", yaml::error_t::INVALID_CHARACTER},
		{"a: \xd1\x80\xd0\xb0\xd0\xb7\xEF\xBB\xBF\n", yaml::error_t::INVALID_CHARACTER},
		{"a: & 1\n", yaml::error_t::INVALID_CHARACTER},
		{"a: * 1\n", yaml::error_t::INVALID_CHARACTER},
		{"a: !!str !!int 1\n", yaml::error_t::INVALID_CHARACTER},
		{"- !!str, x\n", yaml::error_t::INVALID_CHARACTER},
		{"a: !%zz 1\n", yaml::error_t::INVALID_TAG},
		{"% TAG !e! tag:x,2000:\n---\na: 1\n", yaml::error_t::INVALID_DIRECTIVE},
		{"%TAG e! tag:x,2000:\n---\na: 1\n", yaml::error_t::INVALID_DIRECTIVE},
		{"--- - a\n", yaml::error_t::INVALID_CHARACTER},
		{"&\xd0\xbc - \xd0\xb7\n", yaml::error_t::INVALID_CHARACTER},
		{"- \xd0\xbe\n&\xd0\xbc\n- \xd0\xb4\n", yaml::error_t::INVALID_CHARACTER},
		{"\xd0\xb8: \"a\nb\"\n", yaml::error_t::INVALID_INDENTATION},
		{"\"a\nb\": 1\n", yaml::error_t::INVALID_CHARACTER},
		{"a: b: c\n", yaml::error_t::INVALID_CHARACTER},
		{"--- key1: value1\nkey2: value2\n", yaml::error_t::INVALID_CHARACTER},
		{"a: | x\n  y\n", yaml::error_t::TRAILING_CHARACTERS},
		{"a: |\n\t\n", yaml::error_t::TAB_IN_INDENTATION},
		{"a: |\n    \n  x\n", yaml::error_t::INVALID_INDENTATION},
		{"a: [-]\n", yaml::error_t::INVALID_CHARACTER},
		{"[\n--- ,\n]\n", yaml::error_t::INVALID_CHARACTER},
		{"[1] \xd0\xbb\n", yaml::error_t::TRAILING_CHARACTERS},
		{"... \xd0\xbb\n", yaml::error_t::TRAILING_CHARACTERS},
		{" - a\n- b\n", yaml::error_t::TRAILING_CHARACTERS},
		{"%YAML 1.2\n", yaml::error_t::INVALID_DIRECTIVE},
		{"%YAML 1.2\n...\n", yaml::error_t::INVALID_DIRECTIVE},
		{"a:\n\t- b\n", yaml::error_t::TAB_IN_INDENTATION},
		{"a: [1,\n 2] \xd0\xbb\n", yaml::error_t::TRAILING_CHARACTERS},
		{"[1]\n\xd0\xb4\n", yaml::error_t::TRAILING_CHARACTERS},
		{"a: [}\n", yaml::error_t::UNCLOSED_FLOW},
		{"a: {]\n", yaml::error_t::UNCLOSED_FLOW},
		{"a:\n  b: 1\n - c\n", yaml::error_t::INVALID_INDENTATION},
		{"a: [x]\n  - b\n", yaml::error_t::INVALID_INDENTATION}
	};
	/**
	 * Выполняем перебор всех проверяемых отказов разбора
	 */
	for(auto & probe : probes){
		// Объект потокового чтения текста документа
		yaml::reader_t reader;
		// Разбираемая запись текста документа
		const string source(probe.source);
		// Выполняем подачу разбираемой записи текста документа
		reader.feed(source.data(), source.size(), true);
		/**
		 * Выполняем вычитывание накопленных событий разбора
		 */
		while(reader.next());
		// Выполняем проверку выданного кода отказа разбора
		ASSERT_EQ(reader.error(), probe.error) << probe.source;
	}
	/**
	 * Выполняем проверку отказа превышения глубины у блочных построений
	 *
	 * @note Предел вложенности сверяется в нескольких местах разбора, и код отказа у
	 *       каждого свой: перечень блочный, строками записанный, приходит сюда путём,
	 *       отличным от пути записи поточной
	 *
	 */
	{
		// Настройки чтения текста
		yaml::reader_t::settings_t settings;
		// Устанавливаем предел вложенности в два уровня
		settings.maxDepth = 2;
		// Объект потокового чтения текста
		yaml::reader_t reader(settings);
		// Выполняем проверку отказа разбора трёх уровней блочных перечней
		ASSERT_FALSE(reader.feed("- a\n- - b\n  - - c\n"));
		// Выполняем проверку выданного кода отказа разбора
		ASSERT_EQ(reader.error(), yaml::error_t::DEPTH_EXCEEDED);
	}
	/**
	 * Выполняем проверку отказа превышения глубины у поточного построения, содержимым строки открытого
	 *
	 * @note Построение поточное, значением пары стоящее, приходит к сверке предела своим
	 *       путём - не тем, каким приходит построение внутри скобок уже открытых
	 *
	 */
	{
		// Настройки чтения текста
		yaml::reader_t::settings_t settings;
		// Устанавливаем предел вложенности в один уровень
		settings.maxDepth = 1;
		// Объект потокового чтения текста
		yaml::reader_t reader(settings);
		// Выполняем проверку отказа разбора перечня значением пары
		ASSERT_FALSE(reader.feed("a: [1]\n"));
		// Выполняем проверку выданного кода отказа разбора
		ASSERT_EQ(reader.error(), yaml::error_t::DEPTH_EXCEEDED);
	}
}

/**
 * @brief Проверка склейки строки последней, переводом не закрытой
 *
 * @details Значение огранённое вправе стоять в несколько строк, и строки эти склейка
 * сводит в одну логическую прежде разбора. Строка последняя перевода за собою не имеет,
 * и розыск конца её отвечает отсутствием - тем же, чем отвечает отсутствие строк вовсе.
 * Склейка обрывалась на ней, и ограда значения оставалась незакрытой
 *
 * @note Порок опознаётся зависимостью исхода от хвостового перевода строки: текст
 *       `[[],"` со строкою `"]` под ним без перевода отвергался, а с переводом
 *       принимался. Нашёл это ворошитель
 *
 */
TEST(CodecYamlReader, TaillessLastLineJoinsToOpenQuote){
	/**
	 * Проверяемые написания, огранённое значение на строке последней несущие
	 */
	const vector <string> texts = {"[[],\"\n\"]", "a: \"x\n y\"", "- \"x\n  y\"", "{a: \"x\ny\"}"};
	/**
	 * Выполняем перебор всех проверяемых написаний текста
	 */
	for(const string & text : texts){
		// Объект дерева документа, написание без хвостового перевода разбирающего
		yaml::document_t tailless;
		// Выполняем проверку успешного разбора написания без хвостового перевода
		ASSERT_TRUE(tailless.parse(text)) << text << ": " << yaml::message(tailless.error());
		// Объект дерева документа, написание с хвостовым переводом разбирающего
		yaml::document_t tailed;
		// Выполняем проверку успешного разбора написания с хвостовым переводом
		ASSERT_TRUE(tailed.parse(text + "\n")) << text << ": " << yaml::message(tailed.error());
		/**
		 * Выполняем проверку согласия деревьев обоих написаний
		 *
		 * @note Хвостовой перевод строки содержимого не несёт, и деревья обязаны совпасть
		 *
		 */
		ASSERT_TRUE(yaml::value_t(tailless.root()) == yaml::value_t(tailed.root())) << text;
	}
	/**
	 * Выполняем проверку того, что ограда незакрытая отказом и остаётся
	 *
	 * @note Склейка строки последней ограду не закрывает сама по себе: текст, кавычки
	 *       закрывающей не имеющий вовсе, отвергается по-прежнему
	 *
	 */
	{
		// Объект дерева документа, написание с незакрытой оградою разбирающего
		yaml::document_t document;
		// Выполняем проверку отказа разбора написания с незакрытой оградою
		ASSERT_FALSE(document.parse("a: \"x\ny")) << document.dump();
	}
}
/**
 * @brief Проверка обрыва простого значения примечанием внутри скобок
 *
 * @details Описание правилом `ns-plain-multi-line` строке продолжения примечания не
 * отводит: примечание значение оканчивает, и содержимое за ним значением того же
 * значения быть не может. Прежде примечание значение НЕ обрывало, и запись `[a`,
 * `# c`, `b]` склеивалась в одно значение `a b` - примечание пропадало, а два куска,
 * им разделённые, выдавались одним
 *
 * @note Порок опознаётся сличением двух написаний, разнящихся ОДНИМ лишь местом
 *       примечания: то же примечание строкою первой отвергалось по праву. Блочное
 *       построение обрывает значение примечанием всюду, и расходиться поточному с ним
 *       нельзя - написание `a: раз` с примечанием и продолжением ниже отвергается всеми
 *       тремя своими видами
 *
 */
TEST(CodecYamlReader, CommentBreaksThePlainValueInsideBrackets){
	/**
	 * Выполняем проверку отказа примечания внутри значения, на две строки растянутого
	 */
	{
		// Объект потокового чтения текста
		yaml::reader_t reader;
		// Разбираемая запись текста документа
		const string source = "[a\n# c\nb]\n";
		// Выполняем подачу разбираемой записи текста документа
		reader.feed(source.data(), source.size(), true);
		/**
		 * Выполняем вычитывание накопленных событий разбора
		 */
		while(reader.next());
		// Выполняем проверку выданного кода отказа разбора
		ASSERT_EQ(reader.error(), yaml::error_t::EXPECTED_COMMA) << source;
	}
	/**
	 * Выполняем проверку того, что отказ тот же, что и у примечания строкою первой
	 */
	{
		// Объект потокового чтения текста
		yaml::reader_t reader;
		// Разбираемая запись текста документа
		const string source = "[a # c\nb]\n";
		// Выполняем подачу разбираемой записи текста документа
		reader.feed(source.data(), source.size(), true);
		/**
		 * Выполняем вычитывание накопленных событий разбора
		 */
		while(reader.next());
		// Выполняем проверку выданного кода отказа разбора
		ASSERT_EQ(reader.error(), yaml::error_t::EXPECTED_COMMA) << source;
	}
	/**
	 * Выполняем проверку того, что законные написания приняты по-прежнему
	 *
	 * @note Написания эти примечание за ОКОНЧИВШИМСЯ значением несут, а знак примечания
	 *       без пробела перед собою значением и остаётся
	 *
	 */
	{
		/**
		 * Проверяемые написания и значения, каким они отвечают
		 */
		const vector <pair <string, string>> probes = {
			{"[a\nb # c\n]\n", "- a b\n"},
			{"[a\n# c\n]\n", "- a\n"},
			{"[a#b]\n", "- a#b\n"},
			{"[\n  1,\n  2\n  ]\n", "- 1\n- 2\n"}
		};
		/**
		 * Выполняем перебор всех проверяемых написаний
		 */
		for(auto & probe : probes){
			// Объект дерева документа
			yaml::document_t doc;
			// Выполняем проверку успешности разбора написания
			ASSERT_TRUE(doc.parse(probe.first)) << probe.first;
			// Выполняем проверку перезаписи разобранного написания
			ASSERT_EQ(doc.dump(), probe.second) << probe.first;
		}
	}
}
/**
 * @brief Проверка того, что строка продолжения простого значения указателей не несёт
 *
 * @details Описание строку продолжения простого значения берёт правилом
 * `s-ns-plain-next-line`, а первый знак её - правилом `ns-plain-char`, а НЕ
 * `ns-plain-first`. Разница между ними и есть предмет проверки: `ns-plain-first`
 * указатели изымает, а `ns-plain-char` - лишь указатели построения поточного, сиречь
 * запятую да скобки. Оттого метка, род узла, ссылка, ограда, вопрос и черта записи в
 * строке продолжения суть знаки СОДЕРЖИМОГО
 *
 * @note Прежде они разбирались свойствами узла и оградою наравне с началом значения, и
 *       записи выходили небывалые: `[a`, `&m`, `b]` давало значение `a b` с меткою
 *       `&m` - запись метки из содержимого пропадала вовсе, - а `[a`, `"b"]` давало ДВА
 *       значения, да ещё и в обратном порядке. Блочное построение того же кодека держит
 *       эти знаки содержимым всюду, и расходиться поточному с ним нельзя: обе половины
 *       проверки то и сличают
 *
 */
TEST(CodecYamlReader, PlainValueContinuationCarriesNoIndicators){
	/**
	 * Проверяемые написания и перезаписи, каким они отвечают
	 */
	const vector <pair <string, string>> probes = {
		{"[a\n&m\nb]\n", "- a &m b\n"},
		{"[a\n!!str\nb]\n", "- a !!str b\n"},
		{"[a\n*m\nb]\n", "- a *m b\n"},
		{"[a\n\"b\"]\n", "- a \"b\"\n"},
		{"[a\n'b']\n", "- a 'b'\n"},
		{"[a\n? b\n]\n", "- a ? b\n"},
		{"[a\n- b]\n", "- a - b\n"},
		{"[a\n%YAML 1.2\nb]\n", "- a %YAML 1.2 b\n"}
	};
	/**
	 * Выполняем перебор всех проверяемых написаний
	 */
	for(auto & probe : probes){
		// Объект дерева документа
		yaml::document_t doc;
		// Выполняем проверку успешности разбора написания
		ASSERT_TRUE(doc.parse(probe.first)) << probe.first;
		// Выполняем проверку перезаписи разобранного написания
		ASSERT_EQ(doc.dump(), probe.second) << probe.first;
	}
	/**
	 * Выполняем проверку того, что блочное построение отвечает тем же
	 *
	 * @note Написания эти те же самые, лишь построением блочным записанные: расхождение
	 *       между построениями и было признаком порока
	 *
	 */
	{
		/**
		 * Проверяемые написания блочного построения
		 */
		const vector <pair <string, string>> blocks = {
			{"a: \xd1\x80\n  &m \xd0\xb4\n", "a: \xd1\x80 &m \xd0\xb4\n"},
			{"a: \xd1\x80\n  *m\n", "a: \xd1\x80 *m\n"},
			{"a: \xd1\x80\n  !!str \xd0\xb4\n", "a: \xd1\x80 !!str \xd0\xb4\n"}
		};
		/**
		 * Выполняем перебор всех проверяемых написаний блочного построения
		 */
		for(auto & block : blocks){
			// Объект дерева документа
			yaml::document_t doc;
			// Выполняем проверку успешности разбора написания
			ASSERT_TRUE(doc.parse(block.first)) << block.first;
			// Выполняем проверку перезаписи разобранного написания
			ASSERT_EQ(doc.dump(), block.second) << block.first;
		}
	}
	/**
	 * Выполняем проверку того, что указатели построения поточного значение обрывают
	 *
	 * @note Запятая да скобки правилом `ns-plain-safe-in` из содержимого изъяты: они
	 *       значение оканчивают, и запись за ними требует запятой
	 *
	 */
	{
		/**
		 * Проверяемые написания, указателем построения оборванные
		 */
		for(auto & source : {string("[a\n[b]]\n"), string("[a\n{b: 1}]\n")}){
			// Объект потокового чтения текста
			yaml::reader_t reader;
			// Выполняем подачу разбираемой записи текста документа
			reader.feed(source.data(), source.size(), true);
			/**
			 * Выполняем вычитывание накопленных событий разбора
			 */
			while(reader.next());
			// Выполняем проверку выданного кода отказа разбора
			ASSERT_EQ(reader.error(), yaml::error_t::EXPECTED_COMMA) << source;
		}
	}
}
/**
 * @brief Проверка того, что вид блочного значения решает предпосланная метка типа
 *
 * @details Содержимое блочного значения есть строка по построению своему, и вид его
 * назначается строковым: без этого запись `true` под заголовком `|` обратилась бы
 * логическим значением. Метка же типа, ЯВНО предпосланная, вид решает сама, и
 * назначение это её решение отменяло: запись `!!null |` с пустым содержимым выдавалась
 * СТРОКОЮ, тогда как то же пустое содержимое под оградой - `!!null ""` - выдавалось
 * пустотою
 *
 * @note Порок опознаётся сличением двух записей одной пустоты, а не глазами по одной:
 *       перезапись поточным построением обращала первую во вторую, и значение при
 *       перезаписи менялось молча - строка обращалась пустотой. Нашёл это ворошитель
 *       сличением деревьев перезаписи иного оформления
 *
 * @note Строгость к меткам, содержимому противным, правкою не задета: запись `!!int |`
 *       с содержимым `5` отвергается разрешением вида прежде - обе половины проверки
 *       то и стерегут
 *
 */
TEST(CodecYamlReader, BlockValueTakesItsKindFromTheTag){
	/**
	 * Проверяемые записи пустоты и виды, каким они отвечают
	 */
	const vector <pair <string, yaml::type_t>> probes = {
		{"a: !!null |\n", yaml::type_t::NIL},
		{"a: !!null \"\"\n", yaml::type_t::NIL},
		{"a: !!null ''\n", yaml::type_t::NIL},
		{"a: !!null >\n", yaml::type_t::NIL},
		{"a: !!null\n", yaml::type_t::NIL},
		{"a: !!str |\n", yaml::type_t::STRING},
		{"a: |\n  true\n", yaml::type_t::STRING},
		{"a: |\n  5\n", yaml::type_t::STRING}
	};
	/**
	 * Выполняем перебор всех проверяемых записей
	 */
	for(auto & probe : probes){
		// Объект дерева документа
		yaml::document_t doc;
		// Выполняем проверку успешности разбора записи
		ASSERT_TRUE(doc.parse(probe.first)) << probe.first;
		// Получаем владеющее значение дерева документа
		const yaml::value_t value(doc.root());
		// Выполняем проверку вида разобранного значения
		ASSERT_EQ(value.at(string("a")).type(), probe.second) << probe.first;
	}
	/**
	 * Выполняем проверку отказа метки, содержимому блочного значения противной
	 */
	for(auto & source : {string("a: !!int |\n  5\n"), string("a: !!bool |\n  true\n"),
	                     string("a: !!null |\n  x\n"), string("a: !!float |\n  1.5\n")}){
		// Объект потокового чтения текста
		yaml::reader_t reader;
		// Выполняем подачу разбираемой записи текста документа
		reader.feed(source.data(), source.size(), true);
		/**
		 * Выполняем вычитывание накопленных событий разбора
		 */
		while(reader.next());
		// Выполняем проверку выданного кода отказа разбора
		ASSERT_EQ(reader.error(), yaml::error_t::TAG_MISMATCH) << source;
	}
	/**
	 * Выполняем проверку неподвижности перезаписи поточным построением
	 *
	 * @note Ею порок и вскрылся: перезапись обращала строку пустотою, и дерево
	 *       перезаписи с исходным расходилось
	 *
	 */
	{
		// Объект дерева документа
		yaml::document_t doc;
		// Выполняем проверку успешности разбора записи
		ASSERT_TRUE(doc.parse("a: !!null |\nb: 1\n"));
		// Настройки записи текста поточным построением
		yaml::writer_t::settings_t writing;
		// Устанавливаем поточное построение записи
		writing.layout = yaml::layout_t::FLOW;
		// Получаем перезапись дерева поточным построением
		const string restyled = doc.dump(writing);
		// Объект дерева перезаписанного документа
		yaml::document_t back;
		// Выполняем проверку читаемости перезаписи
		ASSERT_TRUE(back.parse(restyled)) << restyled;
		// Выполняем проверку совпадения деревьев перезаписи и исходного
		ASSERT_TRUE(yaml::value_t(back.root()) == yaml::value_t(doc.root())) << restyled;
	}
}
/**
 * @brief Проверка свёртки пустых строк внутри склеенной логической строки
 *
 * @details Строка логическая собирается из нескольких исходных, когда первая из них
 *          ограду значения открывает и не закрывает: ограда та внутри простого значения
 *          оградою не является, но склейка происходит прежде разбора. Свёртка обязана
 *          обойтись со склеенным ровно так же, как со строками, склейке не подвергшимися:
 *          перевод один обращается пробелом, а пустая строка переводом и остаётся
 *
 * @note Замерено покрытием: ветви свёртки, пустую строку разбирающие, не проходил ни
 *       набор проверок, ни ворошитель - склейка достигалась лишь однострочной записью
 *
 */
TEST(CodecYamlReader, GluedLineFoldsItsBlanksLikeAnyOther){
	/**
	 * Проверяемые написания и перезаписи, каким они отвечают
	 */
	const vector <pair <string, string>> probes = {
		{"o[\"\n \n b\n", "\"o[\\\"\\nb\"\n"},
		{"a: v[\"\n\n c\n", "a: \"v[\\\"\\nc\"\n"},
		{"o[\"\n b\n", "'o[\" b'\n"},
		{"a: x, \"\n  y\n", "a: 'x, \" y'\n"},
		{"a: x, \"\n\n  y\n", "a: \"x, \\\"\\ny\"\n"},
		{"- x, \"\n\n  y\n", "- \"x, \\\"\\ny\"\n"}
	};
	/**
	 * Выполняем перебор всех проверяемых написаний
	 */
	for(auto & probe : probes){
		// Объект дерева документа
		yaml::document_t doc;
		// Выполняем проверку успешности разбора написания
		ASSERT_TRUE(doc.parse(probe.first)) << probe.first;
		// Выполняем проверку перезаписи разобранного написания
		ASSERT_EQ(doc.dump(), probe.second) << probe.first;
	}
}
/**
 * @brief Проверка снятия примечания с записи указания
 *
 * @details Указание разбирается остатком строки за именем своим, и примечание, за
 *          указанием стоящее, в остаток этот входит. Снять его надлежит прежде разбора
 *          доводов: иначе `%YAML 1.2 # слово` числилось бы наречием `1.2 # слово`
 *
 * @note Замерено покрытием: снятие примечания с записи указания не проходил ни набор
 *       проверок, ни ворошитель - указания писались ими без примечаний
 *
 */
TEST(CodecYamlReader, DirectiveDropsTheRemarkBehindIt){
	/**
	 * Проверяемые написания и перезаписи, каким они отвечают
	 */
	const vector <pair <string, string>> probes = {
		{"%YAML 1.2 # \xd0\xbf\n---\na: 1\n", "%YAML 1.2\n---\na: 1\n"},
		{"%YAML 1.2 #\n---\na: 1\n", "%YAML 1.2\n---\na: 1\n"},
		{"%TAG !e! tag:x, # \xd0\xbf\n---\na: !e!y 1\n", "a: !<tag:x,y> '1'\n"}
	};
	/**
	 * Выполняем перебор всех проверяемых написаний
	 */
	for(auto & probe : probes){
		// Объект дерева документа
		yaml::document_t doc;
		// Выполняем проверку успешности разбора написания
		ASSERT_TRUE(doc.parse(probe.first)) << probe.first;
		// Выполняем проверку перезаписи разобранного написания
		ASSERT_EQ(doc.dump(), probe.second) << probe.first;
	}
}
/**
 * @brief Проверка закрытия построений имени, вопросом объявленного, прежде пустоты значения
 *
 * @details Имя, вопросом объявленное, вправе быть построением, и построение это стоит
 *          отступом глубже вопроса своего. Пустота значения принадлежит отображению
 *          вопроса, а не построению имени: выданная прежде закрытия уровней, она легла бы
 *          записью перечня имени либо парою отображения его. Случаи KK5P и M2N8 набора
 *          yaml-test-suite
 *
 * @note Проверяется потоковое чтение, а не дерево: дерево имя-построение держать не умеет
 *       и отвечает отказом COMPLEX_KEY, оттого набор проверок сюда и не доходил. Замерено
 *       покрытием: закрытие уровней не проходил ни набор проверок, ни ворошитель
 *
 */
TEST(CodecYamlReader, AskedKeyClosesItsLevelsBeforeTheEmptyValue){
	/**
	 * Проверяемые написания и череда событий, каким они отвечают
	 */
	const vector <pair <string, string>> probes = {
		{"? - a\n  - b\n: v\n", "MAPPING_START,SEQUENCE_START,SCALAR«a»,SCALAR«b»,SEQUENCE_END,SCALAR«v»,MAPPING_END,"},
		{"? - a\n", "MAPPING_START,SEQUENCE_START,SCALAR«a»,SEQUENCE_END,SCALAR«»,MAPPING_END,"},
		{"? a: 1\n  b: 2\n", "MAPPING_START,MAPPING_START,SCALAR«a»,SCALAR«1»,SCALAR«b»,SCALAR«2»,MAPPING_END,SCALAR«»,MAPPING_END,"},
		{"? - a\nb: 1\n", "MAPPING_START,SEQUENCE_START,SCALAR«a»,SEQUENCE_END,SCALAR«»,SCALAR«b»,SCALAR«1»,MAPPING_END,"},
		{"? - a\n? - b\n", "MAPPING_START,SEQUENCE_START,SCALAR«a»,SEQUENCE_END,SCALAR«»,SEQUENCE_START,SCALAR«b»,SEQUENCE_END,SCALAR«»,MAPPING_END,"},
		{"? a: 1\nb: 2\n", "MAPPING_START,MAPPING_START,SCALAR«a»,SCALAR«1»,MAPPING_END,SCALAR«»,SCALAR«b»,SCALAR«2»,MAPPING_END,"}
	};
	/**
	 * Выполняем перебор всех проверяемых написаний
	 */
	for(auto & probe : probes){
		// Объект потокового чтения текста документа
		yaml::reader_t reader;
		// Собираемое описание череды событий разбора
		string collected;
		// Выполняем подачу разбираемой записи текста документа
		ASSERT_TRUE(reader.feed(probe.first.data(), probe.first.size(), true)) << probe.first;
		/**
		 * Выполняем перебор всех накопленных событий разбора
		 */
		while(reader.next()){
			/**
			 * Если событие обрамляет поток либо документ
			 *
			 * @note Обрамление у всех написаний одно и то же, и сличению не подлежит
			 *
			 */
			if((reader.event() == yaml::event_t::STREAM_START) || (reader.event() == yaml::event_t::STREAM_END) ||
			   (reader.event() == yaml::event_t::DOCUMENT_START) || (reader.event() == yaml::event_t::DOCUMENT_END))
				// Выполняем переход к следующему событию разбора
				continue;
			// Выполняем запись названия очередного события
			collected.append(yaml::name(reader.event()));
			/**
			 * Если событие несёт скалярное значение
			 */
			if(reader.event() == yaml::event_t::SCALAR)
				// Выполняем запись содержимого события
				collected.append("«").append(reader.value().text).append("»");
			// Выполняем запись разделителя событий
			collected.append(",");
		}
		// Выполняем проверку собранного описания череды событий
		ASSERT_EQ(collected, probe.second) << probe.first;
	}
}
/**
 * @brief Проверка разбора последней строки, возвратом каретки закрытой
 *
 * @details Строка последняя перевода за собою не имеет, и конец её есть конец текста.
 *          Возврат каретки, за нею стоящий, снять надлежит там же, где он снимается у
 *          строк прочих: иначе он ушёл бы в содержимое значения молча
 *
 * @note Замерено покрытием: снятие возврата каретки с последней строки не проходил ни
 *       набор проверок, ни ворошитель - оба закрывали текст переводом строки
 *
 */
TEST(CodecYamlReader, LastLineDropsItsCarriageReturn){
	/**
	 * Проверяемые написания и перезаписи, каким они отвечают
	 */
	const vector <pair <string, string>> probes = {
		{"a: 1\r", "a: 1\n"},
		{"a: 1\r\n b\r", "a: 1 b\n"},
		{"- a\r", "- a\n"}
	};
	/**
	 * Выполняем перебор всех проверяемых написаний
	 */
	for(auto & probe : probes){
		// Объект дерева документа
		yaml::document_t doc;
		// Выполняем проверку успешности разбора написания
		ASSERT_TRUE(doc.parse(probe.first)) << probe.first;
		// Выполняем проверку перезаписи разобранного написания
		ASSERT_EQ(doc.dump(), probe.second) << probe.first;
	}
}
/**
 * @brief Проверка отказа негодных свойств узла внутри поточного построения
 *
 * @details Свойства снимаются разбором построения, а не разбором значения: за ними вправе
 *          стоять построение вложенное. Отказ разбора свойств обязан выйти отказом
 *          построения, а не быть проглоченным
 *
 * @note Имя метки пустым быть не вправе, а вот двоеточие в имени её ДОЗВОЛЕНО: правило
 *       `ns-anchor-char` изымает лишь указатели построения `,[]{}`, и запись `{&: 1}`
 *       есть метка с именем `:` - она законна и отказом здесь не поверяется
 *
 * @note Замерено покрытием: выход отказа свойств у поточного построения не проходил ни
 *       набор проверок, ни ворошитель
 *
 */
TEST(CodecYamlReader, FlowRefusesTheMalformedProperties){
	/**
	 * @brief Описание проверяемого отказа
	 *
	 */
	struct probe_t {
		// Разбираемая запись текста документа
		const char * source;
		// Ожидаемый код отказа разбора
		yaml::error_t error;
	};
	/**
	 * Проверяемые отказы разбора
	 */
	const probe_t probes[] = {
		{"[&]\n", yaml::error_t::INVALID_CHARACTER},
		{"[!<> a]\n", yaml::error_t::INVALID_TAG},
		{"{a: &}\n", yaml::error_t::INVALID_CHARACTER},
		{"[&, a]\n", yaml::error_t::INVALID_CHARACTER}
	};
	/**
	 * Выполняем перебор всех проверяемых отказов разбора
	 */
	for(auto & probe : probes){
		// Объект потокового чтения текста документа
		yaml::reader_t reader;
		// Разбираемая запись текста документа
		const string source(probe.source);
		// Выполняем проверку отказа разбора написания
		ASSERT_FALSE(reader.feed(source.data(), source.size(), true)) << probe.source;
		// Выполняем проверку выданного кода отказа разбора
		ASSERT_EQ(reader.error(), probe.error) << probe.source;
	}
}

/**
 * @brief Проверка отказа подачи после объявленного конца текста
 *
 * @details Три кодека расходились здесь в трёх местах на одном и том же случае: INI
 * отвергал подачу МОЛЧА - отказ без кода, - TOML принимал её УСПЕХОМ и дописывал текст
 * за объявленным концом, а YAML отвечал `TRAILING_CHARACTERS`, называя не ту причину:
 * лишних знаков в тексте не было, лишним был вызов у потребителя
 *
 */
TEST(CodecYamlReader, FeedAfterTheDeclaredEndIsRefused) {
	// Объект потокового чтения текста
	yaml::reader_t reader;
	// Собираемая подача исходного текста
	const string first = "k: 1\n";
	// Выполняем проверку того, что первая подача с признаком конца принимается
	ASSERT_TRUE(reader.feed(first.data(), first.size(), true)) << yaml::message(reader.error());
	// Собираемая подача, конец текста переступающая
	const string second = "m: 2\n";
	// Выполняем проверку отказа подачи после объявленного конца текста
	ASSERT_FALSE(reader.feed(second.data(), second.size(), true));
	// Выполняем проверку того, что отказ назван поимённо, а не отдан молча
	ASSERT_EQ(reader.error(), yaml::error_t::TEXT_ALREADY_ENDED) << yaml::message(reader.error());
}

/**
 * @brief Проверка поверки содержимого меток `!!binary` и `!!timestamp`
 *
 * @details Поверок этих у кодека не было ВОВСЕ: содержимое обеих меток принималось
 * дословно, и коды `INVALID_BINARY` да `INVALID_STAMP` обещали сверку, какой нет. Довод
 * при месте применения метки гласил, будто запись base64 сверяет извлечение содержимого,
 * - и то была ложь первого разряда: разбора base64 в кодеке не нашлось ни одного места
 *
 */
TEST(CodecYamlReader, TaggedContentIsVerifiedAgainstItsTag) {
	/**
	 * @brief Способ разбора текста наречием 1.1
	 *
	 * @param text разбираемый текст документа
	 * @param code ожидаемый код отказа разбора
	 *
	 */
	const auto probe = [](const string & text, const yaml::error_t code) noexcept -> void {
		// Настройки разбора наречием, отметки времени признающим
		yaml::document_t::settings_t settings;
		// Устанавливаем схему разрешения видов наречия 1.1
		settings.reader.schema = yaml::schema_t::LEGACY;
		// Дерево документа, куда ведётся разбор
		yaml::document_t document(settings);
		// Выполняем проверку исхода разбора текста документа
		ASSERT_EQ(document.parse(text), (code == yaml::error_t::NONE)) << text;
		// Выполняем проверку выданного кода отказа разбора
		ASSERT_EQ(document.error(), code) << text << " -> " << yaml::message(document.error());
	};
	// Выполняем проверку того, что годная запись base64 принимается
	probe("k: !!binary QUJD\n", yaml::error_t::NONE);
	// Выполняем проверку отказа записи, словарю base64 не отвечающей
	probe("k: !!binary не-base64!!\n", yaml::error_t::INVALID_BINARY);
	/**
	 * @note Длина записи base64 обязана быть кратной четырём: три знака виду отвечают,
	 *       а записью не являются
	 *
	 */
	// Выполняем проверку отказа записи base64 некратной длины
	probe("k: !!binary QUJ\n", yaml::error_t::INVALID_BINARY);
	// Выполняем проверку того, что годная отметка времени принимается
	probe("k: !!timestamp 2020-01-02\n", yaml::error_t::NONE);
	// Выполняем проверку отказа записи, отметкою времени не являющейся
	probe("k: !!timestamp не-дата\n", yaml::error_t::INVALID_STAMP);
	/**
	 * @note Числа месяца и дня сверяются ПО СУЩЕСТВУ, а не одним лишь видом: запись
	 *       `2020-99-99` виду отвечает вполне
	 *
	 */
	// Выполняем проверку отказа отметки времени с числами за пределами возможного
	probe("k: !!timestamp 2020-99-99\n", yaml::error_t::INVALID_STAMP);
	/**
	 * @note Написания эти взяты ИЗ ОПИСАНИЯ наречия 1.1 дословно. Первый мой поверщик был
	 *       СТРОЖЕ описания - требовал двузначных месяца, дня и часа, - и отвергал
	 *       `2020-1-2`, описанием дозволенное. Строгость сверх описания есть та же
	 *       неверность, что и попустительство
	 *
	 */
	// Выполняем проверку того, что однозначные месяц и день принимаются
	probe("k: !!timestamp 2020-1-2\n", yaml::error_t::NONE);
	// Выполняем проверку того, что полная запись с долею секунды и поясом принимается
	probe("k: !!timestamp 2001-12-14 21:59:43.10 -5\n", yaml::error_t::NONE);
	// Выполняем проверку того, что запись с разделителем `t` и поясом принимается
	probe("k: !!timestamp 2001-12-14t21:59:43.10-05:00\n", yaml::error_t::NONE);
	// Выполняем проверку того, что запись со всемирным поясом принимается
	probe("k: !!timestamp 2001-12-14 21:59:43.10 Z\n", yaml::error_t::NONE);
	/**
	 * @note Одно время без даты отметкою времени НЕ является: описание требует части даты
	 *
	 */
	// Выполняем проверку отказа записи одного лишь времени
	probe("k: !!timestamp 12:30\n", yaml::error_t::INVALID_STAMP);
	// Выполняем проверку отказа записи с часами за пределами возможного
	probe("k: !!timestamp 2020-01-02T25:00:00\n", yaml::error_t::INVALID_STAMP);
}

/**
 * @brief Проверка того, что состояние окончания наступает по вычерпывании очереди
 *
 * @details Прежде состояние это ставилось при ПОДАЧЕ, тогда как у прочих кодеков рамки
 * оно ставится по вычерпывании очереди событий. Потребитель, спросивший состояние между
 * подачею последнего куска и вычерпыванием, получал «разобрано до конца» при непустой
 * очереди. Событий при том не терялось - очередь вычерпывалась по-прежнему, - но ответ
 * был ложен по существу
 *
 */
TEST(CodecYamlReader, FinishedStateFollowsTheDrainedQueue) {
	// Объект потокового чтения текста документа
	yaml::reader_t reader;
	// Разбираемый текст документа
	const string text = "ключ: значение\nиное: 2\n";
	// Выполняем подачу текста документа целиком
	ASSERT_TRUE(reader.feed(text.data(), text.size(), true)) << yaml::message(reader.error());
	// Выполняем проверку того, что окончание разбора ещё не объявлено
	ASSERT_NE(reader.state(), yaml::state_t::FINISHED);
	// Количество снятых событий разбора
	size_t events = 0;
	/**
	 * Выполняем вычерпывание очереди событий разбора
	 */
	while(reader.next())
		// Выполняем учёт снятого события разбора
		events++;
	// Выполняем проверку того, что события вправду были
	ASSERT_GT(events, static_cast <size_t> (0));
	// Выполняем проверку того, что окончание разбора объявлено по вычерпывании
	ASSERT_EQ(reader.state(), yaml::state_t::FINISHED);
	/**
	 * @note Заслон подачи после объявленного конца поверяется РЯДОМ: он стоял на состоянии,
	 *       а состояние ныне наступает позже, - останься заслон на нём, подача после конца
	 *       снова стала бы приниматься
	 *
	 */
	// Объект потокового чтения текста документа для поверки заслона
	yaml::reader_t guarded;
	// Выполняем подачу текста документа целиком
	ASSERT_TRUE(guarded.feed(text.data(), text.size(), true)) << yaml::message(guarded.error());
	// Выполняем проверку отказа подачи следом, очереди не вычерпав
	ASSERT_FALSE(guarded.feed(text.data(), text.size(), true));
	// Выполняем проверку того, что отказ назван поимённо
	ASSERT_EQ(guarded.error(), yaml::error_t::TEXT_ALREADY_ENDED) << yaml::message(guarded.error());
}

/**
 * @brief Проверка того, что стоимость разбираемой строки не растёт с числом строк прежних
 *
 * @details Розыск конца строки ведётся по обоим знакам: переводу строки и возврату
 *          каретки. Розыск возврата шёл `buffer.find('\r', from)` и в тексте, где возвратов
 *          каретки нет вовсе, - а таков весь обиход LF-only, - ОБАЖДЫ перебирал остаток
 *          накопителя до его конца: на всякой строке весь текст за нею. Стоимость строки
 *          оказалась зависящею от числа строк ПРЕЖНИХ, и разбор стал квадратичным по числу
 *          строк. Замер 05.10.2026 на Apple Silicon, сборка Release: 1 МБ в 152 978 событиях
 *          - 0.662 с, те же 4 МБ в 552 072 событиях - 9.531 с, то есть вчетверо больший
 *          текст разбирался в 14.4 раза дольше вместо четырёхкратного роста. После правки -
 *          0.036 с и 0.086 с, рост в 2.4 раза
 *
 * @note Порог отношения в восемь взят между четырёхкратным ростом честного линейного
 *       разбора и четырнадцатикратным у квадратичного; разбросу машины он не подлежит,
 *       ибо оба окна меряются на одной машине одним процессом, а разогрев вынесен
 *       за пределы сравнения
 *
 * @note Заведено 05.10.2026 актуализацией замеров кодеков: сценарий «чтение крупного файла»
 *       набора замеров YAML дал 0.12 МБ/с при пороге 4.57 МБ/с, и стенд этот не гонялся
 *       ни на одной машине, потому что в раскладку не был внесён
 *
 */
TEST(CodecYamlReader, CostOfTheLineIgnoresTheLinesBeforeIt) {
	/**
	 * Метод сборки текста отображения с указанным числом пар
	 *
	 * @param pairs число собираемых пар отображения
	 * @return      собранный текст документа
	 *
	 */
	const auto compose = [](const size_t pairs) noexcept -> string {
		// Собираемый текст документа
		string text;
		// Выполняем резервирование памяти под собираемый текст
		text.reserve(pairs * 16);
		/**
		 * Выполняем сборку всех пар отображения
		 */
		for(size_t i = 0; i < pairs; i++)
			/**
			 * Выполняем запись очередной пары с именем, прежде не встреченным
			 *
			 * @note Имена берутся неповторными: правило обращения с повтором по умолчанию -
			 *       отказ, и повтор имён обратил бы замер в разбор отвергнутый
			 *
			 */
			text.append("k").append(to_string(i)).append(": ").append(to_string(i)).append("\n");
		// Выводим собранный текст документа
		return text;
	};
	/**
	 * Метод замера времени разбора текста: подачи целиком и вычерпывания очереди
	 *
	 * @param text разбираемый текст документа
	 * @return     затраченное время в микросекундах либо ноль при отказе подачи
	 *
	 */
	const auto spend = [](const string & text) noexcept -> double {
		/**
		 * Начало окна замера
		 *
		 * @note Окно охватывает и ПОДАЧУ текста, а не одно вычерпывание очереди: разбор
		 *       накопителя на строки живёт в подаче, и окно по одну вычерпыванию просадку
		 *       в нём не мерит вовсе - на неправленном коде оно отвечало линейным ростом
		 *
		 */
		const auto begin = chrono::steady_clock::now();
		// Объект потокового чтения текста документа
		yaml::reader_t reader;
		// Количество снятых событий разбора
		size_t events = 0;
		// Выполняем подачу текста документа целиком
		if(!reader.feed(text.data(), text.size(), true))
			// Выводим отсутствие замера
			return 0.0;
		/**
		 * Выполняем вычерпывание очереди событий разбора
		 */
		while(reader.next())
			// Выполняем учёт снятого события разбора
			events++;
		// Конец окна замера
		const auto finish = chrono::steady_clock::now();
		// Если событий разбора не снято вовсе, замер не состоятелен
		if(events == 0)
			// Выводим отсутствие замера
			return 0.0;
		// Выводим затраченное время в микросекундах
		return static_cast <double> (chrono::duration_cast <chrono::microseconds> (finish - begin).count());
	};
	// Текст с числом пар вчетверо меньшим
	const string little = compose(30000);
	// Текст с числом пар вчетверо большим
	const string bigger = compose(120000);
	/**
	 * Выполняем разогрев разбора обоих текстов
	 *
	 * @note Первый прогон берёт на себя рост хранилищ и кэша, а сравнение ведётся
	 *       вторыми прогонами тех же текстов
	 *
	 */
	// Выполняем разогрев разбора малого текста
	spend(little);
	// Выполняем разогрев разбора большого текста
	spend(bigger);
	// Затраченное время разбора малого текста, в микросекундах
	const double littleTime = spend(little);
	// Затраченное время разбора большого текста, в микросекундах
	const double biggerTime = spend(bigger);
	// Выполняем проверку того, что разбор малого текста состоялся
	ASSERT_GT(littleTime, 0.0);
	// Выполняем проверку того, что разбор большого текста состоялся
	ASSERT_GT(biggerTime, 0.0);
	// Выполняем проверку того, что вчетверо больший текст разобран не в восемь раз дороже
	EXPECT_LT(biggerTime / littleTime, 8.0) << "вчетверо больший текст разобран в "
		<< (biggerTime / littleTime) << " раза дороже малого";
}

/**
 * @brief Проверка пустого входа yaml-читателя
 *
 * @details Пустая подача с завершением обязана приниматься, а снятие
 *          события после неё обязано дать готовое событие
 *
 */
TEST(CodecYamlReader, EmptyFeedFinishYieldsEvent) {
	// Читатель текста документа YAML
	yaml::reader_t reader;
	// Подача пустого входа с завершением обязана пройти
	ASSERT_TRUE(reader.feed(nullptr, 0, true));
	// Снятие события после пустого завершения обязано дать готовое событие
	ASSERT_TRUE(reader.next());
	// Ошибка после пустого завершения обязана остаться неустановленной
	ASSERT_EQ(reader.error(), yaml::error_t::NONE);
}

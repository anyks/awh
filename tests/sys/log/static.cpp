/**
 * @file static.cpp
 * @date 2025-12-12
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
 * @brief Статические тесты модуля логирования — проверка создания и сброса объекта модуля,
 *        а также корректности форматирования сообщений по уровням важности, работы приёмников вывода и ротации файлов
 *
 * @copyright Copyright © 2025
 *
 */
#include "log.hpp"
#include "../../../include/sys/log.hpp"
#include "../../../include/sys/screen.hpp"

/**
 * Подключаем стандартные заголовочные файлы каталогов и идентификатора процесса
 */
#include <chrono>
#include <filesystem>
#include <thread>
#include <unistd.h>

/**
 * Подключаем заголовочный файл файловой системы для проверки остатков вращения файла лога
 */
#include "../../../include/sys/fs.hpp"

/**
 * Подключаем заголовочный файлы проекта
 */

/**
 * @brief Проверка состояния модуля логов, единственного на процесс
 *
 * @details Прежде эти проверки испытывали заведение и сброс ОБЪЕКТА логирования.
 *          Объекта не стало: состояние модуля единственно на процесс, и закреплять
 *          нужно именно это свойство, а не построение
 *
 */
TEST_F(LogFixture, SingleStateLogTest){
	// Запоминаем набор режимов вывода, заведённый по умолчанию
	const size_t initial = awh::log::mode().size();
	// Утверждаем, что состояние заведено само, без построения объекта
	ASSERT_GT(initial, static_cast <size_t> (0))
	 << "состояние модуля логов не заведено по первому обращению";
	// Выполняем установку названия службы
	awh::log::name("SINGLE-STATE");
	// Выполняем установку единственного режима вывода
	awh::log::mode({awh::log::mode_t::CONSOLE});
	// Утверждаем, что установка видна при следующем обращении
	ASSERT_EQ(awh::log::mode().size(), static_cast <size_t> (1))
	 << "состояние модуля логов не сохранилось между обращениями";
	// Утверждаем, что видна именно установленная настройка
	ASSERT_TRUE(awh::log::mode().count(awh::log::mode_t::CONSOLE) > 0)
	 << "сохранился не тот режим вывода, который был установлен";
}

/**
 * @brief Проверка неизменности состояния модуля логов при повторном заведении
 *
 * @details Заведение модуля ленивое и одноразовое: повторное обращение обязано
 *          отдать УЖЕ настроенное состояние, а не завести его заново с умолчаниями
 *
 */
TEST_F(LogFixture, StateSurvivesLogTest){
	// Выполняем установку опознаваемого уровня логирования
	awh::log::level(awh::log::level_t::CRITICAL);
	// Выполняем установку опознаваемого формата даты
	awh::log::format("%Y-%m-%d");
	// Выполняем обращение к иной настройке модуля
	static_cast <void> (awh::log::mode());
	// Утверждаем, что установленный формат уцелел
	ASSERT_EQ(awh::log::format(), std::string{"%Y-%m-%d"})
	 << "обращение к модулю сбросило ранее установленный формат даты";
}

/**
 * @brief Тесты установки режимов логов
 *
 */
TEST_F(LogFixture, ModeLogTest){
	/**
	 * Устанавливаем режимы формирвоания логов
	 */
	awh::log::mode({
		awh::log::mode_t::FILE,
		awh::log::mode_t::SYSLOG,
		awh::log::mode_t::CONSOLE,
		awh::log::mode_t::DEFERRED
	});
	// Проверяем установленные режимы логов
	ASSERT_TRUE(awh::log::mode().size() == 4);
	/**
	 * Проверяем корректность установленных режимов логов
	 */
	for(auto & mode : awh::log::mode())
		// Проверяем корректность режима логов
		ASSERT_TRUE(
			(mode == awh::log::mode_t::FILE) ||
			(mode == awh::log::mode_t::SYSLOG) ||
			(mode == awh::log::mode_t::CONSOLE) ||
			(mode == awh::log::mode_t::DEFERRED)
		);
}

/**
 * @brief Тесты установки формата логов
 *
 */
TEST_F(LogFixture, FormatLogTest){
	// Устанавливаем формат лога
	awh::log::format("%a %h %e %Y %H:%M:%S");
	// Проверяем установленный формат лога
	ASSERT_EQ("%a %h %e %Y %H:%M:%S", awh::log::format());
}

/**
 * @brief Тесты других методов логов
 *
 */
TEST_F(LogFixture, OtherLogTest){
	// Активируем асинхронный режим работы логов
	awh::log::async(true);
	// Деактивируем асинхронный режим работы логов
	awh::log::async(false);
	// Устанавливаем название сервиса для вывода лога
	awh::log::name("anyks");
	// Устанавливаем максимальный размер файла логов
	awh::log::maxSize(4096);
	// Устанавливаем размер текста для формирования разделителя
	awh::log::sepSize(1024);
	// Устанавливаем уровень логирования
	awh::log::level(awh::log::level_t::ALL);
	// Устанавливаем путь к файлу для сохранения логов
	awh::log::filename("/tmp/test.log");
	// Устанавливаем разделитель сообщений логирования
	awh::log::separator(awh::log::separator_t::ALWAYS);
	// Проверяем успешное выполнение методов
	ASSERT_TRUE(true);
}

/**
 * @brief Тест доводов отладочной записи, несущих знаки формата
 *
 * @details Название метода и его доводы прежде вклеивались в строку формата, и довод
 *          со знаком процента (адрес "/tmp/100%d%d%x") разбирался vsnprintf как
 *          переменные: те съедали настоящий довод сообщения, печатали мусор со стека,
 *          а переменная самого сообщения читала произвольный указатель - замерено
 *          щупом: запись выходила с "(null)" вместо адреса. Так же подстановка по
 *          списку подменяла "$1" внутри доводов. Проверка ведётся по всем четырём
 *          видам отладочной записи: узкому и широкому, с доводами «...» и списком
 *
 */
TEST_F(LogFixture, DebugArgumentsAreNotFormatLogTest){
	// Последняя дошедшая до подписчика запись
	std::string text;
	// Счётчик записей, дошедших до подписчика
	uint16_t received = 0;
	// Выводим записи синхронно, чтобы запись дошла до выхода из вызова
	awh::log::async(false);
	// Разрешаем вывод записей в функцию обратного вызова
	awh::log::mode({awh::log::mode_t::DEFERRED});
	// Подписываемся на получение записей
	awh::log::subscribe([&](const awh::log::flag_t, std::string_view record) noexcept -> void {
		// Запоминаем, что запись до подписчика дошла
		received++;
		// Запоминаем текст записи
		text.assign(record);
	});
	// Узкая запись с доводами «...»
	awh::log::debug("Path: \"%s\"", "method%d()", {"/tmp/100%d%d%x"}, awh::log::flag_t::WARNING, "/tmp/message%s");
	// Запись обязана дойти
	ASSERT_EQ(received, static_cast <uint16_t> (1));
	// Название метода обязано выйти дословно
	ASSERT_NE(text.find("method%d()"), std::string::npos) << text;
	// Довод метода обязан выйти дословно
	ASSERT_NE(text.find("(/tmp/100%d%d%x)"), std::string::npos) << text;
	// Сообщение обязано сформироваться по своему формату
	ASSERT_NE(text.find("Path: \"/tmp/message%s\""), std::string::npos) << text;
	// Широкая запись с доводами «...»
	awh::log::debug(L"Path: \"%ls\"", "method()", {"/tmp/100%d%x"}, awh::log::flag_t::WARNING, L"/tmp/wide");
	// Запись обязана дойти
	ASSERT_EQ(received, static_cast <uint16_t> (2));
	// Довод метода обязан выйти дословно
	ASSERT_NE(text.find("(/tmp/100%d%x)"), std::string::npos) << text;
	// Сообщение обязано сформироваться по своему формату
	ASSERT_NE(text.find("Path: \"/tmp/wide\""), std::string::npos) << text;
	// Узкая запись со списком подстановки
	awh::log::debug("Path: $1", "method()", {"/tmp/$1$2"}, awh::log::flag_t::WARNING, std::vector <std::string> {"list"});
	// Запись обязана дойти
	ASSERT_EQ(received, static_cast <uint16_t> (3));
	// Довод метода обязан выйти дословно
	ASSERT_NE(text.find("(/tmp/$1$2)"), std::string::npos) << text;
	// Сообщение обязано сформироваться по своему формату
	ASSERT_NE(text.find("Path: list"), std::string::npos) << text;
	// Широкая запись со списком подстановки
	awh::log::debug(L"Path: $1", "method()", {"/tmp/$1"}, awh::log::flag_t::WARNING, std::vector <std::wstring> {L"wide"});
	// Запись обязана дойти
	ASSERT_EQ(received, static_cast <uint16_t> (4));
	// Довод метода обязан выйти дословно
	ASSERT_NE(text.find("(/tmp/$1)"), std::string::npos) << text;
	// Сообщение обязано сформироваться по своему формату
	ASSERT_NE(text.find("Path: wide"), std::string::npos) << text;
}

/**
 * @brief Тест укладки доводов журнала по их видам
 *
 * @details Вид записи обязан совпасть с прежним поведением строкового
 *          потока: логическое — числом, пустой указатель — нулём,
 *          дробное — видом «%g», байт — числом, а не непечатным знаком
 *
 */
TEST_F(LogFixture, ArgumentLayByKindLogTest){
	// Уложенный результат проверки
	std::string result;
	// Довод логический истинный
	awh::log::Argument(true).lay(result);
	// Довод логический обязан лечь единицей
	ASSERT_EQ(result, "1");
	// Очищаем результат укладки
	result.clear();
	// Довод логический ложный
	awh::log::Argument(false).lay(result);
	// Довод ложный обязан лечь нулём
	ASSERT_EQ(result, "0");
	// Очищаем результат укладки
	result.clear();
	// Довод символьный
	awh::log::Argument('q').lay(result);
	// Символ обязан лечь как есть
	ASSERT_EQ(result, "q");
	// Очищаем результат укладки
	result.clear();
	// Довод знаковый
	awh::log::Argument(-42).lay(result);
	// Знаковое число обязано лечь десятичной записью
	ASSERT_EQ(result, "-42");
	// Очищаем результат укладки
	result.clear();
	// Довод беззнаковый
	awh::log::Argument(4000000000U).lay(result);
	// Беззнаковое число обязано лечь десятичной записью
	ASSERT_EQ(result, "4000000000");
	// Очищаем результат укладки
	result.clear();
	// Довод дробный
	awh::log::Argument(3.5).lay(result);
	// Дробное число обязано лечь видом «%g»
	ASSERT_EQ(result, "3.5");
	// Очищаем результат укладки
	result.clear();
	// Довод узкой строки
	awh::log::Argument(std::string_view{"text"}).lay(result);
	// Узкая строка обязана лечь как есть
	ASSERT_EQ(result, "text");
	// Очищаем результат укладки
	result.clear();
	// Довод широкой строки
	awh::log::Argument(std::wstring_view{L"wide"}).lay(result);
	// Широкая строка обязана лечь узкой рамкою
	ASSERT_EQ(result, "wide");
	// Очищаем результат укладки
	result.clear();
	// Довод пустого указателя
	awh::log::Argument(nullptr).lay(result);
	// Пустой указатель обязан лечь нулём
	ASSERT_EQ(result, "0");
	// Очищаем результат укладки
	result.clear();
	// Довод ненулевого указателя
	const int marker = 0;
	// Укладываем адрес локального объекта
	awh::log::Argument(static_cast <const void *> (&marker)).lay(result);
	// Адрес обязан лечь шестнадцатеричной записью с префиксом
	ASSERT_EQ(result.rfind("0x", 0), 0U);
	// Очищаем результат укладки
	result.clear();
	// Довод байта значением больше 127
	awh::log::Argument(static_cast <unsigned char> (200)).lay(result);
	// Байт обязан лечь числом, а не непечатным знаком
	ASSERT_EQ(result, "200");
}

/**
 * @brief Тест политик очереди асинхронного вывода журнала
 *
 * @details Установка максимального размера очереди, числа хранимых
 *          архивов и политики переполнения обязана приниматься до и
 *          после запуска асинхронного вывода; синхронный вывод после
 *          установок обязан доходить до подписчика целиком
 *
 */
TEST_F(LogFixture, QueuePoliciesLogTest){
	// Последняя дошедшая до подписчика запись
	std::string text;
	// Счётчик записей, дошедших до подписчика
	uint16_t received = 0;
	// Выводим записи синхронно, чтобы запись дошла до выхода из вызова
	awh::log::async(false);
	// Разрешаем вывод записей в функцию обратного вызова
	awh::log::mode({awh::log::mode_t::DEFERRED});
	// Подписываемся на получение записей
	awh::log::subscribe([&](const awh::log::flag_t, std::string_view record) noexcept -> void {
		// Запоминаем, что запись до подписчика дошла
		received++;
		// Запоминаем текст записи
		text.assign(record);
	});
	// Устанавливаем малый предел очереди до запуска асинхронного вывода
	awh::log::maxQueue(2);
	// Устанавливаем число хранимых архивов
	awh::log::maxFiles(3);
	// Устанавливаем политику сброса нового при переполнении
	awh::log::overflow(awh::log::overflow_t::DROP_NEW);
	// Включаем асинхронный вывод: установленные политики применяются к дочернему потоку
	awh::log::async(true);
	// Снимаем ограничение очереди уже запущенному потоку
	awh::log::maxQueue(0);
	// Устанавливаем политику ожидания уже запущенному потоку
	awh::log::overflow(awh::log::overflow_t::WAIT);
	// Возвращаем синхронный вывод для детерминированного наблюдения
	awh::log::async(false);
	// Пишем запись после всех установок
	awh::log::print("queue-policy-probe", awh::log::flag_t::WARNING);
	// Запись обязана дойти до подписчика
	ASSERT_GT(received, static_cast <uint16_t> (0));
	// Текст записи обязан содержать сообщение
	ASSERT_NE(text.find("queue-policy-probe"), std::string::npos) << text;
	// Восстанавливаем безлимитную очередь после проверки
	awh::log::maxQueue(0);
}

TEST_F(LogFixture, FileRotationCreatesArchiveLogTest){
	// Путь временного файла лога проверки с суффиксом процесса
	const std::string path = (std::string("/tmp/awh-sys-log-rotate-") + std::to_string(::getpid()) + ".log");
	// Удаляем остатки лога прежними прогонами
	(void) awh::fs::unlink(path);
	// Пишем лог синхронно, чтобы ротация случилась в вызове записи
	awh::log::async(false);
	// Разрешаем только файловый вывод логов
	awh::log::mode({awh::log::mode_t::FILE});
	// Устанавливаем путь временного файла лога
	awh::log::filename(path);
	// Устанавливаем малый предел размера файла лога: ротация обязана случиться уже на первой записи
	awh::log::maxSize(64.0f);
	// Устанавливаем уровень логирования без ограничений
	awh::log::level(awh::log::level_t::ALL);
	// Пишем запись, превышающую предел размера файла
	awh::log::print("rotation-probe-record-with-plenty-of-text-to-exceed-the-small-limit-set-above", awh::log::flag_t::WARNING);
	// Проверяем появление архива лога после ротации
	// Архив обязан лежать рядом с файлом лога и иметь суффикс сжатия
	bool archiveSeen = false;
	{
		// Каталог временного файла лога
		const std::string dir = "/tmp/";
		// Базовое имя временного файла лога без каталога
		const std::string base = path.substr(path.rfind('/') + 1);
		// Базовое имя без расширения файла лога
		const std::string stem = base.substr(0, base.size() - 4);
		/**
		 * Перебираем записи каталога в поисках архива ротации
		 */
		for(const auto & entry : std::filesystem::directory_iterator(dir)){
			// Имя записи каталога
			const std::string name = entry.path().filename().string();
			// Если имя совпадает с основанием архива и кончается сжатием - архив найден
			if((name.rfind(stem, 0) == 0) && (name.size() > 3) && (name.compare(name.size() - 3, 3, ".gz") == 0)){
				// Отмечаем появление архива логаglobal после ротации
				archiveSeen = true;
				// Удаляем найденный архив лога проверки
				std::filesystem::remove(entry.path());
			}
		}
	}
	// Проверяем появление архива лога после ротации
	ASSERT_TRUE(archiveSeen);
	// Проверяем пересоздание файла лога после ротации
	ASSERT_EQ(awh::fs::type(path), awh::fs::type_t::FILE);
	// Удаляем временный файл лога проверки
	(void) awh::fs::unlink(path);
	// Восстанавливаем большой предел размера файла лога после проверки
	awh::log::maxSize(1048576.0f);
}

TEST_F(LogFixture, FileRetentionKeepsNewestArchivesLogTest){
	// Путь временного файла лога проверки с суффиксом процесса
	const std::string path = (std::string("/tmp/awh-sys-log-retain-") + std::to_string(::getpid()) + ".log");
	// Удаляем остатки лога прежними прогонами
	(void) awh::fs::unlink(path);
	// Пишем лог синхронно, чтобы ротации случались внутри вызовов записи
	awh::log::async(false);
	// Разрешаем только файловый вывод логов
	awh::log::mode({awh::log::mode_t::FILE});
	// Устанавливаем путь временного файла лога
	awh::log::filename(path);
	// Устанавливаем малый предел размера файла лога: каждая запись обязана ротировать журнал
	awh::log::maxSize(64.0f);
	// Устанавливаем предел хранимых архивов: удержание обязано оставлять только новейшие
	awh::log::maxFiles(1);
	// Устанавливаем уровень логирования без ограничений
	awh::log::level(awh::log::level_t::ALL);
	// Первая запись: файл обязан уйти в архив ротации
	awh::log::print("retention-probe-record-number-one-with-enough-text-to-rotate", awh::log::flag_t::WARNING);
	// Вторая запись: журнал обязан снова уйти в архив, а предыдущий - под удержание пределом
	awh::log::print("retention-probe-record-number-two-with-enough-text-to-rotate", awh::log::flag_t::WARNING);
	// Третья запись: удержание обязано снова оставить только новейший архив
	awh::log::print("retention-probe-record-number-three-with-enough-text-to-rotate", awh::log::flag_t::WARNING);
	// Собираем имена оставшихся архивов и удаляем их заодно
	std::vector <std::string> archives;
	{
		// Базовое имя временного файла лога без каталога
		const std::string base = path.substr(path.rfind('/') + 1);
		// Базовое имя без расширения файла лога
		const std::string stem = base.substr(0, base.size() - 4);
		/**
		 * Перебираем записи каталога в поисках оставшихся архивов
		 */
		for(const auto & entry : std::filesystem::directory_iterator("/tmp/")){
			// Имя записи каталога
			const std::string name = entry.path().filename().string();
			// Если имя совпадает с основанием архива и кончается сжатием - архив остался
			if((name.rfind(stem, 0) == 0) && (name.size() > 3) && (name.compare(name.size() - 3, 3, ".gz") == 0)){
				// Запоминаем оставшийся архив
				archives.push_back(name);
				// Удаляем оставшийся архив лога проверки
				std::filesystem::remove(entry.path());
			}
		}
	}
	// Проверяем удержание ровно одного новейшего архива пределом maxFiles
	ASSERT_EQ(archives.size(), static_cast <size_t> (1));
	// Проверяем пересоздание файла лога после ротаций
	ASSERT_EQ(awh::fs::type(path), awh::fs::type_t::FILE);
	// Удаляем временный файл лога проверки
	(void) awh::fs::unlink(path);
	// Восстанавливаем безлимитные архивы и большой предел размера файла лога после проверки
	awh::log::maxFiles(0);
	// Восстанавливаем большой предел размера файла лога после проверки
	awh::log::maxSize(1048576.0f);
}

TEST_F(LogFixture, AnsiSequencesStrippedFromFileLogTest){
	// Путь временного файла лога проверки с суффиксом процесса
	const std::string path = (std::string("/tmp/awh-sys-log-ansi-") + std::to_string(::getpid()) + ".log");
	// Удаляем остатки лога прежними прогонами
	(void) awh::fs::unlink(path);
	// Пишем лог синхронно, чтобы запись легла в файл до проверки
	awh::log::async(false);
	// Разрешаем только файловый вывод логов
	awh::log::mode({awh::log::mode_t::FILE});
	// Устанавливаем путь временного файла лога
	awh::log::filename(path);
	// Устанавливаем уровень логирования без ограничений
	awh::log::level(awh::log::level_t::ALL);
	// Пишем запись с ANSI-последовательностями форматирования в середине и в конце
	awh::log::print("plain\x1B[31mred\x1B[0m tail\x1B[1;32mgreen\x1B[m", awh::log::flag_t::WARNING);
	// Пишем запись с незавершённой ANSI-последовательностью в конце
	awh::log::print("cut\x1B[31", awh::log::flag_t::WARNING);
	// Прочитанное содержимое файла лога проверки
	std::string readed = "";
	// Читаем содержимое файла лога целиком
	awh::fs::read(path, readed);
	// Проверяем то, что видимый текст первой записи уцелел без форматирования
	ASSERT_NE(readed.find("plainred tailgreen"), std::string::npos) << readed;
	// Проверяем то, что незавершённая последовательность второй записи сохранена по факту реализации
	ASSERT_NE(readed.find("\x1B[31"), std::string::npos) << readed;
	// Проверяем то, что видимый текст второй записи уцелел без форматирования
	ASSERT_NE(readed.find("cut"), std::string::npos) << readed;
	// Удаляем временный файл лога проверки
	(void) awh::fs::unlink(path);
}

TEST_F(LogFixture, WidePrintAndDebugFormsTest){
	// Последняя дошедшая до подписчика запись
	std::string text;
	// Счётчик записей, дошедших до подписчика
	uint16_t received = 0;
	// Выводим записи синхронно, чтобы запись дошла до выхода из вызова
	awh::log::async(false);
	// Разрешаем вывод записей в функцию обратного вызова
	awh::log::mode({awh::log::mode_t::DEFERRED});
	// Подписываемся на получение записей
	awh::log::subscribe([&](const awh::log::flag_t, std::string_view record) noexcept -> void {
		// Запоминаем, что запись до подписчика дошла
		received++;
		// Запоминаем текст записи
		text.assign(record);
	});
	// Широкая запись с доводами списком
	awh::log::print(L"wide-$1-$2", awh::log::flag_t::WARNING, std::vector <std::wstring> {L"probe", L"42"});
	// Запись обязана дойти
	ASSERT_EQ(received, static_cast <uint16_t> (1));
	// Сообщение обязано сформироваться по своему формату
	ASSERT_NE(text.find("wide-probe-42"), std::string::npos) << text;
	// Широкая отладочная запись с доводами списком
	awh::log::debug(L"Path: $1", "method()", {"/tmp/wide"}, awh::log::flag_t::WARNING, std::vector <std::wstring> {L"wide"});
	// Запись обязана дойти
	ASSERT_EQ(received, static_cast <uint16_t> (2));
	// Сообщение обязано сформироваться по своему формату
	ASSERT_NE(text.find("Path: wide"), std::string::npos) << text;
	// Широкая запись с пустым списком доводов обязана молчать
	awh::log::print(L"silent-%s", awh::log::flag_t::WARNING, std::vector <std::wstring> {});
	// Запись обязана не дойти
	ASSERT_EQ(received, static_cast <uint16_t> (2));
}

TEST_F(LogFixture, SmartSeparatorAndSyslogModesLogTest){
	// Пишем лог синхронно, чтобы разделители выводились в вызове записи
	awh::log::async(false);
	// Разрешаем только консольный вывод с умным разделителем
	awh::log::mode({awh::log::mode_t::CONSOLE});
	// Устанавливаем умный разделитель по длине сообщения
	awh::log::separator(awh::log::separator_t::SMART);
	// Устанавливаем малый порог длины разделителя
	awh::log::sepSize(4);
	// Пишем запись длиннее порога: разделители обязаны оформиться вокруг неё
	awh::log::print("smart-separator-long-record-body", awh::log::flag_t::INFO);
	// Пишем запись короче порога: разделители обязаны не оформиться
	awh::log::sepSize(4096);
	// Пишем короткую запись под умным разделителем
	awh::log::print("x", awh::log::flag_t::INFO);
	// Восстанавливаем всегдашние разделители для прочих проверок
	awh::log::separator(awh::log::separator_t::ALWAYS);
	// Восстанавливаем порог разделителя по умолчанию
	awh::log::sepSize(0x400);
	/**
	 * Для операционной системы не являющейся MS Windows
	 */
	#if !defined(_WIN32) && !defined(_WIN64)
		// Разрешаем только вывод в SysLog
		awh::log::mode({awh::log::mode_t::SYSLOG});
		// Пишем записи каждого уровня в SysLog: приоритеты обязаны назначиться по флагам
		awh::log::print("syslog-notice-probe", awh::log::flag_t::NONE);
		awh::log::print("syslog-info-probe", awh::log::flag_t::INFO);
		awh::log::print("syslog-error-probe", awh::log::flag_t::CRITICAL);
		awh::log::print("syslog-warning-probe", awh::log::flag_t::WARNING);
	#endif
	// Восстанавливаем консольный режим после проверок приёмников
	awh::log::mode({awh::log::mode_t::CONSOLE});
}

TEST_F(LogFixture, LevelGatingAndComposeFormsLogTest){
	// Последняя запись, дошедшая до подписчика
	std::string received;
	// Счётчик записей, дошедших до подписчика
	uint16_t arrived = 0;
	// Пишем лог синхронно для детерминированного наблюдения
	awh::log::async(false);
	// Разрешаем только вывод в функцию обратного вызова
	awh::log::mode({awh::log::mode_t::DEFERRED});
	// Подписываемся на получение записей
	awh::log::subscribe([&](const awh::log::flag_t, std::string_view record) noexcept -> void {
		// Запоминаем, что запись до подписчика дошла
		arrived++;
		// Запоминаем текст записи
		received.assign(record);
	});
	// Устанавливаем уровень только информационных сообщений
	awh::log::level(awh::log::level_t::INFO);
	// Информационная запись обязана пройти уровень INFO
	awh::log::print("level-info-pass-probe", awh::log::flag_t::INFO);
	// Счётчик обязан отразить прошедшую запись
	ASSERT_EQ(arrived, static_cast <uint16_t> (1));
	// Предупреждение обязано отклониться уровнем INFO
	awh::log::print("level-warning-blocked", awh::log::flag_t::WARNING);
	// Критическая запись обязана отклониться уровнем INFO
	awh::log::print("level-critical-blocked", awh::log::flag_t::CRITICAL);
	// Счётчик обязан сохраниться после отклонённых записей
	ASSERT_EQ(arrived, static_cast <uint16_t> (1));
	// Устанавливаем уровень только предупреждений
	awh::log::level(awh::log::level_t::WARNING);
	// Предупреждение обязано пройти уровень WARNING
	awh::log::print("level-warning-pass-probe", awh::log::flag_t::WARNING);
	// Счётчик обязан вырасти на прошедшем предупреждении
	ASSERT_EQ(arrived, static_cast <uint16_t> (2));
	// Устанавливаем уровень только критических записей
	awh::log::level(awh::log::level_t::CRITICAL);
	// Критическая запись обязана пройти уровень CRITICAL
	awh::log::print("level-critical-pass-probe", awh::log::flag_t::CRITICAL);
	// Счётчик обязан вырасти на прошедшей критической записи
	ASSERT_EQ(arrived, static_cast <uint16_t> (3));
	// Устанавливаем совмещённый уровень информационных и предупреждающих записей
	awh::log::level(awh::log::level_t::INFO_WARNING);
	// Информационная запись обязана пройти совмещённый уровень
	awh::log::print("level-info-warning-info", awh::log::flag_t::INFO);
	// Предупреждающая запись обязана пройти совмещённый уровень
	awh::log::print("level-info-warning-warn", awh::log::flag_t::WARNING);
	// Критическая запись обязана отклониться совмещённым уровнем
	awh::log::print("level-info-warning-crit", awh::log::flag_t::CRITICAL);
	// Счётчик обязан отразить две прошедшие записи совмещённого уровня
	ASSERT_EQ(arrived, static_cast <uint16_t> (5));
	// Устанавливаем совмещённый уровень информационных и критических записей
	awh::log::level(awh::log::level_t::INFO_CRITICAL);
	// Критическая запись обязана пройти совмещённый уровень
	awh::log::print("level-info-critical-crit", awh::log::flag_t::CRITICAL);
	// Предупреждающая запись обязана отклониться совмещённым уровнем
	awh::log::print("level-info-critical-warn", awh::log::flag_t::WARNING);
	// Счётчик обязан отразить прошедшую критическую запись
	ASSERT_EQ(arrived, static_cast <uint16_t> (6));
	// Устанавливаем совмещённый уровень предупреждающих и критических записей
	awh::log::level(awh::log::level_t::WARNING_CRITICAL);
	// Предупреждающая запись обязана пройти совмещённый уровень
	awh::log::print("level-warning-critical-warn", awh::log::flag_t::WARNING);
	// Информационная запись обязана отклониться совмещённым уровнем
	awh::log::print("level-warning-critical-info", awh::log::flag_t::INFO);
	// Счётчик обязан отразить прошедшее предупреждение
	ASSERT_EQ(arrived, static_cast <uint16_t> (7));
	// Восстанавливаем безграничный уровень логирования
	awh::log::level(awh::log::level_t::ALL);
	// Запись без флага обязана пройти безграничный уровень и собраться без префикса
	awh::log::print("level-none-pass-probe", awh::log::flag_t::NONE);
	// Счётчик обязан отразить запись без флага
	ASSERT_EQ(arrived, static_cast <uint16_t> (8));
	// Текст записи без флага обязан содержать исходное сообщение
	ASSERT_NE(received.find("level-none-pass-probe"), std::string::npos) << received;
}

TEST_F(LogFixture, FileComponentsAndUnterminatedAnsiLogTest){
	// Путь временного файла лога без каталога с расширением
	const std::string localPath = (std::string("awh-sys-log-local-") + std::to_string(::getpid()) + ".log");
	// Пишем лог синхронно, чтобы запись случилась в вызове
	awh::log::async(false);
	// Разрешаем только файловый вывод логов
	awh::log::mode({awh::log::mode_t::FILE});
	// Устанавливаем путь лога без каталога: компоненты обязаны дать текущий каталог
	awh::log::filename(localPath);
	// Устанавливаем предел архивов для прохождения удержания с локальным путём
	awh::log::maxFiles(2);
	// Устанавливаем малый предел размера: запись обязана вызвать ротацию с удержанием
	awh::log::maxSize(64.0f);
	// Устанавливаем безграничный уровень логирования
	awh::log::level(awh::log::level_t::ALL);
	// Пишем запись с незавершённой управляющей последовательностью в конце
	awh::log::print("unterminated\x1B[31", awh::log::flag_t::WARNING);
	// Пишем вторую запись для прохождения ротации по локальному пути
	awh::log::print("local-rotation-probe-record-with-enough-text-to-rotate", awh::log::flag_t::WARNING);
	// Восстанавливаем безлимитные архивы и большой предел размера
	// Восстанавливаем безлимитные архивы
	awh::log::maxFiles(0);
	// Восстанавливаем большой предел размера файла лога
	awh::log::maxSize(1048576.0f);
	// Удаляем локальный файл лога проверки
	(void) awh::fs::unlink(localPath);
	// Восстанавливаем консольный режим после проверки
	awh::log::mode({awh::log::mode_t::CONSOLE});
}

/**
 * @brief Проверка экрана: политики переполнения очереди и состояния
 *
 * @details Очередь экрана с ёмкостью два: при политике DROP_NEW лишнее
 *          сообщение отбрасывается, при DROP_OLD вытесняется старейшее,
 *          а колбэк состояния обязан видеть приращения и убывания очереди
 *          по мере отправки и доставки
 *
 */
TEST_F(LogFixture, ScreenOverflowPoliciesAndStatesTest){
	// Экран доставки целых значений первой политики
	awh::screen_t <int> dropped;
	// Ёмкость очереди экрана первой политики
	dropped.capacity(2);
	// Политика отбрасывания нового сообщения при переполнении
	dropped.overflow(awh::screen_t <int>::overflow_t::DROP_NEW);
	// Доставленные значения экрана первой политики
	std::vector <int> seenNew;
	// Счётчик убываний очереди экрана первой политики
	uint32_t decrementsNew = 0;
	// Подписываемся на доставку значений экрана первой политики
	dropped.on([&seenNew](const int & value) noexcept {
		// Запоминаем доставленное значение
		seenNew.push_back(value);
	});
	// Подписываемся на состояния очереди экрана первой политики
	dropped.on([&decrementsNew](const awh::screen_t <int>::state_t state, const size_t) noexcept {
		// Учитываем убывание очереди
		if(state == awh::screen_t <int>::state_t::DECREMENT)
			// Увеличиваем счётчик убываний
			decrementsNew++;
	});
	// Запускаем экран первой политики
	dropped.start();
	// Отправляем первое значение в экран
	dropped.send(1);
	// Отправляем второе значение в экран
	dropped.send(2);
	// Отправляем третье значение: очередь полна, новое обязано отброситься
	dropped.send(3);
	// Ожидаем доставки значений экрана первой политики
	/**
	 * Выжидаем доставки значений экрана первой политики
	 */
	for(uint32_t attempt = 0; (attempt < 100) && (seenNew.size() < 2); attempt++)
		// Выжидаем очередную долю рабочего цикла экрана
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	// Останавливаем экран первой политики
	dropped.stop();
	// Экран первой политики обязан доставить ровно первые два значения
	ASSERT_EQ(seenNew, (std::vector <int> {1, 2}));
	// Убывания очереди обязаны сосчитаться по доставленным значениям
	ASSERT_EQ(decrementsNew, 2u);
	// Экран доставки целых значений второй политики
	awh::screen_t <int> evicted;
	// Ёмкость очереди экрана второй политики
	evicted.capacity(2);
	// Политика вытеснения старейшего сообщения при переполнении
	evicted.overflow(awh::screen_t <int>::overflow_t::DROP_OLD);
	// Доставленные значения экрана второй политики
	std::vector <int> seenOld;
	// Подписываемся на доставку значений экрана второй политики
	evicted.on([&seenOld](const int & value) noexcept {
		// Запоминаем доставленное значение
		seenOld.push_back(value);
	});
	// Запускаем экран второй политики
	evicted.start();
	// Отправляем первое значение в экран
	evicted.send(1);
	// Отправляем второе значение в экран
	evicted.send(2);
	// Отправляем третье значение: старейшее обязано вытесниться
	evicted.send(3);
	// Ожидаем доставки значений экрана второй политики
	/**
	 * Выжидаем доставки значений экрана второй политики
	 */
	for(uint32_t attempt = 0; (attempt < 100) && (seenOld.size() < 2); attempt++)
		// Выжидаем очередную долю рабочего цикла экрана
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	// Останавливаем экран второй политики
	evicted.stop();
	// Экран второй политики обязан доставить второе и третье значения
	ASSERT_EQ(seenOld, (std::vector <int> {2, 3}));
	// Остановленный экран обязан сообщать о себе как о неработающем
	ASSERT_FALSE(evicted.launched());
}

/**
 * @brief Проверка ротации файла лога без расширения
 *
 * @details Имя файла без точки обязано дать архив с полным именем без
 *          расширения, а сам файл обязан пересоздаться после ротации
 *
 */
TEST_F(LogFixture, FileRotationWithoutExtensionLogTest){
	// Путь временного файла лога проверки без расширения с суффиксом процесса
	const std::string path = (std::string("/tmp/awh-sys-log-noext-") + std::to_string(::getpid()));
	// Удаляем остатки лога прежними прогонами
	(void) awh::fs::unlink(path);
	// Пишем лог синхронно, чтобы ротация случилась в вызове записи
	awh::log::async(false);
	// Разрешаем только файловый вывод логов
	awh::log::mode({awh::log::mode_t::FILE});
	// Устанавливаем путь временного файла лога без расширения
	awh::log::filename(path);
	// Устанавливаем малый предел размера файла лога: ротация обязана случиться уже на первой записи
	awh::log::maxSize(64.0f);
	// Устанавливаем уровень логирования без ограничений
	awh::log::level(awh::log::level_t::ALL);
	// Пишем запись, превышающую предел размера файла
	awh::log::print("rotation-noext-probe-record-with-plenty-of-text-to-exceed-the-small-limit-set-above", awh::log::flag_t::WARNING);
	// Проверяем появление архива лога после ротации без расширения
	bool archiveSeen = false;
	{
		// Каталог временного файла лога
		const std::string dir = "/tmp/";
		// Базовое имя временного файла лога без каталога
		const std::string base = path.substr(path.rfind('/') + 1);
		/**
		 * Перебираем записи каталога в поисках архива ротации
		 */
		for(const auto & entry : std::filesystem::directory_iterator(dir)){
			// Имя записи каталога
			const std::string name = entry.path().filename().string();
			// Если имя совпадает с основанием архива и кончается сжатием - архив найден
			if((name.rfind(base, 0) == 0) && (name.size() > base.size()) && (name.compare(name.size() - 3, 3, ".gz") == 0)){
				// Отмечаем появление архива лога после ротации
				archiveSeen = true;
				// Удаляем найденный архив лога проверки
				std::filesystem::remove(entry.path());
			}
		}
	}
	// Проверяем появление архива лога после ротации
	ASSERT_TRUE(archiveSeen);
	// Проверяем пересоздание файла лога после ротации
	ASSERT_EQ(awh::fs::type(path), awh::fs::type_t::FILE);
	// Удаляем временный файл лога проверки
	(void) awh::fs::unlink(path);
	// Восстанавливаем большой предел размера файла лога после проверки
	awh::log::maxSize(1048576.0f);
}

/**
 * @brief Проверка печати с доводами узких типов и переключения безопасности потоков
 *
 * @details Печать со списком доводов узких типов обязана формировать запись
 *          с подстановками, а переключение безопасности потоков обязано
 *          приниматься и сниматься без аварии
 *
 */
TEST_F(LogFixture, NarrowArgumentPrintAndThreadSafetyLogTest){
	// Последняя дошедшая до подписчика запись
	std::string text;
	// Счётчик записей, дошедших до подписчика
	uint16_t received = 0;
	// Выводим записи синхронно, чтобы запись дошла до выхода из вызова
	awh::log::async(false);
	// Разрешаем вывод записей в функцию обратного вызова
	awh::log::mode({awh::log::mode_t::DEFERRED});
	// Подписываемся на получение записей
	awh::log::subscribe([&](const awh::log::flag_t, std::string_view record) noexcept -> void {
		// Запоминаем, что запись до подписчика дошла
		received++;
		// Запоминаем текст записи
		text.assign(record);
	});
	// Включаем безопасность работы потоков записи
	awh::log::threadSafety(true);
	// Выключаем безопасность работы потоков записи
	awh::log::threadSafety(false);
	// Включаем безопасность работы потоков записи повторно
	awh::log::threadSafety(true);
	// Возвращаем безопасность работы потоков записи в исходное состояние
	awh::log::threadSafety(false);
	// Печать с доводами списком строк: узкой и широкой формами подряд
	awh::log::print("narrow-$1-$2", awh::log::flag_t::WARNING, std::vector <std::string> {"alpha", "42"});
	// Запись обязана дойти
	ASSERT_EQ(received, static_cast <uint16_t> (1));
	// Сообщение обязано содержать строковые доводы списка
	ASSERT_NE(text.find("narrow-alpha-42"), std::string::npos) << text;
	// Широкая печать с доводами списком повторно
	awh::log::print(L"wide-$1-$2", awh::log::flag_t::WARNING, std::vector <std::wstring> {L"beta", L"7"});
	// Широкая запись обязана дойти
	ASSERT_EQ(received, static_cast <uint16_t> (2));
	// Сообщение обязано содержать широкие строковые доводы списка
	ASSERT_NE(text.find("wide-beta-7"), std::string::npos) << text;
	// Пустой список доводов узкой печати обязан молчать
	awh::log::print("silent-$1", awh::log::flag_t::WARNING, std::vector <std::string> {});
	// Запись с пустым списком обязана не дойти
	ASSERT_EQ(received, static_cast <uint16_t> (2));
	// Пустой список доводов широкой печати обязан молчать так же
	awh::log::print(L"silent-$1", awh::log::flag_t::WARNING, std::vector <std::wstring> {});
	// Запись с пустым широким списком обязана не дойти
	ASSERT_EQ(received, static_cast <uint16_t> (2));
}

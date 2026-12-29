/**
 * @file container.cpp
 * @date 2026-08-23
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
 * @brief Пример работы с контейнером ABC — сборка контейнера из записей, потоковое
 *        снятие его кадров и выборка отдельной записи по номеру без чтения соседей
 *
 * @details Контейнер есть то, чего у текстовых кодеков нет вовсе: заголовок опознания,
 *          тело из сжатых кадров, оглавление и подпись. Записи в него вносятся потоком,
 *          а достаются либо потоком же, либо поштучно - по номеру, читая ровно тот
 *          кусок, где запись лежит
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартные модули
 */
#include <iostream>

/**
 * Подключаем заголовочные файлы проекта
 */
#include "../../../include/sys/fmk.hpp"
#include "../../../include/codec/abc/abc.hpp"

/**
 * @brief Пространство имён образца
 *
 */
namespace {
	/**
	 * @brief Функция сборки одной записи контейнера
	 *
	 * @param number номер собираемой записи
	 * @param text   содержимое собираемой записи
	 * @return       собранная бинарная запись
	 *
	 */
	std::vector <uint8_t> record(const uint64_t number, const std::string & text) noexcept {
		// Объект сборки бинарной записи
		awh::codec::abc::writer_t writer;
		// Выполняем сборку записи из двух полей
		if(writer.mapBegin(static_cast <uint64_t> (2)) &&
		   writer.text("number") && writer.number(number) &&
		   writer.text("text") && writer.text(text) &&
		   writer.mapEnd())
			// Выводим собранную запись
			return writer.record();
		// Выводим пустую запись: сборка отказала
		return std::vector <uint8_t> ();
	}
}

/**
 * Используем стандартное пространство имён
 */
using namespace std;

/**
 * Подписываемся на пространство имён контейнеров данных
 */
using namespace awh::codec;

/**
 * @brief Функция запуска приложения
 *
 * @param argc длина массива параметров
 * @param argv массив параметров
 * @return     код выхода из приложения
 *
 */
int main(int argc, char * argv[]) noexcept {
	/**
	 * Выполняем заведение модуля ядра первым делом
	 *
	 * @note Заведение захватывает выдачу памяти процесса и обязано идти
	 *       ДО всякой выдачи и ДО порождения потоков
	 *
	 */
	awh::fmk::initialize();
	// Не используем параметры приложения
	(void) argc;
	// Не используем сам массив параметров приложения
	(void) argv;
	// Сборщик контейнера
	abc::assembler_t assembler;
	// Количество вносимых записей
	const uint64_t count = 5;
	/**
	 * Выполняем внесение записей в собираемый контейнер
	 */
	for(uint64_t i = 0; i < count; i++){
		// Выполняем сборку очередной записи
		const vector <uint8_t> item = ::record(i, "record number " + to_string(i));
		/**
		 * Выполняем внесение очередной записи в собираемый контейнер
		 *
		 * @note Вид груза объявляется при внесении: он ведёт выбор способа сжатия
		 *       кадра, а не хранится украшением
		 *
		 */
		if(!assembler.append(item.data(), item.size(), abc::payload_t::TEXT)){
			// Выводим сообщение об отказе внесения записи
			cout << "Failed to add record: " << abc::message(assembler.error()) << endl;
			// Выходим из приложения
			return EXIT_FAILURE;
		}
	}
	// Буфер собранного контейнера
	vector <uint8_t> buffer;
	/**
	 * Выполняем завершение сборки контейнера
	 *
	 * @note Завершение дописывает оглавление и подпись: без него контейнер несёт лишь
	 *       тело, и выборка по номеру работать не будет вовсе
	 *
	 */
	if(!assembler.complete(buffer)){
		// Выводим сообщение об отказе завершения сборки
		cout << "Failed to finish building: " << abc::message(assembler.error()) << endl;
		// Выходим из приложения
		return EXIT_FAILURE;
	}
	// Выводим размер собранного контейнера
	cout << "Container assembled: " << buffer.size() << " oct., records " << count << endl;
	/**
	 * Выполняем опознание собранного контейнера
	 *
	 * @note Опознание идёт по заголовку и тела не читает вовсе: им отличают наш
	 *       контейнер от чужого файла прежде, чем браться за содержимое
	 *
	 */
	cout << "Recognized as ABC container: "
	     << (abc::probe(buffer.data(), buffer.size()) ? "yes" : "no") << endl;
	// Сниматель контейнера
	abc::loader_t loader;
	// Выполняем подачу собранного контейнера снимателю
	if(!loader.feed(buffer.data(), buffer.size())){
		// Выводим сообщение об отказе подачи контейнера
		cout << "Failed to supply container: " << abc::message(loader.error()) << endl;
		// Выходим из приложения
		return EXIT_FAILURE;
	}
	// Выводим заголовок потокового снятия кадров
	cout << endl << "Streaming frame extraction:" << endl;
	// Количество снятых кадров контейнера
	size_t frames = 0;
	// Общий размер снятого содержимого
	size_t taken = 0;
	// Буфер содержимого очередного кадра
	vector <uint8_t> payload;
	/**
	 * Приметы снятого кадра
	 *
	 * @note Кадр выдаётся вместе со своими приметами: способом сжатия, длиною до и
	 *       после сжатия и номером. Знать их полезно и потребителю - по ним видно,
	 *       сжался ли груз вообще
	 *
	 */
	abc::chunk_t chunk;
	/**
	 * Снимаем кадры контейнера один за другим
	 */
	while(loader.next(payload, chunk)){
		// Выполняем учёт снятого кадра
		frames++;
		// Выполняем учёт снятого содержимого
		taken += payload.size();
	}
	// Выводим количество снятых кадров и размер содержимого
	cout << "  frames extracted: " << frames << ", content: " << taken << " octets" << endl;
	// Выводим количество записей, объявленное заголовком контейнера
	cout << "  records by header: " << loader.header().records << endl;
	// Выводим длину тела контейнера, объявленную заголовком
	cout << "  body length: " << loader.header().length << " octets" << endl;
	/**
	 * Выполняем выборку записи по номеру
	 *
	 * @details Выборщик читает контейнер отданной ему работой чтения, а не держит его
	 *          в памяти целиком: оглавление даёт смещение кадра, где запись лежит, и
	 *          читается ровно этот кадр. Тем контейнер и годен файлу на диске, какой в
	 *          память не помещается вовсе
	 *
	 */
	cout << endl << "Selecting records by number:" << endl;
	// Выборщик записей контейнера
	abc::fetcher_t fetcher;
	/**
	 * Выполняем открытие контейнера отданной работой чтения
	 *
	 * @note Работа чтения здесь берёт октеты из памяти, а в приложении брала бы их
	 *       из файла: выборщику всё равно, откуда они приходят
	 *
	 */
	if(!fetcher.open([&buffer](const uint64_t offset, const size_t size, vector <uint8_t> & result) noexcept -> bool {
		// Если затребованный отрезок за пределы контейнера не выходит
		if((offset + static_cast <uint64_t> (size)) <= static_cast <uint64_t> (buffer.size())){
			// Выполняем выдачу затребованных октетов контейнера
			result.assign(buffer.begin() + static_cast <ptrdiff_t> (offset),
			              buffer.begin() + static_cast <ptrdiff_t> (offset + size));
			// Выводим признак успешного чтения
			return true;
		}
		// Выводим признак отказа чтения
		return false;
	})){
		// Выводим сообщение об отказе открытия контейнера
		cout << "Failed to open container: " << abc::message(fetcher.error()) << endl;
		// Выходим из приложения
		return EXIT_FAILURE;
	}
	// Выводим количество записей открытого контейнера
	cout << "  records in directory: " << fetcher.records() << endl;
	/**
	 * Выполняем выборку записей вразнобой, от конца к началу
	 *
	 * @note Порядок здесь обратный намеренно: выборка по порядку прошла бы и при
	 *       простом чтении подряд, а обратная показывает, что оглавление и вправду
	 *       даёт доступ по номеру
	 *
	 */
	for(uint64_t i = fetcher.records(); i > 0; i--){
		// Буфер выбранной записи контейнера
		vector <uint8_t> item;
		// Выполняем выборку очередной записи контейнера по номеру
		if(!fetcher.record(i - 1, item)){
			// Выводим сообщение об отказе выборки записи
			cout << "  record selection " << (i - 1) << " failed: "
			     << abc::message(fetcher.error()) << endl;
			// Выходим из приложения
			return EXIT_FAILURE;
		}
		// Объект дерева документа выбранной записи
		abc::document_t document;
		// Выполняем разбор выбранной записи в дерево документа
		if(document.parse(item.data(), item.size()))
			// Выводим содержимое выбранной записи
			cout << "  record " << (i - 1) << ": "
			     << string(document.root().get("text").data()) << endl;
	}
	// Выходим из приложения
	return EXIT_SUCCESS;
}

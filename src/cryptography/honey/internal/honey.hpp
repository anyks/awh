/**
 * @file honey.hpp
 * @date 2026-12-04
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
 * @brief Внутренний заголовочный файл модуля honey-контейнера — постоянные модели и объявления
 *        функций, которые обслуживают сразу несколько единиц трансляции модуля
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Экранируем повторную инициализацию модуля
 */
#pragma once

/**
 * Стандартные заголовочные файлы
 */
#include <string>
#include <vector>
#include <cstdint>
#include <cstddef>
#include <string_view>

/**
 * Подключаем заголовочный файл A-NTS
 */
#include <nts/sys/global.hpp>

/**
 * Подключаем заголовочный файл проекта
 */
#include "../../../../include/cryptography/honey.hpp"

/**
 * @brief Основное пространство имён
 *
 */
namespace awh {
	/**
	 * @brief Пространство имён модуля honey-контейнера
	 *
	 */
	namespace honey {
		/**
		 * @brief Число узлов битового дерева одного контекста
		 *
		 * @details Символ разбирается на восемь битов от старшего к младшему, и каждый бит
		 *          выбирает одну из двух ветвей дерева. Восемь шагов по дереву дают 255 узлов.
		 *
		 */
		static constexpr size_t NODES = 0xFF;
		/**
		 * @brief Число контекстов модели
		 *
		 * @details Контекст есть последние три символа, свёрнутые в индекс. Число контекстов
		 *          ограничено затем, чтобы вся таблица вероятностей помещалась в открытый заголовок
		 *          контейнера и не раздувала его, и чтобы таблица целиком лежала в кэше первого
		 *          уровня: иначе время декодера начинает зависеть от того, какие узлы он читает.
		 *
		 */
		static constexpr size_t CONTEXTS = 0x40;
		/**
		 * @brief Размер таблицы квантованной статистики модели
		 *
		 */
		static constexpr size_t TABLE = (NODES * CONTEXTS);

		/**
		 * @brief Число режимов модели профиля TEXT
		 *
		 * @details Режим есть состояние автомата UTF-8, а для состояния лида ещё и остаток длины
		 *          груза: одиннадцать состояний автомата и три хвостовых режима лида. Каждый режим
		 *          держит свой набор допустимых октетов, поэтому статистика режимов не смешивается.
		 *
		 */
		static constexpr size_t MODES = 0x0E;
		/**
		 * @brief Число корзин истории одного режима профиля TEXT
		 *
		 * @details История есть последние три октета, свёрнутые в индекс. Число корзин выбрано
		 *          вместе с числом режимов так, чтобы вся таблица профиля TEXT оставалась в кэше
		 *          первого уровня: иначе время декодера начинает зависеть от содержимого семени.
		 *
		 */
		static constexpr size_t BUCKETS = 0x08;
		/**
		 * @brief Размер таблицы квантованной статистики модели профиля TEXT
		 *
		 */
		static constexpr size_t TABLE_TEXT = (MODES * BUCKETS * NODES);

		/**
		 * @brief Нижний предел вероятности нулевого бита
		 *
		 * @details Предел держит нулевую ветвь достижимой при любом наполнении таблицы:
		 *          вероятность никогда не падает до нуля, поэтому ни один символ не выпадает.
		 *          Шкала вероятности шестнадцатиразрядная: чем она мельче, тем меньше массы
		 *          уходит на ветви, которых корпус не видел, и тем ближе вывод декодера к корпусу.
		 *
		 */
		static constexpr int32_t MINIMUM = 0x01;
		/**
		 * @brief Верхний предел вероятности нулевого бита
		 *
		 * @details Предел держит единичную ветвь достижимой при любом наполнении таблицы
		 *
		 */
		static constexpr int32_t MAXIMUM = 0xFFFE;
		/**
		 * @brief Вероятность нулевого бита узла, который корпус не посещал
		 *
		 */
		static constexpr uint16_t INITIAL = 0x8000;
		/**
		 * @brief Размер автоматически создаваемого корпуса обманки
		 *
		 * @details Корпус создаётся тогда, когда пользователь не указал ни файла, ни каталога.
		 *          Размер его постоянен, а наполнение воспроизводимо: привязка модели к корпусу
		 *          обязана совпадать на любой машине. Размер равен пределу корпуса и предельному
		 *          размеру контейнера: статистика обманки набирается на том же объёме, который
		 *          потом кодируется, а окна различителя в таком корпусе не перекрываются.
		 *
		 */
		static constexpr size_t GENERATED = 0x1000000;

		/**
		 * @brief Размер ключа вывода в октетах
		 *
		 */
		static constexpr size_t KEY = 32;
		/**
		 * @brief Размер соли вывода ключа в октетах
		 *
		 */
		static constexpr size_t SALT = 16;
		/**
		 * @brief Размер начального заполнения гаммы в октетах
		 *
		 * @details Заполнение в 24 октета ведёт шифр как XChaCha20: подключ выводится HChaCha20 из
		 *          ключа и первых шестнадцати октетов, а последние восемь октетов достаются самому
		 *          потоку. Первые шестнадцать октетов у модуля - метка, последние восемь - индекс
		 *          блока гаммы, поэтому блоки поля независимы и читаются со смещением.
		 *
		 */
		static constexpr size_t NONCE = 24;
		/**
		 * @brief Размер заголовка контейнера в октетах
		 *
		 * @details Заголовок несёт магию, версию, профиль, разновидность вывода ключа, признак подписи,
		 *          поля политики, длину груза, параметры вывода ключа, соль, размер поля семени, размер
		 *          таблицы модели и саму подпись. Размер его постоянен: поля идут по порядку, а
		 *          разбирает их читающий.
		 *
		 */
		static constexpr size_t HEADER = 132;
		/**
		 * @brief Постоянная часть поля семени в октетах
		 *
		 * @details Поле семени равно удвоенной длине груза плюс постоянная часть. Удвоение покрывает
		 *          измеренную цену кода у обоих профилей (у BINARY - около длины груза, у TEXT - от
		 *          половины до полутора длин на реальных текстах), а постоянная часть - код пустого
		 *          груза и случайный хвост. Груз, чей код в поле не помещается, отвергается.
		 *
		 */
		static constexpr size_t FIELD = 128;
		/**
		 * @brief Размер подписи в октетах
		 *
		 */
		static constexpr size_t SIGNATURE = 64;
		/**
		 * @brief Размер чанка содержимого архива
		 *
		 */
		static constexpr size_t CHUNK = 0x10000;
		/**
		 * @brief Верхняя граница числа дорожек вывода ключа
		 *
		 */
		static constexpr uint32_t LANES_LIMIT = 64;
		/**
		 * @brief Верхняя граница числа проходов вывода ключа
		 *
		 */
		static constexpr uint32_t PASSES_LIMIT = 16;
		/**
		 * @brief Размер блока гаммы в октетах
		 *
		 * @details Блок гаммы есть участок поля семени со своим индексом в начальном заполнении.
		 *          Размер выбран равным размеру чанка будущего архива: тогда чтение со смещением
		 *          не вырабатывает гамму раньше нужного участка.
		 *
		 */
		static constexpr size_t GAMMA_BLOCK = 0x10000;
		/**
		 * @brief Верхняя граница памяти вывода ключа в кибибайтах
		 *
		 * @details Граница держит чтение контейнера от отказа в обслуживании: заголовок приходит
		 *          от постороннего, и просить из него память сверх границы модуль не обязан. Отказ
		 *          этот одинаков при любом пароле, потому что проверка идёт до вывода ключа.
		 *
		 */
		static constexpr uint32_t MEMORY_LIMIT = 262144;

		/**
		 * @brief Предельная глубина дерева архива
		 *
		 */
		static constexpr size_t ARCHIVE_DEPTH = 0x40;
		/**
		 * @brief Длина заголовка архива
		 *
		 */
		static constexpr size_t ARCHIVE_HEADER = 0x88;
		/**
		 * @brief Предельная длина имени записи архива в октетах
		 *
		 */
		static constexpr size_t ARCHIVE_NAME = 0x1000;
		/**
		 * @brief Предельное число записей архива
		 *
		 */
		static constexpr size_t ARCHIVE_FILES = 0x10000;
		/**
		 * @brief Издание архива
		 *
		 */
		static constexpr uint8_t ARCHIVE_VERSION = 0x01;
		/**
		 * @brief Магия архива
		 *
		 */
		static constexpr char ARCHIVE_MAGIC[] = "A-HONEY";

		/**
		 * @brief Смещение магии архива
		 *
		 */
		static constexpr size_t OFFSET_ARCHIVE_MAGIC = 0x00;
		/**
		 * @brief Смещение издания архива
		 *
		 */
		static constexpr size_t OFFSET_ARCHIVE_VERSION = 0x0A;
		/**
		 * @brief Смещение профиля модели имён
		 *
		 */
		static constexpr size_t OFFSET_ARCHIVE_NAMES = 0x0B;
		/**
		 * @brief Смещение профиля модели содержимого
		 *
		 */
		static constexpr size_t OFFSET_ARCHIVE_CONTENT = 0x0C;
		/**
		 * @brief Смещение признака подписи
		 *
		 */
		static constexpr size_t OFFSET_ARCHIVE_SIGNED = 0x0D;
		/**
		 * @brief Смещение полей политики
		 *
		 */
		static constexpr size_t OFFSET_ARCHIVE_POLICY = 0x10;
		/**
		 * @brief Смещение памяти вывода ключа
		 *
		 */
		static constexpr size_t OFFSET_ARCHIVE_MEMORY = 0x14;
		/**
		 * @brief Смещение числа проходов вывода ключа
		 *
		 */
		static constexpr size_t OFFSET_ARCHIVE_PASSES = 0x18;
		/**
		 * @brief Смещение числа дорожек вывода ключа
		 *
		 */
		static constexpr size_t OFFSET_ARCHIVE_LANES = 0x1C;
		/**
		 * @brief Смещение соли вывода ключа
		 *
		 */
		static constexpr size_t OFFSET_ARCHIVE_SALT = 0x20;
		/**
		 * @brief Смещение числа записей индекса
		 *
		 */
		static constexpr size_t OFFSET_ARCHIVE_ENTRIES = 0x30;
		/**
		 * @brief Смещение размера поля индекса
		 *
		 */
		static constexpr size_t OFFSET_ARCHIVE_INDEX = 0x38;
		/**
		 * @brief Смещение суммарного размера полей чанков
		 *
		 */
		static constexpr size_t OFFSET_ARCHIVE_CHUNKS = 0x40;
		/**
		 * @brief Смещение подписи архива
		 *
		 */
		static constexpr size_t OFFSET_ARCHIVE_SIGNATURE = 0x48;

		/**
		 * @brief Структура записи индекса архива
		 *
		 * @details Индекс архива несёт имена записей, дерево каталогов и метаданные. Имена
		 *          файлов и каталогов утечкой не являются только когда индекс скрыт, поэтому
		 *          он кодируется honey-моделью имён, а не лежит открыто.
		 *
		 */
		typedef struct Entry {
			// Признак каталога
			bool directory;
			// Права доступа записи
			uint32_t mode;
			// Размер содержимого файла в октетах
			uint64_t size;
			// Время изменения записи
			uint64_t mtime;
			// Число чанков содержимого файла
			uint64_t chunks;
			// Порядковый номер записи в архиве: по нему выводится ключ файла
			uint64_t ordinal;
			// Имя записи относительно корня архива
			string name;
			// Имя владельца записи
			string user;
			// Имя группы владельца записи
			string group;
			// Расширенные атрибуты записи
			vector <pair <string, string>> xattrs;
			/**
			 * @brief Конструктор структуры Строка оглавления контейнера
			 *
			 */
			explicit Entry() noexcept;
		} entry_t;

		/**
		 * @brief Функция закрытия сессии архива
		 *
		 * @details Ключ архива снимается со склада тайн: после закрытия сессии покрытие невозможно.
		 *
		 */
		void sessionClose() noexcept;
		/**
		 * @brief Функция получения числа чанков содержимого файла
		 *
		 * @param size размер содержимого файла в октетах
		 * @return     число чанков содержимого файла
		 *
		 */
		uint64_t chunks(const uint64_t size) noexcept;
		/**
		 * @brief Функция проверки допустимости параметров вывода ключа
		 *
		 * @param params параметры вывода ключа
		 * @return       признак того, что параметры допустимы
		 *
		 */
		bool allowed(const params_t & params) noexcept;
		/**
		 * @brief Функция получения случайных октетов
		 *
		 * @param data буфер под случайные октеты
		 * @param size размер буфера в октетах
		 * @return     признак удавшегося набора
		 *
		 */
		bool entropy(uint8_t * data, const size_t size) noexcept;
		/**
		 * @brief Функция проверки пригодности квантованной статистики модели
		 *
		 * @details Статистика приходит из открытого заголовка контейнера, поэтому проверяется не
		 *          только её размер. У профиля TEXT запрещённые ветви обязаны иметь вероятность
		 *          нуль, а все остальные — вероятность не ниже единицы: иначе декодер смог бы выдать
		 *          невалидный UTF-8, а кодер — зациклиться на вырожденном интервале.
		 *
		 * @param profile профиль модели
		 * @param model   квантованная статистика модели
		 * @return        признак того, что статистика пригодна
		 *
		 */
		bool valid(const profile_t profile, const vector <uint16_t> & model) noexcept;
		/**
		 * @brief Функция разбора индекса архива
		 *
		 * @param data    буфер сериализованного индекса
		 * @param entries записи индекса архива
		 * @return        признак того, что индекс разобран
		 *
		 */
		bool parse(const vector <uint8_t> & data, vector <entry_t> & entries) noexcept;
		/**
		 * @brief Функция сериализации индекса архива
		 *
		 * @details Индекс пишется текстом в кодировке UTF-8, чтобы его можно было кодировать
		 *          текстовым профилем модели. Октеты вне печатного диапазона и служебные
		 *          символы экранируются, поэтому индекс валидным UTF-8 остаётся при любом имени.
		 *
		 * @param entries записи индекса архива
		 * @param data    буфер сериализованного индекса
		 * @return        признак того, что индекс сериализован
		 *
		 */
		bool index(const vector <entry_t> & entries, vector <uint8_t> & data) noexcept;
		/**
		 * @brief Функция покрытия поля гаммой ключа архива
		 *
		 * @param data   буфер поля
		 * @param size   размер покрываемой части поля в октетах
		 * @param offset смещение начала покрываемой части в поле
		 * @return       признак того, что поле покрыто
		 *
		 */
		bool sessionCover(uint8_t * data, const size_t size, const size_t offset) noexcept;
		/**
		 * @brief Функция сбора корпуса имён
		 *
		 * @details Корпус имён собирается обходом файловой системы, а при отсутствии пути
		 *          генерируется детерминированно. Имена сортируются, поэтому привязка модели
		 *          к корпусу воспроизводима.
		 *
		 * @param path    путь каталога либо файла, из которого берутся имена
		 * @param data    буфер корпуса имён
		 * @param binding хэш привязки модели к корпусу
		 * @return        признак того, что корпус имён собран
		 *
		 */
		bool names(string_view path, vector <uint8_t> & data, uint64_t & binding) noexcept;
		/**
		 * @brief Функция обучения модели на корпусе обманки
		 *
		 * @param profile профиль модели
		 * @param data    буфер данных корпуса
		 * @param model   квантованная статистика модели
		 * @return        признак того, что модель обучена
		 *
		 */
		bool train(const profile_t profile, const vector <uint8_t> & data, vector <uint16_t> & model) noexcept;
		/**
		 * @brief Функция извлечения контейнера из открытого каркаса
		 *
		 * @details Разновидность каркаса определяется по магии файла. Голый контейнер каркасом не считается:
		 *          функция отдаёт признак успеха, пустой буфер и каркас NONE. Битый каркас отвергается
		 *          до всякой работы с паролем, поэтому отказ одинаков при любом пароле.
		 *
		 * @param data      буфер данных файла
		 * @param size      размер файла в октетах
		 * @param container контейнер, извлечённый из каркаса
		 * @param frame     разновидность найденного каркаса
		 * @return          признак того, что файл разобран
		 *
		 */
		bool unwrap(const void * data, const size_t size, vector <uint8_t> & container, frame_t & frame) noexcept;
		/**
		 * @brief Функция покрытия поля гаммой ключа файла
		 *
		 * @details Ключ файла выводится из ключа архива по порядковому номеру файла, поэтому
		 *          чанки разных файлов покрыты разными ключами.
		 *
		 * @param ordinal порядковый номер файла в архиве
		 * @param data    буфер поля
		 * @param size    размер покрываемой части поля в октетах
		 * @param offset  смещение начала покрываемой части в поле
		 * @return        признак того, что поле покрыто
		 *
		 */
		bool sessionFile(const uint64_t ordinal, uint8_t * data, const size_t size, const size_t offset) noexcept;
		/**
		 * @brief Функция открытия сессии архива
		 *
		 * @details Ключ архива выводится Argon2id из пароля и укладывается на склад тайн на всё
		 *          время работы с архивом: ключ файла выводится из него без повторного вывода.
		 *
		 * @param params   параметры вывода ключа
		 * @param password пароль вывода ключа
		 * @param salt     соль вывода ключа
		 * @return         признак того, что сессия архива открыта
		 *
		 */
		bool sessionOpen(const params_t & params, const nts::view_t & password, const nts::view_t & salt) noexcept;
		/**
		 * @brief Функция сбора корпуса обманки
		 *
		 * @param profile профиль модели
		 * @param path    путь к каталогу или файлу корпуса, пустая строка - автогенерация
		 * @param data    буфер данных корпуса
		 * @param binding хэш привязки модели к корпусу
		 * @return        признак того, что корпус собран
		 *
		 */
		bool corpus(const profile_t profile, string_view path, vector <uint8_t> & data, uint64_t & binding) noexcept;
		/**
		 * @brief Функция упаковки контейнера в открытый каркас
		 *
		 * @details Каркас строится только из размера контейнера: одни и те же байты контейнера всегда дают
		 *          один и тот же файл. Сам контейнер внутри каркаса не меняется, а тип файла раскрывается
		 *          открыто. Каркас, который не может вместить контейнер, не пишется вовсе.
		 *
		 * @param frame     разновидность каркаса
		 * @param container буфер данных контейнера
		 * @param size      размер контейнера в октетах
		 * @param output    файл, в который пишется каркас вместе с контейнером
		 * @param decoy     буфер файла обманки либо пустой буфер
		 * @return          признак того, что каркас построен
		 *
		 */
		bool wrap(const frame_t frame, const void * container, const size_t size, vector <uint8_t> & output, const vector <uint8_t> & decoy = vector <uint8_t> ()) noexcept;
		/**
		 * @brief Функция покрытия поля гаммой XChaCha20 по ключу из пароля
		 *
		 * @details Ключ выводится Argon2id, укладывается на склад тайн и затирается в обычной памяти;
		 *          гамма накладывается по блокам, у каждого из которых своё начальное заполнение из
		 *          индекса блока. Покрытие обратимо: повторный вызов с тем же ключом и тем же
		 *          смещением снимает гамму.
		 *
		 * @param params   параметры вывода ключа
		 * @param password пароль вывода ключа
		 * @param salt     соль вывода ключа
		 * @param data     буфер поля
		 * @param size     размер покрываемой части поля в октетах
		 * @param offset   смещение начала покрываемой части в поле
		 * @return         признак того, что поле покрыто
		 *
		 */
		bool gamma(const params_t & params, const nts::view_t & password, const nts::view_t & salt, uint8_t * data, const size_t size, const size_t offset) noexcept;
		/**
		 * @brief Функция чтения контейнера
		 *
		 * @param container буфер данных контейнера
		 * @param size      размер контейнера в октетах
		 * @param password  пароль вывода ключа
		 * @param payload   груз, в который декодируется контейнер
		 * @param verify    открытый ключ проверки подписи либо пустой вид
		 * @return          признак того, что груз сформирован
		 *
		 */
		bool read(const void * container, const size_t size, const nts::view_t & password, vector <uint8_t> & payload, const nts::view_t & verify = nts::view_t()) noexcept;
		/**
		 * @brief Функция кодирования груза в семя
		 *
		 * @param profile профиль модели
		 * @param model   квантованная статистика модели
		 * @param payload буфер данных груза
		 * @param length  размер груза в октетах
		 * @param seed    семя, в которое кодируется груз
		 * @param limit   предельный размер семени в октетах
		 * @return        признак того, что семя сформировано
		 *
		 */
		bool encode(const profile_t profile, const vector <uint16_t> & model, const void * payload, const size_t length, vector <uint8_t> & seed, const size_t limit) noexcept;
		/**
		 * @brief Функция декодирования семени в груз
		 *
		 * @param profile профиль модели
		 * @param model   квантованная статистика модели
		 * @param seed    буфер данных семени
		 * @param size    размер семени в октетах
		 * @param length  размер груза в октетах
		 * @param offset  смещение начала чтения в семени
		 * @param payload груз, в который декодируется семя
		 * @return        признак того, что груз сформирован
		 *
		 */
		bool decode(const profile_t profile, const vector <uint16_t> & model, const void * seed, const size_t size, const size_t length, const size_t offset, vector <uint8_t> & payload) noexcept;
		/**
		 * @brief Функция записи контейнера
		 *
		 * @param profile   профиль модели
		 * @param model     квантованная статистика модели
		 * @param payload   буфер данных груза
		 * @param length    размер груза в октетах
		 * @param password  пароль вывода ключа
		 * @param container контейнер, в который пишется груз
		 * @param limit     предельный размер контейнера в октетах
		 * @param policy    поля политики
		 * @param params    параметры вывода ключа
		 * @param secret    закрытый ключ подписи либо пустой вид
		 * @return          признак того, что контейнер записан
		 *
		 */
		bool write(const profile_t profile, const vector <uint16_t> & model, const void * payload, const size_t length, const nts::view_t & password, vector <uint8_t> & container, const size_t limit, const uint32_t policy, const params_t & params, const nts::view_t & secret = nts::view_t()) noexcept;
		/**
		 * @brief Функция разборки архива
		 *
		 * @details Структура архива проверяется до вывода ключа, поэтому отказ на ней одинаков при
		 *          любом пароле. После вывода ключа отказа нет: если индекс не разобрался, архив
		 *          отдаёт обманку — записи и содержимое собираются по объявленным в заголовке размерам.
		 *
		 * @param archive  буфер архива
		 * @param size     размер архива в октетах
		 * @param password пароль вывода ключа
		 * @param entries  записи индекса архива
		 * @param contents содержимое файлов архива
		 * @param verify   ключ проверки подписи либо пустой вид
		 * @return         признак того, что архив разобран
		 *
		 */
		bool unpack(const void * archive, const size_t size, const nts::view_t & password, vector <entry_t> & entries, vector <vector <uint8_t>> & contents, const nts::view_t & verify = nts::view_t()) noexcept;
		/**
		 * @brief Функция сборки архива
		 *
		 * @details Заголовок, таблицы моделей имён и содержимого, поле семени индекса и поля семян
		 *          чанков собираются в один буфер. Поле индекса покрывается гаммой ключа архива,
		 *          поля чанков файла — гаммой ключа этого файла.
		 *
		 * @param names    квантованная статистика модели имён
		 * @param content  квантованная статистика модели содержимого
		 * @param entries  записи индекса архива
		 * @param contents содержимое файлов архива
		 * @param params   параметры вывода ключа
		 * @param password пароль вывода ключа
		 * @param archive  буфер собранного архива
		 * @param limit    предельный размер архива в октетах
		 * @param policy   поля политики
		 * @param secret   закрытый ключ подписи либо пустой вид
		 * @return         признак того, что архив собран
		 *
		 */
		bool pack(const vector <uint16_t> & names, const vector <uint16_t> & content, const vector <entry_t> & entries, const vector <vector <uint8_t>> & contents, const params_t & params, const nts::view_t & password, vector <uint8_t> & archive, const size_t limit, const uint32_t policy, const nts::view_t & secret = nts::view_t()) noexcept;
	};
};

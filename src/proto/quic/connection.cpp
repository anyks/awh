/**
 * @file connection.cpp
 * @date 2026-07-21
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
 * @brief Реализация конечного автомата соединения QUIC — управление пространствами номеров пакетов,
 *        потоками приложения, контролем перегрузки и потока, оценкой RTT, обнаружением и ретрансмиссией потерь,
 *        миграцией пути и завершением соединения (RFC 9000, RFC 9002)
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартные заголовочные файлы
 */
#include <cmath>
#include <limits>
#include <cstring>
#include <algorithm>

/**
 * Заголовочные файлы библиотеки A-NTS
 */
#include <nts/digest/hmac.hpp>
#include <nts/entropy/entropy.hpp>
#include <nts/message/message.hpp>

/**
 * Подключаем заголовочный файл проекта
 */
#include "../../../include/sys/log.hpp"

/**
 * Подключаем заголовочные файлы модуля
 */
#include "../../../include/proto/quic/varint.hpp"
#include "../../../include/proto/quic/packet.hpp"
#include "../../../include/proto/quic/connection.hpp"

/**
 * Подписываемся на стандартное пространство имён
 */
using namespace std;

/**
 * @brief Внутреннее пространство имён вспомогательных констант
 *
 */
namespace {
	/**
	 * Используем пространство имён AWH
	 */
	using namespace awh;

	/**
	 * @brief Количество зондирующих пакетов сверх окна перегрузки по таймеру PTO (RFC 9002 §7.5)
	 *
	 */
	static constexpr uint8_t PTO_PROBES = 2;
	/**
	 * @brief Количество попыток отправки зонда одного размера (RFC 8899 §5.1.2)
	 *
	 */
	static constexpr uint8_t PMTU_PROBES = 3;
	/**
	 * @brief Запас октетов на заголовок фрейма STREAM (тип, поток, смещение и длина)
	 *
	 */
	static constexpr size_t STREAM_OVERHEAD = 25;
	/**
	 * @brief Запас октетов на заголовок фрейма CRYPTO (тип, смещение и длина)
	 *
	 */
	static constexpr size_t CRYPTO_OVERHEAD = 17;
	/**
	 * @brief Точность поиска размера пути в октетах (RFC 8899 §5.1)
	 *
	 * @note Поиск прекращается, когда интервал сузился до этой величины:
	 *       дальнейшее уточнение зондами себя не окупает
	 *
	 */
	static constexpr size_t PMTU_GRANULARITY = 16;
	/**
	 * @brief Предельные накладные расходы фрейма DATAGRAM: тип и поле длины
	 *
	 */
	static constexpr size_t DATAGRAM_OVERHEAD = 9;
	/**
	 * @brief Запас октетов на управляющий фрейм с двумя целочисленными полями
	 *
	 */
	static constexpr size_t CONTROL_OVERHEAD = 25;

	/**
	 * @brief Предельный показатель экспоненциальной выдержки таймера PTO
	 *
	 */
	static constexpr uint8_t MAX_PTO_COUNT = 10;
	/**
	 * @brief Максимальное количество хранимых диапазонов принятых номеров пакетов
	 *
	 */
	static constexpr size_t MAX_ACK_RANGES = 32;
	/**
	 * @brief Предельное количество выдаваемых идентификаторов соединения
	 *
	 */
	static constexpr uint64_t MAX_ISSUED_CIDS = 4;
	/**
	 * @brief Предельное количество данных принятых проверок пути в очереди ответов
	 *
	 * @note Ответы ретрансмиссии не подлежат, поэтому неограниченная очередь
	 *       позволяла бы удалённому эндпоинту наращивать её потоком проверок
	 *       (RFC 9000 §8.2.2)
	 *
	 */
	static constexpr size_t MAX_QUEUED_RESPONSES = 8;
	/**
	 * @brief Предельная длина очереди отправки фреймов RETIRE_CONNECTION_ID (RFC 9000 §5.1.1)
	 *
	 * @note Фреймы RETIRE_CONNECTION_ID ставятся в очередь по требованию удалённого
	 *       эндпоинта фреймами NEW_CONNECTION_ID, а сливаются лишь при отправке,
	 *       темп которой ограничен окном перегрузки. Без предела удалённый эндпоинт
	 *       наращивал бы очередь потоком смен идентификатора быстрее слива; превышение
	 *       предела означает злоупотребление сменой идентификаторов и рвёт соединение
	 *
	 */
	static constexpr size_t MAX_QUEUED_RETIRES = 128;
	/**
	 * @brief Предельная длина очередей датаграмм приложения (RFC 9221 §5.3)
	 *
	 * @note Датаграммы flow control не подчиняются, поэтому очереди ограничены
	 *       сверху: без предела не читающее их приложение исчерпало бы память,
	 *       а ненадёжность доставки позволяет отбрасывать лишние
	 *
	 */
	static constexpr size_t MAX_QUEUED_DATAGRAMS = 64;

	/**
	 * @brief Минимальная длина DCID первого пакета Initial клиента (RFC 9000 §7.2)
	 *
	 */
	static constexpr size_t MIN_INITIAL_DCID = 8;
	/**
	 * @brief Минимальный размер нагрузки пакета для выборки защиты заголовка (RFC 9001 §5.4.2)
	 *
	 */
	static constexpr size_t MIN_PAYLOAD_SIZE = 4;
	/**
	 * @brief Минимальное количество фрагментов сборки потока
	 *
	 * @note Предел не опускается ниже: перестановка пакетов в сети образует разрывы
	 *       и на потоках с малым лимитом приёма
	 *
	 */
	static constexpr size_t MIN_STREAM_CHUNKS = 64;

	/**
	 * @brief Гранулярность таймеров в миллисекундах (RFC 9002 §6.1.2)
	 *
	 */
	static constexpr uint64_t GRANULARITY = 1;
	/**
	 * @brief Начальная оценка задержки приёма-передачи в миллисекундах (RFC 9002 §6.2.2)
	 *
	 */
	static constexpr uint64_t INITIAL_RTT = 333;
	/**
	 * @brief Длительность периода завершения соединения в интервалах таймера PTO
	 *
	 * @note Период выдерживается локальным эндпоинтом после отправки фрейма
	 *       CONNECTION_CLOSE: за него отставшие пакеты удалённого узла получают
	 *       повторный фрейм завершения, после чего состояние соединения
	 *       подлежит освобождению (RFC 9000 §10.2)
	 *
	 */
	static constexpr uint64_t CLOSING_PERIOD = 3;
	/**
	 * @brief Порог детекта потери по номеру пакета (RFC 9002 §6.1.1)
	 *
	 */
	static constexpr uint64_t PACKET_THRESHOLD = 3;
	/**
	 * @brief Порог количества потоков для запуска сборки завершённых
	 *
	 * @details Сборка требует обхода очередей отправки, поэтому запускается только
	 *          когда список потоков вырос настолько, что обход себя окупает
	 *
	 */
	static constexpr size_t COLLECT_THRESHOLD = 64;
	/**
	 * @brief Минимальное количество потерянных пакетов для устойчивой перегрузки (RFC 9002 §7.6)
	 *
	 */
	static constexpr size_t PERSISTENT_PACKETS = 2;
	/**
	 * @brief Предел числа учётных записей пакетов в пуле переиспользования
	 *
	 * @details Пул удерживает буферы освобождённых учётных записей отправленных
	 *          пакетов, чтобы на каждый пакет не выделять их заново. Предел
	 *          соразмерен числу пакетов в полёте на канале с высоким произведением
	 *          полосы на задержку: меньший предел на таком канале не покрывает пик
	 *          одновременно отправленных пакетов, и пул вырождается в поштучное
	 *          выделение. Записи малы (вектор блоков), поэтому удержание предела
	 *          записей стоит порядка сотен килобайт и окупается снятием выделения
	 *          на каждую датаграмму (по образцу objpool ngtcp2).
	 *
	 */
	static constexpr size_t SENT_POOL_LIMIT = 4096;
	/**
	 * @brief Минимальное окно перегрузки в октетах (RFC 9002 §7.2)
	 *
	 */
	static constexpr uint64_t MINIMUM_WINDOW = 2400;
	/**
	 * @brief Начальное окно перегрузки в октетах (RFC 9002 §7.2)
	 *
	 */
	static constexpr uint64_t INITIAL_WINDOW = 12000;
	/**
	 * @brief Порог уплотнения буфера исходящих данных потока в октетах
	 *
	 */
	static constexpr size_t COMPACT_THRESHOLD = 16384;
	/**
	 * @brief Объём анонсированного лимита приёма потока на один фрагмент сборки
	 *
	 * @note Количество фрагментов, буферизируемых до заполнения разрывов, ограничено
	 *       долей от анонсированного лимита приёма потока. Сами данные лимитом
	 *       уже ограничены, а вот их дробление - нет: тысячи однооктетных фрагментов
	 *       занимают на порядки больше памяти, чем несут данных (RFC 9000 §4.1)
	 *
	 */
	static constexpr uint64_t STREAM_CHUNK_SHARE = 512;
	/**
	 * @brief Множитель длительности периода устойчивой перегрузки (RFC 9002 §7.6.1)
	 *
	 */
	static constexpr uint64_t PERSISTENT_THRESHOLD = 3;
	/**
	 * @brief Срок годности токена проверки адреса в миллисекундах (RFC 9000 §8.1.3)
	 *
	 */
	static constexpr uint64_t RETRY_TOKEN_LIFETIME = 10000;
	/**
	 * @brief Срок годности токена проверки адреса фрейма NEW_TOKEN в миллисекундах
	 *
	 * @note Токен предъявляется в первом пакете следующего соединения, между
	 *       которыми проходит сколько угодно времени, поэтому срок годности
	 *       несопоставим со сроком годности токена пакета Retry (RFC 9000 §8.1.3)
	 *
	 */
	static constexpr uint64_t ADDRESS_TOKEN_LIFETIME = 86400000;

	/**
	 * @brief Метка формата токена проверки адреса, выданного пакетом Retry
	 *
	 */
	static constexpr uint8_t RETRY_TOKEN_MARK = 0x01;
	/**
	 * @brief Метка формата токена проверки адреса, выданного фреймом NEW_TOKEN
	 *
	 * @note Формат общий с токеном пакета Retry, различается меткой: обработка
	 *       у них разная, а отличить один от другого сервер обязан (RFC 9000 §8.1.4)
	 *
	 */
	static constexpr uint8_t ADDRESS_TOKEN_MARK = 0x02;

	/**
	 * @brief Размер порции запроса к pull-источнику при снятой верхней водяной метке
	 *
	 * @details Когда ограничение буфера отправки снято (верхняя метка ноль), pull-источник
	 *          опрашивается порциями этого размера, а не всем телом сразу: иначе движок
	 *          затянул бы в буфер весь объём тела за один проход
	 *
	 */
	static constexpr size_t PULL_CHUNK = (64 * 1024);
	/**
	 * @brief Размер фиксированной части токена: метка, отметка времени и длина ODCID
	 *
	 */
	static constexpr size_t RETRY_TOKEN_PREFIX = (1 + 8 + 1);

	/**
	 * @brief Длина генерируемых идентификаторов соединения (RFC 9000 §7.2 требует не менее 8 для DCID клиента)
	 *
	 */
	static constexpr size_t CID_SIZE = proto::quic::Connection::LOCAL_CID_SIZE;

	/**
	 * @brief Коэффициент агрессивности CUBIC C (RFC 9438 §4.1.1)
	 *
	 */
	static constexpr double CUBIC_C = 0.4;
	/**
	 * @brief Множитель сокращения окна beta_cubic (RFC 9438 §4.6)
	 *
	 */
	static constexpr double CUBIC_BETA = 0.7;
	/**
	 * @brief Добавочный коэффициент Reno-дружественной области alpha_cubic (RFC 9438 §4.3)
	 *
	 */
	static constexpr double CUBIC_ALPHA = (3.0 * ((1.0 - CUBIC_BETA) / (1.0 + CUBIC_BETA)));

	/**
	 * @brief Коэффициент запаса скорости пейсинга (RFC 9002 §7.7)
	 *
	 */
	static constexpr double PACING_GAIN = 1.25;
	/**
	 * @brief Предельный кредит пейсинга в октетах, соответствующий всплеску из десяти датаграмм
	 *
	 */
	static constexpr size_t PACING_BURST = (10 * proto::quic::Connection::MAX_DATAGRAM_SIZE);

	/**
	 * @brief Предельный лимит числа потоков фреймов MAX_STREAMS и STREAMS_BLOCKED
	 *
	 * @note Идентификаторы потоков кодируются varint, поэтому лимит сверх 2^60
	 *       разрешал бы открытие потока с некодируемым идентификатором
	 *       (RFC 9000 §19.11/§19.14)
	 *
	 */
	static constexpr uint64_t MAX_STREAMS_LIMIT = (static_cast <uint64_t> (1) << 60);
	/**
	 * @brief Лимит целостности AEAD - предельное число неудачных снятий защиты (RFC 9001 §6.6)
	 *
	 * @details Взят наименьший лимит среди применяемых наборов (ChaCha20-Poly1305, 2^36):
	 *          завершение соединения не позже требуемого спецификацией допустимо
	 *          для любого набора
	 *
	 */
	static constexpr uint64_t AEAD_INTEGRITY_LIMIT = (static_cast <uint64_t> (1) << 36);
	/**
	 * @brief Санитарная верхняя граница анонсируемого начального лимита потоков (RFC 9000 §4.6)
	 *
	 * @note Начальный лимит задаёт окно конкурентности потоков удалённого эндпоинта,
	 *       а неявно открытые потоки материализуются эгерно, поэтому чрезмерный
	 *       начальный лимит позволил бы одним пакетом вынудить пропорциональную
	 *       аллокацию. Граница ограничивает лишь окно конкурентности (стартовый
	 *       кредит): суммарное число потоков за жизнь соединения не ограничивается -
	 *       лимит восполняется фреймами MAX_STREAMS по мере завершения потоков
	 *
	 */
	static constexpr uint64_t MAX_STREAMS_ADVERTISED = (static_cast <uint64_t> (1) << 16);
	/**
	 * @brief Лимит конфиденциальности AEAD - предельное число пакетов на одном ключе (RFC 9001 §6.6)
	 *
	 * @details Взят наименьший лимит среди применяемых наборов (AES-GCM, 2^23):
	 *          обновление ключей не позже требуемого спецификацией допустимо
	 *          для любого набора
	 *
	 */
	static constexpr uint64_t AEAD_CONFIDENTIALITY_LIMIT = (static_cast <uint64_t> (1) << 23);

	/**
	 * @brief Запас октетов на фрейм NEW_CONNECTION_ID (RFC 9000 §19.15)
	 *
	 * @details Тип, порядковый номер, номер вывода из обращения, октет длины,
	 *          идентификатор соединения предельной длины и токен сброса
	 *
	 */
	static constexpr size_t NEW_CID_OVERHEAD = (1 + 8 + 8 + 1 + proto::quic::MAX_CID_SIZE + proto::quic::RESET_TOKEN_SIZE);

	/**
	 * @brief Битовые флаги состояния соединения, упакованные в поле _core.flags
	 *
	 */
	namespace flags {
		// Флаги состояния не установлены
		static constexpr uint8_t NONE = 0x00;
		// Хендшейк подтверждён (RFC 9001 §4.1.2)
		static constexpr uint8_t CONFIRMED = 0x01;
		// Требуется отправка фрейма HANDSHAKE_DONE (только сервер)
		static constexpr uint8_t HANDSHAKE_DONE = 0x02;
		// Возврат отправленных ранних данных при отказе выполнен однократно (RFC 9001 §4.6.2)
		static constexpr uint8_t RESTORED = 0x04;
		// Отправлен ack-eliciting пакет после последнего принятого (RFC 9000 §10.1)
		static constexpr uint8_t IDLE_ELICITED = 0x08;
	};
	/**
	 * @brief Битовые флаги настраиваемых опций соединения, упакованные в поле _core.options
	 *
	 */
	namespace options {
		// Опции не установлены (именованное нулевое состояние поля опций; парно к ROAMING)
		[[maybe_unused]] static constexpr uint8_t NONE = 0x00;
		// Следование за миграцией удалённого эндпоинта (RFC 9000 §9)
		[[maybe_unused]] static constexpr uint8_t ROAMING = 0x01;
	};

	/**
	 * @brief Функция получения общего ключа подписи токенов проверки адреса
	 *
	 * @note Ключ создаётся один раз на процесс: токен обязан проверяться без
	 *       сохранения состояния, в том числе объектом соединения, отличным
	 *       от выдавшего его (RFC 9000 §8.1.4)
	 *
	 * @param output ключ подписи токенов проверки адреса
	 * @return       результат получения (false - ошибка генератора случайных чисел)
	 *
	 */
	static __AWH_INLINE__ bool __awh_token_key__(string & output) noexcept {
		/**
		 * @brief Структура владения общим ключом подписи токенов
		 *
		 */
		typedef struct Key {
			// Флаг успешной генерации ключа
			bool ready;
			// Данные ключа подписи токенов
			string data;
			/**
			 * @brief Конструктор структуры Функция получения общего ключа подписи токенов проверки адреса
			 *
			 */
			explicit Key() noexcept : ready(false), data(32, '\0') {
				// Выполняем генерацию ключа подписи токенов
				this->ready = nts::entropy::bytes(reinterpret_cast <uint8_t *> (&this->data[0]), this->data.size());
			}
		} key_t;
		// Общий ключ подписи токенов проверки адреса
		static const key_t key;
		// Если ключ не сгенерирован
		if(!key.ready)
			// Выводим отрицательный результат
			return false;
		// Устанавливаем ключ подписи токенов
		output = key.data;
		// Выводим положительный результат
		return true;
	}
	/**
	 * @brief Функция генерации случайного идентификатора соединения
	 *
	 * @param cid генерируемый идентификатор соединения
	 * @return    результат генерации (false - ошибка генератора случайных чисел)
	 *
	 */
	static __AWH_INLINE__ bool __awh_make_cid__(proto::quic::cid_t & cid) noexcept {
		// Устанавливаем длину идентификатора соединения
		cid.size = CID_SIZE;
		// Выполняем генерацию случайных данных идентификатора
		return nts::entropy::bytes(cid.data, CID_SIZE);
	}
};

/**
 * @brief Метод получения блока из пула либо выделения нового
 *
 * @param pool пул переиспользуемых блоков
 * @return     блок с сохранённой либо зарезервированной ёмкостью
 *
 */
string awh::proto::quic::Chunked_FIFO::acquire(vector <string> & pool) noexcept {
	// Если в пуле есть освобождённый блок
	if(!pool.empty()){
		// Забираем блок из пула с сохранённой ёмкостью
		string block = std::move(pool.back());
		// Удаляем забранный блок из пула
		pool.pop_back();
		// Сбрасываем размер блока (ёмкость сохраняется)
		block.clear();
		// Выводим переиспользуемый блок
		return block;
	}
	// Создаём новый блок
	string block = "";
	// Резервируем ёмкость блока под его полный размер
	block.reserve(BLOCK);
	// Выводим созданный блок
	return block;
}
/**
 * @brief Метод возврата блока в пул либо его освобождения сверх предела
 *
 * @param pool  пул переиспользуемых блоков
 * @param block возвращаемый блок
 *
 */
void awh::proto::quic::Chunked_FIFO::release(vector <string> & pool, string && block) noexcept {
	// Если пул ещё не достиг предела удержания блоков
	if(pool.size() < POOL_LIMIT){
		// Сбрасываем размер блока (ёмкость сохраняется для переиспользования)
		block.clear();
		// Возвращаем блок в пул
		pool.push_back(std::move(block));
	}
}
/**
 * @brief Метод проверки отсутствия накопленных данных
 *
 * @return признак отсутствия данных
 *
 */
bool awh::proto::quic::Chunked_FIFO::empty() const noexcept {
	// Выводим признак отсутствия накопленных данных
	return (this->_bytes == 0);
}
/**
 * @brief Метод получения суммарного размера накопленных данных
 *
 * @return суммарный размер данных в октетах
 *
 */
size_t awh::proto::quic::Chunked_FIFO::size() const noexcept {
	// Выводим суммарный размер накопленных данных
	return this->_bytes;
}
/**
 * @brief Метод дозаписи данных в хвост буфера
 *
 * @param pool пул переиспользуемых блоков
 * @param data дописываемые данные
 *
 */
void awh::proto::quic::Chunked_FIFO::append(vector <string> & pool, string_view data) noexcept {
	/**
	 * Пока есть данные для записи
	 */
	while(!data.empty()){
		// Если хвостового блока нет либо он заполнен
		if(this->_blocks.empty() || (this->_blocks.back().size() >= BLOCK))
			// Добавляем в хвост новый блок из пула
			this->_blocks.push_back(acquire(pool));
		// Получаем хвостовой блок
		string & tail = this->_blocks.back();
		// Вычисляем свободное место в хвостовом блоке
		const size_t room = (BLOCK - tail.size());
		// Вычисляем объём, помещающийся в хвостовой блок
		const size_t count = ((room < data.size()) ? room : data.size());
		// Дописываем помещающуюся часть данных в хвостовой блок
		tail.append(data.data(), count);
		// Отбрасываем записанную часть данных
		data.remove_prefix(count);
		// Продвигаем суммарный размер накопленных данных
		this->_bytes += count;
	}
}
/**
 * @brief Метод слива всех накопленных данных в выходной буфер
 *
 * @param pool   пул переиспользуемых блоков (блоки возвращаются в него)
 * @param output выходной буфер (данные дописываются)
 *
 */
void awh::proto::quic::Chunked_FIFO::drain(vector <string> & pool, string & output) noexcept {
	/**
	 * Перебираем накопленные блоки в порядке записи
	 */
	for(auto & block : this->_blocks){
		// Дописываем данные блока в выходной буфер
		output.append(block);
		// Возвращаем блок в пул
		release(pool, std::move(block));
	}
	// Очищаем цепочку блоков (ёмкость вектора сохраняется)
	this->_blocks.clear();
	// Сбрасываем суммарный размер накопленных данных
	this->_bytes = 0;
}
/**
 * @brief Метод отбрасывания всех накопленных данных
 *
 * @param pool пул переиспользуемых блоков (блоки возвращаются в него)
 *
 */
void awh::proto::quic::Chunked_FIFO::clear(vector <string> & pool) noexcept {
	/**
	 * Перебираем накопленные блоки
	 */
	for(auto & block : this->_blocks)
		// Возвращаем блок в пул
		release(pool, std::move(block));
	// Очищаем цепочку блоков (ёмкость вектора сохраняется)
	this->_blocks.clear();
	// Сбрасываем суммарный размер накопленных данных
	this->_bytes = 0;
}
/**
 * @brief Конструктор класса Сегментированный FIFO-буфер собранных данных потока на переиспользуемых блоках
 *
 */
awh::proto::quic::Chunked_FIFO::Chunked_FIFO() noexcept : _bytes(0) {}

/**
 * @brief Конструктор отправленного блока данных потока приложения
 *
 */
awh::proto::quic::Connection::Chunk::Chunk() noexcept :
 fin(false), sid(0), size(0), offset(0), data{""} {}

/**
 * @brief Конструктор учётной записи отправленного пакета
 *
 */
awh::proto::quic::Connection::Sent::Sent() noexcept :
 ecn(false), pmtu(false), ping(false),
 early(false), stale(false), handshakeDone(false),
 size(0), pn(0), time(0), pingToken(0) {}

/**
 * @brief Конструктор структуры параметров исходящих данных
 *
 */
awh::proto::quic::Connection::Stream::TX::TX() noexcept :
 fin(false), reset(false), blocked(false),
 finSent(false), resetSent(false), max(0),
 cursor(0), acked(0), offset(0), resetCode(0),
 blockedAt(numeric_limits <uint64_t>::max()), buffer{""},
 source(nullptr) {}

/**
 * @brief Конструктор структуры параметров входящих данных
 *
 */
awh::proto::quic::Connection::Stream::RX::RX() noexcept :
 fin(false), reset(false), maxQueued(false),
 finDelivered(false), max(0), high(0), final(0),
 offset(0), counted(0), resetCode(0) {}

/**
 * @brief Конструктор класса состояния одного потока приложения
 *
 */
awh::proto::quic::Connection::Stream::Stream() noexcept :
 queued(false), credited(false), stopSent(false),
 stopQueued(false), controlPending(false),
 writableNotified(true), stopCode(0) {}

/**
 * @brief Конструктор структуры параметров исходящих данных
 *
 */
awh::proto::quic::Connection::Space::TX::TX() noexcept :
 pn(0), offset(0), buffer{""} {}

/**
 * @brief Конструктор структуры параметров входящих данных
 *
 */
awh::proto::quic::Connection::Space::RX::RX() noexcept :
 has(false), buffered(0), offset(0), largest(0) {}

/**
 * @brief Конструктор класса состояния одного пространства номеров пакетов
 *
 */
awh::proto::quic::Connection::Space::Space() noexcept :
 hasAcked(false), hasPeerEcn(false), pingQueued(false),
 hasLossTime(false), hasElicited(false), ackElicited(false),
 ackImmediate(false), ce(0), ect0(0), ect1(0), dedup(0),
 peerCe(0), peerEct0(0), peerEct1(0), ecnSent(0), ackTime(0),
 lossTime(0), largestAcked(0), lastElicited(0) {}

/**
 * @brief Конструктор структуры состояния пути соединения (RFC 9000 §9)
 *
 */
awh::proto::quic::Connection::Path::Path() noexcept :
 queued(false), pending(false), alternate(false),
 validated(false), relocating(false), deadline(0),
 migrations(0), address{""}, previous{""}, probe{0} {}

/**
 * @brief Конструктор структуры состояния завершения соединения (RFC 9000 §10.2)
 *
 */
awh::proto::quic::Connection::Close::Close() noexcept :
 app(false), sent(false), queued(false),
 code(0), deadline(0), received(0),
 threshold(1), reason{""} {}

/**
 * @brief Конструктор структуры состояния контроллера перегрузки CUBIC (RFC 9438)
 *
 */
awh::proto::quic::Connection::Cubic::Cubic() noexcept :
 active(false), period(.0), credit(.0), estimate(.0),
 epoch(0), prior(0), maximum(0) {}

/**
 * @brief Конструктор структуры состояния пропорционального снижения скорости
 *
 */
awh::proto::quic::Connection::Prr::Prr() noexcept :
 sent(0), flight(0), delivered(0), allowance(0) {}

/**
 * @brief Конструктор структуры состояния пейсинга отправки
 *
 */
awh::proto::quic::Connection::Pacing::Pacing() noexcept :
 tokens(PACING_BURST), stamp(0) {}

/**
 * @brief Конструктор структуры состояния контроля перегрузки (RFC 9002 §7, CUBIC RFC 9438)
 *
 */
awh::proto::quic::Connection::Congestion::Congestion() noexcept :
 hasAcked(false), inRecovery(false), probes(0), acked(0),
 window(INITIAL_WINDOW), recovery(0), inflight(0), threshold(VARINT_MAX) {}

/**
 * @brief Конструктор структуры оценки задержки приёма-передачи (RFC 9002 §5)
 *
 */
awh::proto::quic::Connection::Rtt::Rtt() noexcept :
 sampled(false), ptoCount(0), latest(0),
 minimum(0), smoothed(0), variation(0) {}

/**
 * @brief Конструктор структуры маркировки перегрузки пути (RFC 9000 §13.4)
 *
 */
awh::proto::quic::Connection::Marking::Marking() noexcept :
 failed(false), enabled(false), received(event::ecn_t::NOT_ECT) {}

/**
 * @brief Конструктор структуры лимитов потоков приложения (RFC 9000 §4)
 *
 */
awh::proto::quic::Connection::Limits::Limits() noexcept :
 uniQueued(false), bidiQueued(false), uniBlocked(false), bidiBlocked(false),
 cap(MAX_STREAMS_ADVERTISED), openedUni(0), openedBidi(0), maxUniLocal(0),
 maxUniRemote(0), acceptedUni(0), acceptedBidi(0), maxBidiLocal(0), maxBidiRemote(0),
 uniBlockedAt(numeric_limits <uint64_t>::max()), bidiBlockedAt(numeric_limits <uint64_t>::max()) {}

/**
 * @brief Конструктор структуры параметров исходящих данных
 *
 */
awh::proto::quic::Connection::Flow::TX::TX() noexcept :
 blocked(false), max(0), data(0),
 blockedAt(numeric_limits <uint64_t>::max()) {}

/**
 * @brief Конструктор структуры параметров входящих данных
 *
 */
awh::proto::quic::Connection::Flow::RX::RX() noexcept :
 queued(false), max(0), data(0), consumed(0) {}

/**
 * @brief Конструктор структуры переиспользуемых буферов сборки и разбора пакетов
 *
 */
awh::proto::quic::Connection::Buffers::Buffers() noexcept :
 plain{""}, header{""}, datagram{""} {}

/**
 * @brief Конструктор структуры очередей датаграмм приложения (RFC 9221)
 *
 */
awh::proto::quic::Connection::Datagram::Datagram() noexcept : stateless{""} {}

/**
 * @brief Конструктор структуры идентификаторов соединения локального и удалённого эндпоинтов (RFC 9000 §5.1)
 *
 */
awh::proto::quic::Connection::Identity::Identity() noexcept :
 updated(false), retried(false), relocated(false) {}

/**
 * @brief Конструктор структуры контроля анти-амплификации (RFC 9000 §8.1)
 *
 * @param endpoint роль локального эндпоинта на соединении
 *
 */
awh::proto::quic::Connection::Amplify::Amplify(const endpoint_t endpoint) noexcept :
 validated(endpoint == endpoint_t::CLIENT), sent(0), received(0) {}

/**
 * @brief Конструктор структуры состояния и лимитов защиты AEAD (RFC 9001 §6.6)
 *
 */
awh::proto::quic::Connection::AEAD::AEAD() noexcept :
 failures(0), integrity(AEAD_INTEGRITY_LIMIT),
 confidentiality(AEAD_CONFIDENTIALITY_LIMIT) {}

/**
 * @brief Конструктор структуры основных скаляров состояния соединения
 *
 * @param endpoint роль локального эндпоинта на соединении
 *
 */
awh::proto::quic::Connection::Core::Core(const endpoint_t endpoint) noexcept :
 flags(flags::NONE), options(options::ROAMING), state(state_t::NONE),
 error(error_t::NO_ERROR), endpoint(endpoint), address{""} {}

/**
 * @brief Конструктор структуры временных меток соединения в миллисекундах
 *
 */
awh::proto::quic::Connection::Times::Times() noexcept : now(0), idle(0) {}

/**
 * @brief Конструктор структуры транспортных параметров соединения (RFC 9000 §18)
 *
 */
awh::proto::quic::Connection::Transport::Transport() noexcept : resumed(false) {}

/**
 * @brief Конструктор структуры состояния потоков приложения (RFC 9000 §2)
 *
 */
awh::proto::quic::Connection::Streams::Streams() noexcept : cursor(0) {}

/**
 * @brief Конструктор структуры токенов проверки адреса (RFC 9000 §8.1)
 *
 */
awh::proto::quic::Connection::Token::Token() noexcept :
 retry(false), queued(false), reset{""}, address{""}, initial{""}, retried{""} {}

/**
 * @brief Конструктор структуры состояния фазы ключей уровня приложения (RFC 9001 §6)
 *
 */
awh::proto::quic::Connection::Phase::Phase() noexcept :
 ready(false), current(false), hasPrevious(false), sent(0), packets(0), discard(0) {}

/**
 * @brief Конструктор структуры состояния поиска размера пути (RFC 8899)
 *
 */
awh::proto::quic::Connection::PMTU::PMTU() noexcept :
 queued(false), size(MAX_DATAGRAM_SIZE),
 high(MAX_PROBE_SIZE), limit(MAX_PROBE_SIZE),
 probe(0), count(0), blackhole(0) {}

/**
 * @brief Конструктор структуры идентификатора соединения удалённого эндпоинта (RFC 9000 §5.1.1)
 *
 */
awh::proto::quic::Connection::Remote_CID::Remote_CID() noexcept :
 used(false), hasToken(false), seq(0), resetToken{0} {}

/**
 * @brief Конструктор структуры набора идентификаторов соединения (RFC 9000 §5.1.1)
 *
 */
awh::proto::quic::Connection::Routing::Routing() noexcept :
 retired(false), sequence(0), issuedSeq(1), retirePrior(0) {}

/**
 * @brief Конструктор структуры криптографического состояния соединения (RFC 9001)
 *
 * @param endpoint роль локального эндпоинта на соединении
 * @param ctx      идентификатор шаблона контекста безопасности
 *
 */
awh::proto::quic::Connection::Crypto::Crypto(const endpoint_t endpoint, const tls::coder::id_t ctx) noexcept :
 handshake(endpoint, ctx) {}

/**
 * @brief Метод определения пространства номеров пакетов по уровню шифрования
 *
 * @param level уровень шифрования
 * @return      пространство номеров пакетов
 *
 */
awh::proto::quic::Connection::space_t awh::proto::quic::Connection::space(const level_t level) const noexcept {
	/**
	 * Определяем уровень шифрования
	 */
	switch(level){
		// Уровень Initial
		case level_t::INITIAL:
			// Выводим пространство пакетов Initial
			return space_t::INITIAL;
		// Уровень хендшейка
		case level_t::HANDSHAKE:
			// Выводим пространство пакетов Handshake
			return space_t::HANDSHAKE;
		// Уровни ранних данных и приложения используют общее пространство (RFC 9000 §12.3)
		case level_t::EARLY_DATA:
		case level_t::APPLICATION:
			// Выводим пространство пакетов приложения
			return space_t::APPLICATION;
	}
	// Выводим пространство пакетов Initial по умолчанию
	return space_t::INITIAL;
}
/**
 * @brief Метод регистрации принятого номера пакета в диапазонах пространства
 *
 * @param space пространство номеров пакетов
 * @param pn    принятый номер пакета
 *
 */
void awh::proto::quic::Connection::record(const space_t space, const uint64_t pn) noexcept {
	// Получаем состояние пространства номеров пакетов
	auto & item = this->_spaces[static_cast <size_t> (space)];
	/**
	 * Учитываем маркировку ECN принятого пакета: счётчики возвращаются пиру эхом
	 * во фрейме ACK_ECN, и по их приросту он судит о перегрузке пути. Счёт ведётся
	 * по пакетам, а не по датаграммам: коалесцированные пакеты одной датаграммы
	 * несут одну маркировку и учитываются каждый (RFC 9000 §13.4)
	 */
	switch(static_cast <uint8_t> (this->_marking.received)){
		// Если пакет отмечен маршрутизатором как испытавший перегрузку
		case static_cast <uint8_t> (event::ecn_t::CE):
			// Увеличиваем счётчик принятых пакетов с маркировкой CE
			item.ce++;
		break;
		// Если пакет несёт маркировку поддержки ECN
		case static_cast <uint8_t> (event::ecn_t::ECT0):
			// Увеличиваем счётчик принятых пакетов по маркировке ECN заголовка IP-пакета
			item.ect0++;
		break;
		// Если пакет несёт альтернативную маркировку поддержки ECN
		case static_cast <uint8_t> (event::ecn_t::ECT1):
			// Увеличиваем счётчик принятых пакетов с маркировкой ECT(1)
			item.ect1++;
		break;
	}
	/**
	 * Если пакет принят не как непосредственный преемник наибольшего принятого -
	 * он пришёл вне очереди (переупорядочивание, заполнение либо образование
	 * разрыва), и подтверждение отправляется без задержки: это ускоряет обнаружение
	 * потерь удалённым эндпоинтом. Проверка выполняется до продвижения наибольшего
	 * принятого номера и учитывает лишь текущий пакет, а не давние разрывы в наборе
	 * принятых номеров - иначе одна невосполнимая потеря взводила бы немедленное
	 * подтверждение до конца соединения (RFC 9000 §13.2.1/§13.2.2)
	 */
	if(item.rx.has && (pn != (item.rx.largest + 1)))
		// Устанавливаем флаг необходимости немедленного подтверждения
		item.ackImmediate = true;
	// Если пакет в пространстве принимается впервые
	if(!item.rx.has){
		// Устанавливаем наибольший принятый номер пакета
		item.rx.largest = pn;
		// Устанавливаем флаг приёма хотя бы одного пакета
		item.rx.has = true;
		/**
		 * Запоминаем время приёма наибольшего принятого пакета: задержка подтверждения
		 * отсчитывается от приёма именно наибольшего подтверждаемого пакета, а не первого
		 * в цикле - иначе она систематически завышалась бы, занижая оценку RTT у
		 * удалённого эндпоинта (RFC 9000 §13.2.5)
		 */
		item.ackTime = this->_times.now;
	// Если принят номер пакета выше наибольшего принятого
	} else if(pn > item.rx.largest) {
		// Вычисляем сдвиг окна защиты от повторов
		const uint64_t shift = (pn - item.rx.largest);
		/**
		 * Сдвигаем окно и отмечаем в нём прежний наибольший номер пакета. При сдвиге
		 * ровно на 64 позиции сдвиг содержимого окна недопустим (неопределённое
		 * поведение), но прежний наибольший номер приходится на крайнюю позицию окна
		 * и отмечается старшим битом; при сдвиге свыше 64 окно вытесняется целиком
		 */
		item.dedup = (
			((shift < 64) ? ((item.dedup << shift) | (static_cast <uint64_t> (1) << (shift - 1))) :
			((shift == 64) ? (static_cast <uint64_t> (1) << 63) : 0))
		);
		// Обновляем наибольший принятый номер пакета
		item.rx.largest = pn;
		// Запоминаем время приёма нового наибольшего подтверждаемого пакета (RFC 9000 §13.2.5)
		item.ackTime = this->_times.now;
	/**
	 * Если принят номер пакета строго ниже наибольшего в пределах окна защиты от
	 * повторов. Условие pn < rx.largest делает сдвиг самозащищённым: при pn == rx.largest
	 * показатель (rx.largest - pn) - 1 обернулся бы в неопределённое поведение, а
	 * повторный приём наибольшего номера отсекается вызывающим ещё до record()
	 */
	} else if((pn < item.rx.largest) && ((item.rx.largest - pn) <= 64))
		// Отмечаем номер пакета принятым в окне
		item.dedup |= (static_cast <uint64_t> (1) << ((item.rx.largest - pn) - 1));
	/**
	 * Перебираем диапазоны принятых номеров пакетов (в порядке убывания)
	 */
	for(auto i = item.ranges.begin();; ++i){
		// Если диапазоны закончились
		if(i == item.ranges.end()){
			// Формируем новый диапазон из одного номера пакета
			frame::range_t range;
			// Устанавливаем наименьший номер диапазона
			range.low = pn;
			// Устанавливаем наибольший номер диапазона
			range.high = pn;
			// Добавляем диапазон в конец списка
			item.ranges.push_back(range);
			// Выходим из цикла
			break;
		}
		// Если номер пакета выше текущего диапазона с разрывом
		if(pn > (i->high + 1)){
			// Формируем новый диапазон из одного номера пакета
			frame::range_t range;
			// Устанавливаем наименьший номер диапазона
			range.low = pn;
			// Устанавливаем наибольший номер диапазона
			range.high = pn;
			// Вставляем диапазон перед текущим
			item.ranges.insert(i, range);
			// Выходим из цикла
			break;
		}
		/**
		 * Если номер пакета примыкает к диапазону сверху: смыкание с предыдущим
		 * диапазоном здесь невозможно и не проверяется. Диапазоны хранятся по
		 * убыванию, и чтобы перебор дошёл до непервого диапазона, номер обязан
		 * отстоять от предыдущего не менее чем на два - иначе он был бы поглощён
		 * им самим. Смыкание же требует ровно единицы, поэтому разрыв сверху
		 * закрывается ветвью примыкания снизу к предыдущему диапазону
		 */
		if(pn == (i->high + 1)){
			// Расширяем диапазон вверх
			i->high = pn;
			// Выходим из цикла
			break;
		}
		// Если номер пакета уже входит в диапазон
		if(pn >= i->low)
			// Выходим из цикла - дубликат
			break;
		// Если номер пакета примыкает к диапазону снизу
		if(pn == (i->low - 1)){
			// Расширяем диапазон вниз
			i->low = pn;
			// Если следующий диапазон примыкает к расширенному
			if(((i + 1) != item.ranges.end()) && ((i + 1)->high == (pn - 1))){
				// Расширяем текущий диапазон до следующего
				i->low = (i + 1)->low;
				// Удаляем следующий диапазон
				item.ranges.erase(i + 1);
			}
			// Выходим из цикла
			break;
		}
	}
	// Если количество диапазонов превысило лимит
	if(item.ranges.size() > MAX_ACK_RANGES)
		// Удаляем диапазон с наименьшими номерами пакетов
		item.ranges.pop_back();
}
/**
 * @brief Метод проверки повторного приёма номера пакета
 *
 * @param space пространство номеров пакетов
 * @param pn    принятый номер пакета
 * @return      результат проверки (true - пакет уже был принят)
 *
 */
bool awh::proto::quic::Connection::duplicate(const space_t space, const uint64_t pn) const noexcept {
	// Получаем состояние пространства номеров пакетов
	const auto & item = this->_spaces[static_cast <size_t> (space)];
	// Если пакетов в пространстве ещё не принималось
	if(!item.rx.has)
		// Выводим отрицательный результат
		return false;
	// Если номер пакета выше наибольшего принятого
	if(pn > item.rx.largest)
		// Выводим отрицательный результат - пакет принимается впервые
		return false;
	// Если номер пакета совпадает с наибольшим принятым
	if(pn == item.rx.largest)
		// Выводим положительный результат - дубликат
		return true;
	// Вычисляем удаление номера пакета от наибольшего принятого
	const uint64_t delta = (item.rx.largest - pn);
	/**
	 * Если номер пакета вышел за пределы окна защиты от повторов - принять его
	 * безопасно нельзя, состояние приёма для него уже не хранится (RFC 9000 §12.3)
	 */
	if(delta > 64)
		// Выводим положительный результат - пакет отбрасывается как устаревший
		return true;
	// Выводим результат проверки номера пакета в окне
	return ((item.dedup >> (delta - 1)) & 1) != 0;
}
/**
 * @brief Метод перекладывания исходящих CRYPTO-данных хендшейка в буферы пространств
 *
 */
void awh::proto::quic::Connection::pull() noexcept {
	// Список уровней шифрования с собственными CRYPTO-потоками
	static const level_t levels[] = {level_t::INITIAL, level_t::HANDSHAKE, level_t::APPLICATION};
	/**
	 * Перебираем список уровней шифрования
	 */
	for(auto & level : levels){
		// Если у хендшейк-машины есть исходящие CRYPTO-данные уровня
		if(this->_crypto.handshake.pending(level))
			// Перекладываем данные в буфер пространства номеров пакетов
			this->_spaces[static_cast <size_t> (this->space(level))].tx.buffer.append(this->_crypto.handshake.data(level));
	}
}
/**
 * @brief Метод постановки завершения соединения с ошибкой транспорта в очередь
 *
 * @param error код ошибки транспорта
 *
 */
void awh::proto::quic::Connection::fail(const error_t error) noexcept {
	/**
	 * Если завершение соединения ещё не поставлено в очередь и не выполнено удалённым
	 * эндпоинтом: завершённое им соединение своим завершением не перекрывается -
	 * отправка пакетов в этом состоянии запрещена, а причина завершения уже
	 * получена от него самого (RFC 9000 §10.2.2)
	 */
	if(!this->_close.queued && (this->_core.state != state_t::DRAINING)){
		/**
		 * Записываем причину в лог: завершение с ошибкой транспорта - это единственная
		 * точка, где соединение рвётся по нарушению протокола, и без диагностики
		 * причина разрыва снаружи неразличима
		 */
		const string_view name = errorName(error);
		// Записываем ошибку в лог
		log::print(
			"QUIC connection closed by transport error: %s (0x%llx)", log::flag_t::CRITICAL,
			string(name).c_str(), static_cast <unsigned long long> (error)
		);
		// Устанавливаем код ошибки транспорта соединения
		this->_core.error = error;
		// Устанавливаем код ошибки завершения соединения
		this->_close.code = static_cast <uint64_t> (error);
		// Сбрасываем флаг ошибки приложения
		this->_close.app = false;
		// Устанавливаем флаг постановки завершения соединения в очередь
		this->_close.queued = true;
		// Устанавливаем состояние завершения соединения
		this->_core.state = state_t::CLOSING;
	}
}
/**
 * @brief Метод сброса ключей уровня вместе с состоянием восстановления потерь (RFC 9001 §4.9)
 *
 * @param level уровень шифрования
 *
 */
void awh::proto::quic::Connection::discard(const level_t level) noexcept {
	// Сбрасываем ключи уровня шифрования
	this->_crypto.handshake.discard(level);
	// Получаем состояние пространства номеров пакетов
	auto & item = this->_spaces[static_cast <size_t> (this->space(level))];
	/**
	 * Перебираем список отправленных пакетов пространства
	 */
	for(auto & packet : item.sent)
		// Списываем пакет из октетов в полёте (RFC 9002 §B.8)
		this->_congestion.inflight -= ::min(this->_congestion.inflight, static_cast <uint64_t> (packet.size));
	// Очищаем список отправленных пакетов
	item.sent.clear();
	// При отбрасывании уровня приложения сбрасываем и очередь исходящих PING
	if(level == level_t::APPLICATION)
		// Очищаем очередь токенов PING
		this->_pingTokens.clear();
	// Очищаем очередь ретрансмиссии CRYPTO-данных
	item.rtxQueue.clear();
	// Очищаем буфер исходящих CRYPTO-данных
	item.tx.buffer.clear();
	// Очищаем буфер сборки входящих CRYPTO-данных отброшенного уровня (RFC 9001 §4.9)
	item.rx.buffer.clear();
	// Обнуляем учёт размера буфера сборки входящих CRYPTO-данных
	item.rx.buffered = 0;
	// Сбрасываем флаг необходимости отправки зондирующего фрейма PING
	item.pingQueued = false;
	// Сбрасываем флаг взведённого таймера детекта потерь
	item.hasLossTime = false;
	// Сбрасываем флаг наличия отправленных ack-eliciting пакетов
	item.hasElicited = false;
	// Сбрасываем флаг необходимости отправки подтверждения
	item.ackElicited = false;
	// Сбрасываем флаг необходимости немедленного подтверждения
	item.ackImmediate = false;
}
/**
 * @brief Метод обновления оценки задержки приёма-передачи (RFC 9002 §5.3)
 *
 * @param sample измеренная задержка приёма-передачи
 * @param delay  задержка подтверждения удалённого эндпоинта
 *
 */
void awh::proto::quic::Connection::rtt(const uint64_t sample, const uint64_t delay) noexcept {
	// Устанавливаем последнюю измеренную задержку приёма-передачи
	this->_rtt.latest = sample;
	// Если это первое измерение задержки приёма-передачи
	if(!this->_rtt.sampled){
		// Устанавливаем минимальную задержку приёма-передачи
		this->_rtt.minimum = sample;
		// Устанавливаем сглаженную задержку приёма-передачи
		this->_rtt.smoothed = sample;
		// Устанавливаем вариативность задержки приёма-передачи
		this->_rtt.variation = (sample / 2);
		// Устанавливаем флаг наличия первого измерения
		this->_rtt.sampled = true;
	// Если измерения уже выполнялись
	} else {
		// Обновляем минимальную задержку приёма-передачи
		this->_rtt.minimum = ::min(this->_rtt.minimum, sample);
		// Скорректированная задержка приёма-передачи
		uint64_t adjusted = sample;
		// Если вычитание задержки подтверждения не опускает оценку ниже минимальной (RFC 9002 §5.3)
		if((adjusted >= delay) && ((adjusted - delay) >= this->_rtt.minimum))
			// Вычитаем задержку подтверждения удалённого эндпоинта
			adjusted -= delay;
		// Вычисляем отклонение от сглаженной задержки
		const uint64_t deviation = ((this->_rtt.smoothed > adjusted) ? (this->_rtt.smoothed - adjusted) : (adjusted - this->_rtt.smoothed));
		// Обновляем вариативность задержки приёма-передачи
		this->_rtt.variation = (((3 * this->_rtt.variation) + deviation) / 4);
		// Обновляем сглаженную задержку приёма-передачи
		this->_rtt.smoothed = (((7 * this->_rtt.smoothed) + adjusted) / 8);
	}
}
/**
 * @brief Метод получения переиспользуемой учётной записи пакета из пула
 *
 * @return учётная запись со свежими полями и сохранённой ёмкостью векторов
 *
 */
awh::proto::quic::Connection::sent_t awh::proto::quic::Connection::acquire() noexcept {
	// Создаём запись со свежими скалярными полями (конструктор по умолчанию)
	sent_t record;
	// Если в пуле есть освобождённые записи
	if(!this->_sentPool.empty()){
		// Переносим в запись сохранённую ёмкость векторов из пула (пуловые векторы уже пусты)
		record.stream.swap(this->_sentPool.back().stream);
		record.control.swap(this->_sentPool.back().control);
		record.crypto.swap(this->_sentPool.back().crypto);
		// Удаляем опустошённую запись из пула
		this->_sentPool.pop_back();
	}
	// Возвращаем подготовленную запись
	return record;
}
/**
 * @brief Метод возврата учётной записи пакета в пул для переиспользования
 *
 * @param record освобождаемая учётная запись отправленного пакета
 *
 */
void awh::proto::quic::Connection::recycle(sent_t & record) noexcept {
	// Предел размера пула: не удерживаем больше записей, чем бывает пакетов в полёте
	if(this->_sentPool.size() >= SENT_POOL_LIMIT)
		// Сверх предела запись просто освобождается
		return;
	// Очищаем векторы записи с сохранением выделенной ёмкости
	record.stream.clear();
	record.control.clear();
	record.crypto.clear();
	// Сохраняем запись в пуле для переиспользования её буферов
	this->_sentPool.push_back(::move(record));
}
/**
 * @brief Метод повторной постановки содержимого пакета в очереди отправки (RFC 9002 §6.3)
 *
 * @param space  пространство номеров пакетов
 * @param packet учётная запись потерянного либо зондируемого пакета
 *
 */
void awh::proto::quic::Connection::requeue(const space_t space, const sent_t & packet) noexcept {
	// Получаем состояние пространства номеров пакетов
	auto & item = this->_spaces[static_cast <size_t> (space)];
	/**
	 * Перебираем отправленные CRYPTO-данные пакета
	 */
	for(auto & chunk : packet.crypto)
		// Ставим CRYPTO-данные в очередь ретрансмиссии
		item.rtxQueue.push_back(chunk);
	// Если пакет содержал фрейм HANDSHAKE_DONE
	if(packet.handshakeDone)
		// Восстанавливаем флаг необходимости отправки фрейма HANDSHAKE_DONE
		this->_core.flags |= flags::HANDSHAKE_DONE;
	/**
	 * Перебираем отправленные блоки данных потоков приложения
	 */
	for(auto & chunk : packet.stream){
		/**
		 * Блок пустого фрейма с FIN либо блок ретрансмиссии, уже несущий свои данные,
		 * ставится в очередь как есть. Блок свежей отправки данных при этом не несёт -
		 * он ссылается на буфер отправки потока, откуда данные и перечитываются
		 */
		if((chunk.size == 0) || !chunk.data.empty()){
			// Ставим блок данных потока в очередь ретрансмиссии
			this->_stream.retransmit.push_back(chunk);
			// Переходим к следующему блоку
			continue;
		}
		// Ищем поток по идентификатору
		auto i = this->_stream.list.find(chunk.sid);
		// Если поток уже удалён (сброшен либо собран) - ретранслировать нечего
		if(i == this->_stream.list.end())
			// Переходим к следующему блоку
			continue;
		// Получаем состояние потока
		auto & stream = i->second;
		// Смещение начала буфера отправки в потоке
		const uint64_t base = (stream.tx.offset - stream.tx.cursor);
		/**
		 * Если данные блока уже подтверждены и освобождены уплотнением - ретрансмиссия
		 * не нужна: подтверждённый пакет, ошибочно признанный потерянным, повторной
		 * отправки не требует (RFC 9002 §6.3)
		 */
		if((chunk.offset < base) || ((chunk.offset + chunk.size) > (base + stream.tx.buffer.size())))
			// Переходим к следующему блоку
			continue;
		// Формируем блок данных для очереди ретрансмиссии
		chunk_t rtx;
		// Устанавливаем флаг завершения потока
		rtx.fin = chunk.fin;
		// Устанавливаем идентификатор потока
		rtx.sid = chunk.sid;
		// Устанавливаем длину блока данных
		rtx.size = chunk.size;
		// Устанавливаем смещение данных в потоке
		rtx.offset = chunk.offset;
		// Перечитываем данные блока из удержанного буфера отправки потока
		rtx.data.assign(stream.tx.buffer, static_cast <size_t> (chunk.offset - base), static_cast <size_t> (chunk.size));
		// Ставим блок данных потока в очередь ретрансмиссии
		this->_stream.retransmit.push_back(::move(rtx));
	}
	/**
	 * Перебираем отправленные управляющие фреймы пакета
	 */
	for(auto & control : packet.control){
		/**
		 * Определяем тип управляющего фрейма
		 */
		switch(control.first){
			// Фрейм лимита данных соединения MAX_DATA
			case frame_t::MAX_DATA:
				// Восстанавливаем флаг необходимости отправки обновлённого лимита
				this->_flow.rx.queued = true;
			break;
			// Фрейм токена проверки адреса для будущих соединений NEW_TOKEN
			case frame_t::NEW_TOKEN:
				// Восстанавливаем флаг необходимости отправки токена проверки адреса
				this->_token.queued = true;
			break;
			// Фрейм лимита двунаправленных потоков MAX_STREAMS
			case frame_t::MAX_STREAMS_BIDI:
				// Восстанавливаем флаг необходимости отправки обновлённого лимита
				this->_limits.bidiQueued = true;
			break;
			// Фрейм лимита однонаправленных потоков MAX_STREAMS
			case frame_t::MAX_STREAMS_UNI:
				// Восстанавливаем флаг необходимости отправки обновлённого лимита
				this->_limits.uniQueued = true;
			break;
			// Фрейм анонса нового идентификатора соединения NEW_CONNECTION_ID
			case frame_t::NEW_CONNECTION_ID: {
				// Если идентификатор ещё выдан (не выведен из обращения)
				if(this->_cids.routing.issued.find(control.second) != this->_cids.routing.issued.end())
					// Восстанавливаем порядковый номер в очереди отправки анонсов
					this->_cids.routing.issueQueue.push_back(control.second);
			} break;
			// Фрейм вывода идентификатора соединения из обращения RETIRE_CONNECTION_ID
			case frame_t::RETIRE_CONNECTION_ID:
				/**
				 * Восстанавливаем порядковый номер в очереди вывода, если предел не
				 * достигнут: вывод идемпотентен, а неограниченное восстановление при
				 * потере подтверждений наращивало бы очередь сверх предела приёмного
				 * пути. Сброшенный при переполнении фрейм не критичен - удалённый
				 * эндпоинт лишь дольше удержит выведенный идентификатор (RFC 9000 §5.1.2)
				 */
				if(this->_cids.routing.retireQueue.size() < MAX_QUEUED_RETIRES)
					// Восстанавливаем порядковый номер в очереди вывода из обращения
					this->_cids.routing.retireQueue.push_back(control.second);
			break;
			/**
			 * Фрейм ответа на проверку достижимости пути PATH_RESPONSE: ретрансмиссии
			 * не подлежит - при его потере удалённый эндпоинт присылает новую проверку,
			 * на которую отправляется новый ответ (RFC 9000 §13.3)
			 */
			case frame_t::PATH_RESPONSE: break;
			// Фрейм проверки достижимости пути PATH_CHALLENGE
			case frame_t::PATH_CHALLENGE: {
				// Если ответ на проверку пути ещё не получен
				if(this->_path.pending)
					// Восстанавливаем флаг необходимости отправки фрейма PATH_CHALLENGE
					this->_path.queued = true;
			} break;
			// Фрейм блокировки лимитом данных соединения DATA_BLOCKED
			case frame_t::DATA_BLOCKED:
				// Восстанавливаем флаг заблокированной отправки данных соединения
				this->_flow.tx.blocked = true;
			break;
			// Фрейм блокировки лимитом двунаправленных потоков STREAMS_BLOCKED
			case frame_t::STREAMS_BLOCKED_BIDI:
				// Восстанавливаем флаг блокировки открытия двунаправленных потоков
				this->_limits.bidiBlocked = true;
			break;
			// Фрейм блокировки лимитом однонаправленных потоков STREAMS_BLOCKED
			case frame_t::STREAMS_BLOCKED_UNI:
				// Восстанавливаем флаг блокировки открытия однонаправленных потоков
				this->_limits.uniBlocked = true;
			break;
			// Фреймы состояния потока
			case frame_t::RESET_STREAM:
			case frame_t::STOP_SENDING:
			case frame_t::MAX_STREAM_DATA:
			case frame_t::STREAM_DATA_BLOCKED: {
				// Ищем поток по идентификатору
				auto i = this->_stream.list.find(control.second);
				// Если поток найден
				if(i != this->_stream.list.end()){
					// Если потерян фрейм лимита данных потока MAX_STREAM_DATA
					if(control.first == frame_t::MAX_STREAM_DATA)
						// Восстанавливаем флаг необходимости отправки обновлённого лимита
						i->second.rx.maxQueued = true;
					// Если потерян фрейм аварийного завершения потока RESET_STREAM
					else if(control.first == frame_t::RESET_STREAM)
						// Восстанавливаем флаг необходимости отправки фрейма RESET_STREAM
						i->second.tx.reset = true;
					// Если потерян фрейм блокировки лимитом данных потока STREAM_DATA_BLOCKED
					else if(control.first == frame_t::STREAM_DATA_BLOCKED)
						// Восстанавливаем флаг заблокированной отправки данных потока
						i->second.tx.blocked = true;
					// Если потерян фрейм запроса прекращения передачи STOP_SENDING
					else i->second.stopQueued = true;
					// Ставим поток в список ожидающих управляющих фреймов
					this->schedule(control.second);
				}
			} break;
			// Остальные управляющие фреймы не ретранслируются
			default: break;
		}
	}
}
/**
 * @brief Метод учёта подтверждения отправленного блока данных потока (RFC 9000 §13.3)
 *
 * @param chunk отправленный блок данных потока из учётной записи пакета
 *
 */
void awh::proto::quic::Connection::settle(const chunk_t & chunk) noexcept {
	// Блок без данных (пустой фрейм с FIN) в буфере отправки освобождать нечего
	if(chunk.size == 0)
		// Выходим из метода
		return;
	// Ищем поток по идентификатору
	auto i = this->_stream.list.find(chunk.sid);
	// Если поток уже удалён - подтверждать нечего
	if(i == this->_stream.list.end())
		// Выходим из метода
		return;
	// Получаем состояние потока
	auto & stream = i->second;
	// Вычисляем смещение конца подтверждённого блока
	const uint64_t end = (chunk.offset + chunk.size);
	// Если блок целиком лежит в уже подтверждённом префиксе - повторное подтверждение
	if(end <= stream.tx.acked)
		// Выходим из метода
		return;
	// Если блок примыкает к подтверждённому префиксу либо перекрывает его - продвигаем префикс
	if(chunk.offset <= stream.tx.acked)
		// Продвигаем непрерывно подтверждённый префикс до конца блока
		stream.tx.acked = end;
	// Если блок подтверждён не по порядку - запоминаем его как примыкающий диапазон
	else {
		// Добавляем диапазон в очередь, ключ - смещение начала блока
		auto res = stream.tx.pending.emplace(chunk.offset, end);
		// Если диапазон с таким смещением уже есть (пере-сегментация ретрансмиссии при PTO) - расширяем его концом
		if(!res.second && (end > res.first->second))
			// Запоминаем наибольший конец перекрывающихся диапазонов
			res.first->second = end;
	}
	/**
	 * Поглощаем примыкающие и перекрывающие префикс подтверждённые диапазоны: конец
	 * одного блока примыкает к началу следующего, поэтому префикс продвигается по
	 * цепочке. Диапазоны, целиком ушедшие под префикс (перекрытие при PTO и пере-
	 * сегментации ретрансмиссии), отбрасываются, не оставляя осиротевших записей
	 */
	auto next = stream.tx.pending.begin();
	/**
	 * Пока в очереди есть диапазон, начинающийся на границе префикса либо под ней
	 */
	while((next != stream.tx.pending.end()) && (next->first <= stream.tx.acked)){
		// Если конец диапазона выходит за префикс - продвигаем префикс до него
		if(next->second > stream.tx.acked)
			// Продвигаем префикс до конца поглощённого диапазона
			stream.tx.acked = next->second;
		// Удаляем поглощённый либо ушедший под префикс диапазон и переходим к следующему
		next = stream.tx.pending.erase(next);
	}
}
/**
 * @brief Метод постановки потока в список ожидающих управляющих фреймов
 *
 * @param sid идентификатор потока
 *
 */
void awh::proto::quic::Connection::schedule(const uint64_t sid) noexcept {
	// Ищем поток по идентификатору
	auto i = this->_stream.list.find(sid);
	// Если поток не найден - ставить в очередь нечего
	if(i == this->_stream.list.end())
		// Выходим из метода
		return;
	// Если поток ещё не в списке ожидающих управляющих фреймов
	if(!i->second.controlPending){
		// Отмечаем присутствие потока в списке
		i->second.controlPending = true;
		// Добавляем идентификатор потока в список ожидающих управляющих фреймов
		this->_stream.control.push_back(sid);
	}
}
/**
 * @brief Метод постановки потока в набор потоков с данными к отправке
 *
 * @param sid идентификатор потока
 *
 */
void awh::proto::quic::Connection::pending(const uint64_t sid) noexcept {
	// Позиция вставки в отсортированном наборе потоков с данными
	auto pos = lower_bound(this->_stream.writable.begin(), this->_stream.writable.end(), sid);
	// Если поток ещё не в наборе
	if((pos == this->_stream.writable.end()) || (* pos != sid))
		// Вставляем с сохранением порядка (ёмкость вектора переиспользуется, узлы не выделяются)
		this->_stream.writable.insert(pos, sid);
}
/**
 * @brief Метод удаления потока из набора потоков с данными к отправке
 *
 * @param sid идентификатор потока
 *
 */
void awh::proto::quic::Connection::dequeue(const uint64_t sid) noexcept {
	// Позиция потока в отсортированном наборе потоков с данными
	auto pos = lower_bound(this->_stream.writable.begin(), this->_stream.writable.end(), sid);
	// Если поток присутствует в наборе - удаляем его
	if((pos != this->_stream.writable.end()) && (* pos == sid))
		// Удаляем поток из набора
		this->_stream.writable.erase(pos);
}
/**
 * @brief Метод проверки пути на поддержку ECN по счётчикам подтверждения (RFC 9000 §13.4.2.1)
 *
 * @param space  пространство номеров пакетов
 * @param frame  разобранный фрейм подтверждения со счётчиками маркировок
 * @param marked количество впервые подтверждённых помеченных пакетов
 * @return       результат обнаружения прироста счётчика перегрузки
 *
 */
bool awh::proto::quic::Connection::validate(const space_t space, const frame::ack_t & frame, const uint64_t marked) noexcept {
	/**
	 * Если маркировка исходящих датаграмм не ведётся либо проверка пути уже не
	 * пройдена: счётчики маркировок удалённого узла в обоих случаях недостоверны,
	 * и сокращать по ним окно перегрузки нельзя - иначе удалённый узел получил бы
	 * возможность произвольно давить нашу скорость отправки (RFC 9000 §13.4.2.2)
	 */
	if(!this->_marking.enabled || this->_marking.failed)
		// Выводим отрицательный результат - счётчики маркировок не обрабатываются
		return false;
	// Получаем состояние пространства номеров пакетов
	auto & item = this->_spaces[static_cast <size_t> (space)];
	// Флаг обнаруженного прироста счётчика перегрузки
	bool congested = false;
	// Флаг непройденной проверки пути
	bool failed = false;
	// Если фрейм подтверждения несёт счётчики маркировок
	if(frame.hasEcn){
		/**
		 * Проверяем счётчики на убывание: счётчики маркировок удалённого узла
		 * только растут, и убывание любого из них означает их недостоверность
		 */
		failed = (item.hasPeerEcn && ((frame.ect0 < item.peerEct0) || (frame.ect1 < item.peerEct1) || (frame.ce < item.peerCe)));
		// Если счётчики маркировок достоверны
		if(!failed)
			/**
			 * Проверяем суммарный счётчик: удалённый узел не вправе учесть больше
			 * помеченных пакетов, чем было отправлено локальным эндпоинтом
			 */
			failed = ((frame.ect0 + frame.ect1 + frame.ce) > item.ecnSent);
		// Если счётчики маркировок достоверны и подтверждены помеченные пакеты
		if(!failed && (marked > 0)){
			// Вычисляем прирост счётчика пакетов с маркировкой поддержки ECN
			const uint64_t ect0 = (frame.ect0 - (item.hasPeerEcn ? item.peerEct0 : 0));
			// Вычисляем прирост счётчика пакетов с маркировкой перегрузки
			const uint64_t ce = (frame.ce - (item.hasPeerEcn ? item.peerCe : 0));
			/**
			 * Маркировка накладывается кодом ECT(0), поэтому каждый подтверждённый
			 * помеченный пакет обязан отразиться приростом счётчика поддержки либо
			 * счётчика перегрузки. Меньший прирост означает, что маркировку стёр
			 * либо подменил промежуточный узел пути
			 */
			failed = ((ect0 + ce) < marked);
		}
		// Если проверка пути пройдена
		if(!failed){
			/**
			 * Определяем прирост счётчика пакетов с маркировкой перегрузки: на первом
			 * подтверждении со счётчиками (hasPeerEcn ещё не установлен) базовым значением
			 * служит ноль, иначе - ранее запомненный счётчик. Прежняя привязка к hasPeerEcn
			 * упускала бы самую первую маркировку перегрузки на пути (RFC 9002 §7.1)
			 */
			congested = (frame.ce > (item.hasPeerEcn ? item.peerCe : 0));
			// Устанавливаем флаг приёма счётчиков маркировок от пира
			item.hasPeerEcn = true;
			// Запоминаем счётчик пакетов с маркировкой перегрузки
			item.peerCe = frame.ce;
			// Запоминаем счётчик пакетов с маркировкой поддержки ECN
			item.peerEct0 = frame.ect0;
			// Запоминаем счётчик пакетов с альтернативной маркировкой поддержки ECN
			item.peerEct1 = frame.ect1;
		}
	/**
	 * Если счётчиков маркировок нет, а помеченные пакеты подтверждены: маркировку
	 * стёр промежуточный узел пути либо удалённый узел её не возвращает
	 */
	} else failed = (marked > 0);
	// Если проверка пути не пройдена
	if((this->_marking.failed = failed)){
		// Записываем в лог сообщение о непройденной проверке пути
		log::print("QUIC path does not support ECN, outgoing marking disabled", log::flag_t::WARNING);
		// Выводим отрицательный результат - счётчикам перегрузки доверять нельзя
		return false;
	}
	// Выводим результат обнаружения прироста счётчика перегрузки
	return congested;
}
/**
 * @brief Метод возврата содержимого отправленных ранних данных в очереди отправки (RFC 9001 §4.6.2)
 *
 */
void awh::proto::quic::Connection::restore() noexcept {
	// Количество возвращённых в очереди отправки ранних пакетов
	size_t count = 0;
	/**
	 * Сбрасываем ключи уровня ранних данных: отправка ранних пакетов после отказа
	 * запрещена, а их содержимое уходит защитой уровня приложения. Общий метод
	 * сброса ключей здесь неприменим - уровни ранних данных и приложения делят
	 * пространство номеров пакетов, и он снял бы с учёта пакеты обоих
	 */
	this->_crypto.handshake.discard(level_t::EARLY_DATA);
	// Получаем состояние пространства номеров пакетов приложения
	auto & item = this->_spaces[static_cast <size_t> (space_t::APPLICATION)];
	/**
	 * Перебираем список отправленных и ещё не подтверждённых пакетов пространства
	 */
	for(auto i = item.sent.begin(); i != item.sent.end();){
		// Если пакет отправлен не на уровне ранних данных
		if(!i->early){
			// Переходим к следующему пакету
			++i;
			// Продолжаем перебор
			continue;
		}
		// Ставим содержимое раннего пакета в очереди отправки
		this->requeue(space_t::APPLICATION, * i);
		// Списываем ранний пакет из октетов в полёте (RFC 9002 §B.8)
		this->_congestion.inflight -= ::min(this->_congestion.inflight, static_cast <uint64_t> (i->size));
		// Считаем возвращённый в очереди отправки ранний пакет
		count++;
		// Удаляем ранний пакет из списка отправленных
		i = item.sent.erase(i);
	}
	// Если неподтверждённых пакетов пространства не осталось
	if(item.sent.empty())
		// Сбрасываем флаг взведённого таймера детекта потерь
		item.hasLossTime = false;
	// Записываем в лог сообщение об отказе удалённого узла в ранних данных
	log::print("QUIC early data rejected by peer, %zu packet(s) requeued", log::flag_t::INFO, count);
}
/**
 * @brief Метод продвижения поиска размера пути (RFC 8899 §5.3)
 *
 */
void awh::proto::quic::Connection::discover() noexcept {
	/**
	 * Если хендшейк не подтверждён либо адрес удалённого узла ещё не проверен:
	 * зондирование до завершения хендшейка только мешает - пакеты хендшейка и без
	 * того ограничены размером, который обязан пропускать любой путь (RFC 9000 §14.1).
	 * До подтверждения адреса зонды тратили бы лимит анти-амплификации, отнимая
	 * его у проверки достижимости пути (RFC 9000 §8.1)
	 */
	if(!(this->_core.flags & flags::CONFIRMED) || (this->_core.state != state_t::CONNECTED) || !this->_amplify.validated){
		// Сбрасываем размер собираемого зонда
		this->_pmtu.probe = 0;
		// Сбрасываем флаг необходимости отправки зонда
		this->_pmtu.queued = false;
		// Выходим из метода
		return;
	}
	/**
	 * Ограничиваем верхнюю границу поиска анонсированным удалённым узлом пределом
	 * приёма: датаграмму сверх него он не разберёт (RFC 9000 §18.2)
	 */
	if(this->_transport.remote.maxUdpPayloadSize > 0)
		// Опускаем верхнюю границу до анонсированного предела приёма
		this->_pmtu.high = ::min(this->_pmtu.high, static_cast <size_t> (this->_transport.remote.maxUdpPayloadSize));
	/**
	 * Если интервал поиска сузился до точности: продолжать зондирование незачем -
	 * выигрыш от уточнения не окупает отправки зондов (RFC 8899 §5.1)
	 */
	if((this->_pmtu.high <= this->_pmtu.size) || ((this->_pmtu.high - this->_pmtu.size) < PMTU_GRANULARITY)){
		// Сбрасываем размер собираемого зонда
		this->_pmtu.probe = 0;
		// Сбрасываем флаг необходимости отправки зонда
		this->_pmtu.queued = false;
		// Выходим из метода - поиск размера пути завершён
		return;
	}
	// Вычисляем размер очередного зонда делением интервала поиска пополам
	this->_pmtu.probe = (this->_pmtu.size + ((this->_pmtu.high - this->_pmtu.size + 1) / 2));
	// Обнуляем количество отправленных попыток зонда
	this->_pmtu.count = 0;
	// Устанавливаем флаг необходимости отправки зонда размера пути
	this->_pmtu.queued = true;
}
/**
 * @brief Метод учёта потери полноразмерной датаграммы для детекции чёрной дыры пути (RFC 8899 §5.4)
 *
 */
void awh::proto::quic::Connection::deflate() noexcept {
	// Если серия подряд потерянных полноразмерных датаграмм не исчерпала предел проб
	if((++this->_pmtu.blackhole) < PMTU_PROBES)
		// Продолжаем накапливать серию - одиночная потеря чёрной дырой ещё не является
		return;
	// Опускаем подтверждённый размер исходящей датаграммы к обязательному минимуму
	this->_pmtu.size = MAX_DATAGRAM_SIZE;
	// Восстанавливаем верхнюю границу поиска до заданной вызывающим кодом
	this->_pmtu.high = this->_pmtu.limit;
	// Сбрасываем размер собираемого зонда
	this->_pmtu.probe = 0;
	// Обнуляем количество отправленных попыток зонда
	this->_pmtu.count = 0;
	// Обнуляем счётчик детекции чёрной дыры
	this->_pmtu.blackhole = 0;
	// Записываем в лог сообщение о понижении размера пути
	log::print("QUIC path black hole detected, maximum transmission unit lowered to %zu bytes", log::flag_t::WARNING, this->_pmtu.size);
	// Начинаем поиск размера пути заново зондированием (RFC 8899 §5.4)
	this->discover();
}
/**
 * @brief Метод детекта потерянных пакетов пространства (RFC 9002 §6.1)
 *
 * @param space пространство номеров пакетов
 *
 */
void awh::proto::quic::Connection::detect(const space_t space, const vector <uint64_t> & ackedTimes) noexcept {
	// Получаем состояние пространства номеров пакетов
	auto & item = this->_spaces[static_cast <size_t> (space)];
	// Сбрасываем флаг взведённого таймера детекта потерь
	item.hasLossTime = false;
	// Если подтверждений от пира ещё не было
	if(!item.hasAcked)
		// Выходим из метода - детект потерь невозможен
		return;
	// Размер полёта до списания потерянных пакетов: начало отсчёта PRR (RFC 6937 §3)
	const uint64_t flight = this->_congestion.inflight;
	// Вычисляем базовую задержку детекта потерь (RFC 9002 §6.1.2)
	const uint64_t base = (this->_rtt.sampled ? ::max(this->_rtt.latest, this->_rtt.smoothed) : INITIAL_RTT);
	// Вычисляем задержку детекта потерь с коэффициентом 9/8
	const uint64_t lossDelay = ::max((9 * base) / 8, GRANULARITY);
	// Флаг наличия потерянных пакетов
	bool lost = false;
	// Флаг учтённой в этом проходе потери полноразмерной датаграммы (детекция чёрной дыры)
	bool deflated = false;
	// Флаг обнаруженного периода устойчивой перегрузки
	bool persistent = false;
	// Время отправки наиболее позднего потерянного пакета
	uint64_t lostTime = 0;
	// Время отправки последнего потерянного пакета периода
	uint64_t periodEnd = 0;
	// Количество потерянных пакетов периода
	size_t periodCount = 0;
	/**
	 * Границы периода потерь, пригодного для оценки устойчивой перегрузки: учитываются
	 * только пакеты, отправленные после наиболее позднего подтверждённого прежними
	 * фреймами. Всё отправленное до него подтверждением закрыто. Дополнительно период
	 * разрывается подтверждением текущего фрейма, попавшим внутрь серии потерь: период
	 * устойчивой перегрузки требует отсутствия подтверждений внутри него (RFC 9002 §7.6)
	 */
	uint64_t periodStart = 0;
	// Токены PING приложения, потерянные в этом проходе
	vector <uint64_t> lostPings;
	/**
	 * Перебираем список отправленных пакетов
	 */
	for(auto i = item.sent.begin(); i != item.sent.end();){
		// Если пакет отправлен после наибольшего подтверждённого - потеря не детектируется
		if(i->pn > item.largestAcked){
			// Переходим к следующему пакету
			++i;
			// Продолжаем перебор
			continue;
		}
		// Если пакет потерян по порогу номера либо по порогу времени (RFC 9002 §6.1.1/§6.1.2)
		if(((i->pn + PACKET_THRESHOLD) <= item.largestAcked) || ((i->time + lossDelay) <= this->_times.now)){
			/**
			 * Если потерян зонд размера пути: пакет отброшен как не помещающийся
			 * в путь, а не из-за затора, поэтому событием перегрузки его потеря
			 * не является и в оценку устойчивой перегрузки не входит (RFC 9000 §14.4)
			 */
			if(i->pmtu){
				// Списываем потерянный зонд из октетов в полёте (RFC 9002 §B.8)
				this->_congestion.inflight -= ::min(this->_congestion.inflight, static_cast <uint64_t> (i->size));
				// Если попытки отправки зонда текущего размера не исчерпаны
				if((++this->_pmtu.count) < PMTU_PROBES)
					// Повторяем отправку зонда того же размера
					this->_pmtu.queued = true;
				// Если попытки исчерпаны - путь размера зонда не пропускает
				else {
					// Опускаем верхнюю границу поиска под размер непрошедшего зонда
					this->_pmtu.high = (this->_pmtu.probe - 1);
					// Продвигаем поиск размера пути
					this->discover();
				}
				// Удаляем потерянный зонд из списка отправленных
				i = item.sent.erase(i);
				// Продолжаем перебор
				continue;
			}
			// Ставим содержимое потерянного пакета в очереди отправки
			this->requeue(space, * i);
			// Если потерян пакет с PING приложения - запоминаем токен для уведомления
			if(i->ping)
				// Собираем токен потерянного PING
				lostPings.push_back(i->pingToken);
			/**
			 * Если потерян пакет прежнего пути: его содержимое переотправляется, но
			 * событием перегрузки нового пути его потеря не является - потерян он был
			 * на пути, которого соединение уже не использует (RFC 9000 §9.4)
			 */
			if(i->stale){
				// Удаляем потерянный пакет из списка отправленных
				i = item.sent.erase(i);
				// Продолжаем перебор
				continue;
			}
			// Списываем потерянный пакет из октетов в полёте (RFC 9002 §B.8)
			this->_congestion.inflight -= ::min(this->_congestion.inflight, static_cast <uint64_t> (i->size));
			/**
			 * Детекция чёрной дыры пути (RFC 8899 §5.4): потеря датаграммы сверх базового
			 * размера при уже поднятом подтверждённом размере означает, что путь перестал
			 * пропускать прежний размер (смена маршрута, туннель). Учитываем её в серии,
			 * по исчерпании которой размер опускается к базовому. Этот путь покрывает
			 * случай смешанных размеров, когда мелкие пакеты подтверждаются и продвигают
			 * детекцию потерь; случай чистой чёрной дыры без единого подтверждения
			 * закрывается учётом по срабатыванию таймера PTO. Учитываем не более одной
			 * потери за проход: всплеск потерь одного события перегрузки чёрной дырой не
			 * является, серия же засчитывается по числу событий детекции (RFC 8899 §5.4)
			 */
			if(!deflated && (this->_pmtu.size > MAX_DATAGRAM_SIZE) && (i->size > MAX_DATAGRAM_SIZE)){
				// Отмечаем потерю полноразмерной датаграммы учтённой в этом проходе
				deflated = true;
				// Учитываем потерю полноразмерной датаграммы в детекции чёрной дыры
				this->deflate();
			}
			// Запоминаем время отправки наиболее позднего потерянного пакета
			lostTime = ::max(lostTime, i->time);
			// Устанавливаем флаг наличия потерянных пакетов
			lost = true;
			// Если пакет отправлен после наиболее позднего подтверждённого прежними фреймами
			if(!this->_congestion.hasAcked || (i->time > this->_congestion.acked)){
				/**
				 * Проверяем разрыв серии подтверждением текущего фрейма: если этот фрейм
				 * ACK подтвердил пакет, отправленный между предыдущим и текущим потерянными,
				 * серия прерывается. Так переупорядочивание, когда пир несмежными
				 * диапазонами подтверждает пакет внутри полосы потерь, не образует ложного
				 * периода устойчивой перегрузки. Подтверждения этого фрейма к моменту детекта
				 * уже удалены из списка отправленных, поэтому их времена передаются отдельно
				 */
				bool interrupted = false;
				// Если период уже начат - ищем подтверждение внутри серии
				if(periodCount > 0){
					/**
					 * Перебираем времена отправки подтверждённых текущим фреймом пакетов
					 */
					for(const uint64_t acked : ackedTimes){
						// Если подтверждённый пакет отправлен строго между предыдущим и текущим потерянными
						if((acked > periodEnd) && (acked < i->time)){
							// Отмечаем серию прерванной подтверждением
							interrupted = true;
							// Прекращаем перебор
							break;
						}
					}
				}
				// Если период ещё не начат либо серия прервана подтверждением - начинаем новый период
				if((periodCount == 0) || interrupted){
					// Запоминаем время отправки первого потерянного пакета нового периода
					periodStart = i->time;
					// Устанавливаем время отправки последнего потерянного пакета периода
					periodEnd = i->time;
					// Начинаем счёт потерянных пакетов периода заново
					periodCount = 1;
				// Иначе продолжаем текущий период
				} else {
					// Продвигаем время отправки последнего потерянного пакета периода
					periodEnd = i->time;
					// Считаем потерянный пакет периода
					periodCount++;
				}
				/**
				 * Оцениваем период немедленно: разрыв серии обнуляет накопление, поэтому
				 * судить лишь по итоговым границам после цикла нельзя - квалифицирующий
				 * период мог завершиться раньше разрыва (RFC 9002 §7.6.1)
				 */
				if((periodCount >= PERSISTENT_PACKETS) && ((periodEnd - periodStart) > this->persistence()))
					// Отмечаем обнаруженный период устойчивой перегрузки
					persistent = true;
			}
			// Удаляем потерянный пакет из списка отправленных
			i = item.sent.erase(i);
		// Если пакет ещё не потерян - взводим таймер детекта потерь
		} else {
			// Вычисляем время детекта потери пакета
			const uint64_t when = (i->time + lossDelay);
			// Если таймер ещё не взведён либо время детекта раньше
			if(!item.hasLossTime || (when < item.lossTime)){
				// Устанавливаем время детекта потерь пространства
				item.lossTime = when;
				// Устанавливаем флаг взведённого таймера детекта потерь
				item.hasLossTime = true;
			}
			// Переходим к следующему пакету
			++i;
		}
	}
	// Если детектированы потерянные пакеты
	if(lost)
		// Выполняем обработку события перегрузки (RFC 9002 §7.3.2)
		this->congestion(lostTime, flight);
	/**
	 * Если потери образуют период устойчивой перегрузки: не менее двух потерянных
	 * ack-eliciting пакетов, ни один пакет между ними не подтверждён, а длительность
	 * периода превышает порог (RFC 9002 §7.6). Признак накоплен по ходу цикла с учётом
	 * разрывов серии подтверждениями текущего фрейма
	 */
	if(persistent){
		// Схлопываем окно перегрузки до минимального (RFC 9002 §7.6.2)
		this->_congestion.window = MINIMUM_WINDOW;
		// Завершаем период восстановления - соединение возвращается в замедленный старт
		this->_congestion.inRecovery = false;
		// Сбрасываем эпоху CUBIC: после обрыва кривая начнётся заново
		this->_congestion.cubic.active = false;
		// Сбрасываем время начала периода восстановления
		this->_congestion.recovery = 0;
		// Сбрасываем окно перед сокращением прежней эпохи
		this->_congestion.cubic.prior = 0;
		// Сбрасываем время начала прежней эпохи
		this->_congestion.cubic.epoch = 0;
		// Сбрасываем период K прежней эпохи
		this->_congestion.cubic.period = 0;
		// Сбрасываем накопленную дробную часть прироста прежней эпохи
		this->_congestion.cubic.credit = 0;
		// Сбрасываем максимальное окно прежней эпохи
		this->_congestion.cubic.maximum = 0;
		// Сбрасываем Reno-дружественную оценку прежней эпохи
		this->_congestion.cubic.estimate = 0;
		// Сбрасываем объём отправленных октетов периода восстановления
		this->_congestion.prr.sent = 0;
		// Сбрасываем состояние пропорционального снижения скорости
		this->_congestion.prr.flight = 0;
		// Сбрасываем объём подтверждённых октетов периода восстановления
		this->_congestion.prr.delivered = 0;
		// Сбрасываем остаток бюджета PRR
		this->_congestion.prr.allowance = 0;
	}
	// Уведомляем о потере отправленных PING приложения
	if(this->_pingCallback != nullptr){
		/**
		 * Перебираем токены потерянных PING
		 */
		for(const uint64_t token : lostPings)
			// Передаём токен потерянного PING
			this->_pingCallback(token, false);
	}
}
/**
 * @brief Метод постановки зондирующих данных пространства в очередь (RFC 9002 §6.2.4)
 *
 * @param space пространство номеров пакетов
 *
 */
void awh::proto::quic::Connection::probe(const space_t space) noexcept {
	// Получаем состояние пространства номеров пакетов
	auto & item = this->_spaces[static_cast <size_t> (space)];
	// Если есть неподтверждённые отправленные пакеты
	if(!item.sent.empty()){
		// Получаем самый старый неподтверждённый пакет
		const auto & oldest = item.sent.front();
		// Ставим содержимое зондируемого пакета в очереди отправки
		this->requeue(space, oldest);
		// Если зондирующих данных в пакете не было
		if(oldest.crypto.empty() && !oldest.handshakeDone && oldest.stream.empty() && oldest.control.empty())
			// Устанавливаем флаг необходимости отправки зондирующего фрейма PING
			item.pingQueued = true;
	// Если неподтверждённых пакетов нет, а данных для отправки не осталось
	} else if(item.tx.buffer.empty() && item.rtxQueue.empty())
		// Устанавливаем флаг необходимости отправки зондирующего фрейма PING
		item.pingQueued = true;
}
/**
 * @brief Метод вычисления интервала таймера PTO (RFC 9002 §6.2.1)
 *
 * @param space пространство номеров пакетов
 * @return     интервал таймера PTO в миллисекундах
 *
 */
uint64_t awh::proto::quic::Connection::interval(const space_t space) const noexcept {
	// Базовый интервал таймера PTO: сглаженная задержка + максимум из учетверённой вариативности и гранулярности
	uint64_t result = (this->_rtt.sampled ? (this->_rtt.smoothed + ::max(4 * this->_rtt.variation, GRANULARITY)) : (3 * INITIAL_RTT));
	// Если пространство пакетов приложения и хендшейк подтверждён (RFC 9002 §6.2.1)
	if((space == space_t::APPLICATION) && (this->_core.flags & flags::CONFIRMED))
		// Дописываем максимальную задержку подтверждения удалённого эндпоинта (RFC 9000 §18.2)
		result += this->_transport.remote.maxAckDelay;
	// Выводим интервал таймера PTO
	return result;
}
/**
 * @brief Метод вычисления дедлайна таймера PTO пространства (RFC 9002 §6.2.1)
 *
 * @param space пространство номеров пакетов
 * @return      дедлайн таймера PTO в миллисекундах (0 - таймер не взведён)
 *
 */
uint64_t awh::proto::quic::Connection::deadline(const space_t space) const noexcept {
	// Получаем состояние пространства номеров пакетов
	const auto & item = this->_spaces[static_cast <size_t> (space)];
	// Если неподтверждённых ack-eliciting пакетов нет
	if(item.sent.empty()){
		/**
		 * До подтверждения хендшейка клиент обязан держать таймер PTO взведённым даже
		 * при пустом окне отправки: иначе потеря флайта сервера оставит хендшейк
		 * без зондирования до самого таймаута простоя (RFC 9002 §6.2.2.1)
		 */
		if((this->_core.flags & flags::CONFIRMED) || (this->_core.endpoint != endpoint_t::CLIENT) || (space == space_t::APPLICATION))
			// Выводим нулевой дедлайн - таймер не взведён
			return 0;
		// Определяем уровень шифрования пространства номеров пакетов
		const level_t level = ((space == space_t::INITIAL) ? level_t::INITIAL : level_t::HANDSHAKE);
		// Если ключи защиты исходящих пакетов уровня сброшены - зондировать нечем
		if(this->_crypto.handshake.encryption(level) == nullptr)
			// Выводим нулевой дедлайн - таймер не взведён
			return 0;
		// Отсчитываем дедлайн от последней отправки уровня либо от начала активности
		const uint64_t base = (item.hasElicited ? item.lastElicited : this->_times.idle);
		// Если отправок на соединении ещё не было
		if(base == 0)
			// Выводим нулевой дедлайн - таймер не взведён
			return 0;
		// Выводим дедлайн зондирования с экспоненциальной выдержкой
		return (base + (this->interval(space) << this->_rtt.ptoCount));
	}
	// Выводим дедлайн: время последней ack-eliciting отправки + интервал с экспоненциальной выдержкой
	return (item.lastElicited + (this->interval(space) << this->_rtt.ptoCount));
}
/**
 * @brief Метод вычисления длительности периода устойчивой перегрузки (RFC 9002 §7.6.1)
 *
 * @return длительность периода устойчивой перегрузки в миллисекундах
 *
 */
uint64_t awh::proto::quic::Connection::persistence() const noexcept {
	// Базовый интервал таймера PTO без экспоненциальной выдержки
	const uint64_t base = (this->_rtt.sampled ? (this->_rtt.smoothed + ::max(4 * this->_rtt.variation, GRANULARITY)) : (3 * INITIAL_RTT));
	/**
	 * Длительность включает максимальную задержку подтверждения для ВСЕХ пространств
	 * номеров пакетов - в отличие от таймера PTO (§6.2), где для Initial/Handshake она
	 * равна нулю, период устойчивой перегрузки учитывает её всегда (RFC 9002 §7.6.1)
	 */
	return ((base + this->_transport.remote.maxAckDelay) * PERSISTENT_THRESHOLD);
}
/**
 * @brief Метод вычисления дедлайна таймаута простоя соединения (RFC 9000 §10.1)
 *
 * @return дедлайн таймаута простоя в миллисекундах (0 - таймаут не согласован)
 *
 */
uint64_t awh::proto::quic::Connection::idle() const noexcept {
	// Таймаут простоя локального эндпоинта
	uint64_t result = this->_transport.local.maxIdleTimeout;
	// Таймаут простоя удалённого эндпоинта (известен после завершения хендшейка)
	const uint64_t remote = this->_transport.remote.maxIdleTimeout;
	// Если таймаут удалённого эндпоинта задан и строже локального (RFC 9000 §10.1)
	if((remote > 0) && ((result == 0) || (remote < result)))
		// Устанавливаем таймаут удалённого эндпоинта
		result = remote;
	// Если таймаут простоя не согласован либо активности ещё не было
	if((result == 0) || (this->_times.idle == 0))
		// Выводим нулевой дедлайн - таймаут отключён
		return 0;
	// Выводим дедлайн: таймаут не короче трёх интервалов PTO (RFC 9000 §10.1)
	return (this->_times.idle + ::max(result, 3 * this->interval(space_t::APPLICATION)));
}
/**
 * @brief Метод учёта данных потока потреблёнными в flow control соединения
 *
 * @param stream состояние потока
 * @param target учтённое смещение данных потока в октетах
 *
 */
void awh::proto::quic::Connection::consume(stream_data_t & stream, const uint64_t target) noexcept {
	// Если смещение ещё не учтено потреблённым (защита от повторных фреймов)
	if(target > stream.rx.counted){
		// Учитываем неучтённую часть данных потока в flow control соединения
		this->_flow.rx.consumed += (target - stream.rx.counted);
		// Продвигаем учтённое смещение данных потока
		stream.rx.counted = target;
		/**
		 * Данные сброшенного либо прекращённого потока приложению не выдаются и через
		 * receive() лимит соединения не продвигается, поэтому MAX_DATA переанонсируется
		 * здесь: иначе учтённые потреблёнными байты навсегда сокращают окно приёма
		 * соединения и приём в итоге встаёт (RFC 9000 §4.1, §4.5)
		 */
		if((this->_flow.rx.max - this->_flow.rx.consumed) < (this->_transport.local.initialMaxData / 2)){
			// Продвигаем анонсированный лимит приёма данных соединения
			this->_flow.rx.max = (this->_flow.rx.consumed + this->_transport.local.initialMaxData);
			// Устанавливаем флаг необходимости отправки обновлённого лимита MAX_DATA
			this->_flow.rx.queued = true;
		}
	}
}
/**
 * @brief Метод обнаружения сброса без сохранения состояния (RFC 9000 §10.3.1)
 *
 * @param data буфер принятой датаграммы
 * @param size размер принятой датаграммы
 * @return     результат обнаружения (true - датаграмма является сбросом)
 *
 */
bool awh::proto::quic::Connection::stateless(const uint8_t * data, const size_t size) const noexcept {
	/**
	 * Сброс имитирует пакет с коротким заголовком и не может быть короче суммы
	 * минимального заголовка и токена: более короткие датаграммы сбросом не являются
	 */
	if(size < (5 + RESET_TOKEN_SIZE))
		// Выводим отрицательный результат
		return false;
	// Если датаграмма начинается с длинного заголовка - это не сброс (RFC 9000 §10.3)
	if((data[0] & 0x80) != 0)
		// Выводим отрицательный результат
		return false;
	// Буфер предполагаемого токена сброса в хвосте датаграммы
	const uint8_t * candidate = (data + (size - RESET_TOKEN_SIZE));
	/**
	 * Перебираем список идентификаторов соединения удалённого эндпоинта
	 */
	for(auto & item : this->_cids.routing.remote){
		/**
		 * Сверяем токены только использованных идентификаторов, для которых токен
		 * действительно получен: токены неиспользованных и выведенных из обращения
		 * идентификаторов в опознании не участвуют (RFC 9000 §10.3.1)
		 */
		if(item.used && item.hasToken && nts::message::compare(
			nts::view_t(candidate, RESET_TOKEN_SIZE),
			nts::view_t(item.resetToken, RESET_TOKEN_SIZE)
		))
			// Выводим положительный результат
			return true;
	}
	// Выводим отрицательный результат
	return false;
}
/**
 * @brief Метод формирования ключа сервера для кэша билетов возобновления (RFC 9001 §4.6)
 *
 * @return ключ сервера для кэша билетов возобновления
 *
 */
string awh::proto::quic::Connection::sessionKey() const noexcept {
	// Извлекаем доменное имя сервера (SNI) шаблона контекста безопасности
	const string sni = tls::coder::sni::get(this->_ctx);
	// Если доменное имя сервера установлено - используем его как ключ сервера
	if(!sni.empty())
		// Выводим доменное имя сервера в качестве ключа
		return sni;
	// Иначе используем опаковое представление адреса удалённого эндпоинта
	return this->_core.address;
}
/**
 * @brief Метод сохранения полученного билета возобновления в кэш кодера (RFC 9001 §4.6)
 *
 */
void awh::proto::quic::Connection::persist() noexcept {
	// Если билет возобновления уже сохранён либо эндпоинт не является клиентом
	if(this->_persisted || (this->_core.endpoint != endpoint_t::CLIENT))
		// Выходим из метода
		return;
	// Извлекаем сериализованный билет возобновления сессии
	const string session = this->session();
	// Если билет возобновления сервером ещё не прислан
	if(session.empty())
		// Выходим из метода
		return;
	// Сохраняем билет возобновления в кэш кодера по ключу сервера
	tls::coder::session::set(this->_ctx, this->sessionKey(), session);
	// Отмечаем билет возобновления сохранённым (сохранение выполняется однократно)
	this->_persisted = true;
}
/**
 * @brief Метод формирования токена проверки адреса клиента (RFC 9000 §8.1.4)
 *
 * @param odcid  исходный DCID первого пакета Initial клиента
 * @param output сформированный токен проверки адреса
 * @return       результат формирования (false - ошибка генератора либо кода аутентичности)
 *
 */
bool awh::proto::quic::Connection::token(const uint8_t mark, const cid_t & odcid, string & output) const noexcept {
	/**
	 * Отказываемся выдавать токен без адреса клиента: адрес входит в код аутентичности,
	 * но при неизвестном семействе адреса опаковое представление пусто, и код заверил бы
	 * нулевой адрес - такой токен проверку прошёл бы с любого IP, обходя защиту адреса
	 * (RFC 9000 §8.1). Выдаём токен только с достоверно установленным адресом
	 */
	if(this->_core.address.empty())
		// Формирование невозможно
		return false;
	// Ключ подписи токенов проверки адреса
	string key = "";
	// Получаем общий ключ подписи токенов
	if(!::__awh_token_key__(key))
		// Формирование невозможно
		return false;
	// Очищаем выходной буфер токена
	output.clear();
	// Дописываем метку формата токена
	output.push_back(static_cast <char> (mark));
	/**
	 * Дописываем отметку времени выдачи в сетевом порядке байт
	 */
	for(size_t i = 8; i > 0; i--)
		// Дописываем очередной октет отметки времени
		output.push_back(static_cast <char> ((this->_times.now >> ((i - 1) * 8)) & 0xFF));
	// Дописываем длину исходного DCID
	output.push_back(static_cast <char> (odcid.size));
	// Если исходный DCID не пустой
	if(odcid.size > 0)
		// Дописываем данные исходного DCID
		output.append(reinterpret_cast <const char *> (odcid.data), odcid.size);
	/**
	 * Заверяем содержимое токена вместе с адресом клиента: адрес в токен не пишется,
	 * но входит в код аутентичности, поэтому токен непригоден с чужого адреса
	 */
	string sign = output;
	/**
	 * Адрес клиента для заверения: Retry-токен привязываем к полному пути (IP+порт),
	 * так как клиент повторяет попытку с того же адреса; токен NEW_TOKEN - только к
	 * IP-адресу, поскольку вернувшийся клиент подключается уже с нового эфемерного
	 * порта, и привязка к порту сделала бы такой токен непроверяемым (RFC 9000 §8.1.3)
	 */
	string address = this->_core.address;
	// Если токен выдаётся фреймом NEW_TOKEN и адрес несёт порт - отбрасываем порт, оставляя только IP-адрес
	if((mark == ADDRESS_TOKEN_MARK) && (address.size() > sizeof(uint16_t)))
		// Усекаем опаковое представление адреса до IP-адреса без порта
		address.resize(address.size() - sizeof(uint16_t));
	// Дописываем адрес клиента в заверяемые данные
	sign.append(address);
	// Буфер усечённого кода аутентичности
	uint8_t mac[RESET_TOKEN_SIZE];
	// Вычисляем код аутентичности содержимого токена
	if(!nts::digest::hmac(
		nts::digest::hash_t::SHA256,
		nts::view_t(reinterpret_cast <const uint8_t *> (key.data()), key.size()),
		nts::view_t(reinterpret_cast <const uint8_t *> (sign.data()), sign.size()),
		mac, sizeof(mac)
	))
		// Формирование невозможно
		return false;
	// Дописываем усечённый код аутентичности в токен
	output.append(reinterpret_cast <const char *> (mac), RESET_TOKEN_SIZE);
	// Формирование выполнено успешно
	return true;
}
/**
 * @brief Метод проверки токена проверки адреса клиента (RFC 9000 §8.1.4)
 *
 * @param token принятый токен проверки адреса
 * @param odcid восстановленный исходный DCID первого пакета Initial клиента
 * @return      результат проверки (true - токен выдан этому адресу и не истёк)
 *
 */
bool awh::proto::quic::Connection::validate(string_view token, cid_t & odcid, bool & retried) const noexcept {
	/**
	 * Без адреса клиента проверку не проходим: код аутентичности заверяет адрес, и с
	 * пустым опаковым представлением любой токен подтвердился бы с произвольного IP
	 * (RFC 9000 §8.1). Проверяем токен только при достоверно установленном адресе
	 */
	if(this->_core.address.empty())
		// Проверка не пройдена
		return false;
	// Если токен короче суммы фиксированной части и кода аутентичности
	if(token.size() < (RETRY_TOKEN_PREFIX + RESET_TOKEN_SIZE))
		// Проверка не пройдена
		return false;
	// Извлекаем метку формата токена
	const uint8_t mark = static_cast <uint8_t> (token[0]);
	// Если метка формата токена не соответствует ни одному из известных
	if((mark != RETRY_TOKEN_MARK) && (mark != ADDRESS_TOKEN_MARK))
		// Проверка не пройдена
		return false;
	// Устанавливаем признак выдачи токена пакетом Retry
	retried = (mark == RETRY_TOKEN_MARK);
	// Извлекаем длину исходного DCID
	const size_t length = static_cast <size_t> (static_cast <uint8_t> (token[9]));
	// Если длина исходного DCID превышает лимит QUIC v1
	if(length > MAX_CID_SIZE)
		// Проверка не пройдена
		return false;
	/**
	 * Если токен выдан фреймом NEW_TOKEN и несёт идентификатор соединения: связать
	 * такой токен с соединением, на котором он выдан, наблюдателю не должно быть
	 * возможно, поэтому идентификатора в нём не бывает (RFC 9000 §8.1.3)
	 */
	if(!retried && (length > 0))
		// Проверка не пройдена
		return false;
	// Если объявленная длина не соответствует размеру токена
	if(token.size() != (RETRY_TOKEN_PREFIX + length + RESET_TOKEN_SIZE))
		// Проверка не пройдена
		return false;
	// Ключ подписи токенов проверки адреса
	string key = "";
	// Получаем общий ключ подписи токенов
	if(!::__awh_token_key__(key))
		// Проверка не пройдена
		return false;
	// Формируем заверяемые данные из содержимого токена без кода аутентичности
	string sign(token.substr(0, RETRY_TOKEN_PREFIX + length));
	/**
	 * Адрес клиента для заверения выбираем симметрично генерации: Retry-токен - к
	 * полному пути (IP+порт), токен NEW_TOKEN - только к IP-адресу, поскольку
	 * вернувшийся клиент подключается уже с нового эфемерного порта (RFC 9000 §8.1.3)
	 */
	string address = this->_core.address;
	// Если токен выдан фреймом NEW_TOKEN и адрес несёт порт - отбрасываем порт, оставляя только IP-адрес
	if(!retried && (address.size() > sizeof(uint16_t)))
		// Усекаем опаковое представление адреса до IP-адреса без порта
		address.resize(address.size() - sizeof(uint16_t));
	// Дописываем адрес клиента в заверяемые данные
	sign.append(address);
	// Буфер ожидаемого кода аутентичности
	uint8_t mac[RESET_TOKEN_SIZE];
	// Вычисляем ожидаемый код аутентичности содержимого токена
	if(!nts::digest::hmac(
		nts::digest::hash_t::SHA256,
		nts::view_t(reinterpret_cast <const uint8_t *> (key.data()), key.size()),
		nts::view_t(reinterpret_cast <const uint8_t *> (sign.data()), sign.size()),
		mac, sizeof(mac)
	))
		// Проверка не пройдена
		return false;
	// Сравниваем коды аутентичности за постоянное время
	if(!nts::message::compare(
		nts::view_t(mac, RESET_TOKEN_SIZE),
		nts::view_t(reinterpret_cast <const uint8_t *> (token.data() + (token.size() - RESET_TOKEN_SIZE)), RESET_TOKEN_SIZE)
	))
		// Проверка не пройдена - токен выдан не этому адресу либо подделан
		return false;
	// Отметка времени выдачи токена
	uint64_t issued = 0;
	/**
	 * Собираем отметку времени выдачи из сетевого порядка байт
	 */
	for(size_t i = 1; i < 9; i++)
		// Дописываем очередной октет отметки времени
		issued = ((issued << 8) | static_cast <uint8_t> (token[i]));
	// Определяем срок годности токена по метке его формата
	const uint64_t lifetime = (retried ? RETRY_TOKEN_LIFETIME : ADDRESS_TOKEN_LIFETIME);
	// Если токен выдан в будущем либо срок его годности истёк (RFC 9000 §8.1.3)
	if((issued > this->_times.now) || ((this->_times.now - issued) > lifetime))
		// Проверка не пройдена
		return false;
	// Устанавливаем длину восстановленного исходного DCID
	odcid.size = length;
	// Если исходный DCID не пустой
	if(length > 0)
		// Копируем данные восстановленного исходного DCID
		::memcpy(odcid.data, token.data() + RETRY_TOKEN_PREFIX, length);
	// Проверка пройдена
	return true;
}
/**
 * @brief Метод вычисления доступного к отправке объёма данных (RFC 9000 §8.1)
 *
 * @return доступный к отправке объём данных в октетах
 *
 */
size_t awh::proto::quic::Connection::allowance() const noexcept {
	/**
	 * Если адрес удалённого эндпоинта подтверждён: лимит относится к адресу, а не
	 * к роли эндпоинта - усилителем трафика на чужой адрес соединение становится
	 * с любой стороны (RFC 9000 §8.1/§9.3.1)
	 */
	if(this->_amplify.validated)
		// Выводим подтверждённый размер датаграммы целиком
		return this->_pmtu.size;
	// Вычисляем трёхкратный объём принятых от удалённого эндпоинта октетов
	const uint64_t limit = (this->_amplify.received * 3);
	// Если лимит анти-амплификации исчерпан
	if(this->_amplify.sent >= limit)
		// Отправка запрещена до подтверждения адреса
		return 0;
	// Выводим остаток лимита, ограниченный размером датаграммы
	return static_cast <size_t> (::min(limit - this->_amplify.sent, static_cast <uint64_t> (this->_pmtu.size)));
}
/**
 * @brief Метод проверки невозможности отправки под лимитом анти-амплификации (RFC 9002 §6.2.2.1)
 *
 * @return результат проверки
 *
 */
bool awh::proto::quic::Connection::stalled() const noexcept {
	// Если адрес удалённого эндпоинта подтверждён - лимит отправку не ограничивает
	if(this->_amplify.validated)
		// Выводим отрицательный результат
		return false;
	/**
	 * Сравниваем остаток лимита с минимальным размером защищённого пакета: остаток
	 * меньше него не вмещает ни одного пакета, то есть отправка запрещена не менее
	 * надёжно, чем при исчерпанном нацело лимите
	 */
	return (this->allowance() < (CONTROL_OVERHEAD + MIN_PAYLOAD_SIZE + crypto::AEAD_TAG_SIZE));
}
/**
 * @brief Метод проверки наличия данных, ожидающих отправки
 *
 * @return результат проверки
 *
 */
bool awh::proto::quic::Connection::pending() const noexcept {
	/**
	 * Перебираем пространства номеров пакетов: проверяем очереди CRYPTO и PING
	 */
	for(size_t i = 0; i < SPACES; i++){
		// Получаем состояние пространства номеров пакетов
		const auto & item = this->_spaces[i];
		// Если есть данные CRYPTO в отправке или ретрансмиссии либо взведён PING
		if(!item.tx.buffer.empty() || !item.rtxQueue.empty() || item.pingQueued)
			// Выводим положительный результат - данные ждут отправки
			return true;
	}
	// Если есть управляющие фреймы соединения или потоков
	if(this->_token.queued || (this->_core.flags & flags::HANDSHAKE_DONE) ||
	   this->_path.queued || !this->_path.responses.empty() ||
	   this->_flow.rx.queued || !this->_pingTokens.empty() ||
	   this->_limits.bidiQueued || this->_limits.uniQueued ||
	   this->_limits.bidiBlocked || this->_limits.uniBlocked ||
	   this->_flow.tx.blocked || !this->_stream.control.empty() ||
	   !this->_cids.routing.issueQueue.empty() || !this->_cids.routing.retireQueue.empty())
		// Выводим положительный результат - данные ждут отправки
		return true;
	// Если есть данные или ретрансмиссия потоков либо датаграммы приложения
	if(!this->_stream.retransmit.empty() || !this->_stream.writable.empty() || !this->_dgram.tx.empty())
		// Выводим положительный результат - данные ждут отправки
		return true;
	// Выводим отрицательный результат - данных для отправки нет
	return false;
}
/**
 * @brief Метод вычисления скорости пейсинга в октетах на миллисекунду (RFC 9002 §7.7)
 *
 * @return скорость пейсинга в октетах на миллисекунду
 *
 */
double awh::proto::quic::Connection::rate() const noexcept {
	// Сглаженная оценка задержки приёма-передачи в миллисекундах: до первого замера берётся начальная, после замера - не ниже гранулярности таймеров
	const double rtt = (this->_rtt.sampled ? static_cast <double> (::max(this->_rtt.smoothed, GRANULARITY)) : static_cast <double> (INITIAL_RTT));
	// Выводим скорость пейсинга с запасом PACING_GAIN от окна перегрузки
	return ((static_cast <double> (this->_congestion.window) * PACING_GAIN) / rtt);
}
/**
 * @brief Метод удаления завершённых потоков приложения
 *
 */
void awh::proto::quic::Connection::collect() noexcept {
	// Если количество потоков не достигло порога сборки
	if(this->_stream.list.size() <= COLLECT_THRESHOLD)
		// Выходим из метода - обход списка не окупается
		return;
	// Получаем состояние пространства пакетов приложения
	const auto & item = this->_spaces[static_cast <size_t> (space_t::APPLICATION)];
	/**
	 * Перебираем список потоков приложения
	 */
	for(auto i = this->_stream.list.begin(); i != this->_stream.list.end();){
		// Получаем состояние потока
		const auto & stream = i->second;
		/**
		 * Определяем завершённость отправки: передан FIN либо аварийное завершение.
		 * Сторона, которой у потока нет, завершена всегда: в однонаправленный поток
		 * отправляет только его инициатор, и ждать от прочих завершения отправки
		 * значило бы не освободить такой поток никогда (RFC 9000 §2.1)
		 */
		const bool sent = (!this->sendable(i->first) || ((stream.tx.finSent || stream.tx.resetSent) && (stream.tx.buffer.size() == stream.tx.cursor)));
		/**
		 * Определяем завершённость приёма: поток сброшен, прекращён либо выдан
		 * приложению. Сторона, которой у потока нет, завершена всегда - из
		 * однонаправленного потока принимает кто угодно, кроме его инициатора
		 */
		const bool received = (!this->receivable(i->first) || stream.rx.reset || stream.stopSent || (stream.rx.fin && stream.rx.finDelivered));
		// Если хотя бы одна сторона потока не завершена
		if(!sent || !received){
			// Переходим к следующему потоку
			++i;
			// Продолжаем перебор
			continue;
		}
		/**
		 * Флаг наличия ссылок на поток в очередях отправки. Поток удерживается от сборки,
		 * пока за ним закреплены неотправленные управляющие фреймы: после потери пакета
		 * requeue() восстанавливает флаги их повторной отправки (tx.reset/stopQueued/
		 * rx.maxQueued/tx.blocked), не снимая отметок Sent, поэтому удаление потока по одним
		 * лишь Sent-отметкам потеряло бы ещё не ретранслированный RESET_STREAM либо
		 * STOP_SENDING, и удалённый эндпоинт остался бы ждать его до таймаута (RFC 9000 §13.3)
		 */
		bool referenced = (stream.tx.reset || stream.stopQueued || stream.rx.maxQueued || stream.tx.blocked);
		/**
		 * Перебираем очередь ретрансмиссии блоков данных потоков
		 */
		for(auto & chunk : this->_stream.retransmit)
			// Определяем наличие ссылки на поток
			referenced = (referenced || (chunk.sid == i->first));
		/**
		 * Перебираем учётные записи неподтверждённых пакетов
		 */
		for(auto j = item.sent.begin(); (j != item.sent.end()) && !referenced; ++j){
			/**
			 * Перебираем отправленные блоки данных потоков пакета
			 */
			for(auto & chunk : j->stream)
				// Определяем наличие ссылки на поток
				referenced = (referenced || (chunk.sid == i->first));
			/**
			 * Перебираем отправленные управляющие фреймы пакета
			 */
			for(auto & control : j->control)
				// Определяем наличие ссылки на поток в управляющих фреймах потока
				referenced = (referenced || ((control.second == i->first) &&
				 ((control.first == frame_t::MAX_STREAM_DATA) || (control.first == frame_t::RESET_STREAM) ||
				  (control.first == frame_t::STOP_SENDING) || (control.first == frame_t::STREAM_DATA_BLOCKED))));
		}
		// Если на поток ещё ссылаются очереди отправки
		if(referenced)
			// Переходим к следующему потоку
			++i;
		// Удаляем завершённый поток из списка
		else i = this->_stream.list.erase(i);
	}
}
/**
 * @brief Метод вывода ключей следующей фазы уровня приложения (RFC 9001 §6)
 *
 */
void awh::proto::quic::Connection::prepare() noexcept {
	// Если хендшейк не подтверждён либо ключи следующей фазы уже выведены
	if(!(this->_core.flags & flags::CONFIRMED) || this->_crypto.phase.ready)
		// Выходим из метода
		return;
	// Получаем текущие ключи снятия защиты пакетов уровня приложения
	const crypto::keys_t * read = this->_crypto.handshake.decryption(level_t::APPLICATION);
	// Получаем текущие ключи защиты пакетов уровня приложения
	const crypto::keys_t * write = this->_crypto.handshake.encryption(level_t::APPLICATION);
	// Если ключи уровня приложения ещё не выведены
	if((read == nullptr) || (write == nullptr))
		// Выходим из метода
		return;
	// Выводим ключи следующей фазы обоих направлений меткой "quic ku"
	this->_crypto.phase.ready = (crypto::update(* read, this->_crypto.phase.nextRead) && crypto::update(* write, this->_crypto.phase.nextWrite));
}
/**
 * @brief Метод переключения на следующую фазу ключей уровня приложения (RFC 9001 §6)
 *
 */
void awh::proto::quic::Connection::promote() noexcept {
	// Получаем текущие ключи снятия защиты пакетов уровня приложения
	const crypto::keys_t * read = this->_crypto.handshake.decryption(level_t::APPLICATION);
	// Если ключи уровня приложения недоступны либо ключи следующей фазы не выведены
	if((read == nullptr) || !this->_crypto.phase.ready)
		// Выходим из метода - переключение фазы невозможно
		return;
	// Записываем в лог сообщение о переключении фазы ключей защиты пакетов
	log::print(
		"QUIC key phase switched to %u", log::flag_t::INFO,
		static_cast <uint32_t> (!this->_crypto.phase.current)
	);
	// Сохраняем текущие ключи чтения для отставших пакетов предыдущей фазы
	this->_crypto.phase.prevRead = (* read);
	// Устанавливаем флаг наличия ключей чтения предыдущей фазы
	this->_crypto.phase.hasPrevious = true;
	/**
	 * Планируем сброс ключей предыдущей фазы через трёхкратный интервал PTO: за это
	 * время отставшие пакеты прежней фазы уже придут либо будут признаны потерянными,
	 * а дальнейшее удержание ключей лишь расширяло бы окно их возможного применения
	 * (RFC 9001 §6.3)
	 */
	this->_crypto.phase.discard = (this->_times.now + (3 * this->interval(space_t::APPLICATION)));
	// Устанавливаем ключи следующей фазы текущими
	this->_crypto.handshake.install(level_t::APPLICATION, this->_crypto.phase.nextRead, this->_crypto.phase.nextWrite);
	// Переключаем бит фазы ключей
	this->_crypto.phase.current = !this->_crypto.phase.current;
	// Запоминаем номер первого пакета текущей фазы
	this->_crypto.phase.sent = this->_spaces[static_cast <size_t> (space_t::APPLICATION)].tx.pn;
	// Сбрасываем счётчик пакетов, защищённых ключами фазы (RFC 9001 §6.6)
	this->_crypto.phase.packets = 0;
	// Сбрасываем флаг наличия выведенных ключей следующей фазы
	this->_crypto.phase.ready = false;
	// Выводим ключи новой следующей фазы
	this->prepare();
}
/**
 * @brief Метод учёта подтверждённого пакета в congestion control (RFC 9002 §7.3.1)
 *
 * @param packet учётная запись подтверждённого пакета
 *
 */
void awh::proto::quic::Connection::acked(const sent_t & packet) noexcept {
	/**
	 * Если подтверждён пакет прежнего пути: октеты в полёте по нему уже списаны
	 * сменой пути, а ёмкость нового пути его подтверждение не характеризует -
	 * окно перегрузки нового пути такой пакет наращивать не вправе (RFC 9000 §9.4)
	 */
	if(packet.stale)
		// Выходим из метода
		return;
	// Списываем подтверждённый пакет из октетов в полёте
	this->_congestion.inflight -= ::min(this->_congestion.inflight, static_cast <uint64_t> (packet.size));
	// Подтверждение датаграммы сверх базового размера доказывает проходимость поднятого размера - сбрасываем детекцию чёрной дыры (RFC 8899 §5.4)
	if(packet.size > MAX_DATAGRAM_SIZE)
		// Обнуляем счётчик детекции чёрной дыры пути
		this->_pmtu.blackhole = 0;
	/**
	 * Если подтверждён зонд размера пути: путь пропускает датаграммы такого размера,
	 * поэтому подтверждённый размер поднимается до размера зонда, а поиск
	 * продолжается в оставшемся интервале (RFC 8899 §5.3)
	 */
	if(packet.pmtu && (packet.size > this->_pmtu.size)){
		// Поднимаем подтверждённый размер исходящей датаграммы до размера зонда
		this->_pmtu.size = packet.size;
		// Записываем в лог сообщение о подтверждённом размере пути
		log::print("QUIC path maximum transmission unit raised to %zu bytes", log::flag_t::INFO, this->_pmtu.size);
		// Продвигаем поиск размера пути
		this->discover();
	}
	// Если период восстановления активен
	if(this->_congestion.inRecovery){
		// Учитываем подтверждённые октеты в доставке периода восстановления (RFC 6937 §3)
		this->_congestion.prr.delivered += packet.size;
		// Если подтверждён пакет, отправленный после начала восстановления
		if(packet.time > this->_congestion.recovery){
			// Снимаем остаток бюджета PRR - период восстановления завершён
			this->_congestion.prr.allowance = 0;
			// Завершаем период восстановления (RFC 9002 §7.3.2)
			this->_congestion.inRecovery = false;
		// Пакеты периода восстановления окно перегрузки не увеличивают
		} else return;
	}
	// Если окно перегрузки меньше порога замедленного старта
	if(this->_congestion.window < this->_congestion.threshold)
		// Замедленный старт: окно растёт на размер подтверждённого пакета (RFC 9438 §4.10)
		this->_congestion.window += packet.size;
	// Иначе выполняется предотвращение перегрузки по CUBIC (RFC 9438 §4.2)
	else {
		// Состояние контроллера CUBIC
		auto & cubic = this->_congestion.cubic;
		// Размер сегмента SMSS в октетах
		const double mss = static_cast <double> (MAX_DATAGRAM_SIZE);
		// Если эпоха сжатия ещё не заведена - заводим её от текущего окна
		if(!cubic.active){
			// Период K при начале от текущего окна равен нулю
			cubic.period = 0;
			// Сбрасываем накопленную дробную часть прироста
			cubic.credit = 0;
			// Отмечаем эпоху сжатия заведённой
			cubic.active = true;
			// Устанавливаем время начала эпохи
			cubic.epoch = this->_times.now;
			// Запоминаем окно перед сокращением
			cubic.prior = this->_congestion.window;
			// Запоминаем максимальное окно эпохи
			cubic.maximum = this->_congestion.window;
			// Устанавливаем оценку Reno-дружественной области
			cubic.estimate = static_cast <double> (this->_congestion.window);
		}
		// Текущее окно в октетах как число с плавающей точкой
		const double window = static_cast <double> (this->_congestion.window);
		// Время с начала эпохи сжатия в секундах
		const double elapsed = (((this->_times.now > cubic.epoch) ? static_cast <double> (this->_times.now - cubic.epoch) : .0) / 1000.);
		// Добавочный коэффициент Reno-дружественной области: после достижения cwnd_prior равен единице
		const double alpha = ((cubic.estimate >= cubic.prior) ? 1. : CUBIC_ALPHA);
		// Обновляем оценку окна Reno-дружественной области (RFC 9438 §4.3)
		cubic.estimate += ((alpha * mss * static_cast <double> (packet.size)) / window);
		// Сдвиг времени от начала эпохи до периода K
		const double current = (elapsed - cubic.period);
		// Окно по кубической функции в текущий момент (RFC 9438 §4.2)
		const double cubicNow = (((static_cast <double> (cubic.maximum) / mss) + (CUBIC_C * current * current * current)) * mss);
		// В Reno-дружественной области окно следует за оценкой W_est
		if(cubicNow < cubic.estimate){
			// Если оценка W_est превышает текущее окно - поднимаем окно до неё
			if(cubic.estimate > window)
				// Устанавливаем окно по Reno-дружественной оценке
				this->_congestion.window = static_cast <uint64_t> (cubic.estimate);
		// В области CUBIC окно растёт к цели следующего RTT (RFC 9438 §4.4/§4.5)
		} else {
			// Сглаженная оценка задержки приёма-передачи в секундах
			const double rtt = (((this->_rtt.sampled && (this->_rtt.smoothed > 0)) ? static_cast <double> (this->_rtt.smoothed) : static_cast <double> (INITIAL_RTT)) / 1000.);
			// Сдвиг времени к следующему RTT
			const double future = ((elapsed + rtt) - cubic.period);
			// Целевое окно на следующий RTT в октетах
			double target = (((static_cast <double> (cubic.maximum) / mss) + (CUBIC_C * future * future * future)) * mss);
			// Нижняя граница цели - текущее окно, верхняя - полтора окна (RFC 9438 §4.2)
			if(target < window)
				// Не позволяем цели опуститься ниже текущего окна
				target = window;
			else if(target > (window * 1.5))
				// Ограничиваем цель полутора текущими окнами
				target = (window * 1.5);
			// Накапливаем дробную долю прироста окна по подтверждённым октетам
			cubic.credit += (((target - window) * static_cast <double> (packet.size)) / window);
			// Если накоплено не менее октета - переносим целую часть в окно
			if(cubic.credit >= 1.0){
				// Вычисляем целую прибавку окна
				const uint64_t delta = static_cast <uint64_t> (cubic.credit);
				// Увеличиваем окно перегрузки
				this->_congestion.window += delta;
				// Оставляем дробную часть накопления
				cubic.credit -= static_cast <double> (delta);
			}
		}
	}
}
/**
 * @brief Метод обработки события перегрузки при детекте потерь (RFC 9002 §7.3.2, RFC 9438 §4.6, RFC 6937 §3)
 *
 * @param time   время отправки наиболее позднего потерянного пакета
 * @param flight размер полёта перед списанием потерянных пакетов в октетах
 *
 */
void awh::proto::quic::Connection::congestion(const uint64_t time, const uint64_t flight) noexcept {
	// Если потерянный пакет отправлен в текущем периоде восстановления
	if(this->_congestion.inRecovery && (time <= this->_congestion.recovery))
		// Выходим из метода - окно уже уменьшено (RFC 9002 §7.3.2)
		return;
	// Окно перед сокращением
	const uint64_t window = this->_congestion.window;
	// Максимальное окно перед сокращением с учётом быстрого схождения (RFC 9438 §4.7)
	uint64_t maximum = window;
	// Если эпоха уже была и окно ниже ранее достигнутого максимума
	if(this->_congestion.cubic.active && (window < this->_congestion.cubic.maximum))
		// Уменьшаем W_max по коэффициенту быстрого схождения (17/20 окна)
		maximum = (((window / 20) * 17) + (((window % 20) * 17) / 20));
	// Порог замедленного старта после сокращения по beta_cubic (RFC 9438 §4.6)
	const uint64_t reduced = ::max((((window / 10) * 7) + (((window % 10) * 7) / 10)), MINIMUM_WINDOW);
	// Начинаем период восстановления
	this->_congestion.inRecovery = true;
	// Уменьшаем окно перегрузки не ниже минимального
	this->_congestion.window = reduced;
	// Уменьшаем порог замедленного старта
	this->_congestion.threshold = reduced;
	// Устанавливаем время начала периода восстановления
	this->_congestion.recovery = this->_times.now;
	// Сбрасываем накопленную дробную часть прироста
	this->_congestion.cubic.credit = 0;
	// Заводим новую эпоху сжатия CUBIC
	this->_congestion.cubic.active = true;
	// Запоминаем окно перед сокращением
	this->_congestion.cubic.prior = window;
	// Запоминаем максимальное окно перед сокращением
	this->_congestion.cubic.maximum = maximum;
	// Устанавливаем время начала эпохи
	this->_congestion.cubic.epoch = this->_times.now;
	// Начинаем Reno-дружественную оценку с сокращённого окна
	this->_congestion.cubic.estimate = static_cast <double> (reduced);
	// Число сегментов SMSS в максимальном окне эпохи
	const double maxSegments = (static_cast <double> (maximum) / static_cast <double> (MAX_DATAGRAM_SIZE));
	// Число сегментов SMSS в начальном окне эпохи
	const double epochSegments = (static_cast <double> (reduced) / static_cast <double> (MAX_DATAGRAM_SIZE));
	// Период K до достижения максимума по кубической функции (RFC 9438 §4.2)
	this->_congestion.cubic.period = ((maxSegments > epochSegments) ? ::cbrt((maxSegments - epochSegments) / CUBIC_C) : .0);
	// Сбрасываем накопленный отправленный объём периода восстановления
	this->_congestion.prr.sent = 0;
	// Сбрасываем накопленный доставленный объём периода восстановления
	this->_congestion.prr.delivered = 0;
	// Разрешаем первую отправку в периоде восстановления, чтобы не оборвать подтверждение
	this->_congestion.prr.allowance = MAX_DATAGRAM_SIZE;
	// Размер полёта в начале восстановления RecoverFS для пропорционального снижения (RFC 6937 §3)
	this->_congestion.prr.flight = ::max((flight > 0 ? flight : window), static_cast <uint64_t> (MAX_DATAGRAM_SIZE));
}
/**
 * @brief Метод выдачи дополнительных идентификаторов соединения (RFC 9000 §5.1.1)
 *
 */
void awh::proto::quic::Connection::issue() noexcept {
	// Вычисляем целевое количество активных идентификаторов (включая идентификатор хендшейка)
	const uint64_t target = ::min(this->_transport.remote.activeConnectionIdLimit, MAX_ISSUED_CIDS);
	/**
	 * Выдаём идентификаторы до достижения целевого количества
	 */
	while((this->_cids.routing.issued.size() + (this->_cids.routing.retired ? 0 : 1)) < target){
		// Формируем фрейм анонса нового идентификатора соединения
		frame::new_connection_id_t frame;
		// Устанавливаем порядковый номер идентификатора
		frame.seq = this->_cids.routing.issuedSeq;
		// Идентификаторы из обращения не выводятся
		frame.retirePriorTo = 0;
		// Выполняем генерацию нового идентификатора соединения
		if(!::__awh_make_cid__(frame.cid))
			// Выходим из метода - ошибка генератора случайных чисел
			return;
		/**
		 * Выводим токен сброса из идентификатора соединения на общем ключе: только
		 * так токен воспроизводится после утраты состояния соединения. Без заданного
		 * ключа токен генерируется случайно - соединение работает обычным порядком,
		 * но сброс без сохранения состояния для него невозможен (RFC 9000 §10.3.2)
		 */
		if(!proto::quic::resetToken(this->_token.reset, frame.cid, frame.resetToken)){
			// Выполняем генерацию случайного токена сброса без сохранения состояния
			if(!nts::entropy::bytes(frame.resetToken, RESET_TOKEN_SIZE))
				// Выходим из метода - ошибка генератора случайных чисел
				return;
		}
		// Сохраняем выданный идентификатор соединения
		this->_cids.routing.issued.emplace(frame.seq, frame);
		// Отмечаем идентификатор введённым в обращение для маршрутизации
		this->_cids.routing.added.push_back(frame.cid);
		// Ставим порядковый номер в очередь отправки фрейма NEW_CONNECTION_ID
		this->_cids.routing.issueQueue.push_back(frame.seq);
		// Продвигаем порядковый номер следующего выдаваемого идентификатора
		this->_cids.routing.issuedSeq++;
	}
}
/**
 * @brief Метод проверки закреплённости идентификатора за предпочтительным адресом (RFC 9000 §5.1.1)
 *
 * @param seq порядковый номер идентификатора соединения
 * @return    результат проверки
 *
 */
bool awh::proto::quic::Connection::reserved(const uint64_t seq) const noexcept {
	// Выводим результат проверки закреплённости идентификатора за предпочтительным адресом
	return ((seq == 1) && this->_transport.remote.hasPreferredAddress && !this->_cids.identity.relocated);
}
/**
 * @brief Метод проверки возможности отправки данных в поток локальным эндпоинтом
 *
 * @param sid идентификатор потока
 * @return    результат проверки (true - отправка допустима)
 *
 */
bool awh::proto::quic::Connection::sendable(const uint64_t sid) const noexcept {
	// Если поток двунаправленный - отправка допустима всегда
	if((sid & 0x02) == 0)
		// Выводим положительный результат
		return true;
	// Однонаправленный поток: отправка допустима только инициатору (RFC 9000 §2.1)
	return ((sid & 0x01) == ((this->_core.endpoint == endpoint_t::SERVER) ? 0x01 : 0x00));
}
/**
 * @brief Метод проверки возможности приёма данных потока локальным эндпоинтом
 *
 * @param sid идентификатор потока
 * @return    результат проверки (true - приём допустим)
 *
 */
bool awh::proto::quic::Connection::receivable(const uint64_t sid) const noexcept {
	// Если поток двунаправленный - приём допустим всегда
	if((sid & 0x02) == 0)
		// Выводим положительный результат
		return true;
	// Однонаправленный поток: приём допустим только не инициатору (RFC 9000 §2.1)
	return ((sid & 0x01) != ((this->_core.endpoint == endpoint_t::SERVER) ? 0x01 : 0x00));
}
/**
 * @brief Метод получения начального лимита приёма потока из локальных параметров
 *
 * @param sid идентификатор потока
 * @return    начальный лимит приёма потока в октетах
 *
 */
uint64_t awh::proto::quic::Connection::rxWindow(const uint64_t sid) const noexcept {
	// Определяем инициатора потока
	const bool local = ((sid & 0x01) == ((this->_core.endpoint == endpoint_t::SERVER) ? 0x01 : 0x00));
	// Если поток однонаправленный
	if((sid & 0x02) != 0)
		// Выводим лимит однонаправленных потоков (приём только от удалённого инициатора)
		return (local ? 0 : this->_transport.local.initialMaxStreamDataUni);
	// Двунаправленный поток: лимит зависит от инициатора (RFC 9000 §18.2)
	return (local ? this->_transport.local.initialMaxStreamDataBidiLocal : this->_transport.local.initialMaxStreamDataBidiRemote);
}
/**
 * @brief Метод получения начального лимита отправки потока из параметров удалённого эндпоинта
 *
 * @param sid идентификатор потока
 * @return    начальный лимит отправки потока в октетах
 *
 */
uint64_t awh::proto::quic::Connection::txWindow(const uint64_t sid) const noexcept {
	// Определяем инициатора потока
	const bool local = ((sid & 0x01) == ((this->_core.endpoint == endpoint_t::SERVER) ? 0x01 : 0x00));
	// Если поток однонаправленный
	if((sid & 0x02) != 0)
		// Выводим лимит однонаправленных потоков (отправка только локальным инициатором)
		return (local ? this->_transport.remote.initialMaxStreamDataUni : 0);
	// Двунаправленный поток: лимит зависит от инициатора (RFC 9000 §18.2)
	return (local ? this->_transport.remote.initialMaxStreamDataBidiRemote : this->_transport.remote.initialMaxStreamDataBidiLocal);
}
/**
 * @brief Метод поиска либо создания потока по принятому фрейму (RFC 9000 §3.2)
 *
 * @param sid   идентификатор потока
 * @param error код ошибки транспорта
 * @return      состояние потока (nullptr - нарушение протокола)
 *
 */
awh::proto::quic::Connection::stream_data_t * awh::proto::quic::Connection::accept(const uint64_t sid, error_t & error) noexcept {
	// Ищем поток по идентификатору
	auto i = this->_stream.list.find(sid);
	// Если поток найден
	if(i != this->_stream.list.end())
		// Выводим состояние потока
		return &i->second;
	// Определяем инициатора потока
	const bool local = ((sid & 0x01) == ((this->_core.endpoint == endpoint_t::SERVER) ? 0x01 : 0x00));
	// Если фрейм пришёл для неоткрытого локального потока (RFC 9000 §19.8)
	if(local){
		// Устанавливаем код ошибки состояния потока
		error = error_t::STREAM_STATE_ERROR;
		// Выводим пустой результат
		return nullptr;
	}
	// Определяем направленность потока
	const bool unidirectional = ((sid & 0x02) != 0);
	// Вычисляем порядковый номер потока
	const uint64_t index = (sid >> 2);
	// Получаем анонсированный лимит потоков удалённого эндпоинта
	const uint64_t limit = (unidirectional ? this->_limits.maxUniLocal : this->_limits.maxBidiLocal);
	// Если порядковый номер превышает анонсированный лимит (RFC 9000 §4.6)
	if(index >= limit){
		// Устанавливаем код ошибки превышения лимита потоков
		error = error_t::STREAM_LIMIT_ERROR;
		// Выводим пустой результат
		return nullptr;
	}
	// Создаваемое либо запрашиваемое состояние потока
	stream_data_t * stream = nullptr;
	// Получаем счётчик принятых потоков удалённого эндпоинта
	uint64_t & accepted = (unidirectional ? this->_limits.acceptedUni : this->_limits.acceptedBidi);
	/**
	 * Материализуем неявно открытые потоки с меньшими порядковыми номерами эгерно
	 * (RFC 9000 §3.2): открытие потока с номером N открывает все потоки того же типа
	 * с меньшими номерами. Создавая их объекты сразу, мы добиваемся того, что
	 * отсутствие потока ниже accepted надёжно означает его сборку сборщиком, а не
	 * неоткрытость - на этом строится игнорирование ретрансмиссий закрытых потоков
	 * без хранения отдельного набора закрытых потоков (ngtcp2-подобная модель)
	 */
	for(uint64_t number = accepted; number <= index; number++){
		// Собираем идентификатор потока текущего порядкового номера того же типа и инициатора
		const uint64_t identifier = ((number << 2) | (sid & 0x03));
		// Создаём состояние потока (неявно открытого либо запрошенного)
		auto ret = this->_stream.list.emplace(identifier, stream_data_t());
		// Получаем состояние созданного потока
		stream = &ret.first->second;
		// Устанавливаем начальный лимит приёма потока
		stream->rx.max = this->rxWindow(identifier);
		// Устанавливаем начальный лимит отправки потока
		stream->tx.max = this->txWindow(identifier);
	}
	// Если открыт поток с наибольшим порядковым номером
	if((index + 1) > accepted)
		// Обновляем счётчик принятых потоков (потоки с меньшими номерами открыты неявно)
		accepted = (index + 1);
	// Выводим состояние запрошенного потока
	return stream;
}
/**
 * @brief Метод проверки закрытости потока (RFC 9000 §3.2)
 *
 * @param sid идентификатор потока
 * @return    результат проверки (true - поток был открыт и уже собран)
 *
 */
bool awh::proto::quic::Connection::closed(const uint64_t sid) const noexcept {
	// Если поток присутствует в списке - он не собран, обрабатывается штатно
	if(this->_stream.list.find(sid) != this->_stream.list.end())
		// Выводим отрицательный результат
		return false;
	// Вычисляем порядковый номер потока
	const uint64_t index = (sid >> 2);
	// Определяем направленность потока
	const bool unidirectional = ((sid & 0x02) != 0);
	// Определяем инициатора потока
	const bool local = ((sid & 0x01) == ((this->_core.endpoint == endpoint_t::SERVER) ? 0x01 : 0x00));
	/**
	 * Отсутствующий поток закрыт, если он был открыт: локально открытые потоки
	 * считаются счётчиками opened, открытые удалённым эндпоинтом (включая неявно
	 * открытые эгерной материализацией) - счётчиками accepted. Порядковый номер
	 * ниже соответствующего счётчика означает, что поток существовал и уже собран
	 */
	const uint64_t opened = (
		(local ?
		(unidirectional ? this->_limits.openedUni : this->_limits.openedBidi) :
		(unidirectional ? this->_limits.acceptedUni : this->_limits.acceptedBidi))
	);
	// Выводим результат проверки закрытости потока
	return (index < opened);
}
/**
 * @brief Метод обработки принятого фрейма STREAM (RFC 9000 §19.8)
 *
 * @param frame принятый фрейм данных потока приложения
 * @return      результат обработки (OK/ERROR)
 *
 */
awh::proto::quic::status_t awh::proto::quic::Connection::inputStream(const frame::stream_t & frame) noexcept {
	// Если приём данных потока локальным эндпоинтом недопустим (RFC 9000 §4.6)
	if(!this->receivable(frame.streamId)){
		// Ставим завершение соединения с ошибкой состояния потока в очередь
		this->fail(error_t::STREAM_STATE_ERROR);
		// Выводим отрицательный результат
		return status_t::ERROR;
	}
	// Если поток уже закрыт и собран - фрейм является ретрансмиссией и игнорируется (RFC 9000 §3.2)
	if(this->closed(frame.streamId))
		// Выводим положительный результат - воскрешать завершённый поток нельзя
		return status_t::OK;
	// Код ошибки транспорта
	error_t error = error_t::NO_ERROR;
	// Получаем состояние потока (с неявным созданием)
	stream_data_t * stream = this->accept(frame.streamId, error);
	// Если идентификатор потока нарушает протокол
	if(stream == nullptr){
		// Ставим завершение соединения с кодом ошибки в очередь
		this->fail(error);
		// Выводим отрицательный результат
		return status_t::ERROR;
	}
	// Вычисляем конечное смещение данных фрейма
	const uint64_t end = (frame.offset + frame.data.size());
	// Если поток уже завершён и данные выходят за финальный размер (RFC 9000 §4.5)
	if(stream->rx.fin && ((end > stream->rx.final) || (frame.fin && (end != stream->rx.final)))){
		// Ставим завершение соединения с ошибкой финального размера в очередь
		this->fail(error_t::FINAL_SIZE_ERROR);
		// Выводим отрицательный результат
		return status_t::ERROR;
	}
	// Если завершение потока указывает финальный размер меньше принятых данных
	if(frame.fin && (end < stream->rx.high)){
		// Ставим завершение соединения с ошибкой финального размера в очередь
		this->fail(error_t::FINAL_SIZE_ERROR);
		// Выводим отрицательный результат
		return status_t::ERROR;
	}
	// Если данные превышают анонсированный лимит приёма потока (RFC 9000 §4.1)
	if(end > stream->rx.max){
		// Ставим завершение соединения с ошибкой flow control в очередь
		this->fail(error_t::FLOW_CONTROL_ERROR);
		// Выводим отрицательный результат
		return status_t::ERROR;
	}
	// Прирост наибольшего принятого смещения данных потока
	uint64_t delta = 0;
	/**
	 * Если принято новое наибольшее смещение данных потока. Пустой фрейм без завершения
	 * (нет данных и нет FIN) наибольшее смещение не продвигает: он не несёт ни байт, ни
	 * финального размера, и продвижение по нему открыло бы фантомный разрыв, зачтя в
	 * flow control не отправленные байты (RFC 9000 §19.8)
	 */
	if((end > stream->rx.high) && (!frame.data.empty() || frame.fin)){
		// Вычисляем прирост данных потока
		delta = (end - stream->rx.high);
		// Учитываем прирост данных в flow control соединения
		this->_flow.rx.data += delta;
		// Обновляем наибольшее принятое смещение данных потока
		stream->rx.high = end;
		// Если данные превышают анонсированный лимит приёма соединения (RFC 9000 §4.1)
		if(this->_flow.rx.data > this->_flow.rx.max){
			// Ставим завершение соединения с ошибкой flow control в очередь
			this->fail(error_t::FLOW_CONTROL_ERROR);
			// Выводим отрицательный результат
			return status_t::ERROR;
		}
	}
	// Если принято завершение потока (FIN)
	if(frame.fin){
		// Устанавливаем флаг наличия финального размера потока
		stream->rx.fin = true;
		// Устанавливаем финальный размер потока
		stream->rx.final = end;
	}
	// Если поток сброшен удалённым эндпоинтом либо прекращён локально - данные отбрасываются
	if(stream->rx.reset || stream->stopQueued || stream->stopSent){
		// Учитываем отброшенные данные как потреблённые в flow control соединения
		this->consume(* stream, stream->rx.high);
		/**
		 * Если принят финальный размер потока - приём завершён окончательно. Данные
		 * приложению не выдаются, поэтому лимит потоков нужно вернуть здесь: иначе
		 * кредит MAX_STREAMS не возвращается никогда (RFC 9000 §4.6)
		 */
		if(stream->rx.fin)
			// Учитываем завершение потока удалённого эндпоинта в лимите MAX_STREAMS
			this->credit(frame.streamId, * stream);
		// Обновляем готовность потока к выдаче данных приложению
		this->notify(frame.streamId, * stream);
		// Выводим положительный результат
		return status_t::OK;
	}
	// Если данные фрейма уже полностью собраны
	if(!frame.data.empty() && (end > stream->rx.offset)){
		// Если данные фрейма опережают непрерывно собранное смещение
		if(frame.offset > stream->rx.offset){
			// Ищем буферизированный фрагмент с тем же смещением
			auto i = stream->rx.buffer.find(frame.offset);
			/**
			 * Если фрагмент с тем же смещением уже буферизирован - сверяем перекрытие:
			 * октет потока по своему смещению один и тот же сколько бы раз он ни был
			 * прислан, и расхождение означает неисправный либо злонамеренный удалённый
			 * эндпоинт. Без сверки собранные данные зависели бы от порядка приёма
			 * фрагментов, что для потока недопустимо (RFC 9000 §2.2)
			 */
			if((i != stream->rx.buffer.end()) &&
			   (::memcmp(i->second.data(), frame.data.data(), ::min(i->second.size(), frame.data.size())) != 0)){
				// Ставим завершение соединения с нарушением протокола в очередь
				this->fail(error_t::PROTOCOL_VIOLATION);
				// Выводим отрицательный результат
				return status_t::ERROR;
			}
			// Если фрагмент с тем же смещением не буферизирован либо новый фрагмент длиннее
			if((i == stream->rx.buffer.end()) || (i->second.size() < frame.data.size())){
				/**
				 * Если новый фрагмент образует разрыв сверх предела: удалённый эндпоинт
				 * дробит поток мельче, чем локальный готов собирать. Данные лимитом приёма
				 * ограничены, но накладные расходы на хранение каждого фрагмента их
				 * многократно превышают, поэтому предел нужен и на дробление
				 */
				if((i == stream->rx.buffer.end()) && (stream->rx.buffer.size() >= ::max(MIN_STREAM_CHUNKS, static_cast <size_t> (this->rxWindow(frame.streamId) / STREAM_CHUNK_SHARE)))){
					// Ставим завершение соединения с ошибкой flow control в очередь
					this->fail(error_t::FLOW_CONTROL_ERROR);
					// Выводим отрицательный результат
					return status_t::ERROR;
				}
				// Буферизируем фрагмент до заполнения разрыва
				stream->rx.buffer[frame.offset] = string(frame.data);
			}
		// Если данные продолжают непрерывно собранное смещение
		} else {
			// Определяем несобранную часть данных фрейма
			string_view data = frame.data;
			// Отбрасываем уже собранную часть данных фрейма
			data.remove_prefix(static_cast <size_t> (stream->rx.offset - frame.offset));
			// Дописываем данные в буфер выдачи приложению
			stream->rx.ready.append(this->_blockPool, data);
			// Продвигаем непрерывно собранное смещение
			stream->rx.offset = end;
			/**
			 *  Выполняем сборку буферизированных фрагментов
			 */
			while(!stream->rx.buffer.empty()){
				// Получаем фрагмент с наименьшим смещением
				auto i = stream->rx.buffer.begin();
				// Если фрагмент опережает собранное смещение - разрыв не заполнен
				if(i->first > stream->rx.offset)
					// Выходим из цикла сборки
					break;
				// Вычисляем конечное смещение фрагмента
				const uint64_t chunkEnd = (i->first + i->second.size());
				// Если фрагмент содержит ещё не собранные данные
				if(chunkEnd > stream->rx.offset){
					// Определяем несобранную часть фрагмента
					string_view chunk(i->second);
					// Отбрасываем уже собранную часть фрагмента
					chunk.remove_prefix(static_cast <size_t> (stream->rx.offset - i->first));
					// Дописываем данные в буфер выдачи приложению
					stream->rx.ready.append(this->_blockPool, chunk);
					// Продвигаем непрерывно собранное смещение
					stream->rx.offset = chunkEnd;
				}
				// Удаляем собранный фрагмент из буфера
				stream->rx.buffer.erase(i);
			}
		}
	}
	// Обновляем готовность потока к выдаче данных приложению
	this->notify(frame.streamId, * stream);
	// Выводим положительный результат
	return status_t::OK;
}
/**
 * @brief Метод применения транспортных параметров удалённого эндпоинта после хендшейка
 *
 * @return результат применения (true - параметры применены)
 *
 */
bool awh::proto::quic::Connection::established() noexcept {
	// Код ошибки транспорта
	error_t error = error_t::NO_ERROR;
	// Извлекаем транспортные параметры удалённого эндпоинта
	if(this->_crypto.handshake.peer(this->_transport.remote, error) != status_t::OK){
		// Ставим завершение соединения с ошибкой транспортных параметров в очередь
		this->fail((error != error_t::NO_ERROR) ? error : error_t::TRANSPORT_PARAMETER_ERROR);
		// Выводим отрицательный результат
		return false;
	}
	// Если SCID первого пакета удалённого эндпоинта отсутствует или не совпадает (RFC 9000 §7.3)
	if(!this->_transport.remote.hasInitialScid || !(this->_transport.remote.initialScid == this->_cids.identity.destination)){
		// Ставим завершение соединения с ошибкой транспортных параметров в очередь
		this->fail(error_t::TRANSPORT_PARAMETER_ERROR);
		// Выводим отрицательный результат
		return false;
	}
	// Если локальный эндпоинт является клиентом
	if(this->_core.endpoint == endpoint_t::CLIENT){
		// Если исходный DCID отсутствует или не совпадает с отправленным (RFC 9000 §7.3)
		if(!this->_transport.remote.hasOdcid || !(this->_transport.remote.odcid == this->_cids.identity.original)){
			// Ставим завершение соединения с ошибкой транспортных параметров в очередь
			this->fail(error_t::TRANSPORT_PARAMETER_ERROR);
			// Выводим отрицательный результат
			return false;
		}
		// Если наличие SCID пакета Retry не соответствует обработанному Retry (RFC 9000 §7.3)
		if(this->_cids.identity.retried ? (!this->_transport.remote.hasRetryScid || !(this->_transport.remote.retryScid == this->_cids.identity.retry)) : this->_transport.remote.hasRetryScid){
			// Ставим завершение соединения с ошибкой транспортных параметров в очередь
			this->fail(error_t::TRANSPORT_PARAMETER_ERROR);
			// Выводим отрицательный результат
			return false;
		}
	}
	/**
	 * Если соединение возобновлено и ранние данные приняты: удалённый узел не вправе
	 * занижать анонсированные лимиты относительно запомненных, под которыми ранние
	 * данные были отправлены. Занижение любого из лимитов - нарушение протокола,
	 * рвущее соединение (RFC 9001 §4.6.1). При отклонении ранних данных проверка не
	 * нужна: они переотправляются под фактически анонсированными лимитами
	 */
	if(this->_transport.resumed && this->_crypto.handshake.early()){
		// Ссылки на фактически анонсированные и запомненные параметры удалённого узла
		const auto & remote = this->_transport.remote;
		// Ссылка на запомненные параметры удалённого узла прошлого соединения
		const auto & remembered = this->_transport.remembered;
		// Если любой из ограничивающих ранние данные лимитов занижен относительно запомненного
		if((remote.initialMaxData < remembered.initialMaxData) ||
		   (remote.initialMaxStreamDataBidiLocal < remembered.initialMaxStreamDataBidiLocal) ||
		   (remote.initialMaxStreamDataBidiRemote < remembered.initialMaxStreamDataBidiRemote) ||
		   (remote.initialMaxStreamDataUni < remembered.initialMaxStreamDataUni) ||
		   (remote.initialMaxStreamsBidi < remembered.initialMaxStreamsBidi) ||
		   (remote.initialMaxStreamsUni < remembered.initialMaxStreamsUni) ||
		   (remote.activeConnectionIdLimit < remembered.activeConnectionIdLimit)){
			// Ставим завершение соединения с нарушением протокола в очередь
			this->fail(error_t::PROTOCOL_VIOLATION);
			// Выводим отрицательный результат
			return false;
		}
	}
	// Формируем запись идентификатора хендшейка удалённого эндпоинта (RFC 9000 §5.1.1)
	remote_cid_t cid;
	// Устанавливаем нулевой порядковый номер идентификатора хендшейка
	cid.seq = 0;
	// Устанавливаем идентификатор соединения удалённого эндпоинта
	cid.cid = this->_cids.identity.destination;
	// Устанавливаем флаг использования идентификатора в качестве DCID
	cid.used = true;
	/**
	 * Токен сброса идентификатора хендшейка приходит транспортным параметром
	 * сервера: у клиента он есть, у сервера токена клиента не бывает (RFC 9000 §18.2)
	 */
	if(this->_transport.remote.hasResetToken){
		// Копируем токен сброса без сохранения состояния
		::memcpy(cid.resetToken, this->_transport.remote.resetToken, RESET_TOKEN_SIZE);
		// Устанавливаем флаг наличия токена сброса
		cid.hasToken = true;
	}
	// Добавляем идентификатор хендшейка в список
	this->_cids.routing.remote.push_back(cid);
	/**
	 * Если сервер анонсировал предпочтительный адрес: идентификатор из него
	 * вводится в обращение с порядковым номером 1 - именно на него клиент
	 * переключается при переезде на предпочтительный адрес (RFC 9000 §5.1.1)
	 */
	if((this->_core.endpoint == endpoint_t::CLIENT) && this->_transport.remote.hasPreferredAddress){
		// Формируем запись идентификатора предпочтительного адреса
		remote_cid_t preferred;
		// Устанавливаем порядковый номер идентификатора предпочтительного адреса
		preferred.seq = 1;
		// Устанавливаем идентификатор соединения предпочтительного адреса
		preferred.cid = this->_transport.remote.preferredAddress.cid;
		// Копируем токен сброса без сохранения состояния идентификатора
		::memcpy(preferred.resetToken, this->_transport.remote.preferredAddress.resetToken, RESET_TOKEN_SIZE);
		// Устанавливаем флаг наличия токена сброса
		preferred.hasToken = true;
		// Добавляем идентификатор предпочтительного адреса в список
		this->_cids.routing.remote.push_back(preferred);
	}
	/**
	 * Если локальный эндпоинт анонсировал предпочтительный адрес: выданный вместе
	 * с адресом идентификатор занимает порядковый номер 1, поэтому он вводится
	 * в обращение наравне с остальными, а выдача следующих начинается со второго.
	 * Отправлять его фреймом NEW_CONNECTION_ID не нужно - удалённый узел получил
	 * его транспортным параметром (RFC 9000 §5.1.1)
	 */
	if((this->_core.endpoint == endpoint_t::SERVER) && this->_transport.local.hasPreferredAddress){
		// Формируем запись выданного идентификатора предпочтительного адреса
		frame::new_connection_id_t preferred;
		// Устанавливаем порядковый номер идентификатора предпочтительного адреса
		preferred.seq = 1;
		// Идентификаторы из обращения не выводятся
		preferred.retirePriorTo = 0;
		// Устанавливаем идентификатор соединения предпочтительного адреса
		preferred.cid = this->_transport.local.preferredAddress.cid;
		// Копируем токен сброса без сохранения состояния идентификатора
		::memcpy(preferred.resetToken, this->_transport.local.preferredAddress.resetToken, RESET_TOKEN_SIZE);
		// Сохраняем выданный идентификатор предпочтительного адреса
		this->_cids.routing.issued.emplace(preferred.seq, preferred);
		// Отмечаем идентификатор введённым в обращение для маршрутизации
		this->_cids.routing.added.push_back(preferred.cid);
		// Если порядковый номер следующего выдаваемого идентификатора не продвинут
		if(this->_cids.routing.issuedSeq < 2)
			// Продвигаем порядковый номер за номером предпочтительного адреса
			this->_cids.routing.issuedSeq = 2;
	}
	// Выдаём дополнительные идентификаторы соединения (RFC 9000 §5.1.1)
	this->issue();
	// Устанавливаем лимит отправки данных соединения от удалённого эндпоинта
	this->_flow.tx.max = this->_transport.remote.initialMaxData;
	// Устанавливаем лимит на локально открываемые двунаправленные потоки
	this->_limits.maxBidiRemote = this->_transport.remote.initialMaxStreamsBidi;
	// Устанавливаем лимит на локально открываемые однонаправленные потоки
	this->_limits.maxUniRemote = this->_transport.remote.initialMaxStreamsUni;
	// Выводим положительный результат
	return true;
}
/**
 * @brief Метод учёта завершения потока удалённого эндпоинта в лимите MAX_STREAMS
 *
 * @param sid    идентификатор потока
 * @param stream состояние потока
 *
 */
void awh::proto::quic::Connection::credit(const uint64_t sid, stream_data_t & stream) noexcept {
	// Если завершение потока уже учтено
	if(stream.credited)
		// Выходим из метода
		return;
	// Если поток открыт локальным эндпоинтом - лимит не расходовался
	if((sid & 0x01) == ((this->_core.endpoint == endpoint_t::SERVER) ? 0x01 : 0x00))
		// Выходим из метода
		return;
	// Устанавливаем флаг учтённого завершения потока
	stream.credited = true;
	// Если поток однонаправленный
	if((sid & 0x02) != 0){
		// Увеличиваем анонсированный лимит однонаправленных потоков
		this->_limits.maxUniLocal++;
		// Устанавливаем флаг необходимости отправки обновлённого лимита MAX_STREAMS
		this->_limits.uniQueued = true;
	// Если поток двунаправленный
	} else {
		// Увеличиваем анонсированный лимит двунаправленных потоков
		this->_limits.maxBidiLocal++;
		// Устанавливаем флаг необходимости отправки обновлённого лимита MAX_STREAMS
		this->_limits.bidiQueued = true;
	}
}
/**
 * @brief Метод проверки готовности потока к выдаче данных приложению
 *
 * @param stream состояние потока
 * @return       результат проверки (true - есть что выдать приложению)
 *
 */
bool awh::proto::quic::Connection::ready(const stream_data_t & stream) const noexcept {
	/**
	 * Поток готов к выдаче, когда он не сброшен удалённым эндпоинтом и содержит
	 * собранные данные либо ещё не выданное приложению завершение
	 */
	return (
		(!stream.rx.reset && (!stream.rx.ready.empty() ||
		(stream.rx.fin && !stream.rx.finDelivered && (stream.rx.offset == stream.rx.final))))
	);
}
/**
 * @brief Метод постановки потока в список готовых к выдаче
 *
 * @param sid    идентификатор потока
 * @param stream состояние потока
 *
 */
void awh::proto::quic::Connection::notify(const uint64_t sid, stream_data_t & stream) noexcept {
	// Если поток готов к выдаче и в списке готовых ещё не числится
	if(this->ready(stream) && !stream.queued){
		// Отмечаем поток числящимся в списке готовых
		stream.queued = true;
		// Добавляем идентификатор потока в список готовых
		this->_stream.readable.push_back(sid);
	}
}
/**
 * @brief Метод обработки входящих CRYPTO-данных со сборкой по смещениям
 *
 * @param level  уровень шифрования пакета с CRYPTO-фреймом
 * @param offset смещение данных в потоке криптографического хендшейка
 * @param data   данные CRYPTO-фрейма
 * @return       результат обработки (OK/ERROR)
 *
 */
awh::proto::quic::status_t awh::proto::quic::Connection::input(const level_t level, const uint64_t offset, string_view data) noexcept {
	// Получаем состояние пространства номеров пакетов
	auto & item = this->_spaces[static_cast <size_t> (this->space(level))];
	// Вычисляем конечное смещение данных фрейма
	const uint64_t end = (offset + data.size());
	// Если данные фрейма уже полностью собраны
	if(end <= item.rx.offset)
		// Выводим положительный результат - полный дубликат
		return status_t::OK;
	// Если данные фрейма опережают непрерывно собранное смещение
	if(offset > item.rx.offset){
		// Если лимит буфера сборки превышен - счёт ведётся инкрементально, без обхода буфера (RFC 9000 §7.5)
		if((item.rx.buffered + data.size()) > MAX_CRYPTO_BUFFER){
			// Ставим завершение соединения с ошибкой переполнения буфера в очередь
			this->fail(error_t::CRYPTO_BUFFER_EXCEEDED);
			// Выводим отрицательный результат
			return status_t::ERROR;
		}
		// Ищем буферизированный фрагмент с тем же смещением
		auto i = item.rx.buffer.find(offset);
		/**
		 * Если фрагмент с тем же смещением уже буферизирован - сверяем перекрытие:
		 * поток криптографического хендшейка переписыванию не подлежит, и расхождение
		 * данных по одному смещению является нарушением протокола (RFC 9000 §2.2)
		 */
		if((i != item.rx.buffer.end()) &&
		   (::memcmp(i->second.data(), data.data(), ::min(i->second.size(), data.size())) != 0)){
			// Ставим завершение соединения с нарушением протокола в очередь
			this->fail(error_t::PROTOCOL_VIOLATION);
			// Выводим отрицательный результат
			return status_t::ERROR;
		}
		// Если фрагмент с тем же смещением не буферизирован либо новый фрагмент длиннее
		if((i == item.rx.buffer.end()) || (i->second.size() < data.size())){
			// Если фрагмент замещается более длинным - списываем прежний размер из учёта
			if(i != item.rx.buffer.end())
				// Списываем размер замещаемого фрагмента
				item.rx.buffered -= i->second.size();
			// Буферизируем фрагмент до заполнения разрыва
			item.rx.buffer[offset] = string(data);
			// Учитываем размер буферизированного фрагмента
			item.rx.buffered += data.size();
		}
		// Выводим положительный результат - данные буферизированы
		return status_t::OK;
	}
	// Отбрасываем уже собранную часть данных фрейма
	data.remove_prefix(static_cast <size_t> (item.rx.offset - offset));
	// Передаём данные хендшейк-машине
	if(this->_crypto.handshake.crypto(level, reinterpret_cast <const uint8_t *> (data.data()), data.size()) != status_t::OK){
		// Ставим завершение соединения с ошибкой хендшейка в очередь
		this->fail(this->_crypto.handshake.error());
		// Выводим отрицательный результат
		return status_t::ERROR;
	}
	// Продвигаем непрерывно собранное смещение
	item.rx.offset = end;
	/**
	 *  Выполняем сборку буферизированных фрагментов
	 */
	while(!item.rx.buffer.empty()){
		// Получаем фрагмент с наименьшим смещением
		auto i = item.rx.buffer.begin();
		// Если фрагмент опережает собранное смещение - разрыв не заполнен
		if(i->first > item.rx.offset)
			// Выходим из цикла сборки
			break;
		// Вычисляем конечное смещение фрагмента
		const uint64_t chunkEnd = (i->first + i->second.size());
		// Если фрагмент содержит ещё не собранные данные
		if(chunkEnd > item.rx.offset){
			// Определяем несобранную часть фрагмента
			string_view chunk(i->second);
			// Отбрасываем уже собранную часть фрагмента
			chunk.remove_prefix(static_cast <size_t> (item.rx.offset - i->first));
			// Передаём данные хендшейк-машине
			if(this->_crypto.handshake.crypto(level, reinterpret_cast <const uint8_t *> (chunk.data()), chunk.size()) != status_t::OK){
				// Ставим завершение соединения с ошибкой хендшейка в очередь
				this->fail(this->_crypto.handshake.error());
				// Выводим отрицательный результат
				return status_t::ERROR;
			}
			// Продвигаем непрерывно собранное смещение
			item.rx.offset = chunkEnd;
		}
		// Списываем размер собранного фрагмента из учёта буфера
		item.rx.buffered -= i->second.size();
		// Удаляем собранный фрагмент из буфера
		item.rx.buffer.erase(i);
	}
	// Выводим положительный результат
	return status_t::OK;
}
/**
 * @brief Метод разбора и диспетчеризации фреймов расшифрованной нагрузки пакета
 *
 * @param level уровень шифрования пакета
 * @param data  буфер расшифрованной нагрузки
 * @param size  размер расшифрованной нагрузки
 * @return      результат разбора (OK/ERROR)
 *
 */
awh::proto::quic::status_t awh::proto::quic::Connection::frames(const level_t level, const uint8_t * data, const size_t size, bool & nonProbing) noexcept {
	// Смещение в буфере расшифрованной нагрузки
	size_t offset = 0;
	// Флаг приёма ack-eliciting фрейма (RFC 9000 §13.2.1)
	bool elicit = false;
	/**
	 *  Перебираем фреймы расшифрованной нагрузки
	 */
	while(offset < size){
		// Тип очередного фрейма
		frame_t type = frame_t::UNKNOWN;
		// Определяем тип очередного фрейма
		if(!frame::parser::type(data + offset, size - offset, type)){
			// Ставим завершение соединения с ошибкой кодирования фрейма в очередь
			this->fail(error_t::FRAME_ENCODING_ERROR);
			// Выводим отрицательный результат
			return status_t::ERROR;
		}
		/**
		 * Определяем непробирующий характер пакета: пакет считается непробирующим,
		 * если несёт хотя бы один фрейм помимо PADDING, PATH_CHALLENGE, PATH_RESPONSE
		 * и NEW_CONNECTION_ID. Только такой пакет с наибольшим номером вправе вызвать
		 * миграцию соединения на новый путь (RFC 9000 §9.1)
		 */
		switch(type){
			// Пробирующие фреймы миграцию не инициируют
			case frame_t::PADDING:
			case frame_t::PATH_CHALLENGE:
			case frame_t::PATH_RESPONSE:
			case frame_t::NEW_CONNECTION_ID: break;
			// Любой прочий фрейм делает пакет непробирующим
			default: nonProbing = true;
		}
		// Если пакет уровня ранних данных
		if(level == level_t::EARLY_DATA){
			/**
			 * Определяем допустимость фрейма на уровне (RFC 9000 §12.4 таблица 3)
			 */
			switch(type){
				/**
				 * Недопустимые фреймы уровня ранних данных: подтверждения, данные
				 * хендшейка и всё, что относится к состоянию, согласуемому хендшейком.
				 * Ранние данные отправляются до его завершения, поэтому нести такое
				 * они не могут
				 */
				case frame_t::ACK:
				case frame_t::ACK_ECN:
				case frame_t::CRYPTO:
				case frame_t::NEW_TOKEN:
				case frame_t::PATH_RESPONSE:
				case frame_t::HANDSHAKE_DONE: {
					// Ставим завершение соединения с нарушением протокола в очередь
					this->fail(error_t::PROTOCOL_VIOLATION);
					// Выводим отрицательный результат
					return status_t::ERROR;
				}
				/**
				 * Все остальные фреймы уровня ранних данных допустимы, включая оба
				 * варианта CONNECTION_CLOSE: транспортный 0x1c дозволен в любом
				 * пространстве, а прикладной 0x1d - в пространстве данных приложения,
				 * к которому относится 0-RTT (RFC 9000 §12.5)
				 */
				default: break;
			}
		// Если пакет уровня Initial или Handshake
		} else if((level == level_t::INITIAL) || (level == level_t::HANDSHAKE)) {
			/**
			 * Определяем допустимость фрейма на уровне (RFC 9000 §12.4 таблица 3)
			 */
			switch(type){
				// Допустимые фреймы уровней Initial и Handshake
				case frame_t::PADDING:
				case frame_t::PING:
				case frame_t::ACK:
				case frame_t::ACK_ECN:
				case frame_t::CRYPTO:
				case frame_t::CONNECTION_CLOSE:
					// Продолжаем обработку
					break;
				// Все остальные фреймы недопустимы
				default: {
					// Ставим завершение соединения с нарушением протокола в очередь
					this->fail(error_t::PROTOCOL_VIOLATION);
					// Выводим отрицательный результат
					return status_t::ERROR;
				}
			}
		}
		// Количество потреблённых октетов фрейма
		size_t consumed = 0;
		// Результат разбора фрейма
		status_t status = status_t::OK;
		// Код ошибки транспорта разбора фрейма
		error_t error = error_t::NO_ERROR;
		/**
		 * Определяем тип фрейма
		 */
		switch(type){
			// Фрейм заполнения PADDING
			case frame_t::PADDING:
				// Выполняем разбор серии фреймов PADDING
				status = frame::parser::padding(data + offset, size - offset, consumed, error);
			break;
			// Фрейм проверки живости PING
			case frame_t::PING: {
				// Выполняем разбор фрейма PING
				status = frame::parser::ping(data + offset, size - offset, consumed, error);
				// Устанавливаем флаг приёма ack-eliciting фрейма
				elicit = true;
			} break;
			// Фреймы подтверждения приёма пакетов ACK/ACK_ECN
			case frame_t::ACK:
			case frame_t::ACK_ECN: {
				// Разобранный фрейм подтверждения
				frame::ack_t frame;
				// Выполняем разбор фрейма ACK
				status = frame::parser::ack(data + offset, size - offset, frame, consumed, error);
				// Если фрейм разобран успешно
				if(status == status_t::OK){
					// Получаем пространство номеров пакетов уровня
					const space_t space = this->space(level);
					// Получаем состояние пространства номеров пакетов
					auto & item = this->_spaces[static_cast <size_t> (space)];
					// Если подтверждён номер пакета, который не отправлялся (RFC 9000 §13.1)
					if(!frame.ranges.empty() && (frame.ranges.front().high >= item.tx.pn)){
						// Ставим завершение соединения с нарушением протокола в очередь
						this->fail(error_t::PROTOCOL_VIOLATION);
						// Выводим отрицательный результат
						return status_t::ERROR;
					}
					// Если подтверждён наибольший номер пакета
					if(!frame.ranges.empty() && (!item.hasAcked || (frame.ranges.front().high > item.largestAcked))){
						// Обновляем наибольший подтверждённый номер пакета
						item.largestAcked = frame.ranges.front().high;
						// Устанавливаем флаг наличия подтверждений от пира
						item.hasAcked = true;
					}
					// Флаг наличия впервые подтверждённых пакетов
					bool acked = false;
					// Количество впервые подтверждённых пакетов с маркировкой поддержки ECN
					uint64_t marked = 0;
					// Суммарный объём впервые подтверждённых пакетов текущего фрейма (DeliveredData PRR)
					uint64_t deliveredData = 0;
					/**
					 * Время отправки наиболее позднего подтверждённого пакета до обработки
					 * текущего фрейма: именно оно ограничивает период устойчивой перегрузки
					 * снизу. Пакеты, подтверждаемые этим фреймом, отправлены уже после
					 * потерянных и границей периода служить не могут (RFC 9002 §7.6)
					 */
					const uint64_t priorAcked = this->_congestion.acked;
					// Флаг наличия подтверждённых пакетов до обработки текущего фрейма
					const bool hasPriorAcked = this->_congestion.hasAcked;
					// Время отправки наиболее позднего пакета, подтверждаемого текущим фреймом
					uint64_t newestAcked = 0;
					/**
					 * Времена отправки пакетов, впервые подтверждённых текущим фреймом (по
					 * возрастанию номера, а значит и времени): передаются в детект потерь для
					 * разрыва периода устойчивой перегрузки подтверждением внутри серии.
					 * Пакеты прежнего пути (stale) не учитываются - их подтверждение не
					 * относится к текущему пути (RFC 9000 §9.4). Буфер переиспользуется между
					 * фреймами (только очищается), чтобы горячий путь не выделял память заново
					 */
					vector <uint64_t> & ackedTimes = this->_ackedTimes;
					// Очищаем буфер времён подтверждённых пакетов, сохраняя выделенную ёмкость
					ackedTimes.clear();
					// Время отправки наибольшего впервые подтверждённого пакета
					uint64_t sentTime = 0;
					// Флаг подтверждения наибольшего номера пакета фрейма
					bool largest = false;
					/**
					 * Сопоставляем отправленные пакеты с диапазонами подтверждения одним
					 * проходом: список отправленных упорядочен по возрастанию номера,
					 * диапазоны фрейма - по убыванию, поэтому индекс диапазона движется
					 * от последнего к первому синхронно с перебором пакетов
					 */
					size_t index = frame.ranges.size();
					// Позиция записи неподтверждённых пакетов в списке отправленных
					auto position = item.sent.begin();
					// Токены PING приложения, подтверждённые текущим фреймом ACK
					vector <uint64_t> pingTokens;
					/**
					 * Перебираем список отправленных пакетов
					 */
					for(auto i = item.sent.begin(); i != item.sent.end(); ++i){
						/**
						 * Пропускаем диапазоны, целиком лежащие ниже номера пакета
						 */
						while((index > 0) && (frame.ranges[index - 1].high < i->pn))
							// Переходим к следующему диапазону в порядке возрастания
							index--;
						// Определяем вхождение номера пакета в текущий диапазон подтверждения
						const bool found = ((index > 0) && (i->pn >= frame.ranges[index - 1].low) && (i->pn <= frame.ranges[index - 1].high));
						// Если приём пакета не подтверждён
						if(!found){
							// Если позиция записи отстала от позиции чтения
							if(position != i)
								// Сдвигаем пакет к позиции записи
								(* position) = ::move(* i);
							// Продвигаем позицию записи
							++position;
							// Переходим к следующему пакету
							continue;
						}
						// Устанавливаем флаг наличия впервые подтверждённых пакетов
						acked = true;
						/**
						 * Если подтверждённый пакет был отправлен с маркировкой ECN и не
						 * относится к прежнему пути: маркировка пакета прежнего пути уже
						 * отражена пиром в счётчиках до смены пути, и её повторный учёт
						 * против счётчиков нового пути ложно провалил бы проверку ECN,
						 * навсегда отключив маркировку (RFC 9000 §13.4.2.1/§9.4)
						 */
						if(i->ecn && !i->stale)
							// Считаем впервые подтверждённый помеченный пакет
							marked++;
						// Если подтверждён наибольший номер пакета фрейма
						if(i->pn == frame.ranges.front().high){
							// Запоминаем время отправки пакета
							sentTime = i->time;
							/**
							 * Устанавливаем флаг подтверждения наибольшего номера: подтверждение
							 * пакета прежнего пути измеряет задержку не того пути, по которому
							 * соединение работает теперь, и образцом для оценки не является
							 * (RFC 9000 §9.4)
							 */
							largest = !i->stale;
						}
						// Пакеты прежнего пути в оценку текущего пути не входят (RFC 9000 §9.4)
						if(!i->stale){
							// Запоминаем время отправки наиболее позднего подтверждаемого пакета
							newestAcked = ::max(newestAcked, i->time);
							// Накапливаем объём подтверждённых октетов для бюджета PRR
							deliveredData += i->size;
							// Запоминаем время отправки подтверждённого пакета для разрыва периода устойчивой перегрузки
							ackedTimes.push_back(i->time);
						}
						// Учитываем подтверждённый пакет в congestion control (RFC 9002 §7.3.1)
						this->acked(* i);
						// Если подтверждён пакет с PING приложения - запоминаем токен для уведомления
						if(i->ping)
							// Собираем токен подтверждённого PING
							pingTokens.push_back(i->pingToken);
						/**
						 * Продвигаем подтверждённый префикс буферов отправки потоков:
						 * подтверждённые данные удерживались для ретрансмиссии по ссылке
						 * и теперь могут быть освобождены уплотнением (RFC 9000 §13.3)
						 */
						for(auto & chunk : i->stream)
							// Учитываем подтверждение отправленного блока данных потока
							this->settle(chunk);
						// Возвращаем учётную запись подтверждённого пакета в пул
						this->recycle(* i);
					}
					// Удаляем подтверждённые пакеты из списка отправленных
					item.sent.erase(position, item.sent.end());
					// Уведомляем о подтверждении отправленных PING приложения
					if(this->_pingCallback != nullptr){
						/**
						 * Перебираем подтверждённые токены PING
						 */
						for(const uint64_t token : pingTokens)
							// Передаём токен подтверждённого PING
							this->_pingCallback(token, true);
					}
					// Если впервые подтверждены отправленные пакеты
					if(acked){
						// Если период восстановления активен - пересчитываем бюджет PRR (RFC 6937 §3)
						if(this->_congestion.inRecovery){
							// Состояние пропорционального снижения скорости
							auto & prr = this->_congestion.prr;
							// Размер полёта после списания подтверждённых пакетов
							const uint64_t pipe = this->_congestion.inflight;
							// Порог сокращения, он же целевое окно периода восстановления
							const uint64_t threshold = this->_congestion.threshold;
							// Бюджет отправки, разрешённый накопленным доставленным объёмом
							uint64_t sndcnt = 0;
							// Если полёт превышает сокращённое окно (RFC 6937 §3)
							if(pipe > threshold){
								// Пропорциональная скорость: доля доставленного от полёта в начале восстановления
								const uint64_t target = (prr.flight > 0 ? static_cast <uint64_t> (::ceil((static_cast <double> (prr.delivered) * static_cast <double> (threshold)) / static_cast <double> (prr.flight))) : 0);
								// Разрешаем отправить разницу между целью и уже отправленным
								if(target > prr.sent)
									// Учитываем остаток до целевого объёма
									sndcnt = (target - prr.sent);
							// Иначе действует ограничитель SSRB: банк доставленного плюс одна датаграмма
							} else {
								// Накопленный банк доставленных, но ещё не отправленных октетов
								const uint64_t banked = ((prr.delivered > prr.sent) ? (prr.delivered - prr.sent) : 0);
								// Предел отправки с учётом доставленного текущего подтверждения
								const uint64_t limit = (::max(banked, deliveredData) + MAX_DATAGRAM_SIZE);
								// Свободное место до сокращённого окна
								const uint64_t room = ((threshold > pipe) ? (threshold - pipe) : 0);
								// Ограничиваем отправку свободным местом и банком доставленного
								sndcnt = ::min(room, limit);
							}
							// Устанавливаем остаток разрешённого бюджета PRR
							prr.allowance = sndcnt;
						}
						// Сбрасываем счётчик срабатываний таймера PTO (RFC 9002 §6.2.1)
						this->_rtt.ptoCount = 0;
						// Гасим остаточный кредит проб PTO: таймер разрешён, лишний пакет не вправе выйти за окно перегрузки (RFC 9002 §7.5)
						this->_congestion.probes = 0;
						// Если подтверждён наибольший номер и время отправки известно
						if(largest && (this->_times.now >= sentTime)){
							// Задержка подтверждения удалённого эндпоинта в миллисекундах
							uint64_t delay = 0;
							// Если пространство пакетов приложения (RFC 9002 §5.3)
							if(space == space_t::APPLICATION){
								// Получаем показатель степени задержки удалённого эндпоинта (RFC 9000 §18.2)
								const uint64_t exponent = this->_transport.remote.ackDelayExponent;
								// Если сдвиг не переполняет разрядность
								if(frame.delay <= (VARINT_MAX >> exponent))
									// Вычисляем задержку подтверждения в миллисекундах
									delay = ((frame.delay << exponent) / 1000);
								// Задержка закодирована некорректно - используем максимальную
								else delay = this->_transport.remote.maxAckDelay;
								// Если хендшейк подтверждён - ограничиваем задержку максимумом пира (RFC 9002 §5.3)
								if((this->_core.flags & flags::CONFIRMED) && (delay > this->_transport.remote.maxAckDelay))
									// Ограничиваем задержку анонсированным максимумом
									delay = this->_transport.remote.maxAckDelay;
							}
							// Выполняем обновление оценки задержки приёма-передачи
							this->rtt(this->_times.now - sentTime, delay);
						}
						/**
						 * Если подтверждён наибольший номер пакета фрейма, выполняем проверку
						 * пути на поддержку ECN: подтверждение, не продвинувшее наибольший
						 * номер, счётчиков не обновляет и проверку провалить не вправе
						 * (RFC 9000 §13.4.2.1). Прирост счётчика перегрузки означает, что
						 * маршрутизатор на пути отметил наши пакеты, не отбросив их - сигнал
						 * сократить окно ровно как при потере, но раньше и без утраты данных
						 * (RFC 9002 §7.7). Обработка идёт по времени отправки наибольшего
						 * подтверждённого пакета, поэтому повторный сигнал в том же
						 * периоде восстановления окно не режет
						 */
						if(largest && this->validate(space, frame, marked))
							// Обрабатываем перегрузку пути по сигналу удалённого эндпоинта
							this->congestion(sentTime, this->_congestion.inflight);
						// Выполняем детект потерянных пакетов пространства с разрывом периода по подтверждениям фрейма
						this->detect(space, ackedTimes);
						// Обновляем время отправки наиболее позднего подтверждённого пакета
						if(!hasPriorAcked || (newestAcked > priorAcked)){
							// Устанавливаем время отправки подтверждённого пакета
							this->_congestion.acked = newestAcked;
							// Устанавливаем флаг наличия подтверждённых пакетов
							this->_congestion.hasAcked = true;
						}
					}
				}
			} break;
			// Фрейм данных криптографического хендшейка CRYPTO
			case frame_t::CRYPTO: {
				// Разобранный фрейм криптографического хендшейка
				frame::crypto_t frame;
				// Выполняем разбор фрейма CRYPTO
				status = frame::parser::crypto(data + offset, size - offset, frame, consumed, error);
				// Если фрейм разобран успешно
				if(status == status_t::OK){
					// Выполняем обработку данных криптографического хендшейка
					if(this->input(level, frame.offset, frame.data) != status_t::OK)
						// Выводим отрицательный результат
						return status_t::ERROR;
				}
				// Устанавливаем флаг приёма ack-eliciting фрейма
				elicit = true;
			} break;
			// Фрейм токена будущих соединений NEW_TOKEN
			case frame_t::NEW_TOKEN: {
				// Токен для будущих соединений
				string_view token;
				// Выполняем разбор фрейма NEW_TOKEN
				status = frame::parser::newToken(data + offset, size - offset, token, consumed, error);
				// Если фрейм разобран успешно
				if(status == status_t::OK){
					// Если фрейм прислал клиент (RFC 9000 §19.7)
					if(this->_core.endpoint == endpoint_t::SERVER){
						// Ставим завершение соединения с нарушением протокола в очередь
						this->fail(error_t::PROTOCOL_VIOLATION);
						// Выводим отрицательный результат
						return status_t::ERROR;
					}
					/**
					 * Запоминаем токен проверки адреса для будущих соединений: сервер
					 * вправе прислать несколько токенов, и годен любой из них -
					 * оставляем последний присланный (RFC 9000 §8.1.3)
					 */
					this->_token.address.assign(token);
				}
				// Устанавливаем флаг приёма ack-eliciting фрейма
				elicit = true;
			} break;
			// Фрейм ненадёжно доставляемой датаграммы приложения DATAGRAM
			case frame_t::DATAGRAM: {
				// Данные принятой датаграммы приложения
				string_view payload;
				// Выполняем разбор фрейма DATAGRAM
				status = frame::parser::datagram(data + offset, size - offset, payload, consumed, error);
				// Если фрейм разобран успешно
				if(status == status_t::OK){
					/**
					 * Если приём датаграмм локальным эндпоинтом не анонсирован: отправка
					 * фрейма удалённым узлом без анонса является нарушением протокола
					 * (RFC 9221 §3)
					 */
					if(this->_transport.local.maxDatagramFrameSize == 0){
						// Ставим завершение соединения с нарушением протокола в очередь
						this->fail(error_t::PROTOCOL_VIOLATION);
						// Выводим отрицательный результат
						return status_t::ERROR;
					}
					// Если размер принятого фрейма превышает анонсированный предел
					if(consumed > static_cast <size_t> (this->_transport.local.maxDatagramFrameSize)){
						// Ставим завершение соединения с нарушением протокола в очередь
						this->fail(error_t::PROTOCOL_VIOLATION);
						// Выводим отрицательный результат
						return status_t::ERROR;
					}
					/**
					 * Буферизируем принятую датаграмму до выдачи приложению: очередь
					 * ограничена сверху - датаграммы flow control не подчиняются,
					 * и без предела не читающее их приложение исчерпало бы память
					 * (RFC 9221 §5.3)
					 */
					if(this->_dgram.rx.size() >= MAX_QUEUED_DATAGRAMS)
						// Отбрасываем наиболее старую принятую датаграмму
						this->_dgram.rx.pop_front();
					// Буферизируем принятую датаграмму приложения
					this->_dgram.rx.emplace_back(payload);
				}
				// Устанавливаем флаг приёма ack-eliciting фрейма
				elicit = true;
			} break;
			// Фрейм аварийного завершения потока RESET_STREAM
			case frame_t::RESET_STREAM: {
				// Разобранный фрейм аварийного завершения потока
				frame::reset_stream_t frame;
				// Выполняем разбор фрейма RESET_STREAM
				status = frame::parser::resetStream(data + offset, size - offset, frame, consumed, error);
				// Если фрейм разобран успешно
				if(status == status_t::OK){
					// Если приём данных потока локальным эндпоинтом недопустим (RFC 9000 §19.4)
					if(!this->receivable(frame.streamId)){
						// Ставим завершение соединения с ошибкой состояния потока в очередь
						this->fail(error_t::STREAM_STATE_ERROR);
						// Выводим отрицательный результат
						return status_t::ERROR;
					}
					// Если поток уже закрыт и собран - фрейм является ретрансмиссией: подтверждаем и игнорируем (RFC 9000 §3.2)
					if(this->closed(frame.streamId)){
						// Устанавливаем флаг приёма ack-eliciting фрейма
						elicit = true;
						// Прекращаем обработку фрейма - воскрешать завершённый поток нельзя
						break;
					}
					// Получаем состояние потока (с неявным созданием)
					stream_data_t * stream = this->accept(frame.streamId, error);
					// Если идентификатор потока нарушает протокол
					if(stream == nullptr){
						// Ставим завершение соединения с кодом ошибки в очередь
						this->fail(error);
						// Выводим отрицательный результат
						return status_t::ERROR;
					}
					// Если финальный размер противоречит принятым данным (RFC 9000 §4.5)
					if((frame.finalSize < stream->rx.high) || (stream->rx.fin && (frame.finalSize != stream->rx.final))){
						// Ставим завершение соединения с ошибкой финального размера в очередь
						this->fail(error_t::FINAL_SIZE_ERROR);
						// Выводим отрицательный результат
						return status_t::ERROR;
					}
					// Если финальный размер превышает анонсированный лимит приёма потока
					if(frame.finalSize > stream->rx.max){
						// Ставим завершение соединения с ошибкой flow control в очередь
						this->fail(error_t::FLOW_CONTROL_ERROR);
						// Выводим отрицательный результат
						return status_t::ERROR;
					}
					// Если финальный размер превышает наибольшее принятое смещение
					if(frame.finalSize > stream->rx.high){
						// Учитываем прирост данных в flow control соединения
						this->_flow.rx.data += (frame.finalSize - stream->rx.high);
						// Обновляем наибольшее принятое смещение данных потока
						stream->rx.high = frame.finalSize;
						// Если данные превышают анонсированный лимит приёма соединения
						if(this->_flow.rx.data > this->_flow.rx.max){
							// Ставим завершение соединения с ошибкой flow control в очередь
							this->fail(error_t::FLOW_CONTROL_ERROR);
							// Выводим отрицательный результат
							return status_t::ERROR;
						}
					}
					// Если поток ещё не был сброшен удалённым эндпоинтом — отмечаем его для извещения приложения
					if(!stream->rx.reset)
						// Добавляем идентификатор потока в список сброшенных для извещения приложения
						this->_stream.reset.push_back(frame.streamId);
					// Устанавливаем флаг наличия финального размера потока
					stream->rx.fin = true;
					// Устанавливаем флаг аварийного завершения потока удалённым эндпоинтом
					stream->rx.reset = true;
					// Устанавливаем код ошибки приложения принятого фрейма RESET_STREAM
					stream->rx.resetCode = frame.code;
					// Устанавливаем финальный размер потока
					stream->rx.final = frame.finalSize;
					// Учитываем отброшенные данные как потреблённые в flow control соединения
					this->consume(* stream, frame.finalSize);
					// Отбрасываем несобранные фрагменты данных потока
					stream->rx.buffer.clear();
					// Отбрасываем собранные данные потока (RFC 9000 §3.2)
					stream->rx.ready.clear(this->_blockPool);
					// Учитываем завершение потока удалённого эндпоинта в лимите MAX_STREAMS
					this->credit(frame.streamId, * stream);
					// Обновляем готовность потока к выдаче данных приложению
					this->notify(frame.streamId, * stream);
				}
				// Устанавливаем флаг приёма ack-eliciting фрейма
				elicit = true;
			} break;
			// Фрейм запроса прекращения передачи STOP_SENDING
			case frame_t::STOP_SENDING: {
				// Разобранный фрейм запроса прекращения передачи
				frame::stop_sending_t frame;
				// Выполняем разбор фрейма STOP_SENDING
				status = frame::parser::stopSending(data + offset, size - offset, frame, consumed, error);
				// Если фрейм разобран успешно
				if(status == status_t::OK){
					// Если отправка данных в поток локальным эндпоинтом недопустима (RFC 9000 §19.5)
					if(!this->sendable(frame.streamId)){
						// Ставим завершение соединения с ошибкой состояния потока в очередь
						this->fail(error_t::STREAM_STATE_ERROR);
						// Выводим отрицательный результат
						return status_t::ERROR;
					}
					// Если поток уже закрыт и собран - фрейм является ретрансмиссией: подтверждаем и игнорируем (RFC 9000 §3.2)
					if(this->closed(frame.streamId)){
						// Устанавливаем флаг приёма ack-eliciting фрейма
						elicit = true;
						// Прекращаем обработку фрейма - воскрешать завершённый поток нельзя
						break;
					}
					// Получаем состояние потока (с неявным созданием)
					stream_data_t * stream = this->accept(frame.streamId, error);
					// Если идентификатор потока нарушает протокол
					if(stream == nullptr){
						// Ставим завершение соединения с кодом ошибки в очередь
						this->fail(error);
						// Выводим отрицательный результат
						return status_t::ERROR;
					}
					// Если аварийное завершение отправки ещё не выполнялось
					if(!stream->tx.reset && !stream->tx.resetSent){
						// Ставим отправку фрейма RESET_STREAM в очередь (RFC 9000 §3.5)
						stream->tx.reset = true;
						// Ставим поток в список ожидающих управляющих фреймов
						this->schedule(frame.streamId);
						// Устанавливаем код ошибки приложения фрейма RESET_STREAM
						stream->tx.resetCode = frame.code;
						// Отбрасываем неотправленные данные потока
						stream->tx.buffer.clear();
						/**
						 * Сбрасываем курсор упакованных данных буфера: завершённость отправки
						 * определяется совпадением курсора с размером буфера, и оставленный
						 * ненулевым курсор при опустошённом буфере не совпал бы с ним никогда -
						 * поток остался бы в списке потоков до конца соединения
						 */
						stream->tx.cursor = 0;
						// Сбрасываем флаг постановки завершения потока
						stream->tx.fin = false;
					}
				}
				// Устанавливаем флаг приёма ack-eliciting фрейма
				elicit = true;
			} break;
			// Фрейм данных потока приложения STREAM
			case frame_t::STREAM: {
				// Разобранный фрейм данных потока приложения
				frame::stream_t frame;
				// Выполняем разбор фрейма STREAM
				status = frame::parser::stream(data + offset, size - offset, frame, consumed, error);
				// Если фрейм разобран успешно
				if(status == status_t::OK){
					// Выполняем обработку принятого фрейма STREAM
					if(this->inputStream(frame) != status_t::OK)
						// Выводим отрицательный результат
						return status_t::ERROR;
				}
				// Устанавливаем флаг приёма ack-eliciting фрейма
				elicit = true;
			} break;
			// Фреймы с одним целочисленным полем
			case frame_t::MAX_DATA:
			case frame_t::MAX_STREAMS_BIDI:
			case frame_t::MAX_STREAMS_UNI:
			case frame_t::DATA_BLOCKED:
			case frame_t::STREAMS_BLOCKED_BIDI:
			case frame_t::STREAMS_BLOCKED_UNI:
			case frame_t::RETIRE_CONNECTION_ID: {
				// Значение целочисленного поля фрейма
				uint64_t value = 0;
				// Выполняем разбор фрейма
				status = frame::parser::single(data + offset, size - offset, type, value, consumed, error);
				// Если фрейм разобран успешно
				if(status == status_t::OK){
					/**
					 * Если фрейм лимита числа потоков разрешает идентификатор сверх
					 * кодируемого varint предела: открыть такой поток невозможно,
					 * и лимит сверх него является ошибкой кодирования
					 * (RFC 9000 §19.11/§19.14)
					 */
					if((value > MAX_STREAMS_LIMIT) &&
					   ((type == frame_t::MAX_STREAMS_BIDI) || (type == frame_t::MAX_STREAMS_UNI) ||
					    (type == frame_t::STREAMS_BLOCKED_BIDI) || (type == frame_t::STREAMS_BLOCKED_UNI))){
						// Ставим завершение соединения с ошибкой кодирования фрейма в очередь
						this->fail(error_t::FRAME_ENCODING_ERROR);
						// Выводим отрицательный результат
						return status_t::ERROR;
					}
					/**
					 * Определяем тип фрейма лимита
					 */
					switch(type){
						// Фрейм лимита данных соединения MAX_DATA (RFC 9000 §19.9)
						case frame_t::MAX_DATA:
							// Обновляем лимит отправки данных соединения (лимиты только растут)
							this->_flow.tx.max = ::max(this->_flow.tx.max, value);
						break;
						// Фрейм лимита двунаправленных потоков MAX_STREAMS (RFC 9000 §19.11)
						case frame_t::MAX_STREAMS_BIDI:
							// Обновляем лимит на локально открываемые двунаправленные потоки
							this->_limits.maxBidiRemote = ::max(this->_limits.maxBidiRemote, value);
						break;
						// Фрейм лимита однонаправленных потоков MAX_STREAMS (RFC 9000 §19.11)
						case frame_t::MAX_STREAMS_UNI:
							// Обновляем лимит на локально открываемые однонаправленные потоки
							this->_limits.maxUniRemote = ::max(this->_limits.maxUniRemote, value);
						break;
						// Фрейм вывода идентификатора соединения из обращения (RFC 9000 §19.16)
						case frame_t::RETIRE_CONNECTION_ID: {
							// Если порядковый номер не выдавался локальным эндпоинтом
							if(value >= this->_cids.routing.issuedSeq){
								// Ставим завершение соединения с нарушением протокола в очередь
								this->fail(error_t::PROTOCOL_VIOLATION);
								// Выводим отрицательный результат
								return status_t::ERROR;
							}
							// Если выведен идентификатор соединения хендшейка и он ещё не выводился
							if((value == 0) && !this->_cids.routing.retired){
								// Устанавливаем флаг вывода идентификатора хендшейка из обращения
								this->_cids.routing.retired = true;
								// Отмечаем идентификатор выведенным из обращения для маршрутизации
								this->_cids.routing.removed.push_back(this->_cids.identity.source);
							// Если выведен дополнительно выданный идентификатор
							} else if(value != 0) {
								// Выполняем поиск выведенного из обращения идентификатора
								auto j = this->_cids.routing.issued.find(value);
								// Если выведенный из обращения идентификатор найден
								if(j != this->_cids.routing.issued.end())
									// Отмечаем идентификатор выведенным из обращения для маршрутизации
									this->_cids.routing.removed.push_back(j->second.cid);
								// Удаляем идентификатор из списка выданных
								this->_cids.routing.issued.erase(value);
								/**
								 * Перебираем очередь отправки фреймов NEW_CONNECTION_ID
								 */
								for(auto i = this->_cids.routing.issueQueue.begin(); i != this->_cids.routing.issueQueue.end();){
									// Если порядковый номер выведен из обращения
									if(* i == value)
										// Удаляем порядковый номер из очереди отправки
										i = this->_cids.routing.issueQueue.erase(i);
									// Переходим к следующему порядковому номеру
									else ++i;
								}
							}
							// Выдаём замещающий идентификатор соединения (RFC 9000 §5.1.1)
							this->issue();
						} break;
						// Остальные фреймы информационные - лимиты обновляются локальной логикой
						default: break;
					}
				}
				// Устанавливаем флаг приёма ack-eliciting фрейма
				elicit = true;
			} break;
			// Фреймы с полями идентификатора потока и лимита
			case frame_t::MAX_STREAM_DATA:
			case frame_t::STREAM_DATA_BLOCKED: {
				// Значение лимита
				uint64_t value = 0;
				// Идентификатор потока
				uint64_t streamId = 0;
				// Выполняем разбор фрейма
				status = frame::parser::pair(data + offset, size - offset, type, streamId, value, consumed, error);
				// Если фрейм разобран успешно
				if(status == status_t::OK){
					/**
					 * Проверяем допустимость фрейма для направленности потока: лимит
					 * данных относится к направлению отправки, поэтому недопустим для
					 * потока, принимающего только на приём, а сообщение о блокировке -
					 * наоборот (RFC 9000 §19.10/§19.13)
					 */
					const bool allowed = ((type == frame_t::MAX_STREAM_DATA) ? this->sendable(streamId) : this->receivable(streamId));
					// Если фрейм недопустим для направленности потока
					if(!allowed){
						// Ставим завершение соединения с ошибкой состояния потока в очередь
						this->fail(error_t::STREAM_STATE_ERROR);
						// Выводим отрицательный результат
						return status_t::ERROR;
					}
					// Если поток уже закрыт и собран - фрейм является ретрансмиссией: подтверждаем и игнорируем (RFC 9000 §3.2)
					if(this->closed(streamId)){
						// Устанавливаем флаг приёма ack-eliciting фрейма
						elicit = true;
						// Прекращаем обработку фрейма - воскрешать завершённый поток нельзя
						break;
					}
					// Код ошибки транспорта состояния потока
					error_t reason = error_t::NO_ERROR;
					/**
					 * Получаем состояние потока с неявным созданием: фрейм для локально
					 * инициируемого, но ещё не открытого потока нарушает протокол
					 * и отвергается методом поиска (RFC 9000 §19.10)
					 */
					stream_data_t * stream = this->accept(streamId, reason);
					// Если идентификатор потока нарушает протокол
					if(stream == nullptr){
						// Ставим завершение соединения с кодом ошибки в очередь
						this->fail(reason);
						// Выводим отрицательный результат
						return status_t::ERROR;
					}
					// Если разобран фрейм лимита данных потока MAX_STREAM_DATA
					if(type == frame_t::MAX_STREAM_DATA){
						// Обновляем лимит отправки потока (лимиты только растут)
						stream->tx.max = ::max(stream->tx.max, value);
						// Если поднятый лимит разблокировал поток с данными - возвращаем его в набор к отправке
						if((stream->tx.buffer.size() > stream->tx.cursor) || (stream->tx.fin && !stream->tx.finSent))
							// Возвращаем поток в набор потоков с данными к отправке
							this->pending(streamId);
					}
				}
				// Устанавливаем флаг приёма ack-eliciting фрейма
				elicit = true;
			} break;
			// Фрейм анонса нового идентификатора соединения NEW_CONNECTION_ID
			case frame_t::NEW_CONNECTION_ID: {
				// Разобранный фрейм анонса идентификатора
				frame::new_connection_id_t frame;
				// Выполняем разбор фрейма NEW_CONNECTION_ID
				status = frame::parser::newConnectionId(data + offset, size - offset, frame, consumed, error);
				// Если фрейм разобран успешно
				if(status == status_t::OK){
					// Если анонсирован рост порядкового номера вывода из обращения
					if(frame.retirePriorTo > this->_cids.routing.retirePrior){
						// Обновляем порядковый номер вывода идентификаторов из обращения
						this->_cids.routing.retirePrior = frame.retirePriorTo;
						/**
						 * Перебираем список идентификаторов удалённого эндпоинта
						 */
						for(auto i = this->_cids.routing.remote.begin(); i != this->_cids.routing.remote.end();){
							// Если идентификатор выводится из обращения (RFC 9000 §5.1.2)
							if(i->seq < this->_cids.routing.retirePrior){
								// Ставим порядковый номер в очередь отправки фрейма RETIRE_CONNECTION_ID
								this->_cids.routing.retireQueue.push_back(i->seq);
								// Удаляем идентификатор из списка
								i = this->_cids.routing.remote.erase(i);
							// Переходим к следующему идентификатору
							} else ++i;
						}
						// Если очередь вывода превысила предел - удалённый эндпоинт злоупотребляет сменой идентификаторов (RFC 9000 §5.1.1)
						if(this->_cids.routing.retireQueue.size() > MAX_QUEUED_RETIRES){
							// Ставим завершение соединения с превышением лимита идентификаторов в очередь
							this->fail(error_t::CONNECTION_ID_LIMIT_ERROR);
							// Выводим отрицательный результат
							return status_t::ERROR;
						}
					}
					// Если порядковый номер идентификатора уже выведен из обращения
					if(frame.seq < this->_cids.routing.retirePrior){
						// Флаг наличия порядкового номера в очереди вывода из обращения
						bool queued = false;
						/**
						 * Перебираем очередь отправки фреймов RETIRE_CONNECTION_ID
						 */
						for(const uint64_t seq : this->_cids.routing.retireQueue){
							// Если порядковый номер уже поставлен в очередь
							if(seq == frame.seq){
								// Отмечаем наличие номера в очереди
								queued = true;
								// Прекращаем перебор
								break;
							}
						}
						/**
						 * Ставим порядковый номер в очередь лишь однажды: повторный анонс
						 * уже выведенного из обращения идентификатора вывода для того же
						 * номера не требует - он уже поставлен в очередь (RFC 9000 §5.1.1)
						 */
						if(!queued)
							// Ставим порядковый номер в очередь отправки фрейма RETIRE_CONNECTION_ID (RFC 9000 §19.15)
							this->_cids.routing.retireQueue.push_back(frame.seq);
						// Если очередь вывода превысила предел - удалённый эндпоинт злоупотребляет сменой идентификаторов (RFC 9000 §5.1.1)
						if(this->_cids.routing.retireQueue.size() > MAX_QUEUED_RETIRES){
							// Ставим завершение соединения с превышением лимита идентификаторов в очередь
							this->fail(error_t::CONNECTION_ID_LIMIT_ERROR);
							// Выводим отрицательный результат
							return status_t::ERROR;
						}
						// Устанавливаем флаг приёма ack-eliciting фрейма
						elicit = true;
						// Прекращаем обработку фрейма
						break;
					}
					// Флаг повторного анонса идентификатора
					bool known = false;
					/**
					 * Перебираем список идентификаторов удалённого эндпоинта
					 */
					for(auto & item : this->_cids.routing.remote){
						// Если порядковый номер уже анонсирован
						if(item.seq == frame.seq){
							// Если содержимое анонса отличается (RFC 9000 §19.15)
							if(!(item.cid == frame.cid)){
								// Ставим завершение соединения с нарушением протокола в очередь
								this->fail(error_t::PROTOCOL_VIOLATION);
								// Выводим отрицательный результат
								return status_t::ERROR;
							}
							// Устанавливаем флаг повторного анонса
							known = true;
							// Прекращаем перебор
							break;
						}
					}
					// Если идентификатор анонсирован впервые
					if(!known){
						// Формируем запись идентификатора удалённого эндпоинта
						remote_cid_t item;
						// Устанавливаем порядковый номер идентификатора
						item.seq = frame.seq;
						// Устанавливаем идентификатор соединения
						item.cid = frame.cid;
						// Копируем токен сброса без сохранения состояния
						::memcpy(item.resetToken, frame.resetToken, RESET_TOKEN_SIZE);
						// Устанавливаем флаг наличия токена сброса
						item.hasToken = true;
						// Добавляем идентификатор в список
						this->_cids.routing.remote.push_back(item);
						// Если превышен анонсированный лимит активных идентификаторов (RFC 9000 §5.1.1)
						if(this->_cids.routing.remote.size() > this->_transport.local.activeConnectionIdLimit){
							// Ставим завершение соединения с превышением лимита идентификаторов в очередь
							this->fail(error_t::CONNECTION_ID_LIMIT_ERROR);
							// Выводим отрицательный результат
							return status_t::ERROR;
						}
					}
					// Если текущий идентификатор выведен из обращения
					if(this->_cids.routing.sequence < this->_cids.routing.retirePrior){
						// Флаг выполненного переключения идентификатора
						bool switched = false;
						/**
						 * Перебираем список идентификаторов удалённого эндпоинта дважды:
						 * сперва в обход закреплённого за предпочтительным адресом, а затем
						 * и с ним. Продолжать пользоваться выведенным из обращения
						 * идентификатором нельзя, поэтому при отсутствии прочих берётся
						 * и закреплённый - переезд без идентификатора хуже неотправляемых
						 * пакетов не бывает (RFC 9000 §5.1.1/§5.1.2)
						 */
						for(uint8_t pass = 0; (pass < 2) && !switched; pass++){
							/**
							 * Перебираем список идентификаторов удалённого эндпоинта
							 */
							for(auto & item : this->_cids.routing.remote){
								// Если идентификатор ещё не использовался и допустим на текущем проходе
								if(!item.used && ((pass > 0) || !this->reserved(item.seq))){
									// Переключаем идентификатор соединения удалённого эндпоинта
									this->_cids.identity.destination = item.cid;
									// Обновляем порядковый номер текущего идентификатора
									this->_cids.routing.sequence = item.seq;
									// Устанавливаем флаг использования идентификатора
									item.used = true;
									// Устанавливаем флаг выполненного переключения
									switched = true;
									// Прекращаем перебор
									break;
								}
							}
						}
					}
				}
				// Устанавливаем флаг приёма ack-eliciting фрейма
				elicit = true;
			} break;
			// Фрейм проверки достижимости пути PATH_CHALLENGE
			case frame_t::PATH_CHALLENGE: {
				// Данные принятой проверки достижимости пути
				uint8_t buffer[PATH_DATA_SIZE];
				// Выполняем разбор фрейма PATH_CHALLENGE
				status = frame::parser::path(data + offset, size - offset, type, buffer, consumed, error);
				// Если фрейм разобран успешно
				if(status == status_t::OK){
					/**
					 * Если очередь ответов заполнена: ответы ретрансмиссии не подлежат
					 * (RFC 9000 §13.3), поэтому очередь ограничена сверху, а поток проверок
					 * сверх предела обслуживается вытеснением наиболее старой
					 */
					if(this->_path.responses.size() >= MAX_QUEUED_RESPONSES)
						// Отбрасываем данные наиболее старой принятой проверки
						this->_path.responses.pop_front();
					// Ставим данные принятой проверки в очередь ответов (RFC 9000 §8.2.2)
					this->_path.responses.emplace_back(reinterpret_cast <const char *> (buffer), PATH_DATA_SIZE);
				}
				// Устанавливаем флаг приёма ack-eliciting фрейма
				elicit = true;
			} break;
			// Фрейм ответа на проверку достижимости пути PATH_RESPONSE
			case frame_t::PATH_RESPONSE: {
				// Данные проверки пути
				uint8_t buffer[PATH_DATA_SIZE];
				// Выполняем разбор фрейма PATH_RESPONSE
				status = frame::parser::path(data + offset, size - offset, type, buffer, consumed, error);
				// Если фрейм разобран успешно и проверка пути выполняется
				if((status == status_t::OK) && this->_path.pending){
					/**
					 * Сверяем данные ответа с отправленными: ответ обязан содержать
					 * ровно те же данные, иначе он не подтверждает достижимость пути
					 * и является нарушением протокола (RFC 9000 §8.2.3)
					 */
					if(::memcmp(buffer, this->_path.probe, PATH_DATA_SIZE) != 0){
						// Ставим завершение соединения с нарушением протокола в очередь
						this->fail(error_t::PROTOCOL_VIOLATION);
						// Выводим отрицательный результат
						return status_t::ERROR;
					}
					// Сбрасываем флаг ожидания ответа на проверку пути
					this->_path.pending = false;
					// Сбрасываем дедлайн отказа от проверки достижимости пути
					this->_path.deadline = 0;
					/**
					 * Запоминаем адрес последним проверенным: на него возвращается соединение,
					 * если проверка следующего адреса не пройдёт (RFC 9000 §9.3.2)
					 */
					if(!this->_path.relocating)
						// Запоминаем адрес текущего пути последним проверенным
						this->_path.previous = this->_path.address;
					// Устанавливаем флаг подтверждённой достижимости пути
					this->_path.validated = true;
					/**
					 * Подтверждение достижимости пути снимает лимит анти-амплификации:
					 * адрес удалённого эндпоинта на этом пути проверен (RFC 9000 §9.3)
					 */
					this->_amplify.validated = true;
					/**
					 * Если подтверждена достижимость предпочтительного адреса: проверка
					 * пройдена, и переезд на него становится дозволенным (RFC 9000 §9.6.2)
					 */
					if(this->_path.relocating)
						// Выполняем завершение переезда на предпочтительный адрес
						this->settle();
					// Возобновляем поиск размера пути после подтверждения адреса (RFC 8899)
					this->discover();
				}
				// Устанавливаем флаг приёма ack-eliciting фрейма
				elicit = true;
			} break;
			// Фреймы завершения соединения CONNECTION_CLOSE
			case frame_t::CONNECTION_CLOSE:
			case frame_t::CONNECTION_CLOSE_APP: {
				// Разобранный фрейм завершения соединения
				frame::connection_close_t frame;
				// Выполняем разбор фрейма CONNECTION_CLOSE
				status = frame::parser::connectionClose(data + offset, size - offset, frame, consumed, error);
				// Если фрейм разобран успешно
				if(status == status_t::OK){
					// Если удалённый эндпоинт сообщил об ошибке приложения
					if(frame.app)
						// Устанавливаем код ошибки приложения
						this->_core.error = error_t::APPLICATION_ERROR;
					// Если удалённый эндпоинт сообщил об ошибке транспорта
					else this->_core.error = static_cast <error_t> (frame.code);
					// Устанавливаем состояние завершения соединения удалённым эндпоинтом
					this->_core.state = state_t::DRAINING;
					/**
					 * Прекращаем разбор нагрузки: остаток фреймов относится к соединению,
					 * которое удалённый эндпоинт уже завершил, а ошибка разбора в этом
					 * остатке поставила бы в очередь собственное завершение - отправлять
					 * его в состоянии завершения удалённым узлом запрещено (RFC 9000 §10.2.2)
					 */
					return status_t::OK;
				}
			} break;
			// Фрейм подтверждения завершения хендшейка HANDSHAKE_DONE
			case frame_t::HANDSHAKE_DONE: {
				// Выполняем разбор фрейма HANDSHAKE_DONE
				status = frame::parser::handshakeDone(data + offset, size - offset, consumed, error);
				// Если фрейм разобран успешно
				if(status == status_t::OK){
					// Если фрейм прислал клиент (RFC 9000 §19.20)
					if(this->_core.endpoint == endpoint_t::SERVER){
						// Ставим завершение соединения с нарушением протокола в очередь
						this->fail(error_t::PROTOCOL_VIOLATION);
						// Выводим отрицательный результат
						return status_t::ERROR;
					}
					// Устанавливаем флаг подтверждения хендшейка (RFC 9001 §4.1.2)
					this->_core.flags |= flags::CONFIRMED;
					// Начинаем поиск размера пути зондированием (RFC 8899)
					this->discover();
					// Сбрасываем ключи уровня Handshake (RFC 9001 §4.9.2)
					this->discard(level_t::HANDSHAKE);
				}
				// Устанавливаем флаг приёма ack-eliciting фрейма
				elicit = true;
			} break;
			// Неизвестный тип фрейма
			default: {
				// Ставим завершение соединения с ошибкой кодирования фрейма в очередь
				this->fail(error_t::FRAME_ENCODING_ERROR);
				// Выводим отрицательный результат
				return status_t::ERROR;
			}
		}
		// Если разбор фрейма завершился ошибкой
		if(status != status_t::OK){
			// Ставим завершение соединения с кодом ошибки разбора в очередь
			this->fail(error);
			// Выводим отрицательный результат
			return status_t::ERROR;
		}
		// Переходим к следующему фрейму
		offset += consumed;
	}
	// Если принят ack-eliciting фрейм
	if(elicit)
		/**
		 * Устанавливаем флаг необходимости отправки подтверждения. Время приёма для
		 * расчёта задержки подтверждения фиксирует record() по приёму наибольшего
		 * подтверждаемого пакета, а не первого ack-eliciting в цикле (RFC 9000 §13.2.5)
		 */
		this->_spaces[static_cast <size_t> (this->space(level))].ackElicited = true;
	// Выводим положительный результат
	return status_t::OK;
}
/**
 * @brief Метод сборки нагрузки очередного пакета уровня шифрования
 *
 * @param level   уровень шифрования пакета
 * @param budget  доступно октетов в датаграмме для нагрузки
 * @param output  собранная нагрузка пакета (фреймы)
 * @param meta    учётная запись пакета для восстановления потерь
 * @param elicit  флаг наличия ack-eliciting фреймов в нагрузке
 * @param limited флаг исчерпанного окна перегрузки (только подтверждения)
 * @return        результат сборки (true - нагрузка не пустая)
 *
 */
bool awh::proto::quic::Connection::payload(const level_t level, const size_t budget, string & output, sent_t & meta, bool & elicit, const bool limited) noexcept {
	// Получаем состояние пространства номеров пакетов
	auto & item = this->_spaces[static_cast <size_t> (this->space(level))];
	/**
	 * Если требуется отправка подтверждения, есть принятые пакеты и бюджета хватает
	 * хотя бы на фрейм с одним диапазоном. Уровень ранних данных подтверждений
	 * не несёт: они относятся к состоянию, согласуемому хендшейком (RFC 9000 §12.4)
	 */
	if((level != level_t::EARLY_DATA) && item.ackElicited && !item.ranges.empty()){
		// Задержка подтверждения в миллисекундах
		const uint64_t delay = ((this->_times.now > item.ackTime) ? (this->_times.now - item.ackTime) : 0);
		// Задержка подтверждения в единицах ack_delay_exponent (RFC 9000 §13.2.5)
		const uint64_t encoded = ((this->space(level) == space_t::APPLICATION) ? ((delay * 1000) >> this->_transport.local.ackDelayExponent) : (delay * 1000));
		// Признак возврата счётчиков ECN в составе фрейма ACK_ECN
		const bool ecn = ((item.ect0 > 0) || (item.ect1 > 0) || (item.ce > 0));
		// Размер заголовка ACK с одним диапазоном в октетах (RFC 9000 §19.3)
		size_t size = (1 + varint::size(item.ranges.front().high) + varint::size(encoded) + varint::size(0) + varint::size(item.ranges.front().high - item.ranges.front().low));
		/**
		 * Счётчики ECN входят в тот же бюджет: без их учёта фрейм ACK_ECN с крупными
		 * значениями мог бы выйти за предел датаграммы и погубить её целиком
		 */
		if(ecn)
			// Добавляем размер трёх счётчиков ECN
			size += (varint::size(item.ect0) + varint::size(item.ect1) + varint::size(item.ce));
		// Если бюджета хватает хотя бы на первый диапазон
		if(budget >= size){
			// Количество диапазонов, помещающихся в бюджет (первый уже учтён)
			size_t count = 1;
			/**
			 * Перебираем дополнительные диапазоны, прибавляя точный размер кодирования
			 * разрыва, длины и возможного роста поля числа диапазонов (RFC 9000 §19.3)
			 */
			while(count < item.ranges.size()){
				// Разрыв между предыдущим и очередным диапазонами
				const uint64_t gap = (item.ranges[count - 1].low - item.ranges[count].high - 2);
				// Длина очередного диапазона
				const uint64_t length = (item.ranges[count].high - item.ranges[count].low);
				// Прирост размера фрейма от очередного диапазона
				const size_t extra = (varint::size(gap) + varint::size(length) + (varint::size(count) - varint::size(count - 1)));
				// Если очередной диапазон не помещается в бюджет - прекращаем набор
				if((size + extra) > budget)
					// Прекращаем перебор диапазонов
					break;
				// Учитываем размер размещённого диапазона
				size += extra;
				// Считаем размещённый диапазон
				count++;
			}
			// Формируем фрейм подтверждения приёма пакетов
			frame::ack_t frame;
			// Устанавливаем задержку подтверждения
			frame.delay = encoded;
			// Копируем диапазоны, помещающиеся в бюджет датаграммы
			frame.ranges.assign(item.ranges.begin(), item.ranges.begin() + static_cast <ptrdiff_t> (count));
			/**
			 * Если в пространстве принимались маркированные пакеты, возвращаем счётчики
			 * маркировок эхом: пир судит по их приросту о перегрузке пути (RFC 9000 §13.4.1)
			 */
			if((frame.hasEcn = ecn)){
				// Устанавливаем счётчик принятых пакетов с маркировкой CE
				frame.ce = item.ce;
				// Устанавливаем счётчик принятых пакетов с маркировкой ECT(0)
				frame.ect0 = item.ect0;
				// Устанавливаем счётчик принятых пакетов с маркировкой ECT(1)
				frame.ect1 = item.ect1;
			}
			// Собираем фрейм ACK
			frame::serialize::ack(output, frame);
			// Сбрасываем флаг необходимости отправки подтверждения
			item.ackElicited = false;
			// Сбрасываем флаг необходимости немедленного подтверждения
			item.ackImmediate = false;
		}
	}
	// Если окно перегрузки исчерпано - отправляются только подтверждения (RFC 9002 §7)
	if(limited){
		// Если нагрузка меньше минимума для выборки защиты заголовка
		if(!output.empty() && (output.size() < MIN_PAYLOAD_SIZE))
			// Дополняем нагрузку фреймами PADDING
			frame::serialize::padding(output, MIN_PAYLOAD_SIZE - output.size());
		// Выводим результат сборки
		return !output.empty();
	}
	/**
	 *  Пока есть CRYPTO-данные для ретрансмиссии и в датаграмме осталось место.
	 *  Данные хендшейка на уровне ранних данных недопустимы (RFC 9000 §12.4)
	 */
	while((level != level_t::EARLY_DATA) && !item.rtxQueue.empty() && (budget > (output.size() + CRYPTO_OVERHEAD))){
		// Получаем первый блок данных очереди ретрансмиссии
		auto & front = item.rtxQueue.front();
		// Вычисляем доступный размер данных CRYPTO-фрейма
		const size_t chunk = ::min(front.second.size(), budget - output.size() - CRYPTO_OVERHEAD);
		// Выполняем сборку фрейма CRYPTO с исходным смещением
		frame::serialize::crypto(output, front.first, string_view(front.second.data(), chunk));
		// Запоминаем отправленные CRYPTO-данные в учётной записи пакета
		meta.crypto.emplace_back(front.first, front.second.substr(0, chunk));
		// Устанавливаем флаг наличия ack-eliciting фреймов
		elicit = true;
		// Если блок данных упакован полностью
		if(chunk == front.second.size())
			// Удаляем блок данных из очереди ретрансмиссии
			item.rtxQueue.erase(item.rtxQueue.begin());
		// Если блок данных упакован частично
		else {
			// Продвигаем смещение оставшихся данных блока
			front.first += chunk;
			// Удаляем упакованные данные из блока
			front.second.erase(0, chunk);
		}
	}
	// Если есть исходящие CRYPTO-данные и в датаграмме осталось место
	if((level != level_t::EARLY_DATA) && !item.tx.buffer.empty() && (budget > (output.size() + CRYPTO_OVERHEAD))){
		// Вычисляем доступный размер данных CRYPTO-фрейма
		const size_t chunk = ::min(item.tx.buffer.size(), budget - output.size() - CRYPTO_OVERHEAD);
		// Выполняем сборку фрейма CRYPTO
		frame::serialize::crypto(output, item.tx.offset, string_view(item.tx.buffer.data(), chunk));
		// Запоминаем отправленные CRYPTO-данные в учётной записи пакета
		meta.crypto.emplace_back(item.tx.offset, item.tx.buffer.substr(0, chunk));
		// Устанавливаем флаг наличия ack-eliciting фреймов
		elicit = true;
		// Продвигаем смещение потока криптографического хендшейка
		item.tx.offset += chunk;
		// Удаляем упакованные данные из буфера
		item.tx.buffer.erase(0, chunk);
	}
	/**
	 * Если собирается нагрузка уровня приложения либо ранних данных: ранние данные
	 * несут те же фреймы прикладного уровня, кроме относящихся к состоянию,
	 * которое согласуется хендшейком (RFC 9000 §12.4 таблица 3)
	 */
	if((level == level_t::APPLICATION) || (level == level_t::EARLY_DATA)){
		// Если требуется отправка фрейма HANDSHAKE_DONE (только сервер, только уровень приложения)
		if((level == level_t::APPLICATION) && (this->_core.flags & flags::HANDSHAKE_DONE) && (budget > (output.size() + CONTROL_OVERHEAD))){
			// Выполняем сборку фрейма HANDSHAKE_DONE
			frame::serialize::handshakeDone(output);
			// Запоминаем фрейм HANDSHAKE_DONE в учётной записи пакета
			meta.handshakeDone = true;
			// Устанавливаем флаг наличия ack-eliciting фреймов
			elicit = true;
			// Сбрасываем флаг необходимости отправки фрейма HANDSHAKE_DONE
			this->_core.flags &= ~flags::HANDSHAKE_DONE;
		}
		/**
		 * Если требуется отправка токена проверки адреса для будущих соединений:
		 * фрейм допустим только на уровне приложения - он относится к состоянию,
		 * согласуемому хендшейком (RFC 9000 §12.4)
		 */
		if((level == level_t::APPLICATION) && this->_token.queued && (budget > (output.size() + CONTROL_OVERHEAD + this->_token.address.size()))){
			// Выполняем сборку фрейма NEW_TOKEN (RFC 9000 §19.7)
			frame::serialize::newToken(output, this->_token.address);
			// Запоминаем управляющий фрейм в учётной записи пакета
			meta.control.emplace_back(frame_t::NEW_TOKEN, 0);
			// Устанавливаем флаг наличия ack-eliciting фреймов
			elicit = true;
			// Сбрасываем флаг необходимости отправки фрейма NEW_TOKEN
			this->_token.queued = false;
		}
		/**
		 * Если требуется отправка фрейма PATH_CHALLENGE: проверка предпочтительного
		 * адреса сюда не попадает - она уходит отдельной датаграммой на сам
		 * предпочтительный адрес, а не по текущему пути (RFC 9000 §9.6.2)
		 */
		if(this->_path.queued && !this->_path.relocating && (budget > (output.size() + CONTROL_OVERHEAD))){
			// Выполняем сборку фрейма PATH_CHALLENGE (RFC 9000 §19.17)
			frame::serialize::path(output, frame_t::PATH_CHALLENGE, this->_path.probe);
			// Запоминаем управляющий фрейм в учётной записи пакета
			meta.control.emplace_back(frame_t::PATH_CHALLENGE, 0);
			// Устанавливаем флаг наличия ack-eliciting фреймов
			elicit = true;
			// Сбрасываем флаг необходимости отправки фрейма PATH_CHALLENGE
			this->_path.queued = false;
		}
		/**
		 * Пока есть принятые проверки пути и в пакете осталось место: на каждую
		 * принятую проверку отправляется свой ответ с её данными. Ответы допустимы
		 * только на уровне приложения и ретрансмиссии не подлежат - при потере
		 * удалённый эндпоинт присылает новую проверку (RFC 9000 §8.2.2/§13.3)
		 */
		while((level == level_t::APPLICATION) && !this->_path.responses.empty() && (budget > (output.size() + CONTROL_OVERHEAD))){
			// Выполняем сборку фрейма PATH_RESPONSE с данными принятой проверки
			frame::serialize::path(output, frame_t::PATH_RESPONSE, reinterpret_cast <const uint8_t *> (this->_path.responses.front().data()));
			// Запоминаем управляющий фрейм в учётной записи пакета
			meta.control.emplace_back(frame_t::PATH_RESPONSE, 0);
			// Устанавливаем флаг наличия ack-eliciting фреймов
			elicit = true;
			// Удаляем обслуженную проверку из очереди ответов
			this->_path.responses.pop_front();
		}
		// Если требуется отправка обновлённого лимита данных соединения MAX_DATA
		if(this->_flow.rx.queued && (budget > (output.size() + CONTROL_OVERHEAD))){
			// Выполняем сборку фрейма MAX_DATA (RFC 9000 §19.9)
			frame::serialize::single(output, frame_t::MAX_DATA, this->_flow.rx.max);
			// Запоминаем управляющий фрейм в учётной записи пакета
			meta.control.emplace_back(frame_t::MAX_DATA, 0);
			// Устанавливаем флаг наличия ack-eliciting фреймов
			elicit = true;
			// Сбрасываем флаг необходимости отправки обновлённого лимита
			this->_flow.rx.queued = false;
		}
		// Если требуется отправка обновлённого лимита двунаправленных потоков MAX_STREAMS
		if(this->_limits.bidiQueued && (budget > (output.size() + CONTROL_OVERHEAD))){
			// Выполняем сборку фрейма MAX_STREAMS (RFC 9000 §19.11)
			frame::serialize::single(output, frame_t::MAX_STREAMS_BIDI, this->_limits.maxBidiLocal);
			// Запоминаем управляющий фрейм в учётной записи пакета
			meta.control.emplace_back(frame_t::MAX_STREAMS_BIDI, 0);
			// Устанавливаем флаг наличия ack-eliciting фреймов
			elicit = true;
			// Сбрасываем флаг необходимости отправки обновлённого лимита
			this->_limits.bidiQueued = false;
		}
		// Если требуется отправка обновлённого лимита однонаправленных потоков MAX_STREAMS
		if(this->_limits.uniQueued && (budget > (output.size() + CONTROL_OVERHEAD))){
			// Выполняем сборку фрейма MAX_STREAMS (RFC 9000 §19.11)
			frame::serialize::single(output, frame_t::MAX_STREAMS_UNI, this->_limits.maxUniLocal);
			// Запоминаем управляющий фрейм в учётной записи пакета
			meta.control.emplace_back(frame_t::MAX_STREAMS_UNI, 0);
			// Устанавливаем флаг наличия ack-eliciting фреймов
			elicit = true;
			// Сбрасываем флаг необходимости отправки обновлённого лимита
			this->_limits.uniQueued = false;
		}
		// Если открытие двунаправленных потоков заблокировано лимитом удалённого эндпоинта
		if(this->_limits.bidiBlocked && (budget > (output.size() + CONTROL_OVERHEAD))){
			// Если лимит с момента блокировки поднят - блокировки больше нет
			if(this->_limits.openedBidi < this->_limits.maxBidiRemote)
				// Снимаем флаг без отправки: позднее исчерпание нового лимита переармируется в open()
				this->_limits.bidiBlocked = false;
			// Если открытие всё ещё упирается в текущий лимит удалённого эндпоинта
			else {
				// Выполняем сборку фрейма STREAMS_BLOCKED (RFC 9000 §19.14)
				frame::serialize::single(output, frame_t::STREAMS_BLOCKED_BIDI, this->_limits.maxBidiRemote);
				// Запоминаем управляющий фрейм в учётной записи пакета
				meta.control.emplace_back(frame_t::STREAMS_BLOCKED_BIDI, 0);
				// Устанавливаем флаг наличия ack-eliciting фреймов
				elicit = true;
				// Сбрасываем флаг необходимости отправки блокировки
				this->_limits.bidiBlocked = false;
				// Запоминаем лимит, при котором блокировка сигнализирована
				this->_limits.bidiBlockedAt = this->_limits.maxBidiRemote;
			}
		}
		// Если открытие однонаправленных потоков заблокировано лимитом удалённого эндпоинта
		if(this->_limits.uniBlocked && (budget > (output.size() + CONTROL_OVERHEAD))){
			// Если лимит с момента блокировки поднят - блокировки больше нет
			if(this->_limits.openedUni < this->_limits.maxUniRemote)
				// Снимаем флаг без отправки: позднее исчерпание нового лимита переармируется в open()
				this->_limits.uniBlocked = false;
			// Если открытие всё ещё упирается в текущий лимит удалённого эндпоинта
			else {
				// Выполняем сборку фрейма STREAMS_BLOCKED (RFC 9000 §19.14)
				frame::serialize::single(output, frame_t::STREAMS_BLOCKED_UNI, this->_limits.maxUniRemote);
				// Запоминаем управляющий фрейм в учётной записи пакета
				meta.control.emplace_back(frame_t::STREAMS_BLOCKED_UNI, 0);
				// Устанавливаем флаг наличия ack-eliciting фреймов
				elicit = true;
				// Сбрасываем флаг необходимости отправки блокировки
				this->_limits.uniBlocked = false;
				// Запоминаем лимит, при котором блокировка сигнализирована
				this->_limits.uniBlockedAt = this->_limits.maxUniRemote;
			}
		}
		// Если отправка данных соединения заблокирована лимитом удалённого эндпоинта
		if(this->_flow.tx.blocked && (budget > (output.size() + CONTROL_OVERHEAD))){
			// Если лимит данных соединения с момента блокировки поднят - блокировки больше нет
			if(this->_flow.tx.data < this->_flow.tx.max)
				// Снимаем флаг без отправки: позднее исчерпание нового лимита переармируется
				this->_flow.tx.blocked = false;
			// Если отправка всё ещё упирается в текущий лимит данных соединения
			else {
				// Выполняем сборку фрейма DATA_BLOCKED (RFC 9000 §19.12)
				frame::serialize::single(output, frame_t::DATA_BLOCKED, this->_flow.tx.max);
				// Запоминаем управляющий фрейм в учётной записи пакета
				meta.control.emplace_back(frame_t::DATA_BLOCKED, 0);
				// Устанавливаем флаг наличия ack-eliciting фреймов
				elicit = true;
				// Сбрасываем флаг заблокированной отправки данных соединения
				this->_flow.tx.blocked = false;
				// Запоминаем лимит, о блокировке которым уведомлён удалённый эндпоинт
				this->_flow.tx.blockedAt = this->_flow.tx.max;
			}
		}
		/**
		 * Пока есть анонсы новых идентификаторов соединения и в датаграмме осталось место
		 */
		while(!this->_cids.routing.issueQueue.empty() && (budget > (output.size() + NEW_CID_OVERHEAD))){
			// Получаем порядковый номер первого анонса очереди
			const uint64_t seq = this->_cids.routing.issueQueue.front();
			// Ищем выданный идентификатор по порядковому номеру
			auto i = this->_cids.routing.issued.find(seq);
			// Если идентификатор ещё выдан (не выведен из обращения)
			if(i != this->_cids.routing.issued.end()){
				// Выполняем сборку фрейма NEW_CONNECTION_ID (RFC 9000 §19.15)
				frame::serialize::newConnectionId(output, i->second);
				// Запоминаем управляющий фрейм в учётной записи пакета
				meta.control.emplace_back(frame_t::NEW_CONNECTION_ID, seq);
				// Устанавливаем флаг наличия ack-eliciting фреймов
				elicit = true;
			}
			// Удаляем порядковый номер из очереди отправки
			this->_cids.routing.issueQueue.erase(this->_cids.routing.issueQueue.begin());
		}
		/**
		 * Пока есть выводимые из обращения идентификаторы и в датаграмме осталось место
		 */
		while(!this->_cids.routing.retireQueue.empty() && (budget > (output.size() + CONTROL_OVERHEAD))){
			// Получаем порядковый номер первого вывода очереди
			const uint64_t seq = this->_cids.routing.retireQueue.front();
			// Выполняем сборку фрейма RETIRE_CONNECTION_ID (RFC 9000 §19.16)
			frame::serialize::single(output, frame_t::RETIRE_CONNECTION_ID, seq);
			// Запоминаем управляющий фрейм в учётной записи пакета
			meta.control.emplace_back(frame_t::RETIRE_CONNECTION_ID, seq);
			// Устанавливаем флаг наличия ack-eliciting фреймов
			elicit = true;
			// Удаляем порядковый номер из очереди отправки
			this->_cids.routing.retireQueue.pop_front();
		}
		/**
		 * Перебираем список потоков приложения (управляющие фреймы потоков)
		 */
		size_t position = 0;
		/**
		 * Перебираем список потоков с ожидающими управляющими фреймами вместо всего
		 * списка потоков: у отправителя данных он пуст, а обход всего списка на каждый
		 * пакет давал бы стоимость, растущую с числом потоков. Устаревшие и обслуженные
		 * записи отсеиваются по месту, как и в списке готовых к выдаче потоков
		 */
		for(size_t index = 0; index < this->_stream.control.size(); index++){
			// Идентификатор потока с ожидающими управляющими фреймами
			const uint64_t sid = this->_stream.control[index];
			// Ищем поток по идентификатору
			auto entry = this->_stream.list.find(sid);
			// Если поток удалён - устаревшая запись не сохраняется
			if(entry == this->_stream.list.end())
				continue;
			// Получаем состояние потока
			auto & stream = entry->second;
			// Пока в датаграмме есть место на управляющий фрейм потока
			if(budget > (output.size() + STREAM_OVERHEAD)){
				// Если флаг необходимости отправки обновлённого лимита установлен
				if(stream.rx.maxQueued){
					// Выполняем сборку фрейма MAX_STREAM_DATA (RFC 9000 §19.10)
					frame::serialize::pair(output, frame_t::MAX_STREAM_DATA, sid, stream.rx.max);
					// Запоминаем управляющий фрейм в учётной записи пакета
					meta.control.emplace_back(frame_t::MAX_STREAM_DATA, sid);
					// Устанавливаем флаг наличия ack-eliciting фреймов
					elicit = true;
					// Сбрасываем флаг необходимости отправки обновлённого лимита
					stream.rx.maxQueued = false;
				}
				// Если требуется отправка фрейма RESET_STREAM
				if(stream.tx.reset && (budget > (output.size() + CONTROL_OVERHEAD))){
					// Выполняем сборку фрейма RESET_STREAM с финальным размером отправленных данных (RFC 9000 §19.4)
					frame::serialize::resetStream(output, sid, stream.tx.resetCode, stream.tx.offset);
					// Запоминаем управляющий фрейм в учётной записи пакета
					meta.control.emplace_back(frame_t::RESET_STREAM, sid);
					// Устанавливаем флаг наличия ack-eliciting фреймов
					elicit = true;
					// Сбрасываем флаг необходимости отправки фрейма RESET_STREAM
					stream.tx.reset = false;
					// Устанавливаем флаг выполненной отправки фрейма RESET_STREAM
					stream.tx.resetSent = true;
				}
				// Если требуется отправка фрейма STOP_SENDING
				if(stream.stopQueued && (budget > (output.size() + CONTROL_OVERHEAD))){
					// Выполняем сборку фрейма STOP_SENDING (RFC 9000 §19.5)
					frame::serialize::stopSending(output, sid, stream.stopCode);
					// Запоминаем управляющий фрейм в учётной записи пакета
					meta.control.emplace_back(frame_t::STOP_SENDING, sid);
					// Устанавливаем флаг наличия ack-eliciting фреймов
					elicit = true;
					// Устанавливаем флаг выполненной отправки фрейма STOP_SENDING
					stream.stopSent = true;
					// Сбрасываем флаг необходимости отправки фрейма STOP_SENDING
					stream.stopQueued = false;
				}
				// Если отправка данных потока заблокирована лимитом удалённого эндпоинта
				if(stream.tx.blocked && (budget > (output.size() + CONTROL_OVERHEAD))){
					// Если лимит данных потока с момента блокировки поднят - блокировки больше нет
					if(stream.tx.offset < stream.tx.max)
						// Снимаем флаг без отправки: позднее исчерпание нового лимита переармируется
						stream.tx.blocked = false;
					// Если отправка всё ещё упирается в текущий лимит данных потока
					else {
						// Выполняем сборку фрейма STREAM_DATA_BLOCKED (RFC 9000 §19.13)
						frame::serialize::pair(output, frame_t::STREAM_DATA_BLOCKED, sid, stream.tx.max);
						// Запоминаем управляющий фрейм в учётной записи пакета
						meta.control.emplace_back(frame_t::STREAM_DATA_BLOCKED, sid);
						// Устанавливаем флаг наличия ack-eliciting фреймов
						elicit = true;
						// Сбрасываем флаг заблокированной отправки данных потока
						stream.tx.blocked = false;
						// Запоминаем лимит, о блокировке которым уведомлён удалённый эндпоинт
						stream.tx.blockedAt = stream.tx.max;
					}
				}
			}
			// Сохраняем поток в списке, пока за ним есть неотправленные управляющие фреймы
			if(stream.rx.maxQueued || stream.tx.reset || stream.stopQueued || stream.tx.blocked)
				this->_stream.control[position++] = sid;
			// Иначе снимаем отметку присутствия потока в списке
			else stream.controlPending = false;
		}
		// Удаляем устаревшие и обслуженные записи из списка ожидающих
		this->_stream.control.resize(position);
		/**
		 * Пока есть исходящие датаграммы приложения и в датаграмме осталось место.
		 * Датаграммы отправляются вперёд данных потоков: доставка их ненадёжна,
		 * повторной отправки не будет, а задержка для них обычно и есть смысл
		 * их применения (RFC 9221 §5.2)
		 */
		while(!this->_dgram.tx.empty()){
			// Получаем первую датаграмму очереди отправки
			const string & front = this->_dgram.tx.front();
			/**
			 * Если датаграмма превышает предельный размер пути и не поместится ни в
			 * один пакет (например, после понижения размера пути детекцией чёрной
			 * дыры уже после постановки её в очередь): она блокировала бы голову
			 * очереди навсегда. Датаграммы ненадёжны и ретрансмиссии не подлежат,
			 * поэтому непроходящая датаграмма отбрасывается (RFC 9221 §5.2)
			 */
			if(front.size() > this->datagrams()){
				// Удаляем непомещающуюся датаграмму из очереди
				this->_dgram.tx.pop_front();
				// Продолжаем обработку очереди
				continue;
			}
			// Если датаграмма целиком не помещается в оставшееся место
			if(budget <= (output.size() + DATAGRAM_OVERHEAD + front.size()))
				// Прекращаем упаковку датаграмм - остаток уйдёт следующим пакетом
				break;
			// Выполняем сборку фрейма DATAGRAM (RFC 9221 §4)
			frame::serialize::datagram(output, front);
			// Устанавливаем флаг наличия ack-eliciting фреймов
			elicit = true;
			// Удаляем отправленную датаграмму из очереди
			this->_dgram.tx.pop_front();
		}
		/**
		 * Пока есть блоки данных потоков для ретрансмиссии и в датаграмме осталось место
		 */
		while(!this->_stream.retransmit.empty() && (budget > (output.size() + STREAM_OVERHEAD))){
			// Получаем первый блок данных очереди ретрансмиссии
			auto & front = this->_stream.retransmit.front();
			// Ищем поток по идентификатору
			auto i = this->_stream.list.find(front.sid);
			// Если поток сброшен - ретрансмиссия данных не требуется (RFC 9000 §3.1)
			if((i == this->_stream.list.end()) || i->second.tx.reset || i->second.tx.resetSent){
				// Удаляем блок данных из очереди ретрансмиссии
				this->_stream.retransmit.erase(this->_stream.retransmit.begin());
				// Продолжаем обработку очереди
				continue;
			}
			// Вычисляем доступный размер данных фрейма STREAM
			const size_t chunk = ::min(front.data.size(), budget - output.size() - STREAM_OVERHEAD);
			// Определяем флаг завершения потока для фрагмента
			const bool fin = (front.fin && (chunk == front.data.size()));
			// Выполняем сборку фрейма STREAM с исходным смещением
			frame::serialize::stream(output, front.sid, front.offset, string_view(front.data.data(), chunk), fin);
			// Формируем блок данных для учётной записи пакета
			chunk_t sent;
			// Устанавливаем флаг завершения потока
			sent.fin = fin;
			// Устанавливаем длину отправленного блока
			sent.size = chunk;
			// Устанавливаем идентификатор потока
			sent.sid = front.sid;
			// Устанавливаем смещение данных в потоке
			sent.offset = front.offset;
			/**
			 * Данные блока ретрансмиссии сохраняются: их источник в очереди ретрансмиссии
			 * вырезается по мере упаковки, поэтому перечитать их из буфера потока нельзя
			 */
			sent.data = front.data.substr(0, chunk);
			// Запоминаем отправленный блок данных в учётной записи пакета
			meta.stream.push(::move(sent));
			// Устанавливаем флаг наличия ack-eliciting фреймов
			elicit = true;
			// Если блок данных упакован полностью
			if(chunk == front.data.size())
				// Удаляем блок данных из очереди ретрансмиссии
				this->_stream.retransmit.erase(this->_stream.retransmit.begin());
			// Если блок данных упакован частично
			else {
				// Продвигаем смещение оставшихся данных блока
				front.offset += chunk;
				// Удаляем упакованные данные из блока
				front.data.erase(0, chunk);
				// Прекращаем обработку очереди - датаграмма заполнена
				break;
			}
		}
		/**
		 * Перебираем список потоков приложения кругом начиная с курсора: обход всегда
		 * с начала списка отдавал бы датаграмму потокам с наименьшими идентификаторами,
		 * а остальные простаивали бы неограниченно долго
		 */
		for(size_t rounds = this->_stream.writable.size(); (rounds > 0) && !this->_stream.writable.empty(); rounds--){
			// Если в датаграмме не осталось места на фрейм STREAM
			if(budget <= (output.size() + STREAM_OVERHEAD))
				// Прекращаем упаковку данных потоков
				break;
			// Ищем первый поток с данными начиная с позиции курсора
			auto wit = lower_bound(this->_stream.writable.begin(), this->_stream.writable.end(), this->_stream.cursor);
			// Если потоки от позиции курсора закончились
			if(wit == this->_stream.writable.end())
				// Продолжаем обход с начала набора
				wit = this->_stream.writable.begin();
			// Идентификатор обслуживаемого потока
			const uint64_t sid = (* wit);
			// Продвигаем курсор на следующий поток обхода
			this->_stream.cursor = (sid + 1);
			// Ищем состояние потока
			auto position = this->_stream.list.find(sid);
			// Если поток удалён - устаревшая запись из набора отсеивается
			if(position == this->_stream.list.end()){
				// Удаляем устаревший идентификатор из набора потоков с данными
				this->_stream.writable.erase(wit);
				// Переходим к следующему потоку
				continue;
			}
			// Получаем состояние потока
			auto & stream = position->second;
			// Если отправка потока аварийно завершена - поток из набора отсеивается
			if(stream.tx.reset || stream.tx.resetSent){
				// Удаляем поток из набора потоков с данными
				this->_stream.writable.erase(wit);
				// Переходим к следующему потоку
				continue;
			}
			/**
			 * Если поток питается pull-источником и ещё не завершён - дозаполняем буфер
			 * отправки данными источника до верхней водяной метки. Источник пишет напрямую
			 * в хвост буфера, поэтому приложение не держит копию всего тела (RFC 9000 §2.2)
			 */
			if(stream.tx.source && !stream.tx.fin){
				// Текущий несобранный объём буфера отправки потока
				const size_t backlog = (stream.tx.buffer.size() - stream.tx.cursor);
				// Ёмкость запроса к источнику: место до верхней метки, при снятой метке - порция по умолчанию
				const size_t cap = ((this->_sendHigh > 0) ? ((this->_sendHigh > backlog) ? (this->_sendHigh - backlog) : 0) : PULL_CHUNK);
				// Если в буфере есть место под данные источника
				if(cap > 0){
					// Резервируем ёмкость буфера один раз под верхнюю метку (как в send())
					if((this->_sendHigh > 0) && (stream.tx.buffer.capacity() < this->_sendHigh))
						// Резервируем ёмкость буфера отправки под верхнюю водяную метку
						stream.tx.buffer.reserve(this->_sendHigh);
					// Смещение хвоста буфера, с которого источник пишет данные
					const size_t base = stream.tx.buffer.size();
					// Расширяем буфер под запрашиваемый объём: источник пишет напрямую в его хвост
					stream.tx.buffer.resize(base + cap);
					// Флаг достижения конца тела источником
					bool eof = false;
					// Запрашиваем данные у источника напрямую в хвост буфера отправки
					const int64_t got = stream.tx.source(sid, reinterpret_cast <uint8_t *> (& stream.tx.buffer[base]), cap, eof);
					// Если источник сообщил об ошибке
					if(got < 0){
						// Откатываем расширение буфера
						stream.tx.buffer.resize(base);
						// Аварийно завершаем поток фреймом RESET_STREAM (код приложения по умолчанию)
						this->reset(sid, 0);
						// Удаляем поток из набора потоков с данными
						this->_stream.writable.erase(wit);
						// Переходим к следующему потоку
						continue;
					}
					// Усекаем буфер до фактически записанного источником объёма
					stream.tx.buffer.resize(base + static_cast <size_t> (got));
					// Если источник исчерпан - помечаем завершение потока и снимаем источник
					if(eof){
						// Устанавливаем флаг постановки завершения потока
						stream.tx.fin = true;
						// Снимаем исчерпанный pull-источник
						stream.tx.source = nullptr;
					}
				}
			}
			// Вычисляем объём неупакованных данных потока
			const size_t pending = (stream.tx.buffer.size() - stream.tx.cursor);
			// Если есть данные для отправки
			if(pending > 0){
				// Вычисляем доступное окно flow control потока
				const uint64_t streamWindow = ((stream.tx.max > stream.tx.offset) ? (stream.tx.max - stream.tx.offset) : 0);
				// Вычисляем доступное окно flow control соединения
				const uint64_t connWindow = ((this->_flow.tx.max > this->_flow.tx.data) ? (this->_flow.tx.max - this->_flow.tx.data) : 0);
				// Вычисляем доступный размер данных фрейма STREAM
				const size_t chunk = static_cast <size_t> (::min(::min(static_cast <uint64_t> (pending), ::min(streamWindow, connWindow)), static_cast <uint64_t> (budget - output.size() - STREAM_OVERHEAD)));
				// Если данные заблокированы лимитом потока (RFC 9000 §19.13)
				if((chunk == 0) && (streamWindow == 0)){
					/**
					 * Уведомление о блокировке отправляется однократно на каждое
					 * значение лимита: пока удалённый эндпоинт не поднял лимит,
					 * повторять сигнал бессмысленно (RFC 9000 §4.1)
					 */
					if(stream.tx.blockedAt != stream.tx.max){
						// Устанавливаем флаг заблокированной отправки данных потока
						stream.tx.blocked = true;
						// Ставим поток в список ожидающих управляющих фреймов
						this->schedule(sid);
					}
					// Поток упёрся в лимит своих данных - отсеиваем из набора до подъёма лимита MAX_STREAM_DATA
					this->_stream.writable.erase(wit);
					// Переходим к следующему потоку
					continue;
				}
				// Если данные заблокированы лимитом соединения (RFC 9000 §19.12)
				if((chunk == 0) && (connWindow == 0)){
					// Уведомление отправляется однократно на каждое значение лимита
					if(this->_flow.tx.blockedAt != this->_flow.tx.max)
						// Устанавливаем флаг заблокированной отправки данных соединения
						this->_flow.tx.blocked = true;
					// Прекращаем упаковку данных потоков
					break;
				}
				// Если место в датаграмме исчерпано
				if(chunk == 0)
					// Прекращаем упаковку данных потоков
					break;
				// Определяем флаг завершения потока для фрагмента
				const bool fin = (stream.tx.fin && (chunk == pending));
				// Выполняем сборку фрейма STREAM (RFC 9000 §19.8)
				frame::serialize::stream(output, sid, stream.tx.offset, string_view(stream.tx.buffer.data() + stream.tx.cursor, chunk), fin);
				// Формируем блок данных для учётной записи пакета
				chunk_t sent;
				// Устанавливаем идентификатор потока
				sent.sid = sid;
				// Устанавливаем флаг завершения потока
				sent.fin = fin;
				// Устанавливаем длину отправленного блока
				sent.size = chunk;
				// Устанавливаем смещение данных в потоке
				sent.offset = stream.tx.offset;
				/**
				 * @brief Запоминаем отправленный блок данных в учётной записи пакета
				 *
				 * @details Данные блока в учётную запись не копируются: она ссылается на буфер
				 *          отправки потока (sid+offset+size), а буфер удерживается до подтверждения.
				 *          Копия делается лишь при потере - перечитыванием из буфера в requeue().
				 *
				 */
				meta.stream.push(::move(sent));
				// Устанавливаем флаг наличия ack-eliciting фреймов
				elicit = true;
				// Продвигаем смещение отправленных данных потока
				stream.tx.offset += chunk;
				// Учитываем отправленные данные в flow control соединения
				this->_flow.tx.data += chunk;
				// Продвигаем курсор упакованных данных буфера
				stream.tx.cursor += chunk;
				/**
				 * @brief Смещение начала буфера отправки в потоке: отправленное смещение за вычетом курсора
				 *
				 * @details Уплотняем буфер, когда потреблённая часть занимает не менее половины
				 *          и превышает порог: вырезание на каждый пакет давало бы сдвиг всего
				 *          остатка буфера и квадратичную стоимость на длинных передачах.
				 *
				 */
				const uint64_t base = (stream.tx.offset - stream.tx.cursor);
				// Размер подтверждённого префикса, доступного к освобождению уплотнением
				const size_t freeable = ((stream.tx.acked > base) ? ::min(static_cast <size_t> (stream.tx.acked - base), stream.tx.cursor) : 0);
				/**
				 * Освобождаем только подтверждённую часть буфера: отправленные, но ещё не
				 * подтверждённые данные удерживаются для ретрансмиссии по ссылке из учётной
				 * записи пакета. Уплотняем, когда освобождаемая часть занимает не менее
				 * половины буфера и превышает порог: вырезание на каждый пакет давало бы
				 * сдвиг всего остатка и квадратичную стоимость на длинных передачах
				 */
				if((freeable >= COMPACT_THRESHOLD) && ((freeable * 2) >= stream.tx.buffer.size())){
					// Вырезаем подтверждённую часть буфера
					stream.tx.buffer.erase(0, freeable);
					// Продвигаем курсор упакованных данных на освобождённый объём
					stream.tx.cursor -= freeable;
				}
				// Если отправлено завершение потока
				if(fin)
					// Устанавливаем флаг выполненной отправки завершения потока
					stream.tx.finSent = true;
				/**
				 * Если буфер, заполненный ранее до верхней метки, дренировался ниже нижней -
				 * подаём одноразовый сигнал возобновления: поток попадает в drained(), и
				 * приложение, получившее в send() частичный приём, досылает остаток данных.
				 * Флаг writableNotified удерживает ровно один сигнал на одно заполнение
				 */
				if(!stream.writableNotified && (this->_sendHigh > 0) && ((stream.tx.buffer.size() - stream.tx.cursor) <= this->_sendLow)){
					// Помечаем сигнал возобновления как поданный для текущего заполнения
					stream.writableNotified = true;
					// Ставим поток в список сигналов возобновления отправки
					this->_stream.drained.push_back(sid);
				}
			// Если данных нет, но требуется отправка завершения потока (пустой фрейм с FIN)
			} else if(stream.tx.fin && !stream.tx.finSent) {
				// Выполняем сборку пустого фрейма STREAM с флагом FIN
				frame::serialize::stream(output, sid, stream.tx.offset, string_view(), true);
				// Формируем блок данных для учётной записи пакета
				chunk_t sent;
				// Устанавливаем идентификатор потока
				sent.sid = sid;
				// Устанавливаем смещение данных в потоке
				sent.offset = stream.tx.offset;
				// Устанавливаем флаг завершения потока
				sent.fin = true;
				// Запоминаем отправленный блок данных в учётной записи пакета
				meta.stream.push(::move(sent));
				// Устанавливаем флаг наличия ack-eliciting фреймов
				elicit = true;
				// Устанавливаем флаг выполненной отправки завершения потока
				stream.tx.finSent = true;
			}
			// Если у потока не осталось данных к отправке и не ждёт данных pull-источник - отсеиваем
			if((stream.tx.buffer.size() == stream.tx.cursor) && !(stream.tx.fin && !stream.tx.finSent) && !(stream.tx.source && !stream.tx.fin))
				// Удаляем слитый поток из набора потоков с данными
				this->dequeue(sid);
		}
	}
	// Если есть исходящий PING приложения и бюджета хватает на его фрейм
	if((level == level_t::APPLICATION) && !this->_pingTokens.empty() && (budget > (output.size() + CONTROL_OVERHEAD))){
		// Собираем фрейм PING в полезную нагрузку пакета
		frame::serialize::ping(output);
		// Устанавливаем флаг наличия ack-eliciting фреймов
		elicit = true;
		// Запоминаем флаг PING в учётной записи пакета
		meta.ping = true;
		// Запоминаем токен PING в учётной записи пакета
		meta.pingToken = this->_pingTokens.front();
		// Снимаем токен с очереди отправки
		this->_pingTokens.pop_front();
	}
	// Если требуется отправка зондирующего фрейма PING (RFC 9002 §6.2.4)
	if(item.pingQueued && (budget > (output.size() + CONTROL_OVERHEAD))){
		// Выполняем сборку фрейма PING
		frame::serialize::ping(output);
		// Устанавливаем флаг наличия ack-eliciting фреймов
		elicit = true;
		// Сбрасываем флаг необходимости отправки зондирующего фрейма PING
		item.pingQueued = false;
	}
	// Если нагрузка меньше минимума для выборки защиты заголовка (RFC 9001 §5.4.2)
	if(!output.empty() && (output.size() < MIN_PAYLOAD_SIZE))
		// Дополняем нагрузку фреймами PADDING
		frame::serialize::padding(output, MIN_PAYLOAD_SIZE - output.size());
	// Выводим результат сборки
	return !output.empty();
}
/**
 * @brief Метод вычисления размера заголовка пакета уровня шифрования
 *
 * @param level  уровень шифрования пакета
 * @param length значение поля Length (номер пакета + нагрузка + тег AEAD)
 * @param pnSize размер кодирования номера пакета в октетах
 * @param dcid   идентификатор соединения получателя пакета
 * @return       размер заголовка пакета в октетах
 *
 */
size_t awh::proto::quic::Connection::headerSize(const level_t level, const uint64_t length, const size_t pnSize, const cid_t & dcid) const noexcept {
	// Если пакет уровня приложения (короткий заголовок)
	if(level == level_t::APPLICATION)
		// Выводим размер короткого заголовка: первый октет + DCID + номер пакета
		return (1 + dcid.size + pnSize);
	// Размер длинного заголовка: первый октет + версия + длины и данные идентификаторов
	size_t result = (1 + 4 + 1 + dcid.size + 1 + this->_cids.identity.source.size);
	// Если пакет уровня Initial
	if(level == level_t::INITIAL)
		// Дописываем размер поля длины токена и токена проверки адреса (RFC 9000 §17.2.2)
		result += (varint::size(this->_token.initial.size()) + this->_token.initial.size());
	// Дописываем размер поля Length и номера пакета
	result += (varint::size(length) + pnSize);
	// Выводим размер заголовка пакета
	return result;
}
/**
 * @brief Метод сборки и защиты пакета уровня шифрования (заголовок + нагрузка)
 *
 * @param output  выходной буфер датаграммы (пакет дописывается)
 * @param level   уровень шифрования пакета
 * @param payload нагрузка пакета (фреймы)
 * @param dcid    идентификатор соединения получателя пакета
 * @return        результат сборки (false - ошибка криптографической библиотеки)
 *
 */
bool awh::proto::quic::Connection::seal(string & output, const level_t level, string_view payload, const cid_t & dcid) noexcept {
	// Получаем ключи защиты исходящих пакетов уровня
	const crypto::keys_t * keys = this->_crypto.handshake.encryption(level);
	// Если ключи защиты пакетов уровня не выведены
	if(keys == nullptr)
		// Выводим отрицательный результат
		return false;
	// Получаем состояние пространства номеров пакетов
	auto & item = this->_spaces[static_cast <size_t> (this->space(level))];
	// Получаем номер отправляемого пакета
	const uint64_t pn = item.tx.pn;
	// Вычисляем размер кодирования номера пакета
	const size_t pnSize = packet::packetNumberSize(pn, (item.hasAcked ? item.largestAcked : pn));
	// Вычисляем значение поля Length: номер пакета + нагрузка + тег AEAD
	const uint64_t length = (pnSize + payload.size() + crypto::AEAD_TAG_SIZE);
	// Собираемый заголовок пакета в переиспользуемом буфере
	string & header = this->_buffer.header;
	// Очищаем буфер заголовка от результатов предыдущей сборки
	header.clear();
	/**
	 * Определяем уровень шифрования пакета
	 */
	switch(level){
		// Пакет уровня Initial
		case level_t::INITIAL: {
			// Выполняем сборку длинного заголовка пакета Initial с токеном проверки адреса
			if(!packet::serialize::longHeader(header, packet_t::INITIAL, VERSION_1, dcid, this->_cids.identity.source, this->_token.initial, length, pn, pnSize))
				// Выводим отрицательный результат
				return false;
		} break;
		// Пакет уровня Handshake
		case level_t::HANDSHAKE: {
			// Выполняем сборку длинного заголовка пакета Handshake
			if(!packet::serialize::longHeader(header, packet_t::HANDSHAKE, VERSION_1, dcid, this->_cids.identity.source, "", length, pn, pnSize))
				// Выводим отрицательный результат
				return false;
		} break;
		/**
		 * Пакет уровня ранних данных: токена проверки адреса не несёт, поскольку
		 * тот относится к пакетам Initial (RFC 9000 §17.2.3)
		 */
		case level_t::EARLY_DATA: {
			// Выполняем сборку длинного заголовка пакета ранних данных
			if(!packet::serialize::longHeader(header, packet_t::ZERO_RTT, VERSION_1, dcid, this->_cids.identity.source, "", length, pn, pnSize))
				// Выводим отрицательный результат
				return false;
		} break;
		// Пакет уровня приложения (1-RTT)
		case level_t::APPLICATION: {
			// Выполняем сборку короткого заголовка пакета 1-RTT с битом фазы ключей (RFC 9001 §6)
			if(!packet::serialize::shortHeader(header, dcid, pn, pnSize, this->_crypto.phase.current, false))
				// Выводим отрицательный результат
				return false;
		} break;
		// Остальные уровни на данном этапе не собираются
		default:
			// Выводим отрицательный результат
			return false;
	}
	// Выполняем защиту пакета: AEAD-шифрование нагрузки и защита заголовка
	if(!crypto::seal(output, * keys, pn, header, payload))
		// Выводим отрицательный результат
		return false;
	// Продвигаем номер следующего отправляемого пакета
	item.tx.pn++;
	// Если собран пакет уровня приложения
	if(level == level_t::APPLICATION){
		// Учитываем пакет в лимите конфиденциальности ключей текущей фазы (RFC 9001 §6.6)
		this->_crypto.phase.packets++;
		// Если лимит конфиденциальности ключей исчерпан
		if(this->_crypto.phase.packets >= this->_crypto.aead.confidentiality){
			/**
			 * Ключи текущей фазы более непригодны: переключаемся на следующую фазу,
			 * если она выведена и пакет текущей фазы подтверждён, иначе завершаем
			 * соединение - отправка сверх лимита недопустима (RFC 9001 §6.6)
			 */
			if(this->_crypto.phase.ready && item.hasAcked && (item.largestAcked >= this->_crypto.phase.sent))
				// Выполняем переключение на следующую фазу ключей
				this->promote();
			// Ставим завершение соединения в очередь - обновление ключей невозможно
			else this->fail(error_t::AEAD_LIMIT_REACHED);
		}
	}
	// Выводим положительный результат
	return true;
}
/**
 * @brief Метод извлечения согласованного ALPN-протокола
 *
 * @return согласованный ALPN-протокол (пустое название - согласование не выполнено)
 *
 */
awh::tls::coder::alpn_t awh::proto::quic::Connection::alpn() const noexcept {
	// Выводим согласованный ALPN-протокол хендшейк-машины
	return this->_crypto.handshake.alpn();
}
/**
 * @brief Метод извлечения возобновляемой сессии соединения (RFC 9001 §4.6)
 *
 * @return сериализованная сессия (пусто - сессия недоступна)
 *
 */
string awh::proto::quic::Connection::session() const noexcept {
	// Извлекаем билет возобновления хендшейк-машины
	const string ticket = this->_crypto.handshake.session();
	// Если билет возобновления недоступен
	if(ticket.empty())
		// Выводим пустой результат
		return ticket;
	/**
	 * Прикладываем к билету транспортные параметры удалённого узла: ранние данные
	 * отправляются под лимитами прошлого соединения, поскольку новых до завершения
	 * хендшейка ещё нет, и запомнить их обязан клиент (RFC 9001 §4.6.1)
	 */
	string params = "";
	// Определяем роль удалённого узла (противоположна локальной)
	const endpoint_t sender = ((this->_core.endpoint == endpoint_t::CLIENT) ? endpoint_t::SERVER : endpoint_t::CLIENT);
	/**
	 * Формируем запоминаемый набор параметров: из него исключаются значения,
	 * специфичные для конкретного соединения - для нового соединения клиент обязан
	 * использовать не запомненные, а полученные в хендшейке значения (RFC 9000 §7.4.1):
	 * initial_source_connection_id, original_destination_connection_id,
	 * retry_source_connection_id, stateless_reset_token, preferred_address, а также
	 * ack_delay_exponent и max_ack_delay. Иначе запомненные per-connection параметры
	 * (напр. retry_source_connection_id) при возобновлении сессии выдержали бы проверку
	 * транспортных параметров нового соединения (§7.3) с чужими значениями
	 */
	proto::quic::params::params_t remembered = this->_transport.remote;
	// Значения по умолчанию для сброса непереносимых скалярных параметров
	const proto::quic::params::params_t defaults;
	/**
	 * Исключаем идентификаторы соединения и токен сброса, специфичные для соединения
	 */
	remembered.hasOdcid = false;
	remembered.hasRetryScid = false;
	remembered.hasResetToken = false;
	remembered.hasInitialScid = false;
	remembered.hasPreferredAddress = false;
	/**
	 * Сбрасываем к значениям по умолчанию параметры подтверждений, которые не запоминаются
	 */
	remembered.maxAckDelay = defaults.maxAckDelay;
	remembered.ackDelayExponent = defaults.ackDelayExponent;
	// Если сериализация транспортных параметров удалённого узла не выполнена
	if(!proto::quic::params::serialize::encode(params, remembered, sender))
		// Выводим пустой результат
		return "";
	// Результирующий билет возобновления с транспортными параметрами
	string result = "";
	// Резервируем память под билет возобновления
	result.reserve(4 + params.size() + ticket.size());
	/**
	 * Дописываем размер транспортных параметров в сетевом порядке октетов
	 */
	for(uint8_t i = 0; i < 4; i++)
		// Дописываем очередной октет размера транспортных параметров
		result.push_back(static_cast <char> ((params.size() >> ((3 - i) * 8)) & 0xFF));
	// Дописываем транспортные параметры удалённого узла
	result.append(params);
	// Дописываем билет возобновления
	result.append(ticket);
	// Выводим билет возобновления с транспортными параметрами
	return result;
}
/**
 * @brief Метод установки возобновляемой сессии соединения (RFC 9001 §4.6)
 *
 * @param session сериализованная сессия
 * @return        результат установки
 *
 */
bool awh::proto::quic::Connection::session(string_view session) noexcept {
	// Если соединение уже начато
	if(this->_core.state != state_t::NONE)
		// Выводим отрицательный результат
		return false;
	// Если билет возобновления короче заголовка размера транспортных параметров
	if(session.size() < 4)
		// Выводим отрицательный результат
		return false;
	// Извлекаем размер транспортных параметров удалённого узла
	size_t size = 0;
	/**
	 * Собираем размер транспортных параметров из сетевого порядка октетов
	 */
	for(uint8_t i = 0; i < 4; i++)
		// Дописываем очередной октет размера транспортных параметров
		size = ((size << 8) | static_cast <uint8_t> (session[i]));
	// Если размер транспортных параметров выходит за границы билета
	if((4 + size) > session.size())
		// Выводим отрицательный результат
		return false;
	// Код ошибки разбора транспортных параметров
	error_t error = error_t::NO_ERROR;
	// Транспортные параметры удалённого узла прошлого соединения
	proto::quic::params::params_t params;
	// Определяем роль удалённого узла (противоположна локальной)
	const endpoint_t sender = ((this->_core.endpoint == endpoint_t::CLIENT) ? endpoint_t::SERVER : endpoint_t::CLIENT);
	// Если разбор транспортных параметров удалённого узла не выполнен
	if(proto::quic::params::parser::decode(reinterpret_cast <const uint8_t *> (session.data() + 4), size, sender, params, error) != status_t::OK)
		// Выводим отрицательный результат
		return false;
	/**
	 * Применяем запомненные лимиты удалённого узла: под ними отправляются ранние
	 * данные, а по завершении хендшейка они заменяются анонсированными в этом
	 * соединении. Занижать анонсированные значения относительно запомненных
	 * удалённый узел не вправе (RFC 9001 §4.6.1)
	 */
	this->_flow.tx.max = params.initialMaxData;
	// Устанавливаем запомненный лимит на локально открываемые двунаправленные потоки
	this->_limits.maxBidiRemote = params.initialMaxStreamsBidi;
	// Устанавливаем запомненный лимит на локально открываемые однонаправленные потоки
	this->_limits.maxUniRemote = params.initialMaxStreamsUni;
	// Запоминаем транспортные параметры удалённого узла прошлого соединения
	this->_transport.remote = params;
	// Сохраняем запомненные параметры для проверки их незанижения после хендшейка (RFC 9001 §4.6.1)
	this->_transport.remembered = params;
	// Отмечаем установку возобновляемой сессии с запомненными параметрами
	this->_transport.resumed = true;
	// Устанавливаем возобновляемую сессию хендшейк-машине
	return this->_crypto.handshake.session(session.substr(4 + size));
}
/**
 * @brief Метод проверки принятия ранних данных удалённым узлом (RFC 9001 §4.6.2)
 *
 * @return результат проверки
 *
 */
bool awh::proto::quic::Connection::early() const noexcept {
	// Выводим результат принятия ранних данных хендшейк-машиной
	return this->_crypto.handshake.early();
}
/**
 * @brief Метод проверки готовности соединения к отправке данных приложения
 *
 * @details Установленное соединение отправляет данные обычным порядком. До его
 *          установления отправка возможна только клиентом на возобновлённой
 *          сессии: ключи защиты ранних данных выданы, лимиты взяты из прошлого
 *          соединения, и данные уходят, не дожидаясь хендшейка (RFC 9001 §4.6).
 *
 * @return результат проверки
 *
 */
bool awh::proto::quic::Connection::writable() const noexcept {
	// Если соединение установлено
	if(this->_core.state == state_t::CONNECTED)
		// Выводим положительный результат
		return true;
	// Если соединение не выполняет хендшейк либо эндпоинт не является клиентом
	if((this->_core.state != state_t::HANDSHAKING) || (this->_core.endpoint != endpoint_t::CLIENT))
		// Выводим отрицательный результат
		return false;
	// Выводим результат наличия ключей защиты ранних данных
	return (this->_crypto.handshake.encryption(level_t::EARLY_DATA) != nullptr);
}
/**
 * @brief Метод установки водяных меток буфера отправки одного потока (backpressure)
 *
 * @param high верхняя водяная метка (ёмкость буфера отправки потока)
 * @param low  нижняя водяная метка (порог сигнала возобновления writable)
 *
 */
void awh::proto::quic::Connection::sendWaterMarks(const size_t high, const size_t low) noexcept {
	// Устанавливаем верхнюю водяную метку буфера отправки одного потока
	this->_sendHigh = high;
	// Нижнюю метку удерживаем не выше верхней: иначе сигнал возобновления не подать
	this->_sendLow = ::min(low, high);
}
/**
 * @brief Метод регистрации отброшенного пакета
 *
 * @param reason причина отбрасывания пакета
 *
 */
void awh::proto::quic::Connection::drop([[maybe_unused]] const char * reason) const noexcept {
	/**
	 * Если включён режим отладки
	 */
	#if defined(DEBUG_MODE)
		// Записываем причину отбрасывания пакета в лог
		log::debug(
			"QUIC packet dropped: %s", __PRETTY_FUNCTION__,
			{static_cast <uint16_t> (this->_core.endpoint), static_cast <uint16_t> (this->_core.state)},
			log::flag_t::WARNING, reason
		);
	#endif
}
/**
 * @brief Метод установки локальных транспортных параметров (RFC 9000 §7.4)
 *
 * @param params локальные транспортные параметры
 *
 */
void awh::proto::quic::Connection::params(const proto::quic::params::params_t & params) noexcept {
	// Устанавливаем локальные транспортные параметры
	this->_transport.local = params;
	/**
	 * Ограничиваем анонсируемый начальный лимит потоков настраиваемой санитарной
	 * границей: он задаёт окно конкурентности, а неявно открытые потоки
	 * материализуются эгерно, поэтому чрезмерный лимит позволил бы одним пакетом
	 * вынудить пропорциональную аллокацию. Клампуем сами параметры, чтобы
	 * анонсируемое и внутренне применяемое значения совпадали; суммарное число
	 * потоков не ограничивается - лимит восполняется фреймами MAX_STREAMS по мере
	 * завершения потоков. Границу задаёт вызывающий код методом streams() (RFC 9000 §4.6)
	 */
	this->_transport.local.initialMaxStreamsUni = ::min(this->_transport.local.initialMaxStreamsUni, this->_limits.cap);
	this->_transport.local.initialMaxStreamsBidi = ::min(this->_transport.local.initialMaxStreamsBidi, this->_limits.cap);
	/**
	 * Применяем анонсируемые лимиты приёма сразу: они целиком определяются локальными
	 * параметрами и требуются ещё до завершения хендшейка - ранние данные удалённый
	 * узел отправляет под лимиты, анонсированные прошлым соединением, и разбираются
	 * они на общих основаниях (RFC 9001 §4.6.1)
	 */
	this->_flow.rx.max = this->_transport.local.initialMaxData;
	// Устанавливаем анонсированный лимит на однонаправленные потоки удалённого эндпоинта
	this->_limits.maxUniLocal = this->_transport.local.initialMaxStreamsUni;
	// Устанавливаем анонсированный лимит на двунаправленные потоки удалённого эндпоинта
	this->_limits.maxBidiLocal = this->_transport.local.initialMaxStreamsBidi;
}
/**
 * @brief Метод извлечения транспортных параметров удалённого узла (RFC 9000 §7.4)
 *
 * @param params транспортные параметры удалённого узла
 * @param error  код ошибки транспорта
 * @return       результат извлечения (OK/INCOMPLETE/ERROR)
 *
 */
awh::proto::quic::status_t awh::proto::quic::Connection::peer(proto::quic::params::params_t & params, error_t & error) const noexcept {
	// Извлекаем транспортные параметры удалённого узла у хендшейк-машины
	return this->_crypto.handshake.peer(params, error);
}
/**
 * @brief Метод установки адреса удалённого эндпоинта (RFC 9000 §8.1.4)
 *
 * @param addr структура сетевого адреса удалённого эндпоинта
 * @param port порт удалённого эндпоинта
 *
 */
void awh::proto::quic::Connection::address(const net::addr_t * addr, const uint16_t port) noexcept {
	// Сбрасываем ранее установленное опаковое представление адреса эндпоинта
	this->_core.address.clear();
	// Если структура сетевого адреса не передана — оставляем представление пустым
	if(addr == nullptr)
		// Выходим из функции, так как адрес не передан
		return;
	/**
	 * Формируем опаковое сравнимое представление пути из чистых байт адреса и порта.
	 * Порядок следования байт не важен: значение только сравнивается само с собой
	 * для детекта миграции (RFC 9000 §8.1.4) и подмешивается в подпись Retry-токена.
	 */
	switch(addr->size){
		// Для сетевого адреса IPv4
		case 4: {
			// Извлекаем IPv4-адрес в чистом виде
			const uint32_t ip = static_cast <const net::addr_net_ipv4_t *> (addr)->address;
			// Дописываем байты IPv4-адреса в опаковое представление
			this->_core.address.append(reinterpret_cast <const char *> (&ip), sizeof(ip));
		} break;
		// Для сетевого адреса IPv6
		case 16: {
			// Получаем ссылку на IPv6-адрес в чистом виде
			const auto & ip = static_cast <const net::addr_net_ipv6_t *> (addr)->address;
			// Дописываем байты IPv6-адреса в опаковое представление
			this->_core.address.append(reinterpret_cast <const char *> (ip.data()), ip.size());
		} break;
		// Для неизвестного размера адреса опаковое представление не формируем
		default: return;
	}
	// Дописываем порт эндпоинта в опаковое представление пути
	this->_core.address.append(reinterpret_cast <const char *> (&port), sizeof(port));
}
/**
 * @brief Метод установки адреса удалённого эндпоинта (RFC 9000 §8.1.4)
 *
 * @param attr структура атрибутов подключения удалённого эндпоинта
 *
 */
void awh::proto::quic::Connection::address(const net::attr_t * attr) noexcept {
	// Если структура атрибутов подключения не передана — сбрасываем адрес эндпоинта
	if(attr == nullptr){
		// Сбрасываем ранее установленное опаковое представление адреса эндпоинта
		this->_core.address.clear();
		// Выходим из метода
		return;
	}
	/**
	 * Определяем разновидность атрибутов подключения
	 */
	switch(static_cast <uint8_t> (attr->type)){
		// Для сетевого адреса IPv4
		case static_cast <uint8_t> (net::type_t::IPV4):
		// Для сетевого адреса IPv6
		case static_cast <uint8_t> (net::type_t::IPV6): {
			// Получаем сетевые атрибуты подключения удалённого эндпоинта
			const net::attr_net_t * network = static_cast <const net::attr_net_t *> (attr);
			// Устанавливаем адрес удалённого эндпоинта из штатной структуры сетевого адреса и порта
			this->address(network->ip.get(), network->port);
		} break;
		// Для прочих разновидностей атрибутов опаковое представление адреса не формируем
		default: this->_core.address.clear();
	}
}
/**
 * @brief Метод установки проверки адреса клиента через пакет Retry (RFC 9000 §8.1.2)
 *
 * @param mode режим проверки адреса клиента
 *
 */
void awh::proto::quic::Connection::retry(const bool mode) noexcept {
	// Если эндпоинт является сервером и соединение не начато
	if((this->_core.endpoint == endpoint_t::SERVER) && (this->_core.state == state_t::NONE))
		// Устанавливаем режим проверки адреса клиента
		this->_token.retry = mode;
}
/**
 * @brief Метод установки токена проверки адреса для первого пакета (RFC 9000 §8.1.3)
 *
 * @param token токен проверки адреса
 *
 */
void awh::proto::quic::Connection::token(string_view token) noexcept {
	// Если соединение уже начато
	if(this->_core.state != state_t::NONE)
		// Выходим из метода - токен помещается в первый пакет соединения
		return;
	// Устанавливаем токен пакетов Initial
	this->_token.initial.assign(token);
}
/**
 * @brief Метод установки общего ключа вывода токенов сброса (RFC 9000 §10.3.2)
 *
 * @param key общий ключ вывода токенов сброса
 *
 */
void awh::proto::quic::Connection::resetKey(string_view key) noexcept {
	// Если соединение уже начато
	if(this->_core.state != state_t::NONE)
		// Выходим из метода - токены выдаваемых идентификаторов уже выведены
		return;
	// Устанавливаем общий ключ вывода токенов сброса
	this->_token.reset.assign(key);
}
/**
 * @brief Метод получения токена проверки адреса для будущих соединений (RFC 9000 §8.1.3)
 *
 * @return токен проверки адреса (пусто - токен не присылался)
 *
 */
const string & awh::proto::quic::Connection::token() const noexcept {
	// Выводим принятый от удалённого узла токен проверки адреса
	return this->_token.address;
}
/**
 * @brief Метод установки маркировки исходящих датаграмм поддержкой ECN (RFC 9000 §13.4)
 *
 * @param mode режим маркировки исходящих датаграмм
 *
 */
void awh::proto::quic::Connection::ecn(const bool mode) noexcept {
	// Устанавливаем режим маркировки исходящих датаграмм
	this->_marking.enabled = mode;
	// Сбрасываем флаг непройденной проверки пути - проверка начинается заново
	this->_marking.failed = false;
}
/**
 * @brief Метод установки режима следования за миграцией удалённого эндпоинта (RFC 9000 §9)
 *
 * @param mode режим следования за миграцией удалённого эндпоинта
 *
 */
void awh::proto::quic::Connection::roaming(const bool mode) noexcept {
	// Если следование за миграцией включается
	if(mode)
		// Устанавливаем флаг следования за миграцией удалённого эндпоинта
		this->_core.options |= options::ROAMING;
	// Снимаем флаг следования за миграцией удалённого эндпоинта
	else this->_core.options &= ~options::ROAMING;
}
/**
 * @brief Метод получения маркировки для исходящих датаграмм (RFC 9000 §13.4.2)
 *
 * @return маркировка ECN для исходящих датаграмм
 *
 */
awh::event::ecn_t awh::proto::quic::Connection::marking() const noexcept {
	/**
	 * Выводим маркировку поддержки ECN, пока проверка пути не провалена: код ECT(1)
	 * не применяется - он предназначен для схем с раздельным учётом, которых
	 * транспорт не ведёт (RFC 9000 §13.4.1)
	 */
	return (((this->_marking.enabled && !this->_marking.failed) ? event::ecn_t::ECT0 : event::ecn_t::NOT_ECT));
}
/**
 * @brief Метод начала соединения клиентом
 *
 * @return результат начала соединения (OK/ERROR)
 *
 */
awh::proto::quic::status_t awh::proto::quic::Connection::connect() noexcept {
	// Если эндпоинт не является клиентом либо соединение уже начато
	if((this->_core.endpoint != endpoint_t::CLIENT) || (this->_core.state != state_t::NONE))
		// Выводим отрицательный результат
		return status_t::ERROR;
	// Выполняем генерацию идентификатора соединения локального эндпоинта
	if(!::__awh_make_cid__(this->_cids.identity.source))
		// Выводим отрицательный результат
		return status_t::ERROR;
	// Отмечаем идентификатор введённым в обращение для маршрутизации
	this->_cids.routing.added.push_back(this->_cids.identity.source);
	// Выполняем генерацию идентификатора соединения удалённого эндпоинта
	if(!::__awh_make_cid__(this->_cids.identity.destination))
		// Выводим отрицательный результат
		return status_t::ERROR;
	// Запоминаем исходный DCID первого пакета Initial (RFC 9000 §7.3)
	this->_cids.identity.original = this->_cids.identity.destination;
	// Выполняем вывод ключей уровня Initial из DCID (RFC 9001 §5.2)
	if(!this->_crypto.handshake.initial(this->_cids.identity.destination))
		// Выводим отрицательный результат
		return status_t::ERROR;
	// Устанавливаем флаг наличия SCID первого пакета эндпоинта
	this->_transport.local.hasInitialScid = true;
	// Устанавливаем SCID первого пакета эндпоинта (RFC 9000 §7.3)
	this->_transport.local.initialScid = this->_cids.identity.source;
	// Устанавливаем локальные транспортные параметры хендшейк-машине
	if(!this->_crypto.handshake.params(this->_transport.local))
		// Выводим отрицательный результат
		return status_t::ERROR;
	/**
	 * Подставляем кэшированный билет возобновления сессии из кодера по ключу
	 * сервера: повторное соединение с тем же сервером обходится без полного
	 * хендшейка (RFC 9001 §4.6). Возобновление прозрачно для вызывающего кода
	 */
	{
		// Кэшированный билет возобновления сессии
		string ticket;
		// Если билет возобновления найден в кэше кодера по ключу сервера
		if(tls::coder::session::get(this->_ctx, this->sessionKey(), ticket))
			// Подставляем билет возобновления соединению
			this->session(ticket);
	}
	// Выполняем начало хендшейка (формируется ClientHello)
	if(this->_crypto.handshake.start() != status_t::OK)
		// Выводим отрицательный результат
		return status_t::ERROR;
	// Перекладываем исходящие CRYPTO-данные в буферы пространств
	this->pull();
	// Устанавливаем состояние выполнения хендшейка
	this->_core.state = state_t::HANDSHAKING;
	// Выводим положительный результат
	return status_t::OK;
}
/**
 * @brief Метод обработки входящей UDP-датаграммы
 *
 * @param data буфер входящей UDP-датаграммы
 * @param size размер входящей UDP-датаграммы
 * @param now  текущее время в миллисекундах
 * @return     результат обработки (OK/ERROR)
 *
 */
awh::proto::quic::status_t awh::proto::quic::Connection::read(const uint8_t * data, const size_t size, const uint64_t now, const event::ecn_t ecn) noexcept {
	// Запоминаем маркировку ECN принимаемой датаграммы
	this->_marking.received = ecn;
	// Выполняем обработку входящей датаграммы
	const status_t result = this->read(data, size, now);
	// Сбрасываем маркировку ECN принятой датаграммы
	this->_marking.received = event::ecn_t::NOT_ECT;
	// Выводим результат обработки
	return result;
}
/**
 * @brief Метод обработки входящей датаграммы
 *
 * @param data данные датаграммы
 * @param size размер датаграммы
 * @param now  текущее время в миллисекундах
 * @return     результат обработки (OK/ERROR)
 *
 */
awh::proto::quic::status_t awh::proto::quic::Connection::read(const uint8_t * data, const size_t size, const uint64_t now) noexcept {
	// Если данные датаграммы отсутствуют
	if((data == nullptr) || (size == 0))
		// Выводим отрицательный результат
		return status_t::ERROR;
	// Обновляем текущее время последнего вызова
	this->_times.now = now;
	/**
	 * Фиксируем адрес первичного пути соединения при первой датаграмме после
	 * установления: достижимость этого пути подтверждена самим хендшейком. Смена
	 * адреса миграцией здесь не считается - она отслеживается только по успешно
	 * обработанному непробирующему пакету с наибольшим номером, а не по адресу,
	 * который сообщает вызывающий код и который подделывается (RFC 9000 §9.3)
	 */
	if((this->_core.state == state_t::CONNECTED) && !this->_core.address.empty() && this->_path.address.empty()){
		// Запоминаем адрес первичного пути соединения
		this->_path.address = this->_core.address;
		/**
		 * Запоминаем адрес последним проверенным: достижимость первичного пути
		 * подтверждена самим хендшейком, а после переезда - проверкой пути
		 */
		this->_path.previous = this->_core.address;
	}
	/**
	 * Учитываем принятые октеты для контроля анти-амплификации: считаются все октеты
	 * датаграмм, отнесённых к соединению, независимо от успеха их разбора (RFC 9000 §8.1)
	 */
	this->_amplify.received += size;
	// Если клиент не начал соединение
	if((this->_core.endpoint == endpoint_t::CLIENT) && (this->_core.state == state_t::NONE))
		// Выводим отрицательный результат
		return status_t::ERROR;
	// Если удалённый эндпоинт завершил соединение
	if(this->_core.state == state_t::DRAINING)
		// Выводим положительный результат - датаграммы игнорируются
		return status_t::OK;
	/**
	 * Копируем датаграмму в переиспользуемый буфер: снятие защиты выполняется
	 * на месте, а входной буфер вызывающего кода неизменяем. Буфер удерживает
	 * ёмкость между вызовами, поэтому выделения памяти на датаграмму не происходит
	 */
	string & buffer = this->_buffer.datagram;
	// Заполняем буфер содержимым принятой датаграммы
	buffer.assign(reinterpret_cast <const char *> (data), size);
	// Смещение очередного пакета в датаграмме
	size_t offset = 0;
	// Флаг обработки хотя бы одного пакета датаграммы
	bool processed = false;
	/**
	 *  Перебираем коалесцированные пакеты датаграммы (RFC 9000 §12.2)
	 */
	while(offset < buffer.size()){
		/**
		 * Если удалённый эндпоинт завершил соединение предыдущим пакетом датаграммы:
		 * остаток коалесцированных пакетов относится к соединению, которого больше
		 * нет. Разбор их нагрузки не только бессмыслен, но и опасен - ошибка в ней
		 * поставила бы в очередь собственное завершение, отправлять которое в
		 * завершённом состоянии запрещено (RFC 9000 §10.2.2)
		 */
		if(this->_core.state == state_t::DRAINING)
			// Прекращаем разбор датаграммы
			break;
		// Указатель на начало очередного пакета
		const uint8_t * bytes = (reinterpret_cast <const uint8_t *> (buffer.data()) + offset);
		// Количество доступных октетов пакета
		const size_t avail = (buffer.size() - offset);
		// Если пакет с длинным заголовком содержит поле версии (инварианты RFC 8999)
		if(((bytes[0] & 0x80) != 0) && (avail >= 7)){
			// Извлекаем версию протокола
			const uint32_t version = (
				((static_cast <uint32_t> (bytes[1]) << 24) | (static_cast <uint32_t> (bytes[2]) << 16) |
				(static_cast <uint32_t> (bytes[3]) << 8) | static_cast <uint32_t> (bytes[4]))
			);
			// Если версия пакета не поддерживается
			if((version != VERSION_NEGOTIATION) && (version != VERSION_1)){
				// Если сервер принял первый пакет достаточного размера (RFC 9000 §5.2.2/§6.1)
				if((this->_core.endpoint == endpoint_t::SERVER) && (this->_core.state == state_t::NONE) && (size >= MIN_INITIAL_SIZE)){
					// Извлекаем длину идентификатора соединения получателя (инварианты RFC 8999)
					const size_t dcidSize = static_cast <size_t> (bytes[5]);
					// Если идентификатор получателя с октетом длины отправителя помещаются в пакет
					if((dcidSize <= MAX_CID_SIZE) && (avail >= (7 + dcidSize))){
						// Извлекаем длину идентификатора соединения отправителя
						const size_t scidSize = static_cast <size_t> (bytes[6 + dcidSize]);
						// Если идентификатор отправителя помещается в пакет
						if((scidSize <= MAX_CID_SIZE) && (avail >= (7 + dcidSize + scidSize))){
							// Идентификатор соединения получателя пакета Version Negotiation
							cid_t dcid;
							// Идентификатор соединения отправителя пакета Version Negotiation
							cid_t scid;
							// Устанавливаем длину идентификатора получателя (SCID пакета клиента)
							dcid.size = scidSize;
							// Копируем данные идентификатора получателя
							::memcpy(dcid.data, bytes + 7 + dcidSize, scidSize);
							// Устанавливаем длину идентификатора отправителя (DCID пакета клиента)
							scid.size = dcidSize;
							// Копируем данные идентификатора отправителя
							::memcpy(scid.data, bytes + 6, dcidSize);
							// Поддерживаемые локальным эндпоинтом версии
							static const uint32_t versions[] = {VERSION_1};
							// Очищаем буфер датаграммы без состояния
							this->_dgram.stateless.clear();
							// Выполняем сборку пакета Version Negotiation (RFC 9000 §6.1)
							packet::serialize::versionNegotiation(this->_dgram.stateless, dcid, scid, versions, 1);
						}
					}
				}
				// Прекращаем разбор датаграммы - границы пакета неизвестной версии ненадёжны
				break;
			}
		}
		// Разобранный заголовок пакета
		packet::header_t header;
		// Код ошибки транспорта разбора заголовка
		error_t error = error_t::NO_ERROR;
		// Выполняем разбор заголовка очередного пакета
		if(packet::parser::header(bytes, avail, this->_cids.identity.source.size, header, error) != status_t::OK){
			// Регистрируем отброшенный пакет
			this->drop("header is malformed");
			// Прекращаем разбор датаграммы - остаток отбрасывается (RFC 9000 §12.2)
			break;
		}
		// Если размер пакета не определён либо выходит за пределы датаграммы
		if((header.size == 0) || (header.size > (buffer.size() - offset))){
			// Регистрируем отброшенный пакет
			this->drop("packet size is out of datagram bounds");
			// Прекращаем разбор датаграммы
			break;
		}
		// Если принят пакет Version Negotiation либо Retry
		if((header.type == packet_t::VERSION_NEGOTIATION) || (header.type == packet_t::RETRY)){
			// Флаг приёма хотя бы одного пакета от удалённого эндпоинта
			bool received = false;
			/**
			 * Перебираем пространства номеров пакетов
			 */
			for(size_t i = 0; i < SPACES; i++)
				// Определяем наличие принятых пакетов
				received = (received || this->_spaces[i].rx.has);
			// Если эндпоинт не является клиентом в ожидании первого ответа (RFC 9000 §6.2/§17.2.5.2)
			if((this->_core.endpoint != endpoint_t::CLIENT) || (this->_core.state != state_t::HANDSHAKING) || received || this->_cids.identity.retried){
				// Регистрируем отброшенный пакет
				this->drop("version negotiation or retry is not expected");
				// Прекращаем разбор датаграммы - пакет игнорируется
				break;
			}
			// Если принят пакет Version Negotiation
			if(header.type == packet_t::VERSION_NEGOTIATION){
				// Если идентификаторы соединения не соответствуют отправленным (RFC 9000 §6.2)
				if(!(header.dcid == this->_cids.identity.source) || !(header.scid == this->_cids.identity.destination)){
					// Регистрируем отброшенный пакет
					this->drop("version negotiation identifiers mismatch");
					// Прекращаем разбор датаграммы - пакет игнорируется
					break;
				}
				// Список поддерживаемых удалённым эндпоинтом версий
				vector <uint32_t> versions;
				// Код ошибки транспорта разбора списка версий
				error_t verror = error_t::NO_ERROR;
				// Выполняем разбор списка версий пакета Version Negotiation
				if(packet::parser::versions(header, versions, verror) != status_t::OK){
					// Регистрируем отброшенный пакет
					this->drop("version negotiation list is malformed");
					// Прекращаем разбор датаграммы - пакет игнорируется
					break;
				}
				// Флаг наличия локальной версии в списке
				bool found = false;
				/**
				 * Перебираем список поддерживаемых версий
				 */
				for(auto & version : versions)
					// Определяем наличие локальной версии в списке
					found = (found || (version == VERSION_1));
				// Если локальная версия присутствует в списке (RFC 9000 §6.2)
				if(found){
					// Регистрируем отброшенный пакет
					this->drop("version negotiation offers the current version");
					// Прекращаем разбор датаграммы - пакет игнорируется
					break;
				}
				// Устанавливаем код ошибки согласования версии (RFC 9368 §4)
				this->_core.error = error_t::VERSION_NEGOTIATION_ERROR;
				// Завершаем соединение молча - общей версии нет (RFC 9000 §6.2)
				this->_core.state = state_t::DRAINING;
				// Выводим положительный результат
				return status_t::OK;
			}
			// Токен пакета Retry
			string_view token = "";
			// Тег целостности пакета Retry
			uint8_t tag[RETRY_TAG_SIZE];
			// Код ошибки транспорта разбора пакета Retry
			error_t rerror = error_t::NO_ERROR;
			// Выполняем разбор нагрузки пакета Retry
			if(packet::parser::retry(header, token, tag, rerror) != status_t::OK){
				// Регистрируем отброшенный пакет
				this->drop("retry packet is malformed");
				// Прекращаем разбор датаграммы - пакет игнорируется
				break;
			}
			// Если токен пуст либо SCID не изменился (RFC 9000 §17.2.5.2)
			if(token.empty() || (header.scid == this->_cids.identity.destination)){
				// Регистрируем отброшенный пакет
				this->drop("retry token is empty or source connection id unchanged");
				// Прекращаем разбор датаграммы - пакет игнорируется
				break;
			}
			// Выполняем проверку тега целостности пакета Retry (RFC 9001 §5.8)
			if(!crypto::retryVerify(this->_cids.identity.original, string_view(buffer.data() + offset, header.size))){
				// Регистрируем отброшенный пакет
				this->drop("retry integrity tag mismatch");
				// Прекращаем разбор датаграммы - пакет игнорируется
				break;
			}
			// Устанавливаем флаг обработанного пакета Retry
			this->_cids.identity.retried = true;
			// Запоминаем SCID пакета Retry для проверки транспортных параметров (RFC 9000 §7.3)
			this->_cids.identity.retry = header.scid;
			// Устанавливаем токен последующих пакетов Initial
			this->_token.initial.assign(token);
			// Обновляем идентификатор соединения удалённого эндпоинта
			this->_cids.identity.destination = header.scid;
			// Выполняем повторный вывод ключей уровня Initial из нового DCID (RFC 9001 §5.2)
			if(!this->_crypto.handshake.initial(this->_cids.identity.destination))
				// Выводим отрицательный результат
				return status_t::ERROR;
			// Получаем состояние пространства пакетов Initial
			auto & item = this->_spaces[static_cast <size_t> (space_t::INITIAL)];
			/**
			 * Перебираем список отправленных пакетов Initial
			 */
			for(auto & packet : item.sent){
				// Ставим содержимое пакета в очереди повторной отправки (RFC 9002 §6.3)
				this->requeue(space_t::INITIAL, packet);
				// Списываем пакет из октетов в полёте
				this->_congestion.inflight -= ::min(this->_congestion.inflight, static_cast <uint64_t> (packet.size));
			}
			// Очищаем список отправленных пакетов Initial
			item.sent.clear();
			// Сбрасываем флаг взведённого таймера детекта потерь
			item.hasLossTime = false;
			// Сбрасываем счётчик срабатываний таймера PTO
			this->_rtt.ptoCount = 0;
			// Прекращаем разбор датаграммы - пакет Retry занимает её целиком
			break;
		}
		// Если версия пакета с длинным заголовком не поддерживается
		if((header.type != packet_t::ONE_RTT) && (header.version != VERSION_1))
			// Прекращаем разбор датаграммы - границы пакета ненадёжны
			break;
		// Уровень шифрования пакета
		level_t level = level_t::INITIAL;
		/**
		 * Определяем тип пакета
		 */
		switch(header.type){
			// Пакет Initial
			case packet_t::INITIAL:
				// Устанавливаем уровень шифрования Initial
				level = level_t::INITIAL;
			break;
			// Пакет Handshake
			case packet_t::HANDSHAKE:
				// Устанавливаем уровень шифрования хендшейка
				level = level_t::HANDSHAKE;
			break;
			// Пакет ранних данных
			case packet_t::ZERO_RTT: {
				/**
				 * Ранние данные отправляет только клиент: их приём клиентом означает
				 * нарушение протокола (RFC 9000 §17.2.3)
				 */
				if(this->_core.endpoint != endpoint_t::SERVER){
					// Ставим завершение соединения с нарушением протокола в очередь
					this->fail(error_t::PROTOCOL_VIOLATION);
					// Выводим отрицательный результат
					return status_t::ERROR;
				}
				// Устанавливаем уровень шифрования ранних данных
				level = level_t::EARLY_DATA;
			} break;
			// Пакет 1-RTT с коротким заголовком
			case packet_t::ONE_RTT:
				// Устанавливаем уровень шифрования приложения
				level = level_t::APPLICATION;
			break;
			// Остальные типы пакетов на данном этапе не обрабатываются
			default: {
				// Пропускаем пакет
				offset += header.size;
				// Продолжаем разбор датаграммы
				continue;
			}
		}
		// Если сервер принял пакет Initial в датаграмме меньше 1200 октетов (RFC 9000 §14.1)
		if((this->_core.endpoint == endpoint_t::SERVER) && (header.type == packet_t::INITIAL) && (size < MIN_INITIAL_SIZE))
			// Отбрасываем датаграмму целиком - защита от амплификации
			break;
		// Если сервер принимает первый пакет соединения
		if((this->_core.endpoint == endpoint_t::SERVER) && (this->_core.state == state_t::NONE)){
			// Если первый пакет не является пакетом Initial либо DCID короче минимума (RFC 9000 §7.2)
			if((header.type != packet_t::INITIAL) || (header.dcid.size < MIN_INITIAL_DCID))
				// Прекращаем разбор датаграммы
				break;
			// Если включена проверка адреса клиента через пакет Retry (RFC 9000 §8.1.2)
			if(this->_token.retry){
				// Признак выдачи предъявленного токена пакетом Retry
				bool retried = false;
				// Восстановленный из предъявленного токена исходный DCID
				cid_t restored;
				/**
				 * Определяем предъявление токена, выданного фреймом NEW_TOKEN: такой
				 * токен выдан на прошлом соединении и пакета Retry за собой не имеет,
				 * поэтому не прошедший проверку заменяется выдачей Retry, а не
				 * отбрасыванием датаграммы (RFC 9000 §8.1.3)
				 */
				const bool addressed = (!header.token.empty() && (static_cast <uint8_t> (header.token[0]) == ADDRESS_TOKEN_MARK));
				// Если пакет Initial не содержит токена либо предъявленный токен адреса не прошёл проверку
				if(header.token.empty() || (addressed && !this->validate(header.token, restored, retried))){
					// Запоминаем исходный DCID первого пакета Initial клиента
					this->_cids.identity.original = header.dcid;
					// Выполняем генерацию нового идентификатора соединения пакета Retry
					if(!::__awh_make_cid__(this->_cids.identity.retry))
						// Выводим отрицательный результат
						return status_t::ERROR;
					/**
					 * Отмечаем идентификатор введённым в обращение для маршрутизации:
					 * повторный пакет Initial клиент адресует именно ему, поэтому
					 * маршрут обязан существовать до отправки пакета Retry
					 */
					this->_cids.routing.added.push_back(this->_cids.identity.retry);
					/**
					 * Формируем токен проверки адреса, заверенный от адреса клиента:
					 * состояние выдачи не сохраняется, проверка выполняется пересчётом
					 * кода аутентичности (RFC 9000 §8.1.4)
					 */
					if(!this->token(RETRY_TOKEN_MARK, this->_cids.identity.original, this->_token.retried))
						// Выводим отрицательный результат
						return status_t::ERROR;
					// Нулевой тег целостности для сборки пакета
					uint8_t tag[RETRY_TAG_SIZE] = {0};
					// Очищаем буфер датаграммы без состояния
					this->_dgram.stateless.clear();
					// Выполняем сборку пакета Retry с нулевым тегом (RFC 9000 §17.2.5)
					if(!packet::serialize::retry(this->_dgram.stateless, VERSION_1, header.scid, this->_cids.identity.retry, this->_token.retried, tag))
						// Выводим отрицательный результат
						return status_t::ERROR;
					// Вычисляем тег целостности по пакету без тега (RFC 9001 §5.8)
					if(!crypto::retryTag(this->_cids.identity.original, string_view(this->_dgram.stateless.data(), this->_dgram.stateless.size() - RETRY_TAG_SIZE), tag)){
						// Очищаем буфер датаграммы без состояния
						this->_dgram.stateless.clear();
						// Выводим отрицательный результат
						return status_t::ERROR;
					}
					// Заменяем нулевой тег вычисленным тегом целостности
					this->_dgram.stateless.replace(this->_dgram.stateless.size() - RETRY_TAG_SIZE, RETRY_TAG_SIZE, reinterpret_cast <const char *> (tag), RETRY_TAG_SIZE);
					// Прекращаем разбор датаграммы - соединение продолжится по токену
					break;
				}
				/**
				 * Проверяем токен пересчётом кода аутентичности: исходный DCID
				 * восстанавливается из самого токена, поэтому проверить его вправе
				 * и объект соединения, не выдававший токен (RFC 9000 §8.1.4)
				 */
				if(!addressed && !this->validate(header.token, restored, retried))
					// Прекращаем разбор датаграммы - токен некорректен либо истёк
					break;
				// Если токен выдан пакетом Retry
				if(retried){
					// Запоминаем восстановленный из токена исходный DCID первого пакета клиента
					this->_cids.identity.original = restored;
					/**
					 * Идентификатор получателя повторного пакета Initial и есть SCID
					 * выданного пакета Retry: он же становится идентификатором
					 * локального эндпоинта (RFC 9000 §7.3)
					 */
					this->_cids.identity.retry = header.dcid;
					// Используем SCID пакета Retry идентификатором локального эндпоинта
					this->_cids.identity.source = this->_cids.identity.retry;
					// Устанавливаем флаг продолжения соединения после пакета Retry
					this->_cids.identity.retried = true;
				/**
				 * Если токен выдан фреймом NEW_TOKEN: пакета Retry не было, поэтому
				 * идентификатор локального эндпоинта генерируется обычным порядком,
				 * а исходным DCID остаётся идентификатор первого пакета клиента
				 */
				} else {
					// Выполняем генерацию идентификатора соединения локального эндпоинта
					if(!::__awh_make_cid__(this->_cids.identity.source))
						// Выводим отрицательный результат
						return status_t::ERROR;
					// Запоминаем исходный DCID первого пакета Initial клиента
					this->_cids.identity.original = header.dcid;
				}
				// Отмечаем идентификатор введённым в обращение для маршрутизации
				this->_cids.routing.added.push_back(this->_cids.identity.source);
				/**
				 * Возврат корректного токена подтверждает адрес клиента: лимит
				 * анти-амплификации снимается (RFC 9000 §8.1.2)
				 */
				this->_amplify.validated = true;
				// Возобновляем поиск размера пути после подтверждения адреса (RFC 8899)
				this->discover();
			// Если проверка адреса клиента не выполняется
			} else {
				// Выполняем генерацию идентификатора соединения локального эндпоинта
				if(!::__awh_make_cid__(this->_cids.identity.source))
					// Выводим отрицательный результат
					return status_t::ERROR;
				// Отмечаем идентификатор введённым в обращение для маршрутизации
				this->_cids.routing.added.push_back(this->_cids.identity.source);
				// Запоминаем исходный DCID первого пакета Initial клиента
				this->_cids.identity.original = header.dcid;
			}
			// Устанавливаем идентификатор соединения удалённого эндпоинта
			this->_cids.identity.destination = header.scid;
			/**
			 * Выполняем вывод ключей уровня Initial из идентификатора получателя
			 * принятого пакета: после пакета Retry секреты Initial пересчитываются
			 * от выбранного сервером идентификатора, а не от исходного DCID, который
			 * служит только транспортным параметром (RFC 9001 §5.2)
			 */
			if(!this->_crypto.handshake.initial(header.dcid))
				// Выводим отрицательный результат
				return status_t::ERROR;
			// Устанавливаем флаг наличия SCID первого пакета эндпоинта
			this->_transport.local.hasInitialScid = true;
			// Устанавливаем SCID первого пакета эндпоинта (RFC 9000 §7.3)
			this->_transport.local.initialScid = this->_cids.identity.source;
			/**
			 * Анонсируем токен сброса идентификатора хендшейка: без него удалённый узел
			 * не распознает сброс, отправленный на этот идентификатор, и продолжит
			 * отправку до самого таймаута простоя. Заданный приложением токен
			 * приоритетнее выведенного (RFC 9000 §10.3)
			 */
			if(!this->_transport.local.hasResetToken)
				// Выводим токен сброса идентификатора хендшейка на общем ключе
				this->_transport.local.hasResetToken = proto::quic::resetToken(this->_token.reset, this->_cids.identity.source, this->_transport.local.resetToken);
			// Устанавливаем флаг наличия исходного DCID первого пакета Initial клиента
			this->_transport.local.hasOdcid = true;
			// Устанавливаем исходный DCID первого пакета Initial клиента (RFC 9000 §7.3)
			this->_transport.local.odcid = this->_cids.identity.original;
			// Если соединение продолжается после пакета Retry
			if(this->_cids.identity.retried){
				// Устанавливаем флаг наличия SCID пакета Retry
				this->_transport.local.hasRetryScid = true;
				// Устанавливаем SCID пакета Retry (RFC 9000 §7.3)
				this->_transport.local.retryScid = this->_cids.identity.retry;
			}
			// Устанавливаем локальные транспортные параметры хендшейк-машине
			if(!this->_crypto.handshake.params(this->_transport.local))
				// Выводим отрицательный результат
				return status_t::ERROR;
			// Выполняем начало хендшейка (сервер ожидает ClientHello)
			if(this->_crypto.handshake.start() != status_t::OK)
				// Выводим отрицательный результат
				return status_t::ERROR;
			// Устанавливаем состояние выполнения хендшейка
			this->_core.state = state_t::HANDSHAKING;
		}
		/**
		 * Пакеты уровня приложения (1-RTT) до завершения хендшейка не обрабатываются:
		 * их разбор до подтверждения подлинности собеседника недопустим, даже когда
		 * ключи снятия защиты уже выведены. Криптографический бэкенд удерживает эти
		 * ключи до завершения хендшейка, но полагаться лишь на его тайминг нельзя -
		 * коалесцированный ранее пакет 1-RTT дождётся перехода в CONNECTED тем же
		 * разбором датаграммы, а пришедший отдельно будет переотправлен (RFC 9001 §5.7).
		 * Проверка ограничена состоянием хендшейка: в состояниях завершения пакеты
		 * уровня приложения обрабатываются особо для повтора CONNECTION_CLOSE
		 */
		if((level == level_t::APPLICATION) && (this->_core.state == state_t::HANDSHAKING)){
			// Пропускаем ранний пакет уровня приложения
			offset += header.size;
			// Продолжаем разбор датаграммы
			continue;
		}
		// Получаем ключи снятия защиты входящих пакетов уровня
		const crypto::keys_t * keys = this->_crypto.handshake.decryption(level);
		// Если ключи уровня не выведены либо уже сброшены
		if(keys == nullptr){
			// Пропускаем пакет - расшифровать невозможно
			offset += header.size;
			// Продолжаем разбор датаграммы
			continue;
		}
		// Получаем состояние пространства номеров пакетов
		auto & item = this->_spaces[static_cast <size_t> (this->space(level))];
		// Восстановленный полный номер пакета
		uint64_t pn = 0;
		// Расшифрованная нагрузка пакета в переиспользуемом буфере
		string & plain = this->_buffer.plain;
		// Код ошибки транспорта снятия защиты
		error_t oerror = error_t::NO_ERROR;
		// Флаг возможности сохранения защищённых октетов заголовка
		const bool snapshot = ((header.pnOffset + MAX_PKT_NUM_SIZE) <= header.size);
		// Сохраняем защищённые октеты заголовка для повторных попыток расшифровки
		uint8_t guarded[1 + MAX_PKT_NUM_SIZE] = {0};
		// Если октеты номера пакета помещаются в датаграмму
		if(snapshot){
			// Копируем первый октет пакета
			guarded[0] = static_cast <uint8_t> (buffer[offset]);
			// Копируем октеты номера пакета
			::memcpy(guarded + 1, buffer.data() + offset + header.pnOffset, MAX_PKT_NUM_SIZE);
		}
		// Выполняем снятие защиты пакета: защита заголовка и AEAD-расшифровка
		if(crypto::open(reinterpret_cast <uint8_t *> (buffer.data()) + offset, header.size, header.pnOffset, (item.rx.has ? item.rx.largest : 0), * keys, pn, plain, oerror) != status_t::OK){
			// Флаг успешного снятия защиты ключами другой фазы
			bool unsealed = false;
			/**
			 * Бит фазы ключей снят вместе с защитой заголовка ещё до отказа AEAD:
			 * ключ защиты заголовка при смене фазы не меняется, поэтому бит достоверен
			 * даже при неверных ключах нагрузки (RFC 9001 §6). Ключами другой фазы
			 * имеет смысл пробовать только при несовпадении бита с текущей фазой -
			 * иначе отказ вызван повреждением пакета, а не сменой ключей
			 */
			const bool phase = ((static_cast <uint8_t> (buffer[offset]) & 0x04) != 0);
			// Если пакет уровня приложения, хендшейк подтверждён и фаза ключей не совпадает
			if((level == level_t::APPLICATION) && (this->_core.flags & flags::CONFIRMED) && snapshot && (phase != this->_crypto.phase.current)){
				// Если выведены ключи следующей фазы
				if(this->_crypto.phase.ready){
					// Восстанавливаем первый защищённый октет пакета
					buffer[offset] = static_cast <char> (guarded[0]);
					// Восстанавливаем защищённые октеты номера пакета
					::memcpy(&buffer[offset + header.pnOffset], guarded + 1, MAX_PKT_NUM_SIZE);
					// Выполняем снятие защиты ключами следующей фазы (обновление ключей пиром)
					if(crypto::open(reinterpret_cast <uint8_t *> (buffer.data()) + offset, header.size, header.pnOffset, (item.rx.has ? item.rx.largest : 0), this->_crypto.phase.nextRead, pn, plain, oerror) == status_t::OK){
						// Выполняем переключение на следующую фазу ключей (RFC 9001 §6.2)
						this->promote();
						// Устанавливаем флаг успешного снятия защиты
						unsealed = true;
					}
				}
				// Если снятие защиты не выполнено и есть ключи предыдущей фазы
				if(!unsealed && this->_crypto.phase.hasPrevious){
					// Восстанавливаем первый защищённый октет пакета
					buffer[offset] = static_cast <char> (guarded[0]);
					// Восстанавливаем защищённые октеты номера пакета
					::memcpy(&buffer[offset + header.pnOffset], guarded + 1, MAX_PKT_NUM_SIZE);
					// Выполняем снятие защиты ключами предыдущей фазы (отставший пакет)
					unsealed = (crypto::open(reinterpret_cast <uint8_t *> (buffer.data()) + offset, header.size, header.pnOffset, (item.rx.has ? item.rx.largest : 0), this->_crypto.phase.prevRead, pn, plain, oerror) == status_t::OK);
				}
			}
			/**
			 * Если пакет аутентифицирован (AEAD-тег верен), но несёт ненулевые
			 * зарезервированные биты заголовка - это нарушение протокола, а не отказ
			 * расшифровки: пакет подлинный, а нарушение обязано завершить соединение,
			 * а не тратить попытку лимита целостности AEAD (RFC 9000 §17.2/§17.3.1)
			 */
			if(oerror == error_t::PROTOCOL_VIOLATION){
				// Ставим завершение соединения с нарушением протокола в очередь
				this->fail(error_t::PROTOCOL_VIOLATION);
				// Выводим отрицательный результат
				return status_t::ERROR;
			}
			// Если снятие защиты не выполнено ни одним набором ключей
			if(!unsealed){
				// Учитываем неудачное снятие защиты в лимите целостности AEAD (RFC 9001 §6.6)
				this->_crypto.aead.failures++;
				// Если лимит целостности AEAD исчерпан
				if(this->_crypto.aead.failures >= this->_crypto.aead.integrity){
					// Ставим завершение соединения в очередь - ключи более не пригодны
					this->fail(error_t::AEAD_LIMIT_REACHED);
					// Выводим отрицательный результат
					return status_t::ERROR;
				}
				// Пропускаем повреждённый либо чужой пакет (RFC 9000 §12.2)
				offset += header.size;
				// Продолжаем разбор датаграммы
				continue;
			}
		}
		// Если пакет с таким номером уже был принят
		if(this->duplicate(this->space(level), pn)){
			// Пропускаем дубликат пакета
			offset += header.size;
			// Продолжаем разбор датаграммы
			continue;
		}
		// Если клиент принял первый ответ сервера с длинным заголовком
		if((this->_core.endpoint == endpoint_t::CLIENT) && !this->_cids.identity.updated && (header.type != packet_t::ONE_RTT)){
			// Обновляем идентификатор соединения удалённого эндпоинта (RFC 9000 §7.2)
			this->_cids.identity.destination = header.scid;
			// Устанавливаем флаг обновления DCID по первому ответу сервера
			this->_cids.identity.updated = true;
		}
		// Если локальный эндпоинт завершил соединение
		if(this->_core.state == state_t::CLOSING){
			// Если фрейм CONNECTION_CLOSE уже отправлен
			if(this->_close.sent){
				// Учитываем очередной принятый пакет после отправки завершения
				this->_close.received++;
				// Если порог принятых пакетов достигнут (RFC 9000 §10.2.1)
				if(this->_close.received >= this->_close.threshold){
					// Сбрасываем счётчик принятых пакетов
					this->_close.received = 0;
					// Удваиваем порог повторной отправки (экспоненциальная выдержка)
					this->_close.threshold <<= 1;
					// Разрешаем повторную отправку фрейма CONNECTION_CLOSE
					this->_close.sent = false;
				}
			}
			/**
			 * Нагрузка принятых пакетов в состоянии завершения не разбирается:
			 * эндпоинт отвечает на них только повторным фреймом CONNECTION_CLOSE
			 * и никаких иных фреймов не обрабатывает (RFC 9000 §10.2.1). Разбор
			 * оставлял бы поверхность атаки на уже закрываемом соединении
			 */
			offset += header.size;
			// Устанавливаем флаг обработки пакета датаграммы
			processed = true;
			// Продолжаем разбор датаграммы
			continue;
		}
		// Устанавливаем флаг обработки пакета датаграммы
		processed = true;
		/**
		 * Определяем, станет ли пакет наибольшим по номеру в пространстве приложения:
		 * миграцию вправе инициировать лишь непробирующий пакет с наибольшим номером,
		 * поэтому признак снимается до регистрации его номера (RFC 9000 §9.3)
		 */
		const auto & appItem = this->_spaces[static_cast <size_t> (space_t::APPLICATION)];
		// Признак наибольшего номера пакета уровня приложения
		const bool largest = ((level == level_t::APPLICATION) && (!appItem.rx.has || (pn > appItem.rx.largest)));
		// Регистрируем принятый номер пакета в диапазонах пространства
		this->record(this->space(level), pn);
		// Признак наличия непробирующего фрейма в пакете (RFC 9000 §9.1)
		bool nonProbing = false;
		// Выполняем разбор и диспетчеризацию фреймов нагрузки пакета
		if(this->frames(level, reinterpret_cast <const uint8_t *> (plain.data()), plain.size(), nonProbing) != status_t::OK)
			// Выводим отрицательный результат
			return status_t::ERROR;
		/**
		 * Отслеживаем миграцию соединения на новый путь: адрес отправки меняется
		 * только в ответ на успешно обработанный непробирующий пакет с наибольшим
		 * номером, пришедший с нового адреса. Реакция на неаутентифицированные байты
		 * позволяла бы off-path атакующему перенаправить путь и сбросить оценки
		 * перегрузки, поэтому проверка выполняется после снятия защиты (RFC 9000 §9.3)
		 */
		if((this->_core.options & options::ROAMING) && (level == level_t::APPLICATION) && (this->_core.state == state_t::CONNECTED) && nonProbing && largest &&
		   !this->_core.address.empty() && !this->_path.address.empty() && (this->_core.address != this->_path.address)){
			/**
			 * Если выполняется проверка достижимости другого адреса: отказываемся от неё
			 * до записи нового адреса и без возврата на проверенный. Сменив адрес отправки,
			 * эндпоинт вправе бросить проверки прочих адресов, а возврат затёр бы адрес,
			 * на который соединение как раз переходит (RFC 9000 §9.3.1)
			 */
			if(this->_path.pending)
				// Выполняем отказ от проверки достижимости прежнего адреса
				this->abandon(false);
			// Запоминаем адрес нового пути соединения
			this->_path.address = this->_core.address;
			// Записываем в лог сообщение о миграции соединения на новый путь
			log::print(
				"QUIC connection migrated to a new path: %s", log::flag_t::INFO,
				this->_path.address.c_str()
			);
			// Выполняем сброс состояния пути соединения со сменой адреса удалённого эндпоинта
			this->repath(true);
			/**
			 * Возвращаем октеты вызвавшей миграцию датаграммы в лимит анти-амплификации:
			 * repath обнулил учёт нового пути, а принятая с него датаграмма - первый
			 * подтверждённый объём, дающий право на ответ проверкой пути (RFC 9000 §8.1)
			 */
			this->_amplify.received += size;
			// Начинаем проверку достижимости нового пути
			this->probe();
		}
		// Обновляем время последнего принятого и обработанного пакета (RFC 9000 §10.1)
		this->_times.idle = this->_times.now;
		/**
		 * Разрешаем однократный перезапуск отсчёта отправкой: приём пакета
		 * подтвердил, что удалённый эндпоинт жив, поэтому начатая после него
		 * активность вправе продлить соединение (RFC 9000 §10.1)
		 */
		this->_core.flags &= ~flags::IDLE_ELICITED;
		// Если сервер успешно обработал пакет уровня Handshake
		if((this->_core.endpoint == endpoint_t::SERVER) && (level == level_t::HANDSHAKE)){
			/**
			 * Успешно расшифрованный пакет Handshake подтверждает адрес клиента:
			 * лимит анти-амплификации снимается (RFC 9000 §8.1)
			 */
			this->_amplify.validated = true;
			// Возобновляем поиск размера пути после подтверждения адреса (RFC 8899)
			this->discover();
			// Если ключи уровня Initial ещё не сброшены
			if(this->_crypto.handshake.decryption(level_t::INITIAL) != nullptr)
				// Сбрасываем ключи уровня Initial (RFC 9001 §4.9.1)
				this->discard(level_t::INITIAL);
		}
		/**
		 * Если хендшейк успешно завершён - применяем параметры сразу,
		 * не дожидаясь конца датаграммы: следующие коалесцированные
		 * пакеты 1-RTT могут содержать фреймы STREAM (RFC 9000 §12.2)
		 */
		if((this->_core.state == state_t::HANDSHAKING) && (this->_crypto.handshake.state() == handshake_t::state_t::COMPLETED)){
			// Выполняем применение транспортных параметров удалённого эндпоинта
			if(!this->established())
				// Выводим отрицательный результат
				return status_t::ERROR;
			// Устанавливаем состояние установленного соединения
			this->_core.state = state_t::CONNECTED;
			/**
			 * Сбрасываем ключи уровня ранних данных: с выводом ключей уровня приложения
			 * отправка ранних пакетов запрещена. Общий метод сброса ключей здесь
			 * неприменим - уровни делят пространство номеров пакетов, и он снял бы
			 * с учёта отправленные ранние пакеты, которые ещё будут подтверждены
			 * удалённым узлом. Сервер ключи ранних данных удерживает: они у него
			 * только на чтение и позволяют разобрать переупорядоченные ранние
			 * пакеты, пришедшие после хендшейка (RFC 9001 §4.9.3)
			 */
			if((this->_core.endpoint == endpoint_t::CLIENT) && (this->_crypto.handshake.encryption(level_t::EARLY_DATA) != nullptr))
				// Сбрасываем ключи защиты исходящих пакетов уровня ранних данных
				this->_crypto.handshake.discard(level_t::EARLY_DATA);
			// Если локальный эндпоинт является сервером
			if(this->_core.endpoint == endpoint_t::SERVER){
				// Устанавливаем флаг необходимости отправки фрейма HANDSHAKE_DONE (RFC 9000 §19.20)
				this->_core.flags |= flags::HANDSHAKE_DONE;
				/**
				 * Формируем токен проверки адреса для будущих соединений: он выдаётся
				 * только при включённой проверке адреса - без неё пакет Retry не
				 * отправляется, и пропускать клиенту нечего (RFC 9000 §8.1.3)
				 */
				if(this->_token.retry && this->_token.address.empty()){
					// Идентификатор соединения токена: токен фрейма NEW_TOKEN его не несёт
					const cid_t empty;
					// Если формирование токена проверки адреса выполнено
					if(this->token(ADDRESS_TOKEN_MARK, empty, this->_token.address))
						// Устанавливаем флаг необходимости отправки фрейма NEW_TOKEN
						this->_token.queued = true;
					// Записываем предупреждение в лог - будущие соединения пройдут через пакет Retry
					else log::print("QUIC address validation token is not issued", log::flag_t::WARNING);
				}
				// Устанавливаем флаг подтверждения хендшейка (RFC 9001 §4.1.2)
				this->_core.flags |= flags::CONFIRMED;
				// Начинаем поиск размера пути зондированием (RFC 8899)
				this->discover();
				// Сбрасываем ключи уровня Handshake (RFC 9001 §4.9.2)
				this->discard(level_t::HANDSHAKE);
			}
		}
		// Переходим к следующему пакету датаграммы
		offset += header.size;
	}
	/**
	 * Если ни один пакет датаграммы обработать не удалось - датаграмма может
	 * оказаться сбросом без сохранения состояния. Проверка выполняется только
	 * здесь: для успешно обработанной датаграммы совпадение хвоста с токеном
	 * было бы случайным (RFC 9000 §10.3.1)
	 */
	if(!processed && this->stateless(data, size)){
		/**
		 * Удалённый эндпоинт утратил состояние соединения: переходим в состояние
		 * завершения молча, отправка любых пакетов далее запрещена (RFC 9000 §10.3)
		 */
		this->_core.state = state_t::DRAINING;
		// Записываем в лог сообщение о приёме сброса без сохранения состояния
		log::print("QUIC connection terminated by stateless reset", log::flag_t::WARNING);
		// Выводим положительный результат
		return status_t::OK;
	}
	// Если хендшейк завершился ошибкой и завершение соединения ещё не в очереди
	if((this->_crypto.handshake.state() == handshake_t::state_t::FAILED) && !this->_close.queued)
		// Ставим завершение соединения с ошибкой хендшейка в очередь
		this->fail(this->_crypto.handshake.error());
	// Если удалённый узел отказал в ранних данных и отказ ещё не обработан (RFC 9001 §4.6.2)
	if(!(this->_core.flags & flags::RESTORED) && this->_crypto.handshake.rejected()){
		// Устанавливаем флаг обработанного отказа в ранних данных
		this->_core.flags |= flags::RESTORED;
		// Возвращаем содержимое отправленных ранних данных в очереди отправки
		this->restore();
	}
	// Перекладываем исходящие CRYPTO-данные в буферы пространств
	this->pull();
	// Выводим ключи следующей фазы после подтверждения хендшейка (RFC 9001 §6)
	this->prepare();
	/**
	 * Сохраняем присланный сервером билет возобновления в кэш кодера: билет
	 * приходит уже после установления соединения, поэтому проверяется на каждой
	 * датаграмме, пока не будет получен и сохранён (RFC 9001 §4.6)
	 */
	this->persist();
	// Выводим положительный результат
	return status_t::OK;
}
/**
 * @brief Метод сборки исходящей UDP-датаграммы
 *
 * @param output буфер исходящей UDP-датаграммы (очищается)
 * @param now    текущее время в миллисекундах
 * @return       результат сборки (true - датаграмма готова к отправке)
 *
 */
bool awh::proto::quic::Connection::write(string & output, const uint64_t now) noexcept {
	// Очищаем буфер исходящей датаграммы
	output.clear();
	// Сбрасываем признак адресации датаграммы предпочтительному адресу
	this->_path.alternate = false;
	// Если подготовлена датаграмма без состояния (Version Negotiation либо Retry)
	if(!this->_dgram.stateless.empty()){
		// Передаём датаграмму без состояния вызывающему коду
		output.swap(this->_dgram.stateless);
		// Очищаем буфер датаграммы без состояния
		this->_dgram.stateless.clear();
		/**
		 * Учитываем отправленные октеты в контроле анти-амплификации: датаграммы
		 * без состояния всегда короче вызвавшей их датаграммы, но исключать их
		 * из учёта нельзя - иначе лимит считается по неполному объёму (RFC 9000 §8.1)
		 */
		this->_amplify.sent += output.size();
		// Выводим положительный результат
		return true;
	}
	// Если соединение не начато
	if(this->_core.state == state_t::NONE)
		// Выводим отрицательный результат
		return false;
	// Обновляем текущее время последнего вызова
	this->_times.now = now;
	// Вычисляем доступный к отправке объём данных (RFC 9000 §8.1)
	size_t capacity = this->allowance();
	// Если лимит анти-амплификации исчерпан до подтверждения адреса
	if(capacity == 0)
		// Выводим отрицательный результат - отправка запрещена
		return false;
	// Если активности на соединении ещё не было
	if(this->_times.idle == 0)
		// Начинаем отсчёт таймаута простоя с первой отправки (RFC 9000 §10.1)
		this->_times.idle = now;
	// Перекладываем исходящие CRYPTO-данные в буферы пространств
	this->pull();
	// Выводим ключи следующей фазы после подтверждения хендшейка (RFC 9001 §6)
	this->prepare();
	// Удаляем завершённые потоки приложения
	this->collect();
	/**
	 * Если завершение соединения поставлено в очередь и ещё не отправлено. Опередивший
	 * отправку приём завершения от удалённого эндпоинта её отменяет: эндпоинт в
	 * состоянии завершения удалённым узлом не вправе отправлять пакеты (RFC 9000 §10.2.2)
	 */
	if(this->_close.queued && !this->_close.sent && (this->_core.state != state_t::DRAINING)){
		/**
		 * С выведенными ключами уровня приложения довольно одного пакета 1-RTT.
		 * До этого хендшейк ещё не подтверждён, и удалённый узел может не иметь
		 * ключей старших уровней, поэтому завершение дублируется в пакетах Initial
		 * и Handshake, коалесцированных в одну датаграмму в порядке возрастания
		 * уровня - так узел прочтёт его любыми доступными ключами (RFC 9000 §10.2.3/§12.2)
		 */
		const bool application = (this->_crypto.handshake.encryption(level_t::APPLICATION) != nullptr);
		// Уровень отправки завершения после вывода ключей приложения
		static const level_t single[] = {level_t::APPLICATION};
		// Уровни отправки завершения до подтверждения хендшейка (в порядке коалесценции)
		static const level_t multiple[] = {level_t::INITIAL, level_t::HANDSHAKE};
		// Выбираем список уровней отправки завершения
		const level_t * levels = (application ? single : multiple);
		// Количество уровней отправки завершения
		const size_t count = (application ? 1 : 2);
		// Готовые к отправке уровни шифрования (у которых выведены ключи защиты)
		level_t ready[2];
		// Количество готовых уровней шифрования
		size_t total = 0;
		// Флаг наличия пакета Initial в датаграмме завершения
		bool initial = false;
		/**
		 * Отбираем уровни шифрования с выведенными ключами защиты
		 */
		for(size_t i = 0; i < count; i++){
			// Если ключи защиты исходящих пакетов уровня выведены
			if(this->_crypto.handshake.encryption(levels[i]) != nullptr){
				// Запоминаем готовый уровень шифрования
				ready[total++] = levels[i];
				// Отмечаем наличие пакета Initial в датаграмме
				initial = (initial || (levels[i] == level_t::INITIAL));
			}
		}
		// Если ни один уровень не готов - ключи недоступны
		if(total == 0)
			// Выводим отрицательный результат
			return false;
		/**
		 * Собираем и защищаем пакеты завершения в порядке возрастания уровня
		 */
		for(size_t i = 0; i < total; i++){
			// Уровень шифрования очередного пакета завершения
			const level_t level = ready[i];
			// Нагрузка пакета завершения соединения
			string payload = "";
			// Если ошибка приложения отправляется в пакете Initial или Handshake (RFC 9000 §10.2.3)
			if(this->_close.app && (level != level_t::APPLICATION))
				// Выполняем сборку фрейма CONNECTION_CLOSE с кодом APPLICATION_ERROR без причины
				frame::serialize::connectionClose(payload, static_cast <uint64_t> (error_t::APPLICATION_ERROR), 0, "", false);
			// Если завершение отправляется штатно
			else
				// Выполняем сборку фрейма CONNECTION_CLOSE (RFC 9000 §10.2.1)
				frame::serialize::connectionClose(payload, this->_close.code, 0, this->_close.reason, this->_close.app);
			// Если нагрузка меньше минимума для выборки защиты заголовка
			if(payload.size() < MIN_PAYLOAD_SIZE)
				// Дополняем нагрузку фреймами PADDING
				frame::serialize::padding(payload, MIN_PAYLOAD_SIZE - payload.size());
			/**
			 * Последний пакет датаграммы с пакетом Initial дополняется PADDING до
			 * минимального размера датаграммы: короткую датаграмму с пакетом Initial
			 * соответствующий стандарту сервер отбрасывает (RFC 9000 §14.1). Под лимитом
			 * анти-амплификации дополнение не выполняется - лимит имеет приоритет
			 */
			if(((i + 1) == total) && initial && (capacity >= MIN_INITIAL_SIZE)){
				// Получаем состояние пространства номеров пакетов уровня
				const auto & item = this->_spaces[static_cast <size_t> (this->space(level))];
				// Вычисляем размер кодирования номера пакета
				const size_t pnSize = packet::packetNumberSize(item.tx.pn, (item.hasAcked ? item.largestAcked : item.tx.pn));
				// Вычисляем размер заголовка при двухоктетном поле Length (верно для датаграмм ~1200 октетов)
				const size_t header = this->headerSize(level, MIN_INITIAL_SIZE, pnSize, this->_cids.identity.destination);
				// Вычисляем накладной размер датаграммы без нагрузки последнего пакета
				const size_t overhead = (output.size() + header + crypto::AEAD_TAG_SIZE);
				// Если нагрузку требуется нарастить до минимального размера датаграммы
				if((overhead < MIN_INITIAL_SIZE) && ((MIN_INITIAL_SIZE - overhead) > payload.size()))
					// Дополняем нагрузку фреймами PADDING до минимального размера датаграммы
					frame::serialize::padding(payload, (MIN_INITIAL_SIZE - overhead) - payload.size());
			}
			// Выполняем сборку и защиту пакета завершения, дописывая его в датаграмму
			if(!this->seal(output, level, payload, this->_cids.identity.destination)){
				// Откатываем буфер датаграммы
				output.clear();
				// Выводим отрицательный результат
				return false;
			}
		}
		// Если датаграмма завершения не помещается в доступный объём отправки
		if(output.size() > capacity){
			// Откатываем буфер датаграммы
			output.clear();
			// Выводим отрицательный результат
			return false;
		}
		// Учитываем отправленные октеты в контроле анти-амплификации
		this->_amplify.sent += output.size();
		// Устанавливаем флаг выполненной отправки фрейма CONNECTION_CLOSE
		this->_close.sent = true;
		/**
		 * Если дедлайн периода завершения ещё не взведён: период отсчитывается
		 * от первой отправки фрейма завершения, а его повторы, отправляемые
		 * в ответ на приходящие пакеты, дедлайн не отодвигают (RFC 9000 §10.2)
		 */
		if(this->_close.deadline == 0)
			// Взводим дедлайн периода завершения соединения
			this->_close.deadline = (now + (CLOSING_PERIOD * this->interval(space_t::APPLICATION)));
		// Выводим положительный результат
		return true;
	}
	// Если соединение завершается либо завершено удалённым эндпоинтом
	if((this->_core.state == state_t::CLOSING) || (this->_core.state == state_t::DRAINING))
		// Выводим отрицательный результат
		return false;
	/**
	 * Если требуется проверка достижимости предпочтительного адреса: она уходит
	 * отдельной датаграммой на сам предпочтительный адрес, а не по текущему пути,
	 * и несёт одни пробирующие фреймы. Соединение при этом продолжает работать
	 * по текущему пути - переезжать дозволено лишь на проверенный адрес
	 * (RFC 9000 §9.1/§9.6.2)
	 */
	if(this->_path.relocating && this->_path.queued && (this->_crypto.handshake.encryption(level_t::APPLICATION) != nullptr)){
		// Сбрасываем флаг необходимости отправки фрейма PATH_CHALLENGE
		this->_path.queued = false;
		// Получаем состояние пространства номеров пакетов приложения
		auto & item = this->_spaces[static_cast <size_t> (space_t::APPLICATION)];
		// Получаем переиспользуемый буфер нагрузки уровня приложения
		string & buffer = this->_buffer.payload[static_cast <size_t> (level_t::APPLICATION)];
		// Очищаем буфер от результатов предыдущей сборки
		buffer.clear();
		// Выполняем сборку фрейма PATH_CHALLENGE (RFC 9000 §19.17)
		frame::serialize::path(buffer, frame_t::PATH_CHALLENGE, this->_path.probe);
		// Вычисляем размер кодирования номера отправляемого пакета
		const size_t pnSize = packet::packetNumberSize(item.tx.pn, (item.hasAcked ? item.largestAcked : item.tx.pn));
		/**
		 * Вычисляем точные накладные расходы пакета: заголовок с номером пакета
		 * и тег AEAD. Оценка с запасом здесь неприменима - датаграмма обязана
		 * достичь минимального размера ровно (RFC 9000 §8.2.1)
		 */
		const size_t reserve = (this->headerSize(level_t::APPLICATION, MIN_INITIAL_SIZE, pnSize, this->_path.relocation) + crypto::AEAD_TAG_SIZE);
		/**
		 * Если датаграмма не достигает минимального размера: датаграмма с фреймом
		 * проверки дополняется до него - проверка подтверждает пригодность пути
		 * к переносу датаграмм именно такого размера (RFC 9000 §8.2.1)
		 */
		if((reserve + buffer.size()) < MIN_INITIAL_SIZE)
			// Дополняем нагрузку фреймами PADDING до минимального размера датаграммы
			frame::serialize::padding(buffer, MIN_INITIAL_SIZE - reserve - buffer.size());
		// Учётная запись пробирующего пакета
		sent_t meta;
		// Устанавливаем номер отправляемого пакета
		meta.pn = item.tx.pn;
		/**
		 * Устанавливаем флаг отправки пакета вне текущего пути: контроль перегрузки
		 * и оценка задержки текущего пути к пробирующему пакету на другой адрес
		 * отношения не имеют
		 */
		meta.stale = true;
		// Запоминаем управляющий фрейм в учётной записи пакета для повтора при потере
		meta.control.emplace_back(frame_t::PATH_CHALLENGE, 0);
		/**
		 * Выполняем сборку и защиту пакета идентификатором предпочтительного адреса:
		 * прежний идентификатор на новом пути позволил бы наблюдателю связать
		 * пути между собой (RFC 9000 §9.5)
		 */
		if(!this->seal(output, level_t::APPLICATION, buffer, this->_path.relocation)){
			// Очищаем буфер исходящей датаграммы
			output.clear();
			// Выводим отрицательный результат - собрать проверку не удалось
			return false;
		}
		// Устанавливаем время отправки пробирующего пакета
		meta.time = now;
		// Устанавливаем размер пробирующего пакета
		meta.size = output.size();
		// Устанавливаем время отправки последнего ack-eliciting пакета
		item.lastElicited = now;
		// Устанавливаем флаг наличия отправленных ack-eliciting пакетов
		item.hasElicited = true;
		// Добавляем учётную запись пробирующего пакета в список отправленных
		item.sent.push_back(::move(meta));
		/**
		 * Устанавливаем признак адресации датаграммы предпочтительному адресу: в учёт
		 * анти-амплификации текущего пути она не входит намеренно - уходит она не по
		 * нему. Лимит же самого предпочтительного адреса неприменим: адрес анонсирован
		 * удалённым эндпоинтом в заверенных хендшейком параметрах, подделать его
		 * посторонний не может, а поток проверок ограничен сроком отказа от них
		 * (RFC 9000 §8.1/§8.2.4/§9.6.2)
		 */
		this->_path.alternate = true;
		// Выводим положительный результат - проверка предпочтительного адреса собрана
		return true;
	}
	/**
	 * Если требуется отправка зонда размера пути: зонд собирается отдельной
	 * датаграммой увеличенного размера с фреймом PING и дополнением. Полезных
	 * данных он не несёт намеренно - путь может его не пропустить, а повторная
	 * отправка потерянных данных обошлась бы дороже (RFC 9000 §14.4)
	 */
	if(this->_pmtu.queued && (this->_pmtu.probe > this->_pmtu.size) && (this->_crypto.handshake.encryption(level_t::APPLICATION) != nullptr)){
		// Сбрасываем флаг необходимости отправки зонда размера пути
		this->_pmtu.queued = false;
		// Получаем состояние пространства номеров пакетов приложения
		auto & item = this->_spaces[static_cast <size_t> (space_t::APPLICATION)];
		// Получаем переиспользуемый буфер нагрузки уровня приложения
		string & buffer = this->_buffer.payload[static_cast <size_t> (level_t::APPLICATION)];
		// Очищаем буфер от результатов предыдущей сборки
		buffer.clear();
		// Выполняем сборку фрейма PING (RFC 9000 §19.2)
		frame::serialize::ping(buffer);
		/**
		 * Вычисляем накладные расходы пакета: заголовок с номером пакета
		 * максимальной длины и тег AEAD
		 */
		const size_t reserve = (this->headerSize(level_t::APPLICATION, this->_pmtu.probe, MAX_PKT_NUM_SIZE, this->_cids.identity.destination) + crypto::AEAD_TAG_SIZE);
		// Если зонд вместе с накладными расходами в датаграмму не помещается
		if((reserve + buffer.size()) < this->_pmtu.probe)
			// Дополняем нагрузку фреймами PADDING до размера зонда
			frame::serialize::padding(buffer, this->_pmtu.probe - reserve - buffer.size());
		// Учётная запись зонда размера пути
		sent_t meta;
		// Устанавливаем номер отправляемого зонда
		meta.pn = item.tx.pn;
		// Устанавливаем флаг отправки пакета зондом размера пути
		meta.pmtu = true;
		// Устанавливаем флаг отправки зонда с маркировкой поддержки ECN
		meta.ecn = (this->marking() != event::ecn_t::NOT_ECT);
		// Очищаем буфер исходящей датаграммы
		output.clear();
		// Выполняем сборку и защиту пакета зонда
		if(!this->seal(output, level_t::APPLICATION, buffer, this->_cids.identity.destination)){
			// Очищаем буфер исходящей датаграммы
			output.clear();
			// Выводим отрицательный результат - собрать зонд не удалось
			return false;
		}
		// Устанавливаем время отправки зонда
		meta.time = now;
		// Устанавливаем размер зонда для congestion control
		meta.size = output.size();
		// Учитываем отправленный зонд в октетах в полёте (RFC 9002 §B.2)
		this->_congestion.inflight += meta.size;
		// Устанавливаем время отправки последнего ack-eliciting пакета
		item.lastElicited = now;
		// Устанавливаем флаг наличия отправленных ack-eliciting пакетов
		item.hasElicited = true;
		// Если исходящие датаграммы помечаются поддержкой ECN
		if(meta.ecn)
			// Считаем отправленный с маркировкой зонд пространства
			item.ecnSent++;
		// Добавляем учётную запись зонда в список отправленных пакетов
		item.sent.push_back(::move(meta));
		// Учитываем отправленные октеты в контроле анти-амплификации (RFC 9000 §8.1)
		this->_amplify.sent += output.size();
		// Если зонд отправлен впервые после последнего принятого пакета
		if(!(this->_core.flags & flags::IDLE_ELICITED)){
			// Перезапускаем отсчёт таймаута простоя от момента отправки (RFC 9000 §10.1)
			this->_times.idle = now;
			// Устанавливаем флаг выполненного перезапуска отсчёта отправкой
			this->_core.flags |= flags::IDLE_ELICITED;
		}
		// Выводим положительный результат - зонд размера пути собран
		return true;
	}
	// Список уровней шифрования в порядке возрастания (RFC 9000 §12.2)
	static const level_t levels[] = {level_t::INITIAL, level_t::EARLY_DATA, level_t::HANDSHAKE, level_t::APPLICATION};
	/**
	 * @brief Структура собранного пакета датаграммы
	 *
	 */
	typedef struct Spec {
		// Уровень шифрования пакета
		level_t level;
		// Учётная запись пакета для восстановления потерь
		sent_t meta;
		// Флаг наличия ack-eliciting фреймов в нагрузке
		bool elicit;
		/**
		 * @brief Конструктор структуры собранного пакета датаграммы
		 *
		 */
		explicit Spec() noexcept : level(level_t::INITIAL), elicit(false) {}
	} spec_t;
	// Список собранных нагрузок пакетов датаграммы
	spec_t specs[4];
	// Оценка занятого размера датаграммы
	size_t used = 0;
	// Количество собранных пакетов датаграммы (не более числа уровней шифрования)
	size_t count = 0;
	// Состояние пейсинга отправки (RFC 9002 §7.7)
	auto & pacing = this->_congestion.pacing;
	// Если кредит пейсинга ещё не заведён - заводим его на полный всплеск
	if(pacing.stamp == 0){
		// Устанавливаем момент начала отсчёта пополнения кредита
		pacing.stamp = now;
		// Устанавливаем кредит пейсинга на предельный всплеск
		pacing.tokens = static_cast <double> (PACING_BURST);
	// Если с последнего обновления прошло время - пополняем кредит
	} else if(now > pacing.stamp) {
		// Пополняем кредит пропорционально прошедшему времени и ограничиваем всплеском
		pacing.tokens = (pacing.tokens + (static_cast <double> (now - pacing.stamp) * this->rate()));
		// Ограничиваем кредит пейсинга предельным всплеском
		if(pacing.tokens > static_cast <double> (PACING_BURST))
			// Устанавливаем кредит пейсинга на предельный всплеск
			pacing.tokens = static_cast <double> (PACING_BURST);
		// Запоминаем момент пополнения кредита
		pacing.stamp = now;
	}
	// Флаг отправки зондирующего пакета сверх окна перегрузки (RFC 9002 §7.5)
	const bool probe = (this->_congestion.probes > 0);
	// Флаг исчерпанного бюджета отправки периода восстановления
	bool prrBlocked = (this->_congestion.inRecovery && (this->_congestion.prr.allowance == 0));
	/**
	 * Во время восстановления бюджет PRR ограничивает размер собираемой датаграммы:
	 * пакеты Initial и ответы проверки пути дополняются до минимального размера,
	 * поэтому для них бюджетная обрезка не применяется (RFC 6937 §3, RFC 9000 §14.1)
	 */
	if(this->_congestion.inRecovery && !probe && (this->_congestion.prr.allowance > 0) && (this->_crypto.handshake.encryption(level_t::INITIAL) == nullptr) && this->_path.responses.empty()){
		// Минимальный защищённый пакет с управляющим фреймом
		const uint64_t minimal = (CONTROL_OVERHEAD + MIN_PAYLOAD_SIZE + crypto::AEAD_TAG_SIZE);
		// Если бюджета PRR не хватает даже на минимальный пакет - отправка данных запрещена
		if(this->_congestion.prr.allowance < minimal)
			// Отмечаем исчерпание бюджета PRR
			prrBlocked = true;
		// Если бюджет PRR меньше доступного объёма отправки - ограничиваем им датаграмму
		else if(this->_congestion.prr.allowance < capacity)
			// Ограничиваем объём собираемой датаграммы бюджетом PRR
			capacity = static_cast <size_t> (this->_congestion.prr.allowance);
	}
	/**
	 * Флаг запрета отправки данных: окно перегрузки исчерпано, бюджет PRR
	 * исчерпан либо кредит пейсинга меньше датаграммы (RFC 9002 §7, RFC 6937 §3)
	 */
	const bool limited = (
		((!this->_congestion.inRecovery) && (this->_congestion.inflight >= this->_congestion.window) && !probe) ||
		(this->_congestion.inRecovery && prrBlocked && !probe) ||
		((pacing.tokens < static_cast <double> (MAX_DATAGRAM_SIZE)) && !probe)
	);
	/**
	 * Перебираем список уровней шифрования
	 */
	for(auto & level : levels){
		// Если ключи защиты исходящих пакетов уровня не выведены
		if(this->_crypto.handshake.encryption(level) == nullptr)
			// Переходим к следующему уровню
			continue;
		/**
		 * Вычисляем предельные накладные расходы пакета уровня: заголовок с номером
		 * пакета максимальной длины и тег AEAD. Для пакетов Initial заголовок включает
		 * токен проверки адреса, который бывает длиннее сотни октетов, поэтому
		 * фиксированный запас здесь неприменим
		 */
		const size_t reserve = (this->headerSize(level, capacity, MAX_PKT_NUM_SIZE, this->_cids.identity.destination) + crypto::AEAD_TAG_SIZE);
		// Если в датаграмме не осталось места на пакет уровня
		if((used + reserve) >= capacity)
			// Прекращаем сборку датаграммы
			break;
		// Собираемый пакет уровня
		spec_t spec;
		// Берём учётную запись пакета из пула переиспользования
		spec.meta = this->acquire();
		// Устанавливаем уровень шифрования пакета
		spec.level = level;
		// Устанавливаем флаг отправки пакета на уровне ранних данных (RFC 9001 §4.6.2)
		spec.meta.early = (level == level_t::EARLY_DATA);
		// Получаем переиспользуемый буфер нагрузки уровня
		string & buffer = this->_buffer.payload[static_cast <size_t> (level)];
		// Очищаем буфер от результатов предыдущей сборки
		buffer.clear();
		// Выполняем сборку нагрузки пакета уровня
		if(!this->payload(level, capacity - used - reserve, buffer, spec.meta, spec.elicit, limited))
			// Переходим к следующему уровню
			continue;
		// Учитываем предельную оценку размера пакета: накладные расходы и нагрузка
		used += (reserve + buffer.size());
		// Добавляем нагрузку пакета в список сборки
		specs[count++] = ::move(spec);
	}
	// Если нагрузок для отправки нет
	if(count == 0)
		// Выводим отрицательный результат
		return false;
	// Флаг наличия пакета Initial в датаграмме
	// Флаг датаграммы, подлежащей дополнению до минимального размера
	bool expand = false;
	/**
	 * Перебираем список собранных нагрузок
	 */
	for(size_t s = 0; s < count; s++){ auto & spec = specs[s];
		// Датаграмма с пакетом Initial дополняется до минимального размера (RFC 9000 §14.1)
		expand = (expand || (spec.level == level_t::INITIAL));
		/**
		 * Перебираем управляющие фреймы нагрузки пакета
		 */
		for(auto & control : spec.meta.control)
			/**
			 * Определяем наличие фреймов проверки достижимости пути: датаграммы с ними
			 * дополняются до того же минимального размера, что и датаграммы с пакетом
			 * Initial. Проверка подтверждает не сам факт достижимости, а пригодность
			 * пути к переносу датаграмм минимального размера, поэтому короткая
			 * датаграмма проверила бы не то (RFC 9000 §8.2.1/§8.2.2)
			 */
			expand = (expand || (control.first == frame_t::PATH_CHALLENGE) || (control.first == frame_t::PATH_RESPONSE));
	}
	/**
	 * Если датаграмма подлежит дополнению и доступного объёма отправки хватает
	 * на минимальный размер: под лимитом анти-амплификации дополнение не выполняется,
	 * лимит имеет приоритет над требованием минимального размера (RFC 9000 §14.1)
	 */
	if(expand && (capacity >= MIN_INITIAL_SIZE)){
		// Количество добавленных октетов PADDING
		size_t added = 0;
		/**
		 * Выполняем итеративное дополнение датаграммы до минимального размера
		 */
		for(uint8_t i = 0; i < 4; i++){
			// Точный суммарный размер датаграммы
			size_t total = 0;
			/**
			 * Перебираем список собранных нагрузок
			 */
			for(size_t s = 0; s < count; s++){ auto & spec = specs[s];
				// Получаем состояние пространства номеров пакетов
				const auto & item = this->_spaces[static_cast <size_t> (this->space(spec.level))];
				// Получаем размер собранной нагрузки уровня
				const size_t length = this->_buffer.payload[static_cast <size_t> (spec.level)].size();
				// Вычисляем размер кодирования номера пакета
				const size_t pnSize = packet::packetNumberSize(item.tx.pn, (item.hasAcked ? item.largestAcked : item.tx.pn));
				// Суммируем точный размер пакета: заголовок + номер + нагрузка + тег AEAD
				total += (this->headerSize(spec.level, pnSize + length + crypto::AEAD_TAG_SIZE, pnSize, this->_cids.identity.destination) + length + crypto::AEAD_TAG_SIZE);
			}
			// Если датаграмма меньше минимального размера
			if(total < MIN_INITIAL_SIZE){
				// Учитываем количество добавленных октетов PADDING
				added += (MIN_INITIAL_SIZE - total);
				// Дополняем нагрузку последнего пакета фреймами PADDING
				frame::serialize::padding(this->_buffer.payload[static_cast <size_t> (specs[count - 1].level)], MIN_INITIAL_SIZE - total);
			// Если датаграмма превысила минимум из-за роста поля Length (varint)
			} else if((total > MIN_INITIAL_SIZE) && (added >= (total - MIN_INITIAL_SIZE))){
				// Учитываем количество удаляемых октетов PADDING
				added -= (total - MIN_INITIAL_SIZE);
				// Удаляем излишек фреймов PADDING из конца нагрузки
				this->_buffer.payload[static_cast <size_t> (specs[count - 1].level)].erase(this->_buffer.payload[static_cast <size_t> (specs[count - 1].level)].size() - (total - MIN_INITIAL_SIZE));
			// Если датаграмма достигла минимального размера
			} else
				// Прекращаем дополнение
				break;
		}
	}
	// Количество успешно собранных и защищённых пакетов датаграммы
	size_t assembled = 0;
	/**
	 * Первая фаза: собираем и защищаем пакеты, не трогая состояние восстановления
	 * потерь. Учётные записи фиксируются только после успешной сборки всей датаграммы
	 */
	for(; assembled < count; assembled++){
		// Получаем собираемую нагрузку
		auto & spec = specs[assembled];
		// Получаем состояние пространства номеров пакетов
		const auto & item = this->_spaces[static_cast <size_t> (this->space(spec.level))];
		// Запоминаем номер отправляемого пакета
		spec.meta.pn = item.tx.pn;
		// Смещение начала пакета в буфере датаграммы
		const size_t start = output.size();
		// Выполняем сборку и защиту пакета уровня
		if(!this->seal(output, spec.level, this->_buffer.payload[static_cast <size_t> (spec.level)], this->_cids.identity.destination))
			// Прекращаем сборку - содержимое оставшихся пакетов будет возвращено в очереди
			break;
		// Устанавливаем время отправки пакета
		spec.meta.time = now;
		// Устанавливаем размер пакета для congestion control
		spec.meta.size = (output.size() - start);
	}
	/**
	 * Если датаграмма не уместилась в доступный объём отправки - отменяем её целиком:
	 * отправка датаграммы сверх лимита анти-амплификации либо сверх размера пути
	 * недопустима, а частичная отправка нарушила бы границы пакетов
	 */
	if(output.size() > capacity){
		// Очищаем буфер датаграммы
		output.clear();
		// Отменяем все собранные пакеты
		assembled = 0;
	}
	/**
	 * Возвращаем содержимое несобранных пакетов в очереди отправки: без этого
	 * снятые с очередей CRYPTO-данные, блоки потоков и управляющие фреймы
	 * потерялись бы безвозвратно - в список отправленных они не попадают
	 */
	for(size_t i = assembled; i < count; i++){
		// Определяем пространство номеров пакетов несобранного пакета
		const space_t space = this->space(specs[i].level);
		// Возвращаем содержимое пакета в очереди отправки
		this->requeue(space, specs[i].meta);
		/**
		 * Восстанавливаем необходимость отправки подтверждения: сборка нагрузки
		 * сбрасывает флаг, а лишнее подтверждение безвредно в отличие от потерянного
		 */
		this->_spaces[static_cast <size_t> (space)].ackElicited = true;
	}
	// Если ни одного пакета собрать не удалось
	if(assembled == 0)
		// Выводим отрицательный результат
		return false;
	// Суммарный размер ack-eliciting пакетов датаграммы в октетах
	uint64_t sent = 0;
	// Флаг наличия ack-eliciting пакетов в датаграмме
	bool elicited = false;
	// Флаг наличия пакета Handshake в датаграмме
	bool handshake = false;
	// Флаг маркировки исходящей датаграммы поддержкой ECN (RFC 9000 §13.4.1)
	const bool marked = (this->marking() != event::ecn_t::NOT_ECT);
	/**
	 * Вторая фаза: фиксируем учётные записи отправленных пакетов
	 */
	for(size_t i = 0; i < assembled; i++){
		// Получаем собранную нагрузку
		auto & spec = specs[i];
		// Определяем наличие пакета Handshake в датаграмме
		handshake = (handshake || (spec.level == level_t::HANDSHAKE));
		// Получаем состояние пространства номеров пакетов
		auto & item = this->_spaces[static_cast <size_t> (this->space(spec.level))];
		// Если исходящая датаграмма помечается поддержкой ECN
		if(marked){
			// Устанавливаем флаг отправки пакета с маркировкой поддержки ECN
			spec.meta.ecn = true;
			/**
			 * Считаем отправленный с маркировкой пакет пространства: счёт ведётся
			 * по всем пакетам, а не только по учитываемым в восстановлении потерь -
			 * удалённый узел считает маркировки всех принятых (RFC 9000 §13.4.2.1)
			 */
			item.ecnSent++;
		}
		// Если пакет не содержит ack-eliciting фреймов (RFC 9002 §A.1)
		if(!spec.elicit)
			// Переходим к следующему пакету - учёт потерь для него не ведётся
			continue;
		// Учитываем отправленный пакет в октетах в полёте (RFC 9002 §B.2)
		this->_congestion.inflight += spec.meta.size;
		// Учитываем размер отправленного ack-eliciting пакета в бюджете PRR
		sent += spec.meta.size;
		// Добавляем учётную запись в список отправленных пакетов
		item.sent.push_back(::move(spec.meta));
		// Устанавливаем время отправки последнего ack-eliciting пакета
		item.lastElicited = now;
		// Устанавливаем флаг наличия отправленных ack-eliciting пакетов
		item.hasElicited = true;
		// Устанавливаем флаг наличия ack-eliciting пакетов в датаграмме
		elicited = true;
	}
	// Учитываем отправленные октеты в контроле анти-амплификации (RFC 9000 §8.1)
	this->_amplify.sent += output.size();
	// Если отправлен зондирующий пакет сверх окна перегрузки (RFC 9002 §7.5)
	/**
	 * Если ack-eliciting пакет отправлен впервые после последнего принятого:
	 * перезапускаем отсчёт таймаута простоя, иначе начатая после долгой паузы
	 * активность оборвалась бы, не дождавшись ответа удалённого эндпоинта.
	 * Повторные отправки отсчёт уже не сдвигают (RFC 9000 §10.1)
	 */
	if(elicited && !(this->_core.flags & flags::IDLE_ELICITED)){
		// Перезапускаем отсчёт таймаута простоя от момента отправки
		this->_times.idle = now;
		// Устанавливаем флаг выполненного перезапуска отсчёта отправкой
		this->_core.flags |= flags::IDLE_ELICITED;
	}
	// Если отправлены ack-eliciting пакеты и это не зондирующий пакет
	if(elicited && !probe){
		// Если период восстановления активен - учитываем отправленное в бюджете PRR
		if(this->_congestion.inRecovery){
			// Состояние пропорционального снижения скорости
			auto & prr = this->_congestion.prr;
			// Учитываем отправленные октеты периода восстановления (RFC 6937 §3)
			prr.sent += sent;
			// Списываем отправленное из остатка разрешённого бюджета
			prr.allowance = ((prr.allowance > sent) ? (prr.allowance - sent) : 0);
		}
		// Списываем отправленные октеты из кредита пейсинга (RFC 9002 §7.7)
		pacing.tokens -= static_cast <double> (output.size());
	}
	if(elicited && (this->_congestion.probes > 0))
		// Списываем разрешение на зондирующий пакет
		this->_congestion.probes--;
	// Если клиент отправил первый пакет Handshake
	if((this->_core.endpoint == endpoint_t::CLIENT) && handshake && (this->_crypto.handshake.encryption(level_t::INITIAL) != nullptr))
		// Сбрасываем ключи уровня Initial (RFC 9001 §4.9.1)
		this->discard(level_t::INITIAL);
	// Выводим положительный результат
	return true;
}
/**
 * @brief Метод получения дедлайна ближайшего события таймера (RFC 9002 §6)
 *
 * @return дедлайн ближайшего события в миллисекундах (0 - таймер не требуется)
 *
 */
uint64_t awh::proto::quic::Connection::timeout() const noexcept {
	/**
	 * Если локальный эндпоинт выдерживает период завершения соединения: до его
	 * истечения соединение живо ради повтора фрейма CONNECTION_CLOSE, поэтому
	 * дедлайном таймера является дедлайн периода (RFC 9000 §10.2)
	 */
	if(this->_core.state == state_t::CLOSING)
		// Выводим дедлайн периода завершения, а до его взведения - немедленный дедлайн
		return (this->_close.deadline > 0 ? this->_close.deadline : (this->_times.now + 1));
	// Если соединение не активно
	if((this->_core.state != state_t::HANDSHAKING) && (this->_core.state != state_t::CONNECTED))
		// Выводим нулевой дедлайн - таймер не требуется
		return 0;
	// Дедлайн ближайшего события таймера
	uint64_t result = 0;
	/**
	 * Флаг запрета отправки лимитом анти-амплификации: зондировать нечем, поэтому
	 * таймер PTO не взводится - его срабатывания лишь наращивали бы экспоненциальную
	 * выдержку вхолостую, а разблокирует отправку приём датаграммы, а не таймер
	 * (RFC 9002 §6.2.2.1)
	 */
	const bool blocked = this->stalled();
	/**
	 * Перебираем пространства номеров пакетов
	 */
	for(size_t i = 0; i < SPACES; i++){
		// Получаем состояние пространства номеров пакетов
		const auto & item = this->_spaces[i];
		// Если таймер детекта потерь пространства взведён
		if(item.hasLossTime && ((result == 0) || (item.lossTime < result)))
			// Устанавливаем дедлайн детекта потерь
			result = item.lossTime;
		// Получаем дедлайн таймера PTO пространства
		const uint64_t pto = (blocked ? 0 : this->deadline(static_cast <space_t> (i)));
		// Если таймер PTO пространства взведён
		if((pto > 0) && ((result == 0) || (pto < result)))
			// Устанавливаем дедлайн таймера PTO
			result = pto;
		// Если подтверждение приёма поставлено в очередь
		if(item.ackElicited){
			/**
			 * Вычисляем дедлайн отправки подтверждения: откладывать его дозволено не
			 * долее анонсированной локальным эндпоинтом задержки, а подтверждения
			 * пакетов хендшейка откладывать нельзя вовсе (RFC 9000 §13.2.1)
			 */
			const uint64_t ack = (item.ackTime + (((static_cast <space_t> (i) == space_t::APPLICATION) && !item.ackImmediate) ? this->_transport.local.maxAckDelay : 0));
			// Если дедлайн подтверждения является ближайшим событием
			if((result == 0) || (ack < result))
				// Устанавливаем дедлайн отправки подтверждения
				result = ack;
		}
	}
	/**
	 * Если выполняется проверка достижимости пути: по истечении её дедлайна путь
	 * признаётся непригодным, поэтому дедлайн является событием таймера
	 * (RFC 9000 §8.2.4)
	 */
	if(this->_path.pending && (this->_path.deadline > 0) && ((result == 0) || (this->_path.deadline < result)))
		// Устанавливаем дедлайн отказа от проверки достижимости пути
		result = this->_path.deadline;
	/**
	 * Если запланирован сброс ключей предыдущей фазы: по истечении дедлайна ключи
	 * подлежат удалению, поэтому дедлайн является событием таймера (RFC 9001 §6.3)
	 */
	if(this->_crypto.phase.hasPrevious && (this->_crypto.phase.discard > 0) && ((result == 0) || (this->_crypto.phase.discard < result)))
		// Устанавливаем дедлайн сброса ключей предыдущей фазы
		result = this->_crypto.phase.discard;
	/**
	 * Если данные ждут отправки, а кредит пейсинга исчерпан: ближайшим событием
	 * является пополнение кредита до размера датаграммы (RFC 9002 §7.7)
	 */
	if(this->pending() && (this->_congestion.pacing.stamp > 0) && (this->_congestion.pacing.tokens < static_cast <double> (MAX_DATAGRAM_SIZE))){
		// Время последнего обновления кредита пейсинга
		const uint64_t stamp = this->_congestion.pacing.stamp;
		// Скорость пейсинга в октетах на миллисекунду
		const double rate = this->rate();
		// Кредит пейсинга на текущий момент с учётом прошедшего времени
		double tokens = this->_congestion.pacing.tokens;
		// Текущее время для расчёта пополнения кредита
		uint64_t now = this->_times.now;
		// Если время отстаёт от момента обновления кредита - берём момент обновления
		if(now < stamp)
			// Устанавливаем время момента обновления кредита
			now = stamp;
		// Если с последнего обновления прошло время - пополняем кредит
		else if(now > stamp)
			// Пополняем кредит пропорционально прошедшему времени
			tokens += (static_cast <double> (now - stamp) * rate);
		// Если кредита всё ещё недостаточно для датаграммы
		if(tokens < static_cast <double> (MAX_DATAGRAM_SIZE)){
			// Время ожидания до пополнения кредита на датаграмму
			const uint64_t wait = static_cast <uint64_t> (::ceil((static_cast <double> (MAX_DATAGRAM_SIZE) - tokens) / (rate > 1.0e-9 ? rate : 1.0e-9)));
			// Дедлайн пополнения кредита пейсинга
			const uint64_t pacing = (now + ::max(wait, static_cast <uint64_t> (1)));
			// Если дедлайн пейсинга является ближайшим событием
			if((result == 0) || (pacing < result))
				// Устанавливаем дедлайн пейсинга
				result = pacing;
		}
	}
	// Получаем дедлайн таймаута простоя соединения (RFC 9000 §10.1)
	const uint64_t idle = this->idle();
	// Если таймаут простоя согласован и является ближайшим событием
	if((idle > 0) && ((result == 0) || (idle < result)))
		// Устанавливаем дедлайн таймаута простоя
		result = idle;
	// Выводим дедлайн ближайшего события таймера
	return result;
}
/**
 * @brief Метод обработки просроченных таймеров (RFC 9002 §6.2)
 *
 * @param now текущее время в миллисекундах
 *
 */
void awh::proto::quic::Connection::tick(const uint64_t now) noexcept {
	/**
	 * Если локальный эндпоинт выдерживает период завершения соединения: по его
	 * истечении состояние соединения подлежит освобождению, о чём вызывающий код
	 * узнаёт по переходу в завершённое состояние (RFC 9000 §10.2)
	 */
	if(this->_core.state == state_t::CLOSING){
		// Обновляем текущее время последнего вызова
		this->_times.now = now;
		// Если дедлайн периода завершения ещё не взведён
		if(this->_close.deadline == 0)
			// Взводим дедлайн периода завершения соединения
			this->_close.deadline = (now + (CLOSING_PERIOD * this->interval(space_t::APPLICATION)));
		// Если период завершения соединения истёк
		else if(now >= this->_close.deadline)
			// Переводим соединение в завершённое состояние
			this->_core.state = state_t::DRAINING;
		// Выходим из метода
		return;
	}
	// Если соединение не активно
	if((this->_core.state != state_t::HANDSHAKING) && (this->_core.state != state_t::CONNECTED))
		// Выходим из метода
		return;
	// Обновляем текущее время последнего вызова
	this->_times.now = now;
	// Получаем дедлайн таймаута простоя соединения (RFC 9000 §10.1)
	const uint64_t idle = this->idle();
	// Если таймаут простоя соединения истёк
	if((idle > 0) && (idle <= now)){
		// Завершаем соединение молча без отправки фреймов (RFC 9000 §10.1)
		this->_core.state = state_t::DRAINING;
		// Выходим из метода
		return;
	}
	/**
	 * Если истёк дедлайн удержания ключей предыдущей фазы: отставшие пакеты прежней
	 * фазы уже пришли либо признаны потерянными, поэтому ключи сбрасываются, а их
	 * материал затирается деструктором временного при обмене (RFC 9001 §6.3)
	 */
	if(this->_crypto.phase.hasPrevious && (this->_crypto.phase.discard > 0) && (now >= this->_crypto.phase.discard)){
		// Временный набор ключей для затирания сбрасываемых через деструктор
		crypto::keys_t discarded;
		// Перемещаем ключи предыдущей фазы во временный набор для затирания
		std::swap(this->_crypto.phase.prevRead, discarded);
		// Сбрасываем флаг наличия ключей предыдущей фазы
		this->_crypto.phase.hasPrevious = false;
		// Снимаем дедлайн сброса ключей предыдущей фазы
		this->_crypto.phase.discard = 0;
	}
	/**
	 * Если дедлайн проверки достижимости пути истёк: ответа не дождались, и
	 * переотправлять проверку далее незачем - путь признаётся непригодным
	 * (RFC 9000 §8.2.4)
	 */
	if(this->_path.pending && (this->_path.deadline > 0) && (now >= this->_path.deadline))
		// Выполняем отказ от проверки достижимости пути с возвратом на проверенный адрес
		this->abandon(true);
	// Флаг выполненного детекта потерь
	bool detected = false;
	/**
	 * Перебираем пространства номеров пакетов
	 */
	for(size_t i = 0; i < SPACES; i++){
		// Если таймер детекта потерь пространства просрочен
		if(this->_spaces[i].hasLossTime && (this->_spaces[i].lossTime <= now)){
			// Выполняем детект потерянных пакетов пространства
			this->detect(static_cast <space_t> (i));
			// Устанавливаем флаг выполненного детекта потерь
			detected = true;
		}
	}
	// Если детект потерь выполнен - таймер PTO не обрабатывается (RFC 9002 §6.2)
	if(detected)
		// Выходим из метода
		return;
	/**
	 * Если отправка запрещена лимитом анти-амплификации: зондирование невозможно,
	 * а счётчик срабатываний таймера PTO наращивал бы выдержку вхолостую
	 * (RFC 9002 §6.2.2.1)
	 */
	if(this->stalled())
		// Выходим из метода
		return;
	// Дедлайн просроченного таймера PTO
	uint64_t earliest = 0;
	// Пространство с просроченным таймером PTO
	space_t expired = space_t::INITIAL;
	/**
	 * Перебираем пространства номеров пакетов
	 */
	for(size_t i = 0; i < SPACES; i++){
		// Получаем дедлайн таймера PTO пространства
		const uint64_t pto = this->deadline(static_cast <space_t> (i));
		// Если таймер PTO пространства просрочен и является самым ранним
		if((pto > 0) && (pto <= now) && ((earliest == 0) || (pto < earliest))){
			// Запоминаем пространство с просроченным таймером PTO
			expired = static_cast <space_t> (i);
			// Запоминаем дедлайн просроченного таймера PTO
			earliest = pto;
		}
	}
	// Если просроченный таймер PTO найден
	if(earliest > 0){
		// Если предел экспоненциальной выдержки не достигнут
		if(this->_rtt.ptoCount < MAX_PTO_COUNT)
			// Увеличиваем счётчик срабатываний таймера PTO (RFC 9002 §6.2.1)
			this->_rtt.ptoCount++;
		// Разрешаем отправку зондирующих пакетов сверх окна перегрузки (RFC 9002 §7.5)
		this->_congestion.probes = PTO_PROBES;
		/**
		 * Детекция чёрной дыры пути по срабатыванию таймера PTO (RFC 8899 §5.4): если
		 * подтверждённый размер поднят зондированием, а полноразмерный пакет уровня
		 * приложения остаётся неподтверждённым до истечения PTO - путь мог перестать
		 * пропускать этот размер. Обычная детекция потерь тут бессильна: без единого
		 * подтверждения наибольший подтверждённый номер не продвигается, и потеря по
		 * порогу времени не начисляется. По исчерпании серии PTO размер опускается
		 */
		if((expired == space_t::APPLICATION) && (this->_pmtu.size > MAX_DATAGRAM_SIZE)){
			// Флаг наличия неподтверждённого полноразмерного пакета в полёте
			bool oversized = false;
			/**
			 * Перебираем отправленные пакеты пространства приложения
			 */
			for(const auto & sent : this->_spaces[static_cast <size_t> (space_t::APPLICATION)].sent){
				// Если пакет крупнее минимума, не является зондом размера пути и не относится к прежнему пути
				if(!sent.stale && !sent.pmtu && (sent.size > MAX_DATAGRAM_SIZE)){
					// Отмечаем наличие полноразмерного пакета в полёте
					oversized = true;
					// Прекращаем перебор
					break;
				}
			}
			// Если полноразмерный пакет остался неподтверждённым - учитываем в детекции чёрной дыры
			if(oversized)
				// Учитываем истечение PTO полноразмерного пакета в детекции чёрной дыры
				this->deflate();
		}
		// Ставим зондирующие данные пространства в очередь отправки
		this->probe(expired);
		/**
		 * Если выполняется проверка достижимости пути: повторяем её отправку. Ответа
		 * на неё нет, а ретрансмиссии фрейм проверки не подлежит - вместо потерянного
		 * отправляется новый, и так до истечения срока отказа (RFC 9000 §8.2/§13.3)
		 */
		if(this->_path.pending)
			// Ставим отправку фрейма PATH_CHALLENGE в очередь
			this->_path.queued = true;
	}
}
/**
 * @brief Метод открытия нового потока приложения (RFC 9000 §2.1)
 *
 * @param unidirectional флаг однонаправленного потока
 * @return               идентификатор потока (INVALID_STREAM - открытие невозможно)
 *
 */
uint64_t awh::proto::quic::Connection::open(const bool unidirectional) noexcept {
	// Если соединение к отправке данных приложения не готово
	if(!this->writable())
		// Выводим недопустимый идентификатор потока
		return INVALID_STREAM;
	// Получаем счётчик открытых локально потоков
	uint64_t & opened = (unidirectional ? this->_limits.openedUni : this->_limits.openedBidi);
	// Получаем лимит удалённого эндпоинта на локально открываемые потоки
	const uint64_t limit = (unidirectional ? this->_limits.maxUniRemote : this->_limits.maxBidiRemote);
	// Если лимит потоков удалённого эндпоинта исчерпан (RFC 9000 §4.6)
	if(opened >= limit){
		/**
		 * Сигнализируем удалённому эндпоинту блокировку лимитом потоков фреймом
		 * STREAMS_BLOCKED - однократно на каждое значение лимита, чтобы не наводнять
		 * повторами при частых попытках открытия (RFC 9000 §19.14)
		 */
		if(unidirectional){
			// Если блокировка при текущем лимите ещё не сигнализирована
			if(this->_limits.uniBlockedAt != limit)
				// Устанавливаем флаг необходимости отправки STREAMS_BLOCKED
				this->_limits.uniBlocked = true;
		// Если блокировка двунаправленных потоков при текущем лимите ещё не сигнализирована
		} else if(this->_limits.bidiBlockedAt != limit)
			// Устанавливаем флаг необходимости отправки STREAMS_BLOCKED
			this->_limits.bidiBlocked = true;
		// Выводим недопустимый идентификатор потока
		return INVALID_STREAM;
	}
	// Вычисляем идентификатор нового потока (RFC 9000 §2.1)
	const uint64_t sid = ((opened << 2) | (unidirectional ? 0x02 : 0x00) | ((this->_core.endpoint == endpoint_t::SERVER) ? 0x01 : 0x00));
	// Увеличиваем счётчик открытых локально потоков
	opened++;
	// Создаём состояние нового потока
	auto ret = this->_stream.list.emplace(sid, stream_data_t());
	// Устанавливаем начальный лимит приёма потока
	ret.first->second.rx.max = this->rxWindow(sid);
	// Устанавливаем начальный лимит отправки потока
	ret.first->second.tx.max = this->txWindow(sid);
	// Выводим идентификатор нового потока
	return sid;
}
/**
 * @brief Метод постановки данных потока в очередь отправки (RFC 9000 §2.2)
 *
 * @param sid  идентификатор потока
 * @param data данные потока приложения
 * @param fin  флаг завершения потока (FIN)
 * @return     результат постановки (OK/ERROR)
 *
 */
size_t awh::proto::quic::Connection::send(const uint64_t sid, string_view data, const bool fin) noexcept {
	// Если соединение к отправке данных приложения не готово
	if(!this->writable())
		// Ничего не принято
		return 0;
	// Если отправка данных в поток локальным эндпоинтом недопустима
	if(!this->sendable(sid))
		// Ничего не принято
		return 0;
	// Ищем поток по идентификатору
	auto i = this->_stream.list.find(sid);
	// Если поток не найден
	if(i == this->_stream.list.end())
		// Ничего не принято
		return 0;
	// Если отправка потока завершена либо аварийно прекращена
	if(i->second.tx.fin || i->second.tx.reset || i->second.tx.resetSent)
		// Ничего не принято
		return 0;
	// Объём данных, принимаемый в очередь: по умолчанию все переданные данные
	size_t accepted = data.size();
	/**
	 * Частичный приём по верхней водяной метке (backpressure): принимаем лишь столько,
	 * сколько влезает до метки от текущего несобранного объёма буфера. Буферизировать
	 * больше, чем движок способен держать в полёте, бессмысленно, а неограниченный буфер -
	 * латентный источник неограниченного роста памяти. Остаток приложение дописывает
	 * позже, по сигналу drained(). Верхняя метка ноль снимает ограничение
	 */
	if(this->_sendHigh > 0){
		// Текущий несобранный объём буфера отправки потока
		const size_t backlog = (i->second.tx.buffer.size() - i->second.tx.cursor);
		// Свободное место до верхней водяной метки
		const size_t room = ((this->_sendHigh > backlog) ? (this->_sendHigh - backlog) : 0);
		// Ограничиваем приём свободным местом
		accepted = ::min(accepted, room);
		/**
		 * Резервируем ёмкость буфера отправки один раз под верхнюю метку. Иначе дописывание
		 * наращивало бы строку геометрически - чередой перевыделений с копированием, дающей
		 * многократный кумулятивный расход памяти. Объём буфера метка и ограничивает, поэтому
		 * единичный резерв под неё убирает перевыделения роста: выделение один раз на поток
		 */
		if((accepted > 0) && (i->second.tx.buffer.capacity() < this->_sendHigh))
			// Резервируем ёмкость буфера отправки под верхнюю водяную метку
			i->second.tx.buffer.reserve(this->_sendHigh);
	}
	// Дописываем принятую часть данных в буфер исходящих данных потока
	if(accepted > 0)
		// Дописываем принятые данные
		i->second.tx.buffer.append(data.substr(0, accepted));
	// Признак приёма переданных данных целиком (в т.ч. пустых - для одиночного FIN)
	const bool complete = (accepted == data.size());
	// Флаг завершения потока применяется только при приёме данных целиком
	if(fin && complete)
		// Устанавливаем флаг постановки завершения потока
		i->second.tx.fin = true;
	/**
	 * Приём неполный - буфер достиг верхней метки: взводим сигнал возобновления, чтобы
	 * при падении буфера ниже нижней метки поток попал в drained() и приложение досылало
	 */
	if(!complete)
		// Взводим сигнал writable для текущего заполнения буфера
		i->second.writableNotified = false;
	// Если есть что отправлять (принятые данные либо одиночный FIN) - ставим поток в набор
	if((accepted > 0) || (fin && complete))
		// Ставим поток в набор потоков с данными к отправке
		this->pending(sid);
	// Выводим число принятых в очередь байт
	return accepted;
}
/**
 * @brief Метод назначения pull-источника данных потока (RFC 9000 §2.2)
 *
 * @param sid    идентификатор потока
 * @param source pull-источник данных тела потока
 *
 */
void awh::proto::quic::Connection::dataSource(const uint64_t sid, data_source_callback_t source) noexcept {
	// Если отправка данных в поток локальным эндпоинтом недопустима
	if(!this->sendable(sid))
		// Выходим из метода
		return;
	// Ищем поток по идентификатору
	auto i = this->_stream.list.find(sid);
	// Если поток не найден либо отправка его уже завершена/прекращена
	if((i == this->_stream.list.end()) || i->second.tx.fin || i->second.tx.reset || i->second.tx.resetSent)
		// Выходим из метода
		return;
	// Запоминаем pull-источник данных тела потока
	i->second.tx.source = ::move(source);
	// Если источник задан - ставим поток в набор к отправке: движок начнёт дозаполнять буфер
	if(i->second.tx.source)
		// Ставим поток в набор потоков с данными к отправке
		this->pending(sid);
}
/**
 * @brief Метод отправки PING приложения (проверка живости, RFC 9000 §19.2)
 *
 * @param token токен для сопоставления с ответом
 * @return      признак постановки PING к отправке
 *
 */
bool awh::proto::quic::Connection::ping(const uint64_t token) noexcept {
	// Проверка живости применима только к установленному соединению
	if(this->_core.state != state_t::CONNECTED)
		// Выводим отказ - соединение ещё не установлено либо уже закрывается
		return false;
	// Ставим токен в очередь на отправку в ближайшем пакете уровня приложения
	this->_pingTokens.push_back(token);
	// Выводим признак постановки PING в очередь
	return true;
}
/**
 * @brief Метод установки функции обратного вызова о подтверждении или потере PING приложения
 *
 * @param callback функция обратного вызова о подтверждении или потере PING приложения
 *
 */
void awh::proto::quic::Connection::on(ping_callback_t callback) noexcept {
	// Устанавливаем функцию обратного вызова
	this->_pingCallback = ::move(callback);
}
/**
 * @brief Метод постановки датаграммы приложения в очередь отправки (RFC 9221 §4)
 *
 * @param data данные датаграммы приложения
 * @return     результат постановки (ERROR - датаграммы не поддерживаются либо размер превышен)
 *
 */
awh::proto::quic::status_t awh::proto::quic::Connection::datagram(string_view data) noexcept {
	// Если соединение к отправке данных приложения не готово
	if(!this->writable())
		// Выводим отрицательный результат
		return status_t::ERROR;
	// Получаем предельный размер данных отправляемой датаграммы
	const size_t limit = this->datagrams();
	// Если удалённый узел датаграммы не принимает либо размер превышает предел
	if((limit == 0) || (data.size() > limit))
		// Выводим отрицательный результат
		return status_t::ERROR;
	/**
	 * Если очередь отправки заполнена: датаграммы flow control не подчиняются,
	 * поэтому очередь ограничена сверху, а ненадёжность доставки позволяет
	 * отбросить наиболее старую (RFC 9221 §5.3)
	 */
	if(this->_dgram.tx.size() >= MAX_QUEUED_DATAGRAMS)
		// Отбрасываем наиболее старую датаграмму очереди отправки
		this->_dgram.tx.pop_front();
	// Ставим датаграмму приложения в очередь отправки
	this->_dgram.tx.emplace_back(data);
	// Выводим положительный результат
	return status_t::OK;
}
/**
 * @brief Метод извлечения принятой датаграммы приложения (RFC 9221 §4)
 *
 * @param output буфер принятой датаграммы приложения
 * @return       результат извлечения (false - принятых датаграмм нет)
 *
 */
bool awh::proto::quic::Connection::datagram(string & output) noexcept {
	// Если принятых датаграмм приложения нет
	if(this->_dgram.rx.empty())
		// Выводим отрицательный результат
		return false;
	// Извлекаем наиболее раннюю принятую датаграмму приложения
	output = ::move(this->_dgram.rx.front());
	// Удаляем выданную датаграмму из очереди
	this->_dgram.rx.pop_front();
	// Выводим положительный результат
	return true;
}
/**
 * @brief Метод получения предельного размера отправляемой датаграммы (RFC 9221 §3)
 *
 * @return предельный размер данных отправляемой датаграммы в октетах
 *
 */
size_t awh::proto::quic::Connection::datagrams() const noexcept {
	// Получаем анонсированный удалённым узлом предел размера фрейма
	const uint64_t limit = this->_transport.remote.maxDatagramFrameSize;
	// Если удалённый узел приём датаграмм не анонсировал
	if(limit == 0)
		// Выводим нулевой предел - отправка датаграмм невозможна
		return 0;
	/**
	 * Ограничиваем предел размером, помещающимся в одну исходящую датаграмму:
	 * фрейм DATAGRAM не фрагментируется, и не помещающийся в пакет отправлен
	 * быть не может (RFC 9221 §5)
	 */
	const size_t bound = ::min(static_cast <size_t> (limit), this->_pmtu.size);
	// Предельные накладные расходы пакета уровня приложения с защитой
	const size_t reserve = (DATAGRAM_OVERHEAD + CONTROL_OVERHEAD);
	// Если предел не покрывает накладные расходы пакета и фрейма
	if(bound <= reserve)
		// Выводим нулевой предел - отправка датаграмм невозможна
		return 0;
	// Выводим предельный размер данных отправляемой датаграммы
	return (bound - reserve);
}
/**
 * @brief Метод получения списка потоков с освободившимся буфером отправки (сигнал writable)
 *
 * @param output список идентификаторов потоков, готовых принять данные
 *
 */
void awh::proto::quic::Connection::drained(vector <uint64_t> & output) noexcept {
	// Очищаем выходной список идентификаторов потоков
	output.clear();
	// Если сигналов возобновления нет - список пуст
	if(this->_stream.drained.empty())
		// Выходим из метода
		return;
	/**
	 * Переносим накопленные сигналы в выходной список и очищаем внутренний: сигнал
	 * возобновления одноразовый - на одно заполнение буфера приходится один сигнал,
	 * повторная подача до следующего заполнения не нужна (флаг writableNotified)
	 */
	output.swap(this->_stream.drained);
}
/**
 * @brief Метод получения списка потоков с данными для приложения
 *
 * @return список идентификаторов потоков с собранными данными либо завершением
 *
 */
void awh::proto::quic::Connection::readable(vector <uint64_t> & output) noexcept {
	// Очищаем список идентификаторов потоков
	output.clear();
	// Позиция записи сохраняемых записей списка готовых
	auto position = this->_stream.readable.begin();
	/**
	 * Перебираем список готовых потоков, отсеивая устаревшие записи: поток мог
	 * быть выдан приложению, сброшен либо удалён сборкой завершённых
	 */
	for(auto i = this->_stream.readable.begin(); i != this->_stream.readable.end(); ++i){
		// Ищем поток по идентификатору
		auto entry = this->_stream.list.find(* i);
		// Если поток удалён либо более не готов к выдаче
		if((entry == this->_stream.list.end()) || !this->ready(entry->second)){
			// Если поток ещё существует
			if(entry != this->_stream.list.end())
				// Снимаем отметку о присутствии в списке готовых
				entry->second.queued = false;
			// Переходим к следующей записи - устаревшая запись не сохраняется
			continue;
		}
		// Если позиция записи отстала от позиции чтения
		if(position != i)
			// Сдвигаем запись к позиции записи
			(* position) = (* i);
		// Продвигаем позицию записи
		++position;
		// Добавляем идентификатор потока в выходной список
		output.push_back(* i);
	}
	// Удаляем устаревшие записи из списка готовых
	this->_stream.readable.erase(position, this->_stream.readable.end());
}
/**
 * @brief Метод выдачи собранных данных потока приложению (RFC 9000 §2.2)
 *
 * @param sid    идентификатор потока
 * @param output собранные данные потока (дописываются)
 * @param fin    флаг завершения потока удалённым эндпоинтом (FIN)
 * @return       результат выдачи (OK/ERROR - поток неизвестен либо сброшен)
 *
 */
awh::proto::quic::status_t awh::proto::quic::Connection::receive(const uint64_t sid, string & output, bool & fin) noexcept {
	// Сбрасываем флаг завершения потока
	fin = false;
	// Ищем поток по идентификатору
	auto i = this->_stream.list.find(sid);
	// Если поток не найден либо приём данных недопустим
	if((i == this->_stream.list.end()) || !this->receivable(sid))
		// Выводим отрицательный результат
		return status_t::ERROR;
	// Получаем состояние потока
	auto & stream = i->second;
	// Если поток сброшен удалённым эндпоинтом
	if(stream.rx.reset)
		// Выводим отрицательный результат
		return status_t::ERROR;
	// Если есть собранные данные потока
	if(!stream.rx.ready.empty()){
		// Учитываем выданные данные в flow control соединения
		this->_flow.rx.consumed += stream.rx.ready.size();
		// Продвигаем учтённое смещение данных потока
		stream.rx.counted += stream.rx.ready.size();
		// Сливаем собранные данные в выходной буфер, возвращая блоки в пул
		stream.rx.ready.drain(this->_blockPool, output);
	}
	// Если поток ещё не завершён - обновляем окно приёма потока
	if(!stream.rx.fin){
		// Получаем начальный лимит приёма потока (размер окна)
		const uint64_t window = this->rxWindow(sid);
		// Если потреблено больше половины окна приёма потока
		if((stream.rx.max - stream.rx.offset) < (window / 2)){
			// Продвигаем анонсированный лимит приёма потока
			stream.rx.max = (stream.rx.offset + window);
			// Устанавливаем флаг необходимости отправки обновлённого лимита MAX_STREAM_DATA
			stream.rx.maxQueued = true;
			// Ставим поток в список ожидающих управляющих фреймов
			this->schedule(sid);
		}
	}
	// Если потреблено больше половины окна приёма соединения
	if((this->_flow.rx.max - this->_flow.rx.consumed) < (this->_transport.local.initialMaxData / 2)){
		// Продвигаем анонсированный лимит приёма данных соединения
		this->_flow.rx.max = (this->_flow.rx.consumed + this->_transport.local.initialMaxData);
		// Устанавливаем флаг необходимости отправки обновлённого лимита MAX_DATA
		this->_flow.rx.queued = true;
	}
	// Если поток завершён и все данные собраны и выданы
	if(stream.rx.fin && (stream.rx.offset == stream.rx.final)){
		// Устанавливаем флаг завершения потока
		fin = true;
		// Если завершение потока выдаётся впервые
		if(!stream.rx.finDelivered){
			// Устанавливаем флаг выданного завершения потока
			stream.rx.finDelivered = true;
			// Учитываем завершение потока удалённого эндпоинта в лимите MAX_STREAMS
			this->credit(sid, stream);
		}
	}
	// Обновляем готовность потока к выдаче данных приложению
	this->notify(sid, stream);
	// Выводим положительный результат
	return status_t::OK;
}
/**
 * @brief Метод аварийного завершения отправки потока (RFC 9000 §2.4)
 *
 * @param sid  идентификатор потока
 * @param code код ошибки приложения
 *
 */
void awh::proto::quic::Connection::reset(const uint64_t sid, const uint64_t code) noexcept {
	// Если отправка данных в поток локальным эндпоинтом недопустима
	if(!this->sendable(sid))
		// Выходим из метода
		return;
	// Ищем поток по идентификатору
	auto i = this->_stream.list.find(sid);
	// Если поток не найден либо аварийное завершение уже выполнялось
	if((i == this->_stream.list.end()) || i->second.tx.reset || i->second.tx.resetSent)
		// Выходим из метода
		return;
	// Ставим отправку фрейма RESET_STREAM в очередь
	i->second.tx.reset = true;
	// Ставим поток в список ожидающих управляющих фреймов
	this->schedule(sid);
	// Устанавливаем код ошибки приложения фрейма RESET_STREAM
	i->second.tx.resetCode = code;
	// Отбрасываем неотправленные данные потока
	i->second.tx.buffer.clear();
	// Сбрасываем курсор упакованных данных буфера
	i->second.tx.cursor = 0;
	// Сбрасываем флаг постановки завершения потока
	i->second.tx.fin = false;
}
/**
 * @brief Метод запроса прекращения передачи удалённым эндпоинтом (RFC 9000 §3.5)
 *
 * @param sid  идентификатор потока
 * @param code код ошибки приложения
 *
 */
void awh::proto::quic::Connection::stop(const uint64_t sid, const uint64_t code) noexcept {
	// Если приём данных потока локальным эндпоинтом недопустим
	if(!this->receivable(sid))
		// Выходим из метода
		return;
	// Ищем поток по идентификатору
	auto i = this->_stream.list.find(sid);
	// Если поток не найден либо запрос прекращения уже выполнялся
	if((i == this->_stream.list.end()) || i->second.stopQueued || i->second.stopSent)
		// Выходим из метода
		return;
	// Получаем состояние потока
	auto & stream = i->second;
	// Ставим отправку фрейма STOP_SENDING в очередь
	stream.stopQueued = true;
	// Ставим поток в список ожидающих управляющих фреймов
	this->schedule(sid);
	// Устанавливаем код ошибки приложения фрейма STOP_SENDING
	stream.stopCode = code;
	// Учитываем отброшенные данные как потреблённые в flow control соединения
	this->consume(stream, stream.rx.high);
	// Отбрасываем несобранные фрагменты данных потока
	stream.rx.buffer.clear();
	// Отбрасываем собранные данные потока
	stream.rx.ready.clear(this->_blockPool);
	/**
	 * Если финальный размер потока уже принят - приём завершён и данные приложению
	 * выданы не будут, поэтому лимит потоков возвращается здесь (RFC 9000 §4.6)
	 */
	if(stream.rx.fin)
		// Учитываем завершение потока удалённого эндпоинта в лимите MAX_STREAMS
		this->credit(sid, stream);
	// Обновляем готовность потока к выдаче данных приложению
	this->notify(sid, stream);
}
/**
 * @brief Метод получения списка потоков, аварийно завершённых удалённым эндпоинтом
 *
 * @param output список идентификаторов сброшенных потоков (очищается)
 *
 */
void awh::proto::quic::Connection::aborted(vector <uint64_t> & output) noexcept {
	// Очищаем выходной список идентификаторов потоков
	output.clear();
	// Если извещений о сбросе нет - список пуст
	if(this->_stream.reset.empty())
		// Выходим из метода
		return;
	/**
	 * Переносим накопленные извещения в выходной список и очищаем внутренний: извещение
	 * о сбросе одноразовое - на один принятый RESET_STREAM приходится одно извещение,
	 * повторная подача до следующего сброса не нужна
	 */
	output.swap(this->_stream.reset);
}
/**
 * @brief Метод проверки аварийного завершения потока удалённым эндпоинтом
 *
 * @param sid  идентификатор потока
 * @param code код ошибки приложения принятого фрейма RESET_STREAM
 * @return     результат проверки (true - поток сброшен удалённым эндпоинтом)
 *
 */
bool awh::proto::quic::Connection::aborted(const uint64_t sid, uint64_t & code) const noexcept {
	// Ищем поток по идентификатору
	auto i = this->_stream.list.find(sid);
	// Если поток найден и сброшен удалённым эндпоинтом
	if((i != this->_stream.list.end()) && i->second.rx.reset){
		// Устанавливаем код ошибки приложения принятого фрейма RESET_STREAM
		code = i->second.rx.resetCode;
		// Выводим положительный результат
		return true;
	}
	// Выводим отрицательный результат
	return false;
}
/**
 * @brief Метод инициирования обновления ключей уровня приложения (RFC 9001 §6)
 *
 * @return результат инициирования (OK/ERROR)
 *
 */
awh::proto::quic::status_t awh::proto::quic::Connection::rekey(const uint64_t now) noexcept {
	// Обновляем текущее время последнего вызова
	this->_times.now = now;
	// Если соединение не установлено, хендшейк не подтверждён либо ключи не выведены
	if((this->_core.state != state_t::CONNECTED) || !(this->_core.flags & flags::CONFIRMED) || !this->_crypto.phase.ready)
		// Выводим отрицательный результат
		return status_t::ERROR;
	// Получаем состояние пространства пакетов приложения
	const auto & item = this->_spaces[static_cast <size_t> (space_t::APPLICATION)];
	// Если пакет текущей фазы ещё не подтверждён (RFC 9001 §6.1)
	if(!item.hasAcked || (item.largestAcked < this->_crypto.phase.sent))
		// Выводим отрицательный результат
		return status_t::ERROR;
	// Выполняем переключение на следующую фазу ключей
	this->promote();
	// Выводим положительный результат
	return status_t::OK;
}
/**
 * @brief Метод получения бита фазы ключей уровня приложения (RFC 9001 §6)
 *
 * @return бит фазы ключей
 *
 */
bool awh::proto::quic::Connection::phase() const noexcept {
	// Выводим бит фазы ключей уровня приложения
	return this->_crypto.phase.current;
}
/**
 * @brief Метод установки лимитов AEAD текущего соединения (RFC 9001 §6.6)
 *
 * @param confidentiality предельное число пакетов на одном ключе
 * @param integrity       предельное число неудачных снятий защиты
 *
 */
void awh::proto::quic::Connection::aeadLimits(const uint64_t confidentiality, const uint64_t integrity) noexcept {
	/**
	 * Лимиты ограничиваются сверху пределами спецификации: метод способен только
	 * ужесточить проверку, но не ослабить её ниже гарантий набора (RFC 9001 §6.6)
	 */
	this->_crypto.aead.confidentiality = ((confidentiality < AEAD_CONFIDENTIALITY_LIMIT) ? confidentiality : AEAD_CONFIDENTIALITY_LIMIT);
	// Ограничиваем лимит целостности пределом спецификации
	this->_crypto.aead.integrity = ((integrity < AEAD_INTEGRITY_LIMIT) ? integrity : AEAD_INTEGRITY_LIMIT);
}
/**
 * @brief Метод сброса состояния пути соединения (RFC 9000 §9.4)
 *
 */
void awh::proto::quic::Connection::repath(const bool remote) noexcept {
	/**
	 * Окно перегрузки и оценка задержки характеризуют конкретный сетевой путь:
	 * на новом пути прежние значения неприменимы и приводят к отправке заведомо
	 * избыточного объёма данных в неизвестный по ёмкости канал
	 */
	this->_congestion.window = INITIAL_WINDOW;
	/**
	 * Списываем октеты в полёте: отправленное прежним путём ёмкость нового не
	 * занимает, а оставленный учёт запер бы отправку по новому пути окном
	 * перегрузки - в том числе проверку его достижимости (RFC 9000 §9.4)
	 */
	this->_congestion.inflight = 0;
	/**
	 * Перебираем пространства номеров пакетов
	 */
	for(size_t i = 0; i < SPACES; i++){
		/**
		 * Помечаем отправленное прежним путём: содержимое таких пакетов при потере
		 * переотправляется обычным порядком, но контроль перегрузки и оценку задержки
		 * нового пути их подтверждения и потери не затрагивают
		 */
		for(auto & packet : this->_spaces[i].sent)
			// Устанавливаем флаг отправки пакета по прежнему пути соединения
			packet.stale = true;
	}
	// Восстанавливаем начальный порог замедленного старта
	this->_congestion.threshold = VARINT_MAX;
	// Сбрасываем флаг наличия измерения задержки приёма-передачи
	this->_rtt.sampled = false;
	// Сбрасываем флаг необходимости отправки зонда
	this->_pmtu.queued = false;
	// Сбрасываем флаг подтверждённой достижимости пути
	this->_path.validated = false;
	/**
	 * Проверка поддержки ECN относится к конкретному пути: новый путь маркировку
	 * стирать не обязан, поэтому непройденная на прежнем пути проверка выполняется
	 * заново. Накопленные счётчики маркировок при этом сохраняются: удалённый
	 * эндпоинт ведёт их нарастающим итогом по пространству номеров за всё
	 * соединение, а не по пути, и обнуление локального учёта сделало бы первый же
	 * присланный им счётчик недостоверно большим - проверка провалилась бы сразу
	 * и навсегда отключила маркировку (RFC 9000 §13.4.2)
	 */
	this->_marking.failed = false;
	// Сбрасываем флаг наличия подтверждённых пакетов для оценки устойчивой перегрузки
	this->_congestion.hasAcked = false;
	// Завершаем период восстановления
	this->_congestion.inRecovery = false;
	// Сбрасываем эпоху сжатия CUBIC: новый путь начинает кривую заново
	this->_congestion.cubic.active = false;
	// Сбрасываем последнюю измеренную задержку приёма-передачи
	this->_rtt.latest = 0;
	// Сбрасываем минимальную задержку приёма-передачи
	this->_rtt.minimum = 0;
	// Сбрасываем счётчик срабатываний таймера PTO
	this->_rtt.ptoCount = 0;
	// Сбрасываем сглаженную задержку приёма-передачи
	this->_rtt.smoothed = 0;
	// Сбрасываем вариативность задержки приёма-передачи
	this->_rtt.variation = 0;
	// Сбрасываем размер собираемого зонда
	this->_pmtu.probe = 0;
	// Обнуляем количество отправленных попыток зонда
	this->_pmtu.count = 0;
	// Обнуляем счётчик детекции чёрной дыры пути
	this->_pmtu.blackhole = 0;
	/**
	 * Сбрасываем нижнюю границу периода устойчивой перегрузки: она хранит время
	 * отправки наиболее позднего подтверждённого пакета прежнего пути, которое
	 * предшествует любому пакету нового пути. Сохранённая, она отключила бы разрыв
	 * периода по подтверждениям на новом пути ровно тогда, когда потери там наиболее
	 * вероятны - на непроверенном канале (RFC 9002 §7.6)
	 */
	this->_congestion.acked = 0;
	// Сбрасываем время начала периода восстановления
	this->_congestion.recovery = 0;
	// Сбрасываем окно перед сокращением прежнего пути
	this->_congestion.cubic.prior = 0;
	// Сбрасываем время начала эпохи прежнего пути
	this->_congestion.cubic.epoch = 0;
	// Сбрасываем период K прежнего пути
	this->_congestion.cubic.period = 0;
	// Сбрасываем накопленную дробную часть прироста прежнего пути
	this->_congestion.cubic.credit = 0;
	// Сбрасываем максимальное окно прежнего пути
	this->_congestion.cubic.maximum = 0;
	// Сбрасываем Reno-дружественную оценку прежнего пути
	this->_congestion.cubic.estimate = 0;
	// Сбрасываем объём отправленных октетов прежнего пути
	this->_congestion.prr.sent = 0;
	// Сбрасываем состояние пропорционального снижения скорости прежнего пути
	this->_congestion.prr.flight = 0;
	// Сбрасываем объём подтверждённых октетов прежнего пути
	this->_congestion.prr.delivered = 0;
	// Сбрасываем остаток бюджета PRR прежнего пути
	this->_congestion.prr.allowance = 0;
	// Сбрасываем момент пополнения кредита пейсинга прежнего пути
	this->_congestion.pacing.stamp = 0;
	// Сбрасываем кредит пейсинга прежнего пути
	this->_congestion.pacing.tokens = static_cast <double> (PACING_BURST);
	/**
	 * Размер пути характеризует конкретный путь: на новом пути прежний
	 * подтверждённый размер неприменим, и поиск начинается заново от размера,
	 * который обязан пропускать любой путь (RFC 8899 §5.4)
	 */
	this->_pmtu.size = MAX_DATAGRAM_SIZE;
	// Восстанавливаем верхнюю границу поиска до заданной вызывающим кодом
	this->_pmtu.high = this->_pmtu.limit;
	/**
	 * Если сменился адрес удалённого эндпоинта: достижимости нового адреса ничто
	 * не подтверждало, а сменить его мог и посторонний, подделавший адрес
	 * отправителя - до проверки пути объём отправки на него ограничен трёхкратным
	 * объёмом принятого, иначе соединение стало бы усилителем трафика на чужой
	 * адрес. Смена лишь собственного адреса лимита не возвращает: адрес удалённого
	 * эндпоинта остаётся прежним и проверенным (RFC 9000 §8.1/§9.3.1)
	 */
	if(remote){
		// Обнуляем счётчик отправленных удалённому эндпоинту октетов
		this->_amplify.sent = 0;
		// Обнуляем счётчик принятых от удалённого эндпоинта октетов
		this->_amplify.received = 0;
		// Сбрасываем флаг подтверждённого адреса удалённого эндпоинта
		this->_amplify.validated = false;
	}
	// Учитываем выполненную смену пути соединения
	this->_path.migrations++;
	// Начинаем поиск размера нового пути зондированием (RFC 8899)
	this->discover();
}
/**
 * @brief Метод завершения переезда на предпочтительный адрес (RFC 9000 §9.6.2)
 *
 */
void awh::proto::quic::Connection::settle() noexcept {
	// Сбрасываем флаг выполняемой проверки предпочтительного адреса
	this->_path.relocating = false;
	// Ставим прежний идентификатор в очередь вывода из обращения (RFC 9000 §5.1.2)
	this->_cids.routing.retireQueue.push_back(this->_cids.routing.sequence);
	/**
	 * Перебираем список идентификаторов удалённого эндпоинта
	 */
	for(auto i = this->_cids.routing.remote.begin(); i != this->_cids.routing.remote.end(); ++i){
		// Если найден прежний идентификатор
		if(i->seq == this->_cids.routing.sequence){
			// Удаляем прежний идентификатор из списка
			this->_cids.routing.remote.erase(i);
			// Прекращаем перебор
			break;
		}
	}
	/**
	 * Перебираем список идентификаторов после удаления прежнего
	 */
	for(auto & item : this->_cids.routing.remote){
		// Если найден идентификатор предпочтительного адреса
		if(item.seq == 1){
			// Переключаем идентификатор соединения удалённого эндпоинта
			this->_cids.identity.destination = item.cid;
			// Обновляем порядковый номер текущего идентификатора
			this->_cids.routing.sequence = item.seq;
			// Устанавливаем флаг использования идентификатора
			item.used = true;
			// Прекращаем перебор
			break;
		}
	}
	// Устанавливаем флаг выполненного переезда на предпочтительный адрес
	this->_cids.identity.relocated = true;
	/**
	 * Выполняем сброс состояния пути соединения: предпочтительный адрес анонсирован
	 * самим удалённым эндпоинтом в заверенных хендшейком параметрах, подделать его
	 * посторонний не может, поэтому лимит анти-амплификации к нему неприменим
	 */
	this->repath(false);
	/**
	 * Восстанавливаем флаг подтверждённой достижимости пути: сброс состояния снял
	 * его наравне с прочим состоянием прежнего пути, но достижимость нового адреса
	 * только что подтверждена ответом на проверку - повторять её незачем
	 */
	this->_path.validated = true;
	/**
	 * Освобождаем адрес пути: соединение переезжает на предпочтительный адрес, и
	 * первая пришедшая с него датаграмма станет первичным путём, а не поводом
	 * счесть переезд подделанной сменой адреса
	 */
	this->_path.address.clear();
	// Записываем в лог сообщение о переезде на предпочтительный адрес
	log::print("QUIC connection relocated to the server preferred address", log::flag_t::INFO);
}
/**
 * @brief Метод отказа от проверки достижимости пути (RFC 9000 §8.2.4)
 *
 * @param revert признак возврата на последний проверенный адрес
 *
 */
void awh::proto::quic::Connection::abandon(const bool revert) noexcept {
	// Сбрасываем флаг ожидания ответа на проверку пути
	this->_path.pending = false;
	// Сбрасываем флаг необходимости отправки фрейма PATH_CHALLENGE
	this->_path.queued = false;
	// Сбрасываем дедлайн отказа от проверки достижимости пути
	this->_path.deadline = 0;
	/**
	 * Если проверялась достижимость предпочтительного адреса: переезд на него
	 * отменяется, а соединение остаётся на текущем пути - переезжать дозволено
	 * лишь на проверенный адрес (RFC 9000 §9.6.2)
	 */
	if(this->_path.relocating){
		// Сбрасываем флаг выполняемой проверки предпочтительного адреса
		this->_path.relocating = false;
		// Записываем в лог сообщение об отмене переезда на предпочтительный адрес
		log::print("QUIC preferred address is unreachable, connection stays on the current path", log::flag_t::WARNING);
	/**
	 * Если проверялась достижимость текущего пути: путь признаётся непригодным,
	 * но соединение не завершается - непригодность пути его разрывом не является.
	 * Адрес удалённого эндпоинта остаётся неподтверждённым, поэтому объём отправки
	 * на него ограничен лимитом анти-амплификации (RFC 9000 §8.2.4/§9.3.1)
	 *
	 * Если проверялась достижимость нового адреса удалённого эндпоинта, а прежний
	 * проверенный адрес известен: возвращаем соединение на него. Смену адреса
	 * способен подделать находящийся на пути посторонний, и без возврата одна
	 * поддельная датаграмма уводила бы соединение на недостижимый адрес насовсем
	 * (RFC 9000 §9.3.2)
	 */
	} else if(revert && !this->_path.previous.empty() && (this->_path.previous != this->_path.address)) {
		// Возвращаем соединение на последний проверенный адрес
		this->_path.address = this->_path.previous;
		// Восстанавливаем флаг подтверждённой достижимости пути
		this->_path.validated = true;
		/**
		 * Восстанавливаем флаг подтверждённого адреса удалённого эндпоинта: прежний
		 * адрес проверку уже проходил, повторять её незачем (RFC 9000 §9.3)
		 */
		this->_amplify.validated = true;
		// Записываем в лог сообщение о возврате на последний проверенный адрес
		log::print(
			"QUIC path validation failed, connection reverted to the last validated address: %s",
			log::flag_t::WARNING, this->_path.address.c_str()
		);
	/**
	 * Если возвращаться некуда: путь признаётся непригодным, но соединение не
	 * завершается - непригодность пути его разрывом не является. Адрес удалённого
	 * эндпоинта остаётся неподтверждённым, поэтому объём отправки на него ограничен
	 * лимитом анти-амплификации (RFC 9000 §8.2.4/§9.3.1)
	 */
	} else log::print("QUIC path validation failed, path is considered unusable", log::flag_t::WARNING);
}
/**
 * @brief Метод инициирования проверки достижимости пути (RFC 9000 §8.2)
 *
 * @return результат инициирования (false - проверка уже выполняется либо соединение не установлено)
 *
 */
bool awh::proto::quic::Connection::probe() noexcept {
	// Если соединение не установлено либо проверка пути уже выполняется
	if((this->_core.state != state_t::CONNECTED) || this->_path.pending)
		// Выводим отрицательный результат
		return false;
	// Выполняем генерацию случайных данных проверки достижимости пути
	if(!nts::entropy::bytes(this->_path.probe, PATH_DATA_SIZE))
		// Выводим отрицательный результат - ошибка генератора случайных чисел
		return false;
	// Устанавливаем флаг ожидания ответа на проверку пути
	this->_path.pending = true;
	// Сбрасываем флаг подтверждённой достижимости пути
	this->_path.validated = false;
	// Ставим отправку фрейма PATH_CHALLENGE в очередь
	this->_path.queued = true;
	/**
	 * Взводим дедлайн отказа от проверки: новый путь бывает длиннее прежнего,
	 * поэтому отводится троекратный интервал PTO, но не меньше троекратного
	 * интервала по начальной оценке задержки - иначе быстрый прежний путь
	 * задал бы заведомо недостижимый срок (RFC 9000 §8.2.4)
	 */
	this->_path.deadline = (this->_times.now + (3 * ::max(this->interval(space_t::APPLICATION), (3 * INITIAL_RTT))));
	// Выводим положительный результат
	return true;
}
/**
 * @brief Метод получения состояния проверки достижимости пути (RFC 9000 §8.2)
 *
 * @return состояние проверки (true - путь подтверждён ответом удалённого эндпоинта)
 *
 */
bool awh::proto::quic::Connection::validated() const noexcept {
	// Выводим состояние проверки достижимости пути
	return this->_path.validated;
}
/**
 * @brief Метод инициирования миграции соединения на новый путь (RFC 9000 §9)
 *
 * @return результат инициирования (false - соединение не установлено либо нет неиспользованных идентификаторов)
 *
 */
bool awh::proto::quic::Connection::migrate() noexcept {
	// Если соединение не установлено
	if(this->_core.state != state_t::CONNECTED)
		// Выводим отрицательный результат
		return false;
	/**
	 * Если проверка достижимости пути уже выполняется: выходим до поворота
	 * идентификатора и сброса состояния пути. Иначе неудача запуска новой проверки
	 * оставила бы соединение с повёрнутым идентификатором на сброшенном пути,
	 * достижимость которого никто не проверяет
	 */
	if(this->_path.pending)
		// Выводим отрицательный результат
		return false;
	/**
	 * Если удалённый узел запретил активную миграцию: отправлять ему с нового
	 * локального адреса запрещено. Запрет на переезд по анонсированному
	 * предпочтительному адресу не распространяется - он активной миграцией
	 * не является (RFC 9000 §9.6.3)
	 */
	if(this->_transport.remote.disableActiveMigration){
		// Записываем в лог сообщение о запрете активной миграции удалённым узлом
		log::print("QUIC active migration is disabled by peer", log::flag_t::WARNING);
		// Выводим отрицательный результат
		return false;
	}
	/**
	 * Переключаемся на неиспользованный идентификатор удалённого эндпоинта:
	 * использование прежнего идентификатора на новом пути позволило бы связать
	 * пути между собой наблюдателю (RFC 9000 §9.5)
	 */
	if(!this->rotate())
		// Выводим отрицательный результат - неиспользованных идентификаторов нет
		return false;
	/**
	 * Выполняем сброс состояния пути соединения: сменился лишь собственный адрес,
	 * поэтому проверенный адрес удалённого эндпоинта лимита анти-амплификации
	 * не возвращает (RFC 9000 §9.2)
	 */
	this->repath(false);
	// Начинаем проверку достижимости нового пути
	return this->probe();
}
/**
 * @brief Метод проверки наличия анонсированного предпочтительного адреса сервера (RFC 9000 §9.6)
 *
 * @return результат проверки
 *
 */
bool awh::proto::quic::Connection::relocatable() const noexcept {
	/**
	 * Предпочтительный адрес анонсирует только сервер и применяет только клиент:
	 * переезд возможен единожды на установленном соединении, повторный переезд
	 * анонсированного адреса под собой не имеет (RFC 9000 §9.6)
	 */
	return (
		((this->_core.endpoint == endpoint_t::CLIENT) && (this->_core.state == state_t::CONNECTED) &&
		this->_transport.remote.hasPreferredAddress && !this->_cids.identity.relocated)
	);
}
/**
 * @brief Метод извлечения предпочтительного адреса сервера (RFC 9000 §9.6)
 *
 * @param ipv6 флаг извлечения адреса семейства IPv6
 * @param ip   адрес сервера в сетевом порядке октетов (4 октета IPv4 либо 16 октетов IPv6)
 * @param port порт сервера
 * @return     результат извлечения (false - адрес семейства не анонсирован)
 *
 */
bool awh::proto::quic::Connection::preferred(const bool ipv6, string & ip, uint16_t & port) const noexcept {
	// Если предпочтительный адрес сервера не анонсирован
	if(!this->_transport.remote.hasPreferredAddress)
		// Выводим отрицательный результат
		return false;
	// Получаем анонсированный предпочтительный адрес сервера
	const auto & address = this->_transport.remote.preferredAddress;
	// Если извлекается адрес семейства IPv6
	if(ipv6){
		// Флаг наличия анонсированного адреса семейства IPv6
		bool present = false;
		/**
		 * Определяем наличие адреса: нулевой адрес означает, что для этого семейства
		 * предпочтительный адрес не анонсирован (RFC 9000 §18.2)
		 */
		for(uint8_t i = 0; (i < 16) && !present; i++)
			// Определяем ненулевой октет адреса
			present = (address.ipv6[i] != 0);
		// Если адрес семейства IPv6 не анонсирован
		if(!present)
			// Выводим отрицательный результат
			return false;
		// Устанавливаем адрес сервера в сетевом порядке октетов
		ip.assign(reinterpret_cast <const char *> (address.ipv6), 16);
		// Устанавливаем порт сервера
		port = address.ipv6Port;
	// Если извлекается адрес семейства IPv4
	} else {
		// Определяем наличие адреса семейства IPv4 по ненулевым октетам
		const bool present = ((address.ipv4[0] != 0) || (address.ipv4[1] != 0) || (address.ipv4[2] != 0) || (address.ipv4[3] != 0));
		// Если адрес семейства IPv4 не анонсирован
		if(!present)
			// Выводим отрицательный результат
			return false;
		// Устанавливаем адрес сервера в сетевом порядке октетов
		ip.assign(reinterpret_cast <const char *> (address.ipv4), 4);
		// Устанавливаем порт сервера
		port = address.ipv4Port;
	}
	// Выводим положительный результат
	return true;
}
/**
 * @brief Метод получения адреса удалённого эндпоинта текущего пути (RFC 9000 §9.3)
 *
 * @return адрес удалённого эндпоинта в заданном вызывающим кодом представлении
 *
 */
const awh::string & awh::proto::quic::Connection::path() const noexcept {
	// Выводим адрес удалённого эндпоинта текущего пути
	return this->_path.address;
}
/**
 * @brief Метод получения адресата собранной датаграммы (RFC 9000 §9.6.2)
 *
 * @return результат проверки (true - датаграмма адресована предпочтительному адресу)
 *
 */
bool awh::proto::quic::Connection::alternate() const noexcept {
	// Выводим признак адресации собранной датаграммы предпочтительному адресу
	return this->_path.alternate;
}
/**
 * @brief Метод переезда соединения на предпочтительный адрес сервера (RFC 9000 §9.6)
 *
 * @return результат инициирования переезда (false - переезд невозможен)
 *
 */
bool awh::proto::quic::Connection::relocate() noexcept {
	// Если переезд на предпочтительный адрес невозможен
	if(!this->relocatable())
		// Выводим отрицательный результат
		return false;
	// Если проверка достижимости пути уже выполняется
	if(this->_path.pending)
		// Выводим отрицательный результат
		return false;
	// Флаг наличия идентификатора предпочтительного адреса
	bool found = false;
	/**
	 * Ищем неиспользованный идентификатор предпочтительного адреса: он введён
	 * в обращение с порядковым номером 1 при применении транспортных параметров
	 * сервера (RFC 9000 §5.1.1)
	 */
	for(auto & item : this->_cids.routing.remote){
		// Если найден неиспользованный идентификатор предпочтительного адреса
		if(!item.used && (item.seq == 1)){
			// Запоминаем идентификатор соединения предпочтительного адреса
			this->_path.relocation = item.cid;
			// Устанавливаем флаг наличия идентификатора предпочтительного адреса
			found = true;
			// Прекращаем перебор
			break;
		}
	}
	// Если идентификатор предпочтительного адреса недоступен
	if(!found)
		// Выводим отрицательный результат
		return false;
	// Запоминаем состояние подтверждения достижимости текущего пути
	const bool validated = this->_path.validated;
	/**
	 * Начинаем проверку достижимости предпочтительного адреса, не переключая на него
	 * соединение: переезжать дозволено лишь на проверенный адрес, поэтому до ответа
	 * удалённого эндпоинта соединение продолжает работать по текущему пути, а на
	 * предпочтительный адрес уходят одни пробирующие датаграммы (RFC 9000 §9.6.2)
	 */
	if(!this->probe())
		// Выводим отрицательный результат
		return false;
	/**
	 * Восстанавливаем подтверждение достижимости текущего пути: проверяется другой
	 * адрес - предпочтительный, - а текущий путь остаётся прежним и проверку уже
	 * проходил. Снятое подтверждение осталось бы снятым и при отказе от переезда,
	 * выставляя исправный путь непроверенным
	 */
	this->_path.validated = validated;
	// Устанавливаем флаг выполняемой проверки предпочтительного адреса
	this->_path.relocating = true;
	// Выводим положительный результат
	return true;
}
/**
 * @brief Метод получения количества обслуживаемых потоков приложения
 *
 * @return количество обслуживаемых потоков приложения
 *
 */
size_t awh::proto::quic::Connection::streams() const noexcept {
	// Выводим количество обслуживаемых потоков приложения
	return this->_stream.list.size();
}
/**
 * @brief Метод установки санитарной границы анонсируемого начального лимита потоков (RFC 9000 §4.6)
 *
 * @param limit верхняя граница анонсируемого начального лимита потоков одного направления
 *
 */
void awh::proto::quic::Connection::streams(const uint64_t limit) noexcept {
	/**
	 * Ограничиваем границу протокольным максимумом кодируемого лимита: значение
	 * задаёт окно конкурентности потоков удалённого эндпоинта и должно применяться
	 * до установки транспортных параметров методом params() (RFC 9000 §4.6/§19.11)
	 */
	this->_limits.cap = ::min(limit, MAX_STREAMS_LIMIT);
}
/**
 * @brief Метод получения количества выполненных смен пути соединения
 *
 * @return количество выполненных смен пути
 *
 */
uint64_t awh::proto::quic::Connection::migrations() const noexcept {
	// Выводим количество выполненных смен пути соединения
	return this->_path.migrations;
}
/**
 * @brief Метод получения подтверждённого размера исходящей датаграммы (RFC 8899)
 *
 * @return подтверждённый размер исходящей датаграммы в октетах
 *
 */
size_t awh::proto::quic::Connection::pmtu() const noexcept {
	// Выводим подтверждённый размер исходящей датаграммы
	return this->_pmtu.size;
}
/**
 * @brief Метод установки верхней границы поиска размера пути (RFC 8899 §5.1)
 *
 * @param limit верхняя граница размера исходящей датаграммы в октетах
 *
 */
void awh::proto::quic::Connection::pmtu(const size_t limit) noexcept {
	/**
	 * Опускаем заданную вызывающим кодом границу поиска: размер, который обязан
	 * пропускать любой путь, границей снизу остаётся в любом случае (RFC 9000 §14.1)
	 */
	this->_pmtu.limit = ::max(::min(this->_pmtu.limit, limit), static_cast <size_t> (MAX_DATAGRAM_SIZE));
	// Опускаем рабочую границу поиска до заданной вызывающим кодом
	this->_pmtu.high = ::min(this->_pmtu.high, this->_pmtu.limit);
	// Продвигаем поиск размера пути с учётом новой границы
	this->discover();
}
/**
 * @brief Метод ротации идентификатора соединения удалённого эндпоинта (RFC 9000 §5.1.1)
 *
 * @return результат ротации (false - неиспользованных идентификаторов нет)
 *
 */
bool awh::proto::quic::Connection::rotate() noexcept {
	// Если соединение не установлено
	if(this->_core.state != state_t::CONNECTED)
		// Выводим отрицательный результат
		return false;
	// Порядковый номер неиспользованного идентификатора удалённого эндпоинта
	uint64_t next = 0;
	// Флаг наличия неиспользованного идентификатора
	bool found = false;
	/**
	 * Перебираем список идентификаторов удалённого эндпоинта
	 */
	for(auto & item : this->_cids.routing.remote){
		/**
		 * Если найден первый неиспользованный идентификатор: идентификатор с порядковым
		 * номером 1 закреплён за предпочтительным адресом сервера и для обычной смены
		 * пути непригоден - забрав его, соединение сделало бы переезд невозможным
		 * (RFC 9000 §5.1.1/§9.6.1)
		 */
		if(!item.used && !found && !this->reserved(item.seq)){
			// Запоминаем порядковый номер неиспользованного идентификатора
			next = item.seq;
			// Устанавливаем флаг наличия неиспользованного идентификатора
			found = true;
		}
	}
	// Если неиспользованных идентификаторов нет
	if(!found)
		// Выводим отрицательный результат
		return false;
	// Ставим прежний идентификатор в очередь вывода из обращения (RFC 9000 §5.1.2)
	this->_cids.routing.retireQueue.push_back(this->_cids.routing.sequence);
	/**
	 * Перебираем список идентификаторов удалённого эндпоинта
	 */
	for(auto i = this->_cids.routing.remote.begin(); i != this->_cids.routing.remote.end(); ++i){
		// Если найден прежний идентификатор
		if(i->seq == this->_cids.routing.sequence){
			// Удаляем прежний идентификатор из списка
			this->_cids.routing.remote.erase(i);
			// Прекращаем перебор
			break;
		}
	}
	/**
	 * Перебираем список идентификаторов после удаления прежнего
	 */
	for(auto & item : this->_cids.routing.remote){
		// Если найден новый идентификатор
		if(item.seq == next){
			// Переключаем идентификатор соединения удалённого эндпоинта
			this->_cids.identity.destination = item.cid;
			// Обновляем порядковый номер текущего идентификатора
			this->_cids.routing.sequence = item.seq;
			// Устанавливаем флаг использования идентификатора
			item.used = true;
			// Прекращаем перебор
			break;
		}
	}
	// Выводим положительный результат
	return true;
}
/**
 * @brief Метод получения окна перегрузки congestion control (RFC 9002 §7)
 *
 * @return окно перегрузки в октетах
 *
 */
uint64_t awh::proto::quic::Connection::cwnd() const noexcept {
	// Выводим окно перегрузки
	return this->_congestion.window;
}
/**
 * @brief Метод получения количества неподтверждённых октетов в полёте
 *
 * @return количество неподтверждённых октетов в полёте
 *
 */
uint64_t awh::proto::quic::Connection::inflight() const noexcept {
	// Выводим количество неподтверждённых октетов в полёте
	return this->_congestion.inflight;
}
/**
 * @brief Метод завершения соединения приложением (RFC 9000 §10.2)
 *
 * @param code   код ошибки приложения
 * @param reason человекочитаемая причина завершения
 *
 */
void awh::proto::quic::Connection::close(const uint64_t code, string_view reason) noexcept {
	// Если завершение соединения ещё не поставлено в очередь
	if(!this->_close.queued && (this->_core.state != state_t::NONE) && (this->_core.state != state_t::DRAINING)){
		// Устанавливаем код ошибки завершения соединения
		this->_close.code = code;
		// Устанавливаем флаг ошибки приложения
		this->_close.app = true;
		// Устанавливаем причину завершения соединения
		this->_close.reason.assign(reason);
		// Устанавливаем флаг постановки завершения соединения в очередь
		this->_close.queued = true;
		// Устанавливаем состояние завершения соединения
		this->_core.state = state_t::CLOSING;
	}
}
/**
 * @brief Метод получения состояния соединения
 *
 * @return состояние соединения
 *
 */
awh::proto::quic::Connection::state_t awh::proto::quic::Connection::state() const noexcept {
	// Выводим состояние соединения
	return this->_core.state;
}
/**
 * @brief Метод получения кода ошибки транспорта соединения
 *
 * @return код ошибки транспорта (NO_ERROR - ошибки нет)
 *
 */
awh::proto::quic::error_t awh::proto::quic::Connection::error() const noexcept {
	// Выводим код ошибки транспорта соединения
	return this->_core.error;
}
/**
 * @brief Метод получения идентификатора соединения локального эндпоинта
 *
 * @return идентификатор соединения локального эндпоинта
 *
 */
const awh::proto::quic::cid_t & awh::proto::quic::Connection::scid() const noexcept {
	// Выводим идентификатор соединения локального эндпоинта
	return this->_cids.identity.source;
}
/**
 * @brief Метод извлечения изменений набора идентификаторов локального эндпоинта
 *
 * @param added   идентификаторы, введённые в обращение
 * @param removed идентификаторы, выведенные из обращения
 *
 */
void awh::proto::quic::Connection::issued(vector <cid_t> & added, vector <cid_t> & removed) noexcept {
	// Выполняем очистку списка введённых в обращение идентификаторов
	added.clear();
	// Выполняем очистку списка выведенных из обращения идентификаторов
	removed.clear();
	// Если накоплены введённые в обращение идентификаторы
	if(!this->_cids.routing.added.empty())
		// Выполняем выдачу введённых в обращение идентификаторов
		added.swap(this->_cids.routing.added);
	// Если накоплены выведенные из обращения идентификаторы
	if(!this->_cids.routing.removed.empty())
		// Выполняем выдачу выведенных из обращения идентификаторов
		removed.swap(this->_cids.routing.removed);
}
/**
 * @brief Метод получения идентификатора соединения удалённого эндпоинта
 *
 * @return идентификатор соединения удалённого эндпоинта
 *
 */
const awh::proto::quic::cid_t & awh::proto::quic::Connection::dcid() const noexcept {
	// Выводим идентификатор соединения удалённого эндпоинта
	return this->_cids.identity.destination;
}
/**
 * @brief Метод доступа к машине криптографического хендшейка
 *
 * @return машина криптографического хендшейка
 *
 */
const awh::proto::quic::handshake_t & awh::proto::quic::Connection::handshake() const noexcept {
	// Выводим машину криптографического хендшейка
	return this->_crypto.handshake;
}
/**
 * @brief Конструктор класса соединения QUIC (RFC 9000 §5)
 *
 * @param endpoint роль локального эндпоинта на соединении
 * @param ctx      идентификатор шаблона контекста безопасности
 *
 */
awh::proto::quic::Connection::Connection(const endpoint_t endpoint, const tls::coder::id_t ctx) noexcept :
 _persisted(false), _sendLow(0), _sendHigh(0), _ctx(ctx), _core(endpoint), _amplify(endpoint),
 _crypto(endpoint, ctx), _pingCallback(nullptr) {}

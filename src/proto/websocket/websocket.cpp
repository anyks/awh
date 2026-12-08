/**
 * @file websocket.cpp
 * @date 2026-12-08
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
 * @brief Реализация базового класса протокола WebSocket (RFC 6455) — разбор и сборка кадров,
 *        маскирование по роли стороны, досборка потока и границ сообщений, выработка ключей рукопожатия
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартные заголовочные файлы
 */
#include <random>
#include <cstring>
#include <climits>

/**
 * Подключаем заголовочный файл проекта
 */
#include <sys/log.hpp>

/**
 * Подключаем заголовочный файл модуля
 */
#include <proto/websocket/websocket.hpp>

/**
 * Используем стандартное пространство имён
 */
using namespace std;

/**
 * @brief Инкапсулируем вспомогательные функции в пространство имён
 *
 */
namespace {
	/**
	 * @brief Буфер временного хранения собираемого кадра
	 *
	 */
	static thread_local vector <uint8_t> __awh_frame__;

	/**
	 * @brief Функция проверки управляющего кода операции
	 *
	 * @param opcode код операции кадра
	 * @return       признак управляющего кадра
	 *
	 */
	static constexpr bool __awh_is_control__(const uint8_t opcode) noexcept {
		// Управляющими считаются коды от закрытия и выше (RFC 6455 §5.2)
		return (opcode >= 0x08);
	}
	/**
	 * @brief Функция проверки известного кода операции
	 *
	 * @param opcode код операции кадра
	 * @return       признак известного кода операции
	 *
	 */
	static constexpr bool __awh_is_known_opcode__(const uint8_t opcode) noexcept {
		/**
		 * Перечисляем коды, определённые RFC 6455, прочие зарезервированы
		 */
		switch(opcode){
			// Продолжение, текст и двоичные данные — кадры данных
			case 0x00:
			case 0x01:
			case 0x02:
			// Закрытие, проверка и ответ — управляющие кадры
			case 0x08:
			case 0x09:
			case 0x0A:
				// Код операции известен протоколу
				return true;
			// Прочие коды зарезервированы и подлежат отказу
			default:
				// Код операции протоколу не известен
				return false;
		}
	}
	/**
	 * @brief Функция заполнения буфера случайными байтами
	 *
	 * @param data буфер для заполнения случайными байтами
	 * @param size размер буфера для заполнения
	 *
	 */
	static __AWH_INLINE__ void __awh_fill_random__(uint8_t * data, const size_t size) noexcept {
		// Источник энтропии для ключей маскирования и рукопожатия
		random_device entropy;
		// Равномерное распределение байтов в полном диапазоне октета
		uniform_int_distribution <uint16_t> distribution(0, 255);
		/**
		 * Заполняем буфер случайными октетами
		 */
		for(size_t index = 0; index < size; index++)
			// Записываем очередной случайный октет
			data[index] = static_cast <uint8_t> (distribution(entropy));
	}
};

/**
 * @brief Конструктор
 *
 */
awh::proto::Websocket::Frame::Frame() noexcept :
 fin(true), rsv1(false), rsv2(false), rsv3(false),
 mask(false), opcode(opcode_t::TEXT),
 maskingKey{0, 0, 0, 0} {}

/**
 * @brief Конструктор
 *
 */
awh::proto::Websocket::Context::Context() noexcept :
 closed(false), consumed(0), role(role_t::CLIENT),
 state(state_t::NONE), framing(framing_t::STREAM),
 closeCode(close_t::NORMAL),
 messageOpcode(opcode_t::CONTINUATION) {}

/**
 * @brief Конструктор
 *
 */
awh::proto::Websocket::Handshake::Handshake() noexcept : version(WS_VERSION) {}

/**
 * @brief Метод сборки одного кадра в поток
 *
 * @param buffer указатель на буфер для извлечения данных
 * @param size   ссылка на размер буфера для извлечения данных
 * @param ctx    объект для установки параметров кадра
 * @return       результат сборки кадра
 *
 */
bool awh::proto::Websocket::encodeFrame(uint8_t ** buffer, size_t & size, ctx_t & ctx) const noexcept {
	// Результат работы функции
	bool result = false;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Обнуляем размер собираемого буфера
		size = 0;
		// Если буфер для извлечения не передан
		if(buffer == nullptr)
			// Сообщаем о неудачной сборке
			return false;
		// Управляющий кадр не несёт нагрузку свыше 125 октетов
		if(::__awh_is_control__(static_cast <uint8_t> (ctx.frame.opcode)) && (ctx.frame.payload.size() > WS_MAX_CONTROL_PAYLOAD))
			// Сообщаем о неудачной сборке
			return false;
		// Управляющий кадр обязан быть завершающим
		if(::__awh_is_control__(static_cast <uint8_t> (ctx.frame.opcode)) && !ctx.frame.fin)
			// Сообщаем о неудачной сборке
			return false;
		// Очищаем буфер собираемого кадра
		::__awh_frame__.clear();
		// Клиент маскирует исходящие кадры, сервер не маскирует
		const bool mask = (ctx.role == role_t::CLIENT);
		// Собираем первый октет из признаков и кода операции
		uint8_t first = static_cast <uint8_t> (ctx.frame.opcode);
		// Если кадр завершающий
		if(ctx.frame.fin)
			// Ставим бит завершающего кадра
			first |= 0x80;
		// Добавляем первый октет в буфер
		::__awh_frame__.push_back(first);
		// Размер полезной нагрузки кадра
		const size_t payload = ctx.frame.payload.size();
		// Собираем второй октет из признака маскирования и длины
		uint8_t second = (mask ? 0x80 : 0x00);
		// Если длина умещается в семь бит
		if(payload <= 125)
			// Добавляем длину во второй октет
			second |= static_cast <uint8_t> (payload);
		// Если длина кодируется шестнадцатью битами
		else if(payload <= 0xFFFF)
			// Ставим признак расширенной длины
			second |= 126;
		// Если длина кодируется шестьюдесятью четырьмя битами
		else
			// Ставим признак расширенной длины
			second |= 127;
		// Добавляем второй октет в буфер
		::__awh_frame__.push_back(second);
		// Если длина кодируется шестнадцатью битами
		if(payload > 125 && payload <= 0xFFFF){
			// Добавляем старший октет длины в сетевом порядке
			::__awh_frame__.push_back(static_cast <uint8_t> ((payload >> 8) & 0xFF));
			// Добавляем младший октет длины
			::__awh_frame__.push_back(static_cast <uint8_t> (payload & 0xFF));
		// Если длина кодируется шестьюдесятью четырьмя битами
		} else if(payload > 0xFFFF) {
			/**
			 * Добавляем восемь октетов длины в сетевом порядке
			 */
			for(size_t index = 0; index < 8; index++)
				// Добавляем очередной октет длины от старшего к младшему
				::__awh_frame__.push_back(static_cast <uint8_t> ((static_cast <uint64_t> (payload) >> ((7 - index) * 8)) & 0xFF));
		}
		// Если кадр маскируется
		if(mask){
			// Вырабатываем случайный ключ маскирования
			::__awh_fill_random__(ctx.frame.maskingKey, 4);
			/**
			 * Добавляем ключ маскирования в заголовок
			 */
			for(size_t index = 0; index < 4; index++)
				// Добавляем очередной октет ключа
				::__awh_frame__.push_back(ctx.frame.maskingKey[index]);
		}
		// Запоминаем позицию начала полезной нагрузки
		const size_t offset = ::__awh_frame__.size();
		// Добавляем полезную нагрузку в буфер
		::__awh_frame__.insert(::__awh_frame__.end(), ctx.frame.payload.begin(), ctx.frame.payload.end());
		// Если кадр маскируется
		if(mask){
			/**
			 * Накладываем маскирование на полезную нагрузку
			 */
			for(size_t index = 0; index < payload; index++)
				// Исключаем октет нагрузки ключом маскирования
				::__awh_frame__[offset + index] ^= ctx.frame.maskingKey[index % 4];
		}
		// Отдаём указатель на собранный кадр
		(* buffer) = ::__awh_frame__.data();
		// Отдаём размер собранного кадра
		size = ::__awh_frame__.size();
		// Сообщаем об успешной сборке
		result = true;
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {size}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
		// Обнуляем размер за неудачной сборкой
		size = 0;
		// Сообщаем о неудачной сборке
		result = false;
	}
	// Выводим результат
	return result;
}
/**
 * @brief Метод разбора одного кадра из потока
 *
 * @param buffer бинарный буфер входящих данных
 * @param size   размер бинарного буфера входящих данных
 * @param ctx    объект для извлечения параметров кадра
 * @return       результат разбора кадра
 *
 */
bool awh::proto::Websocket::decodeFrame(const void * buffer, const size_t size, ctx_t & ctx) const noexcept {
	// Результат работы функции
	bool result = false;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Сбрасываем размер поглощённых данных
		ctx.consumed = 0;
		// Размер разбираемых октетов
		size_t length = size;
		// Буфер досборки кадра в потоковом режиме
		vector <uint8_t> assembled;
		// Указатель на разбираемые октеты
		const uint8_t * data = static_cast <const uint8_t *> (buffer);
		// Если транспорт потоковый и остался недособранный кадр
		if((ctx.framing == framing_t::STREAM) && !ctx.pending.empty()){
			// Переносим остаток прошлого разбора в начало буфера
			assembled.assign(ctx.pending.begin(), ctx.pending.end());
			// Если новые октеты переданы
			if((data != nullptr) && (size > 0))
				// Добавляем новые октеты к остатку
				assembled.insert(assembled.end(), data, data + size);
			// Переводим разбор на собранный буфер
			data = assembled.data();
			// Принимаем размер собранного буфера за разбираемый
			length = assembled.size();
		}
		// Если разбираемые октеты отсутствуют
		if((data == nullptr) || (length == 0)){
			// Ставим состояние ожидания данных
			ctx.state = state_t::INCOMPLETE;
			// Сообщаем об успехе ожидания
			return true;
		}
		// Определяем полный размер кадра
		const size_t frame = frameSize(data, length);
		// Если кадр некорректный
		if(frame == SIZE_MAX){
			// Ставим состояние бракованных данных
			ctx.state = state_t::BAD;
			// Сообщаем о неудачном разборе
			return false;
		}
		// Если кадр неполный
		if(frame == 0){
			// В потоковом режиме сохраняем остаток для досборки
			if(ctx.framing == framing_t::STREAM)
				// Запоминаем недособранные октеты
				ctx.pending.assign(data, data + length);
			// Ставим состояние ожидания данных
			ctx.state = state_t::INCOMPLETE;
			// Сообщаем об успехе ожидания
			return true;
		}
		// В режиме сообщений граница сообщения обязана совпасть с кадром
		if((ctx.framing == framing_t::MESSAGE) && (frame != length)){
			// Ставим состояние бракованных данных
			ctx.state = state_t::BAD;
			// Сообщаем о неудачном разборе
			return false;
		}
		// Выделяем признак завершающего кадра
		ctx.frame.fin = ((data[0] & 0x80) != 0);
		// Выделяем зарезервированный бит расширения RSV1
		ctx.frame.rsv1 = ((data[0] & 0x40) != 0);
		// Выделяем зарезервированный бит расширения RSV2
		ctx.frame.rsv2 = ((data[0] & 0x20) != 0);
		// Выделяем зарезервированный бит расширения RSV3
		ctx.frame.rsv3 = ((data[0] & 0x10) != 0);
		// Выделяем код операции кадра
		ctx.frame.opcode = static_cast <opcode_t> (data[0] & 0x0F);
		// Выделяем признак маскирования
		ctx.frame.mask = ((data[1] & 0x80) != 0);
		// Выделяем младшие семь бит длины
		const uint8_t shortLength = data[1] & 0x7F;
		// Размер заголовка без ключа маскирования
		size_t header = 2;
		// Размер полезной нагрузки
		uint64_t payload = shortLength;
		// Если длина закодирована шестнадцатью битами
		if(shortLength == 126){
			// Собираем длину в сетевом порядке
			payload = (static_cast <uint64_t> (data[2]) << 8) | static_cast <uint64_t> (data[3]);
			// Учитываем расширенную длину
			header = 4;
		// Если длина закодирована шестьюдесятью четырьмя битами
		} else if(shortLength == 127) {
			// Обнуляем собираемую длину
			payload = 0;
			/**
			 * Собираем длину из восьми октетов
			 */
			for(size_t index = 0; index < 8; index++)
				// Добавляем очередной октет длины
				payload = (payload << 8) | static_cast <uint64_t> (data[2 + index]);
			// Учитываем расширенную длину
			header = 10;
		}
		// Клиент обязан маскировать, серверу маскирование запрещено (RFC 6455 §5.3)
		const bool expectMask = (ctx.role == role_t::SERVER);
		// Если признак маскирования не соответствует роли собеседника
		if(ctx.frame.mask != expectMask){
			// Ставим состояние бракованных данных
			ctx.state = state_t::BAD;
			// Сообщаем о неудачном разборе
			return false;
		}
		// Если кадр маскирован
		if(ctx.frame.mask){
			// Переносим ключ маскирования из заголовка
			::memcpy(ctx.frame.maskingKey, data + header, 4);
			// Учитываем ключ маскирования в заголовке
			header += 4;
		}
		// Управляющий кадр обязан быть завершающим (RFC 6455 §5.5)
		if(::__awh_is_control__(static_cast <uint8_t> (ctx.frame.opcode)) && !ctx.frame.fin){
			// Ставим состояние бракованных данных
			ctx.state = state_t::BAD;
			// Сообщаем о неудачном разборе
			return false;
		}
		// Извлекаем полезную нагрузку кадра
		ctx.frame.payload.assign(data + header, data + header + static_cast <size_t> (payload));
		// Если полезная нагрузка маскирована
		if(ctx.frame.mask){
			/**
			 * Снимаем маскирование полезной нагрузки
			 */
			for(size_t index = 0; index < ctx.frame.payload.size(); index++)
				// Исключаем октет ключом маскирования по модулю четыре
				ctx.frame.payload[index] ^= ctx.frame.maskingKey[index % 4];
		}
		// Запоминаем размер поглощённых октетов
		ctx.consumed = frame;
		// В потоковом режиме сохраняем остаток за пределами кадра
		if(ctx.framing == framing_t::STREAM){
			// Если за кадром остались октеты
			if(length > frame)
				// Запоминаем остаток для следующего разбора
				ctx.pending.assign(data + frame, data + length);
			// Если кадр поглотил весь буфер
			else
				// Очищаем остаток потока
				ctx.pending.clear();
		}
		// Обрабатываем управляющие кадры отдельно от данных
		if(::__awh_is_control__(static_cast <uint8_t> (ctx.frame.opcode))){
			// Если кадр закрывает соединение
			if(ctx.frame.opcode == opcode_t::CLOSE){
				// Ставим признак полученного закрытия
				ctx.closed = true;
				// Если код закрытия передан в нагрузке
				if(ctx.frame.payload.size() >= 2)
					// Собираем код закрытия в сетевом порядке
					ctx.closeCode = static_cast <close_t> ((static_cast <uint16_t> (ctx.frame.payload[0]) << 8) | static_cast <uint16_t> (ctx.frame.payload[1]));
				// Если код закрытия не передан
				else
					// Ставим код отсутствия статуса
					ctx.closeCode = close_t::NO_STATUS;
			}
			// Ставим состояние завершённого разбора
			ctx.state = state_t::COMPLETE;
			// Сообщаем об успешном разборе
			return true;
		}
		// Если кадр начинает новое сообщение
		if(ctx.frame.opcode != opcode_t::CONTINUATION){
			// Запоминаем код операции сообщения
			ctx.messageOpcode = ctx.frame.opcode;
			// Очищаем накопитель сообщения
			ctx.message.clear();
		// Если кадр продолжает сообщение без начального кадра
		} else if(ctx.messageOpcode == opcode_t::CONTINUATION) {
			// Ставим состояние бракованных данных
			ctx.state = state_t::BAD;
			// Сообщаем о неудачном разборе
			return false;
		}
		// Добавляем нагрузку кадра к накопителю сообщения
		ctx.message.insert(ctx.message.end(), ctx.frame.payload.begin(), ctx.frame.payload.end());
		// Если сообщение собрано завершающим кадром
		if(ctx.frame.fin)
			// Сбрасываем код операции для следующего сообщения
			ctx.messageOpcode = opcode_t::CONTINUATION;
		// Ставим состояние завершённого разбора
		ctx.state = state_t::COMPLETE;
		// Сообщаем об успешном разборе
		result = true;
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {buffer, size}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
		// Сообщаем о неудачном разборе
		result = false;
		// Ставим состояние бракованных данных за исключением
		ctx.state = state_t::BAD;
	}
	// Выводим результат
	return result;
}
/**
 * @brief Метод генерации ключа рукопожатия клиента
 *
 * @return ключ Sec-WebSocket-Key в кодировке BASE64
 *
 */
string awh::proto::Websocket::key() const noexcept {
	// Результат работы функции
	string result = "";
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Если объект криптографии не установлен
		if(this->_crypto == nullptr)
			// Возвращаем пустой ключ за отсутствием кодировщика
			return result;
		// Буфер случайных октетов ключа
		uint8_t nonce[WS_KEY_SIZE];
		// Заполняем ключ случайными октетами
		::__awh_fill_random__(nonce, WS_KEY_SIZE);
		// Кодируем случайные октеты в BASE64
		result = this->_crypto->encrypt <string> (nonce, WS_KEY_SIZE, crypto_t::hash_t::NONE, crypto_t::cipher_t::BASE64);
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
		// Сбрасываем результат за неудачной выработкой ключа
		result = "";
	}
	// Выводим результат
	return result;
}
/**
 * @brief Метод установки объекта криптографии
 *
 * @param crypto объект криптографии для выработки ключей
 *
 */
void awh::proto::Websocket::crypto(const crypto_t * crypto) noexcept {
	// Запоминаем объект криптографии для выработки ключей
	this->_crypto = crypto;
}
/**
 * @brief Метод выработки ключа ответа сервера
 *
 * @param key ключ клиента Sec-WebSocket-Key
 * @return    ключ Sec-WebSocket-Accept в кодировке BASE64
 *
 */
string awh::proto::Websocket::accept(const string & key) const noexcept {
	// Результат работы функции
	string result = "";
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Если объект криптографии не установлен или ключ не передан
		if((this->_crypto == nullptr) || key.empty())
			// Возвращаем пустой ключ ответа
			return result;
		// Соединяем ключ клиента с магической строкой RFC 6455
		const string base = key + WS_GUID;
		// Вырабатываем SHA-1 в двоичном виде, а не в шестнадцатеричной записи
		const vector <uint8_t> digest = this->_crypto->hash <vector <uint8_t>> (base, crypto_t::hash_t::SHA1, crypto_t::format_t::RAW);
		// Если хэш выработан
		if(!digest.empty()){
			// Формируем строку из сырых октетов хэша
			const string raw(digest.begin(), digest.end());
			// Кодируем двоичный хэш в BASE64
			result = this->_crypto->encrypt <string> (raw, crypto_t::hash_t::NONE, crypto_t::cipher_t::BASE64);
		}
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
		// Сбрасываем результат за неудачной выработкой ключа ответа
		result = "";
	}
	// Выводим результат
	return result;
}
/**
 * @brief Метод получения текстового описания кода закрытия
 *
 * @param code код закрытия соединения
 * @return     текстовое значение кода закрытия
 *
 */
string awh::proto::Websocket::closeMessage(const close_t code) noexcept {
	/**
	 * Определяем текстовое значение кода закрытия
	 */
	switch(static_cast <uint16_t> (code)){
		// Обычное завершение работы
		case static_cast <uint16_t> (close_t::NORMAL):
			// Возвращаем описание обычного завершения
			return "Normal closure";
		// Узел покидает соединение
		case static_cast <uint16_t> (close_t::GOING_AWAY):
			// Возвращаем описание ухода узла
			return "Going away";
		// Нарушение протокола
		case static_cast <uint16_t> (close_t::PROTOCOL_ERROR):
			// Возвращаем описание нарушения протокола
			return "Protocol error";
		// Неподдерживаемый вид данных
		case static_cast <uint16_t> (close_t::UNSUPPORTED_DATA):
			// Возвращаем описание неподдерживаемых данных
			return "Unsupported data";
		// Код закрытия не получен
		case static_cast <uint16_t> (close_t::NO_STATUS):
			// Возвращаем описание отсутствия кода
			return "No status received";
		// Аварийное закрытие без кадра
		case static_cast <uint16_t> (close_t::ABNORMAL):
			// Возвращаем описание аварийного закрытия
			return "Abnormal closure";
		// Некорректная полезная нагрузка
		case static_cast <uint16_t> (close_t::INVALID_PAYLOAD):
			// Возвращаем описание некорректной нагрузки
			return "Invalid payload data";
		// Нарушение политики узла
		case static_cast <uint16_t> (close_t::POLICY_VIOLATION):
			// Возвращаем описание нарушения политики
			return "Policy violation";
		// Сообщение превышает допустимый размер
		case static_cast <uint16_t> (close_t::MESSAGE_TOO_BIG):
			// Возвращаем описание превышения размера
			return "Message too big";
		// Требуется неподдерживаемое расширение
		case static_cast <uint16_t> (close_t::EXTENSION_REQUIRED):
			// Возвращаем описание требуемого расширения
			return "Extension required";
		// Внутренняя ошибка узла
		case static_cast <uint16_t> (close_t::INTERNAL_ERROR):
			// Возвращаем описание внутренней ошибки
			return "Internal error";
		// Прочие коды описания не имеют
		default:
			// Возвращаем описание неизвестного кода
			return "Unknown status";
	}
}
/**
 * @brief Метод определения полного размера кадра WebSocket
 *
 * @param data буфер входящих данных
 * @param size размер буфера входящих данных
 * @return     0 — кадр неполный; SIZE_MAX — кадр некорректный; иначе размер кадра
 *
 */
size_t awh::proto::Websocket::frameSize(const uint8_t * data, const size_t size) noexcept {
	// Если буфер входящих данных не передан
	if((data == nullptr) || (size < 2))
		// Возвращаем признак неполного кадра
		return 0;
	// Выделяем код операции из первого октета
	const uint8_t opcode = data[0] & 0x0F;
	// Если код операции протоколу не известен
	if(!::__awh_is_known_opcode__(opcode))
		// Возвращаем признак некорректного кадра
		return SIZE_MAX;
	// Если зарезервированные биты расширений установлены без переговоров
	if((data[0] & 0x70) != 0)
		// Возвращаем признак некорректного кадра
		return SIZE_MAX;
	// Выделяем признак маскирования из второго октета
	const bool masked = ((data[1] & 0x80) != 0);
	// Выделяем младшие семь бит длины полезной нагрузки
	const uint8_t shortLength = data[1] & 0x7F;
	// Управляющий кадр не несёт нагрузку свыше 125 октетов (RFC 6455 §5.5)
	if(::__awh_is_control__(opcode) && (shortLength > WS_MAX_CONTROL_PAYLOAD))
		// Возвращаем признак некорректного кадра
		return SIZE_MAX;
	// Размер заголовка кадра без ключа маскирования
	size_t header = 2;
	// Размер полезной нагрузки кадра
	uint64_t payload = shortLength;
	// Если длина закодирована шестнадцатью битами
	if(shortLength == 126){
		// Если данных недостаточно для расширенной длины
		if(size < 4)
			// Возвращаем признак неполного кадра
			return 0;
		// Собираем шестнадцатизначную длину в сетевом порядке
		payload = (static_cast <uint64_t> (data[2]) << 8) | static_cast <uint64_t> (data[3]);
		// Учитываем два октета расширенной длины
		header = 4;
	// Если длина закодирована шестьюдесятью четырьмя битами
	} else if(shortLength == 127) {
		// Если данных недостаточно для расширенной длины
		if(size < 10)
			// Возвращаем признак неполного кадра
			return 0;
		// Обнуляем собираемую длину
		payload = 0;
		/**
		 * Собираем длину из восьми октетов в сетевом порядке
		 */
		for(size_t index = 0; index < 8; index++)
			// Добавляем очередной октет длины
			payload = (payload << 8) | static_cast <uint64_t> (data[2 + index]);
		// Старший бит длины должен быть нулевым (RFC 6455 §5.2)
		if((payload & (static_cast <uint64_t> (1) << 63)) != 0)
			// Возвращаем признак некорректного кадра
			return SIZE_MAX;
		// Учитываем восемь октетов расширенной длины
		header = 10;
	}
	// Если кадр маскирован, ключ занимает четыре октета
	if(masked)
		// Учитываем ключ маскирования в заголовке
		header += 4;
	// Полный размер кадра с полезной нагрузкой
	const uint64_t total = static_cast <uint64_t> (header) + payload;
	// Если данных недостаточно для полного кадра
	if(static_cast <uint64_t> (size) < total)
		// Возвращаем признак неполного кадра
		return 0;
	// Возвращаем полный размер кадра
	return static_cast <size_t> (total);
}
/**
 * @brief Конструктор
 *
 */
awh::proto::Websocket::Websocket() noexcept : _crypto(nullptr) {}
/**
 * @brief Деструктор
 *
 */
awh::proto::Websocket::~Websocket() noexcept = default;

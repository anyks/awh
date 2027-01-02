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
#include "../../../include/sys/log.hpp"
#include "../../../include/sys/fmk.hpp"
#include "../../../include/num/lexical/lexical.hpp"

/**
 * Подключаем заголовочный файл модуля
 */
#include "../../../include/proto/websocket/websocket.hpp"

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
	 * Пространство имён библиотеки
	 */
	using namespace awh;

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
	/**
	 * @brief Функция проверки ключа рукопожатия
	 *
	 * @param key    ключ рукопожатия Sec-WebSocket-Key
	 * @param octets количество октетов ключа после декодирования BASE64
	 * @return       признак корректного ключа рукопожатия
	 *
	 */
	static __AWH_INLINE__ bool __awh_key_valid__(const string_view key, const size_t octets) noexcept {
		// Ключ обязан быть кратен четырём октетам BASE64
		if(key.empty() || ((key.size() % 4) != 0))
			// Сообщаем о некорректном ключе
			return false;
		/**
		 * Перебираем октеты ключа рукопожатия
		 */
		for(const char symbol : key){
			// Если октет не входит в алфавит BASE64 и не является дополнением
			if(!::isalnum(static_cast <unsigned char> (symbol)) && (symbol != '+') && (symbol != '/') && (symbol != '='))
				// Сообщаем о некорректном ключе
				return false;
		}
		// Количество октетов ключа после декодирования
		size_t decoded = ((key.size() / 4) * 3);
		// Если ключ дополнен одним октетом
		if(key.back() == '=')
			// Уменьшаем количество октетов ключа после декодирования
			decoded--;
		// Если ключ дополнен двумя октетами
		if((key.size() > 1) && (key[key.size() - 2] == '='))
			// Уменьшаем количество октетов ключа после декодирования
			decoded--;
		// Возвращаем соответствие размера ключа протоколу
		return (decoded == octets);
	}
	/**
	 * @brief Функция проверки корректности последовательности UTF-8
	 *
	 * @param data буфер проверяемых октетов
	 * @param size размер буфера проверяемых октетов
	 * @return     признак корректной последовательности UTF-8
	 *
	 */
	static __AWH_INLINE__ bool __awh_utf8_valid__(const uint8_t * data, const size_t size) noexcept {
		// Позиция разбираемого октета последовательности
		size_t index = 0;
		/**
		 * Перебираем октеты последовательности UTF-8
		 */
		while(index < size){
			// Октет начала последовательности
			const uint8_t lead = data[index];
			// Количество октетов последовательности
			size_t length = 0;
			// Нижняя граница первого октета продолжения
			uint8_t low = 0x80;
			// Верхняя граница первого октета продолжения
			uint8_t high = 0xBF;
			// Если октет однобайтовый
			if(lead < 0x80)
				// Указываем количество октетов последовательности
				length = 1;
			// Если октет начинает двухбайтовую последовательность
			else if((lead >= 0xC2) && (lead <= 0xDF))
				// Указываем количество октетов последовательности
				length = 2;
			// Если октет начинает трёхбайтовую последовательность без суррогатов
			else if(((lead >= 0xE1) && (lead <= 0xEC)) || ((lead >= 0xEE) && (lead <= 0xEF)))
				// Указываем количество октетов последовательности
				length = 3;
			// Если октет начинает трёхбайтовую последовательность с нижней границей
			else if(lead == 0xE0) {
				// Указываем количество октетов последовательности
				length = 3;
				// Указываем границу первого октета продолжения
				low = 0xA0;
			// Если октет начинает трёхбайтовую последовательность с верхней границей
			} else if(lead == 0xED) {
				// Указываем количество октетов последовательности
				length = 3;
				// Указываем границу первого октета продолжения
				high = 0x9F;
			// Если октет начинает четырёхбайтовую последовательность с нижней границей
			} else if(lead == 0xF0) {
				// Указываем количество октетов последовательности
				length = 4;
				// Указываем границу первого октета продолжения
				low = 0x90;
			// Если октет начинает четырёхбайтовую последовательность
			} else if((lead >= 0xF1) && (lead <= 0xF3))
				// Указываем количество октетов последовательности
				length = 4;
			// Если октет начинает четырёхбайтовую последовательность с верхней границей
			else if(lead == 0xF4) {
				// Указываем количество октетов последовательности
				length = 4;
				// Указываем границу первого октета продолжения
				high = 0x8F;
			// Иначе октет не является началом последовательности
			} else
				// Сообщаем о некорректной последовательности
				return false;
			// Если последовательность не помещается в буфер
			if((index + length) > size)
				// Сообщаем о некорректной последовательности
				return false;
			/**
			 * Перебираем октеты продолжения последовательности
			 */
			for(size_t offset = 1; offset < length; offset++){
				// Октет продолжения последовательности
				const uint8_t next = data[index + offset];
				// Нижняя граница октета продолжения
				const uint8_t minimum = ((offset == 1) ? low : 0x80);
				// Верхняя граница октета продолжения
				const uint8_t maximum = ((offset == 1) ? high : 0xBF);
				// Если октет продолжения выходит за границы
				if((next < minimum) || (next > maximum))
					// Сообщаем о некорректной последовательности
					return false;
			}
			// Смещаемся за разобранную последовательность
			index += length;
		}
		// Возвращаем признак корректной последовательности
		return true;
	}
	/**
	 * @brief Функция проверки значения окна расширения
	 *
	 * @param value значение окна расширения
	 * @param bits  разобранное значение окна
	 * @return      признак корректного значения окна
	 *
	 */
	static __AWH_INLINE__ bool __awh_window_valid__(const string & value, uint16_t & bits) noexcept {
		// Значение окна обязано быть десятичным числом без ведущих нулей
		if(value.empty() || (value.size() > 2) || (value[0] == '0'))
			// Сообщаем о некорректном значении
			return false;
		/**
		 * Перебираем октеты значения окна
		 */
		for(const char symbol : value){
			// Если октет не является десятичной цифрой
			if((symbol < '0') || (symbol > '9'))
				// Сообщаем о некорректном значении
				return false;
		}
		// Разбираемое значение окна
		uint16_t parsed = 0;
		// Разбираем значение окна собственным лексическим модулем
		if(!lexical::fromChars(value.data(), value.data() + value.size(), parsed))
			// Сообщаем о некорректном значении
			return false;
		// Значение окна обязано лежать в диапазоне протокола
		if((parsed < 8) || (parsed > 15))
			// Сообщаем о некорректном значении
			return false;
		// Запоминаем разобранное значение окна
		bits = parsed;
		// Возвращаем признак корректного значения
		return true;
	}
	/**
	 * @brief Функция разбора заголовка расширения permessage-deflate
	 *
	 * @param header                  значение заголовка расширения
	 * @param response                признак разбора ответа сервера
	 * @param serverWindowBits        разобранное окно сервера (0 — не задано)
	 * @param serverNoContextTakeover признак запрета контекста сервера
	 * @param clientWindowBits        разобранное окно клиента (0 — не задано)
	 * @param clientNoContextTakeover признак запрета контекста клиента
	 * @param clientWindowOffered     признак поддержки параметра окна клиента
	 * @param invalid                 признак наличия некорректного элемента расширения
	 * @return                        признак разобранного корректного элемента расширения
	 *
	 */
	static __AWH_INLINE__ bool __awh_parse_ext__(const string_view header, const bool response, uint16_t & serverWindowBits, bool & serverNoContextTakeover, uint16_t & clientWindowBits, bool & clientNoContextTakeover, bool & clientWindowOffered, bool & invalid) noexcept {
		// Признак разобранного корректного элемента расширения
		bool result = false;
		// Сбрасываем признак наличия некорректного элемента расширения
		invalid = false;
		// Сбрасываем разобранное окно сервера
		serverWindowBits = 0;
		// Сбрасываем разобранное окно клиента
		clientWindowBits = 0;
		// Сбрасываем признак поддержки окна клиента
		clientWindowOffered = false;
		// Сбрасываем признак запрета контекста клиента
		clientNoContextTakeover = false;
		// Сбрасываем признак запрета контекста сервера
		serverNoContextTakeover = false;
		// Список элементов заголовка расширения
		vector <string> elements;
		// Разделяем значение заголовка на элементы расширений
		fmk::split(string(header), ",", elements);
		/**
		 * Перебираем элементы заголовка расширения
		 */
		for(auto & element : elements){
			// Список параметров элемента расширения
			vector <string> params;
			// Удаляем крайние пробелы у элемента расширения
			fmk::transform(element, fmk::transform_t::TRIM);
			// Разделяем элемент расширения на параметры
			fmk::split(element, ";", params);
			// Если элемент расширения пуст — пропускаем его
			if(params.empty())
				// Переходим к следующему элементу расширения
				continue;
			// Удаляем крайние пробелы у названия расширения
			fmk::transform(params.front(), fmk::transform_t::TRIM);
			// Если элемент не является permessage-deflate
			if(params.front() != "permessage-deflate"){
				// В ответе сервера расширение, которое не предлагалось, делает ответ некорректным
				if(response)
					// Помечаем наличие некорректного элемента расширения
					invalid = true;
				// Переходим к следующему элементу расширения
				continue;
			}
			// Разобранное окно сервера элемента расширения
			uint16_t elementServerBits = 0;
			// Разобранное окно клиента элемента расширения
			uint16_t elementClientBits = 0;
			// Признак корректного элемента расширения
			bool correct = true;
			// Признак разобранного окна сервера
			bool seenServerBits = false;
			// Признак разобранного окна клиента
			bool seenClientBits = false;
			// Признак разобранного запрета контекста сервера
			bool seenServerNoTakeover = false;
			// Признак разобранного запрета контекста клиента
			bool seenClientNoTakeover = false;
			// Признак поддержки окна клиента элемента расширения
			bool elementClientOffered = false;
			// Признак запрета контекста сервера элемента расширения
			bool elementServerNoTakeover = false;
			// Признак запрета контекста клиента элемента расширения
			bool elementClientNoTakeover = false;
			/**
			 * Перебираем параметры элемента расширения
			 */
			for(size_t index = 1; index < params.size(); index++){
				// Удаляем крайние пробелы у параметра расширения
				fmk::transform(params[index], fmk::transform_t::TRIM);
				// Параметр расширения
				const string & param = params[index];
				// Позиция знака равенства в параметре расширения
				const size_t equal = param.find('=');
				// Имя параметра расширения
				const string name = param.substr(0, equal);
				// Значение параметра расширения
				const string value = ((equal == string::npos) ? string() : param.substr(equal + 1));
				// Если параметр запрещает серверу переиспользование контекста
				if((name == "server_no_context_takeover") && value.empty()){
					// Повторное появление параметра делает элемент некорректным
					if(seenServerNoTakeover)
						// Помечаем элемент расширения некорректным
						correct = false;
					// Помечаем параметр разобранным
					seenServerNoTakeover = true;
					// Фиксируем запрет переиспользования контекста сервера
					elementServerNoTakeover = true;
				// Если параметр запрещает клиенту переиспользование контекста
				} else if((name == "client_no_context_takeover") && value.empty()) {
					// Повторное появление параметра делает элемент некорректным
					if(seenClientNoTakeover)
						// Помечаем элемент расширения некорректным
						correct = false;
					// Помечаем параметр разобранным
					seenClientNoTakeover = true;
					// Фиксируем запрет переиспользования контекста клиента
					elementClientNoTakeover = true;
				// Если параметр задаёт окно сервера
				} else if(name == "server_max_window_bits") {
					// Параметр обязан нести значение окна и не повторяться
					if(seenServerBits || !::__awh_window_valid__(value, elementServerBits))
						// Помечаем элемент расширения некорректным
						correct = false;
					// Помечаем параметр разобранным
					seenServerBits = true;
				// Если параметр задаёт окно клиента
				} else if(name == "client_max_window_bits") {
					// Повторное появление параметра делает элемент некорректным
					if(seenClientBits)
						// Помечаем элемент расширения некорректным
						correct = false;
					// Иначе разбираем значение окна клиента
					else if(!value.empty()) {
						// Значение окна обязано быть корректным
						if(!::__awh_window_valid__(value, elementClientBits))
							// Помечаем элемент расширения некорректным
							correct = false;
						// Фиксируем поддержку параметра окна клиента
						elementClientOffered = true;
					// Иначе параметр идёт без значения
					} else {
						// В ответе сервера параметр обязан нести значение окна
						if(response)
							// Помечаем элемент расширения некорректным
							correct = false;
						// Фиксируем поддержку параметра окна клиента
						elementClientOffered = true;
					}
					// Помечаем параметр разобранным
					seenClientBits = true;
				// Иначе параметр расширению не известен
				} else
					// Помечаем элемент расширения некорректным
					correct = false;
				// Если элемент расширения уже некорректен — прекращаем разбор параметров
				if(!correct)
					// Прерываем перебор параметров элемента
					break;
			}
			// Если элемент расширения некорректен — пробуем следующий элемент
			if(!correct){
				// Помечаем наличие некорректного элемента расширения
				invalid = true;
				// Переходим к следующему элементу расширения
				continue;
			}
			// Принимаем окно сервера первого корректного элемента расширения
			serverWindowBits = elementServerBits;
			// Принимаем окно клиента первого корректного элемента расширения
			clientWindowBits = elementClientBits;
			// Принимаем поддержку окна клиента первого корректного элемента расширения
			clientWindowOffered = elementClientOffered;
			// Принимаем запрет контекста сервера первого корректного элемента расширения
			serverNoContextTakeover = elementServerNoTakeover;
			// Принимаем запрет контекста клиента первого корректного элемента расширения
			clientNoContextTakeover = elementClientNoTakeover;
			// Помечаем разобранный корректный элемент расширения
			result = true;
			// Прерываем перебор элементов расширения
			break;
		}
		// Возвращаем признак разобранного корректного элемента расширения
		return result;
	}
};

/**
 * @brief Конструктор структуры кадра WebSocket
 *
 */
awh::proto::Websocket::Frame::Frame() noexcept :
 fin(true), rsv1(false), rsv2(false), rsv3(false),
 mask(false), opcode(opcode_t::TEXT),
 maskingKey{0, 0, 0, 0} {}

/**
 * @brief Конструктор структуры параметров одного направления permessage-deflate (RFC 7692)
 *
 */
awh::proto::Websocket::Direction::Direction() noexcept :
 enabled(false), takeover(false), offerWindow(false), windowBits(0) {}

 /**
 * @brief Конструктор структуры контекста разбора и сборки
 *
 */
awh::proto::Websocket::Context::Context() noexcept :
 closed(false), compressed(false), negotiated(false),
 consumed(0), role(role_t::CLIENT),
 state(state_t::NONE), framing(framing_t::STREAM),
 failCode(close_t::PROTOCOL_ERROR), closeCode(close_t::NORMAL),
 messageOpcode(opcode_t::CONTINUATION) {}

/**
 * @brief Конструктор структуры статуса SCTP подключения
 *
 */
awh::proto::Websocket::Status::Status() noexcept :
 noContextTakeover(false), maxWindowBits(0) {}

/**
 * @brief Конструктор структуры параметров рукопожатия
 *
 */
awh::proto::Websocket::Handshake::Handshake() noexcept :
 permessageDeflate(false), client(), server(), version(WS_VERSION),
 key{""}, accept{""}, protocol{""} {}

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
		// Полезная нагрузка, уходящая в кадр (после возможного сжатия сообщения)
		vector <uint8_t> wire = ctx.frame.payload;
		// Признак сжатия завершающего кадра данных permessage-deflate
		const bool deflate = (ctx.negotiated && ctx.encode.enabled && ctx.frame.fin && !::__awh_is_control__(static_cast <uint8_t> (ctx.frame.opcode)) && (ctx.frame.opcode != opcode_t::CONTINUATION));
		// Если кадр подлежит сжатию сообщением — сжимаем его полезную нагрузку
		if(deflate){
			// Сжатая полезная нагрузка сообщения permessage-deflate
			const vector <uint8_t> packed = this->_compressor.compress <vector <uint8_t>> (wire.data(), wire.size(), compressor::method_t::DEFLATE);
			// Если сжатие не выполнено — сборка невозможна
			if(packed.empty() && !wire.empty())
				// Сообщаем о неудачной сборке
				return false;
			// Принимаем сжатый результат за полезную нагрузку кадра
			wire.assign(packed.begin(), packed.end());
			// Снимаем хвост Z_SYNC_FLUSH из полезной нагрузки кадра (RFC 7692)
			if(wire.size() >= 4)
				// Отрезаем четыре октета пустого хранимого блока из хвоста нагрузки
				wire.resize(wire.size() - 4);
		}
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
		// Если кадр несёт сжатое сообщение — ставим бит расширения RSV1
		if(deflate)
			// Ставим бит RSV1 сжатого сообщения permessage-deflate
			first |= 0x40;
		// Добавляем первый октет в буфер
		::__awh_frame__.push_back(first);
		// Размер полезной нагрузки кадра
		const size_t payload = wire.size();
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
		::__awh_frame__.insert(::__awh_frame__.end(), wire.begin(), wire.end());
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
			log::debug("%s", __PRETTY_FUNCTION__, {buffer, size}, log::flag_t::CRITICAL, error.what());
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
		// Размер разбираемых октетов
		size_t length = size;
		// Буфер досборки кадра в потоковом режиме
		vector <uint8_t> assembled;
		// Сбрасываем размер поглощённых данных
		ctx.consumed = 0;
		// Сбрасываем код завершения соединения к ошибке протокола
		ctx.failCode = close_t::PROTOCOL_ERROR;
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
		// Признак бита RSV1 в первом октете кадра
		const bool rsv1 = ((data[0] & 0x40) != 0);
		// Код операции кадра до полного разбора заголовка
		const uint8_t opcode = static_cast <uint8_t> (data[0] & 0x0F);
		// Бит RSV1 допустим только при согласованном расширении и включённом декодировании на первом кадре данных
		if(rsv1 && (!ctx.negotiated || !ctx.decode.enabled || ::__awh_is_control__(opcode) || (opcode == 0x00))){
			// Ставим состояние бракованных данных
			ctx.state = state_t::BAD;
			// Сообщаем о неудачном разборе
			return false;
		}
		// Определяем полный размер кадра с учётом согласованного бита RSV1
		size_t frame = frameSize(data, length);
		// Если статический разбор отверг только бит RSV1 согласованного расширения
		if((frame == SIZE_MAX) && rsv1 && ctx.negotiated && ctx.decode.enabled){
			// Записываем первый октет без бита RSV1 в копию заголовка
			uint8_t plain[10] = {0};
			/**
			 * Копируем заголовок кадра без бита RSV1 для определения размера
			 */
			for(size_t index = 0; index < ((length < 10) ? length : 10); index++)
				// Копируем очередной октет заголовка кадра
				plain[index] = data[index];
			// Снимаем бит RSV1 в копии заголовка кадра
			plain[0] = static_cast <uint8_t> (plain[0] & ~0x40);
			// Определяем размер полного кадра по копии без бита RSV1
			frame = frameSize(plain, length);
		}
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
		// Биты RSV2 и RSV3 расширением permessage-deflate не используются
		if(ctx.frame.rsv2 || ctx.frame.rsv3){
			// Ставим состояние бракованных данных
			ctx.state = state_t::BAD;
			// Сообщаем о неудачном разборе
			return false;
		}
		// Бит RSV1 допустим только на первом кадре сообщения данных
		if(ctx.frame.rsv1 && (::__awh_is_control__(static_cast <uint8_t> (ctx.frame.opcode)) || (ctx.frame.opcode == opcode_t::CONTINUATION))){
			// Ставим состояние бракованных данных
			ctx.state = state_t::BAD;
			// Сообщаем о неудачном разборе
			return false;
		}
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
				// Нагрузка кадра закрытия обязана быть пустой либо нести код и причину (RFC 6455 §5.5.1)
				if(ctx.frame.payload.size() == 1){
					// Ставим состояние бракованных данных
					ctx.state = state_t::BAD;
					// Сообщаем о неудачном разборе
					return false;
				}
				// Ставим признак полученного закрытия
				ctx.closed = true;
				// Если код закрытия передан в нагрузке
				if(ctx.frame.payload.size() >= 2){
					// Собираем код закрытия в сетевом порядке
					const uint16_t code = static_cast <uint16_t> ((static_cast <uint16_t> (ctx.frame.payload[0]) << 8) | static_cast <uint16_t> (ctx.frame.payload[1]));
					// Коды вне 1000..4999 не определены, а 1005, 1006 и 1015 на провод не отправляются (RFC 6455 §7.4.1)
					if((code < 1000) || (code > 4999) || (code == 1005) || (code == 1006) || (code == 1015)){
						// Ставим состояние бракованных данных
						ctx.state = state_t::BAD;
						// Сообщаем о неудачном разборе
						return false;
					}
					// Запоминаем полученный код закрытия
					ctx.closeCode = static_cast <close_t> (code);
					// Если причина закрытия передана — проверяем её корректность в UTF-8 (RFC 6455 §5.5.1)
					if((ctx.frame.payload.size() > 2) && !::__awh_utf8_valid__(ctx.frame.payload.data() + 2, ctx.frame.payload.size() - 2)){
						// Запоминаем код завершения по некорректной полезной нагрузке
						ctx.failCode = close_t::INVALID_PAYLOAD;
						// Ставим состояние бракованных данных
						ctx.state = state_t::BAD;
						// Сообщаем о неудачном разборе
						return false;
					}
				// Если код закрытия не передан
				} else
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
		// Если кадр начинает новое сообщение — запоминаем признак его сжатия
		if(ctx.frame.opcode != opcode_t::CONTINUATION)
			// Запоминаем сжатие сообщения по биту RSV1 первого кадра
			ctx.compressed = ctx.frame.rsv1;
		// Добавляем нагрузку кадра к накопителю сообщения
		ctx.message.insert(ctx.message.end(), ctx.frame.payload.begin(), ctx.frame.payload.end());
		// Если задан предел размера сообщения и накопитель его превысил
		if((this->_maxMessage != 0) && (ctx.message.size() > this->_maxMessage)){
			// Запоминаем код завершения по превышению размера сообщения
			ctx.failCode = close_t::MESSAGE_TOO_BIG;
			// Ставим состояние бракованных данных
			ctx.state = state_t::BAD;
			// Сообщаем о неудачном разборе
			return false;
		}
		// Если сообщение собрано завершающим кадром и было сжато — распаковываем его
		if(ctx.frame.fin && ctx.compressed){
			// Сжатое сообщение с дописанным хвостом пустого хранимого блока
			string packed(reinterpret_cast <const char *> (ctx.message.data()), ctx.message.size());
			// Дописываем хвост Z_SYNC_FLUSH к сжатому сообщению (RFC 7692 п. 7.2.2)
			packed.append("\x00\x00\xFF\xFF", 4);
			// Распакованное сообщение permessage-deflate
			const string unpacked = this->_compressor.decompress <string> (packed.data(), packed.size(), compressor::method_t::DEFLATE);
			// Если распаковка не выполнена — сообщение некорректно
			if(unpacked.empty() && !ctx.message.empty()){
				// Ставим состояние бракованных данных
				ctx.state = state_t::BAD;
				// Сообщаем о неудачном разборе
				return false;
			}
			// Принимаем распакованное сообщение за накопитель сообщения
			ctx.message.assign(unpacked.begin(), unpacked.end());
			// Если задан предел размера сообщения и распакованное сообщение его превысило
			if((this->_maxMessage != 0) && (ctx.message.size() > this->_maxMessage)){
				// Запоминаем код завершения по превышению размера сообщения
				ctx.failCode = close_t::MESSAGE_TOO_BIG;
				// Ставим состояние бракованных данных
				ctx.state = state_t::BAD;
				// Сообщаем о неудачном разборе
				return false;
			}
			// Сбрасываем признак сжатия сообщения после распаковки
			ctx.compressed = false;
		}
		// Если сообщение собрано завершающим кадром и является текстовым — проверяем корректность UTF-8
		if(ctx.frame.fin && (ctx.messageOpcode == opcode_t::TEXT) && !::__awh_utf8_valid__(ctx.message.data(), ctx.message.size())){
			// Запоминаем код завершения по некорректной полезной нагрузке
			ctx.failCode = close_t::INVALID_PAYLOAD;
			// Ставим состояние бракованных данных
			ctx.state = state_t::BAD;
			// Сообщаем о неудачном разборе
			return false;
		}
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
			log::debug("%s", __PRETTY_FUNCTION__, {key}, log::flag_t::CRITICAL, error.what());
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
 * @brief Метод установки переиспользования контекста направления (RFC 7692)
 *
 * @param event    направление операции (ENCODE — кодирование, DECODE — декодирование)
 * @param takeover признак переиспользования контекста направления
 *
 */
void awh::proto::Websocket::maxMessage(const size_t size) noexcept {
	// Запоминаем предельный размер собираемого сообщения
	this->_maxMessage = size;
}
/**
 * @brief Метод проверки ключа рукопожатия
 *
 * @param key ключ рукопожатия Sec-WebSocket-Key
 * @return    признак корректного ключа рукопожатия
 *
 */
bool awh::proto::Websocket::keyValid(const string_view key) noexcept {
	// Проверяем ключ рукопожатия на соответствие размеру протокола
	return ::__awh_key_valid__(key, WS_KEY_SIZE);
}
/**
 * @brief Метод установки порядка выбора подпротокола
 *
 * @param enabled признак выбора по порядку предложения клиента
 *
 */
void awh::proto::Websocket::subprotocolClientFirst(const bool enabled) noexcept {
	// Запоминаем порядок выбора подпротокола
	this->_clientFirst = enabled;
}
/**
 * @brief Метод включения расширения permessage-deflate (RFC 7692)
 *
 * @param enabled признак включения расширения
 *
 */
void awh::proto::Websocket::permessageDeflate(const bool enabled) noexcept {
	// Запоминаем признак включения расширения кодека
	this->_permessage = enabled;
}
/**
 * @brief Метод установки переиспользования контекста направления (RFC 7692)
 *
 * @param event    направление операции (ENCODE — кодирование, DECODE — декодирование)
 * @param takeover признак переиспользования контекста направления
 *
 */
void awh::proto::Websocket::takeover(const compressor::event_t event, const bool takeover) noexcept {
	// Если направление кодирования — запоминаем признак в структуре кодирования
	if(event == compressor::event_t::ENCODE)
		// Запоминаем переиспользование контекста кодирования
		this->_encode.takeover = takeover;
	// Если направление декодирования — запоминаем признак в структуре декодирования
	else if(event == compressor::event_t::DECODE)
		// Запоминаем переиспользование контекста декодирования
		this->_decode.takeover = takeover;
	// Применяем переиспользование контекста к компрессору направления
	this->_compressor.takeoverDeflate(event, takeover);
}
/**
 * @brief Метод установки поддержки окна направления в предложении (RFC 7692)
 *
 * @param event   направление операции (ENCODE — клиент, DECODE — сервер)
 * @param offered признак поддержки окна направления в предложении
 *
 */
void awh::proto::Websocket::offerWindow(const compressor::event_t event, const bool offered) noexcept {
	// Если направление клиента — запоминаем поддержку окна клиента в предложении
	if(event == compressor::event_t::ENCODE)
		// Запоминаем поддержку окна клиента в предложении
		this->_encode.offerWindow = offered;
	// Если направление сервера — запоминаем поддержку окна сервера в предложении
	else if(event == compressor::event_t::DECODE)
		// Запоминаем поддержку окна сервера в предложении
		this->_decode.offerWindow = offered;
}
/**
 * @brief Метод установки окна направления (RFC 7692)
 *
 * @param event      направление операции (ENCODE — кодирование, DECODE — декодирование)
 * @param windowBits размер окна направления (0 — умолчание)
 *
 */
void awh::proto::Websocket::windowBits(const compressor::event_t event, const uint16_t windowBits) noexcept {
	// Если направление кодирования — запоминаем и применяем окно к компрессору
	if(event == compressor::event_t::ENCODE){
		// Запоминаем окно кодирования в допустимом диапазоне 9..15
		this->_encode.windowBits = ((windowBits < 9) ? ((windowBits == 0) ? 0 : 9) : ((windowBits > 15) ? 15 : windowBits));
		// Если окно кодирования задано — применяем его к компрессору
		if(windowBits != 0)
			// Устанавливаем размер окна DEFLATE компрессора
			static_cast <void> (this->_compressor.wbitsDeflate(static_cast <int16_t> (this->_encode.windowBits)));
	// Если направление декодирования — только запоминаем размер окна
	} else if(event == compressor::event_t::DECODE)
		// Запоминаем размер окна декодирования без сужения Block
		this->_decode.windowBits = windowBits;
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
 * @brief Метод сборки заголовка предложения permessage-deflate
 *
 * @return значение заголовка расширения
 *
 */
string awh::proto::Websocket::offerDeflate() const noexcept {
	// Значение заголовка предложения permessage-deflate
	string result = "permessage-deflate";
	// Если клиент не готов принимать takeover сервера — запрещаем его серверу
	if(!this->_decode.takeover)
		// Дописываем запрет контекста сервера в предложение расширения
		result.append("; server_no_context_takeover");
	// Если клиент не планирует takeover при кодировании — подсказываем серверу
	if(!this->_encode.takeover)
		// Дописываем запрет контекста клиента в предложение расширения
		result.append("; client_no_context_takeover");
	// Если клиент поддерживает параметр окна — добавляем его поддержку с подсказкой при заданном окне
	if(this->_encode.offerWindow || (this->_encode.windowBits != 0)){
		// Если окно кодирования задано явно — добавляем подсказку с его значением
		if(this->_encode.windowBits != 0)
			// Дописываем подсказку окна клиента со значением в предложение расширения
			result.append(fmk::format("; client_max_window_bits=%u", static_cast <unsigned> (this->_encode.windowBits)));
		// Иначе добавляем параметр поддержки окна клиента без значения
		else
			// Дописываем параметр поддержки окна клиента в предложение расширения
			result.append("; client_max_window_bits");
	}
	// Если серверу предлагается предел окна — добавляем его значение
	if(this->_decode.windowBits != 0)
		// Дописываем предел окна сервера со значением в предложение расширения
		result.append(fmk::format("; server_max_window_bits=%u", static_cast <unsigned> (this->_decode.windowBits)));
	// Возвращаем значение заголовка предложения расширения
	return result;
}
/**
 * @brief Метод разбора заголовка расширения permessage-deflate
 *
 * @param header            значение заголовка расширения
 * @param windowBits        разобранное окно сжатия (0 — не задано)
 * @param noContextTakeover признак запрета переиспользования контекста
 * @return                  признак согласованности расширения
 *
 */
bool awh::proto::Websocket::parseDeflate(const string & header, const bool response, uint16_t & serverWindowBits, bool & serverNoContextTakeover, uint16_t & clientWindowBits, bool & clientNoContextTakeover, bool & clientWindowOffered, bool & invalid) const noexcept {
	// Разбираем заголовок расширения общим помощником кодека
	return ::__awh_parse_ext__(header, response, serverWindowBits, serverNoContextTakeover, clientWindowBits, clientNoContextTakeover, clientWindowOffered, invalid);
}
/**
 * @brief Конструктор класса Пространство имён протоколов
 *
 */
awh::proto::Websocket::Websocket() noexcept :
 _permessage(false), _clientFirst(true), _maxMessage(0), _crypto(nullptr) {
	// Устанавливаем переиспользование контекста компрессии по умолчанию выключенным
	this->_compressor.takeoverDeflate(compressor::event_t::ENCODE, false);
	// Устанавливаем переиспользование контекста декомпрессии по умолчанию выключенным
	this->_compressor.takeoverDeflate(compressor::event_t::DECODE, false);
}
/**
 * @brief Деструктор класса Пространство имён протоколов
 *
 */
awh::proto::Websocket::~Websocket() noexcept = default;

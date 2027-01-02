/**
 * @file front.cpp
 * @date 2026-12-17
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
 * @brief Реализация базового протокольного фронта клиента WEB (HTTP)
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартные заголовочные файлы
 */
#include <cmath>
#include <cctype>
#include <atomic>
#include <algorithm>

/**
 * Подключаем заголовочные файлы проекта
 */
#include "../../../include/sys/log.hpp"
#include "../../../include/sys/fmk.hpp"
#include "../../../include/compressor/block.hpp"

/**
 * Подключаем внутренний заголовочный файл модуля
 */
#include "internal/front.hpp"

/**
 * Используем стандартное пространство имён
 */
using namespace std;

/**
 * Используем пространство имён placeholders
 */
using namespace placeholders;

/**
 * @brief Пространство имён вспомогательных функций
 *
 */
namespace {
	/**
	 * Пространство имён библиотеки
	 */
	using namespace awh;

	/**
	 * @brief Функция приведения имени кодирования к нижнему регистру
	 *
	 * @param text исходное имя кодирования
	 * @return     имя кодирования в нижнем регистре
	 *
	 */
	static __AWH_INLINE__ string __awh_lower_encoding__(const string_view text) noexcept {
		// Результат приведения
		string result;
		// Резервируем место под все символы
		result.reserve(text.size());
		/**
		 * Перебираем символы исходного имени кодирования
		 */
		for(const char letter : text){
			// Пропускаем внешние пробелы
			if(::isspace(static_cast <unsigned char> (letter)))
				// Продолжаем разбор
				continue;
			// Дописываем символ в нижнем регистре
			result.push_back(static_cast <char> (::tolower(static_cast <unsigned char> (letter))));
		}
		// Выводим результат приведения
		return result;
	}
	/**
	 * @brief Функция разбора списка кодирований тела
	 *
	 * @param encoding значение заголовка Content-Encoding
	 * @return         список имён кодирований в нижнем регистре
	 *
	 */
	static __AWH_INLINE__ vector <string> __awh_parse_encodings__(const string & encoding) noexcept {
		// Начало очередного имени кодирования
		size_t begin = 0;
		// Список имён кодирований тела
		vector <string> encodings;
		/**
		 * Разбираем перечисление кодирований тела через запятую
		 */
		for(;;){
			// Позиция ближайшего разделителя перечисления
			const size_t comma = encoding.find(',', begin);
			// Извлекаем очередное имя кодирования
			string item = ::__awh_lower_encoding__(string_view(encoding).substr(begin, (comma == string::npos) ? string::npos : (comma - begin)));
			// Дописываем непустое имя кодирования
			if(!item.empty())
				// Запоминаем имя кодирования
				encodings.push_back(::move(item));
			// Если перечисление исчерпано - выходим
			if(comma == string::npos)
				// Выходим из разбора перечисления
				break;
			// Переходим к следующему имени кодирования
			begin = (comma + 1);
		}
		// Выводим список имён кодирований
		return encodings;
	}
	/**
	 * @brief Функция преобразования имени кодирования в метод встроенного компрессора
	 *
	 * @param encoding имя кодирования
	 * @return         метод компрессора либо NONE
	 *
	 */
	static __AWH_INLINE__ compressor::method_t __awh_encoding_method__(const string_view encoding) noexcept {
		// Имя кодирования в нижнем регистре
		const string name = ::__awh_lower_encoding__(encoding);
		// Определяем метод компрессора по имени кодирования
		if(name == "gzip")
			// Метод сжатия GZip
			return compressor::method_t::GZIP;
		// Проверяем метод Deflate
		if(name == "deflate")
			// Метод сжатия Deflate
			return compressor::method_t::ZLIB;
		// Проверяем метод Brotli
		if(name == "br")
			// Метод сжатия Brotli
			return compressor::method_t::BROTLI;
		// Проверяем метод ZStandard
		if(name == "zstd")
			// Метод сжатия ZStandard
			return compressor::method_t::ZSTD;
		// Проверяем метод LZ4
		if(name == "lz4")
			// Метод сжатия LZ4
			return compressor::method_t::LZ4;
		// Проверяем метод BZip2
		if(name == "bzip2")
			// Метод сжатия BZip2
			return compressor::method_t::BZIP2;
		// Проверяем метод LZMA
		if(name == "lzma")
			// Метод сжатия LZMA
			return compressor::method_t::LZMA;
		// Проверяем метод Snappy
		if(name == "snappy")
			// Метод сжатия Snappy
			return compressor::method_t::SNAPPY;
		// Проверяем метод Lizard
		if(name == "lizard")
			// Метод сжатия Lizard
			return compressor::method_t::LIZARD;
		// Проверяем метод Density
		if(name == "density")
			// Метод сжатия Density
			return compressor::method_t::DENSITY;
		// Метод не распознан
		return compressor::method_t::NONE;
	}
	/**
	 * @brief Функция формирования одноразового значения подписи HMAC
	 *
	 * @return одноразовое значение подписи
	 *
	 */
	static __AWH_INLINE__ string __awh_hmac_nonce__() noexcept {
		// Счётчик одноразовых значений подписи
		static atomic <uint64_t> counter{0};
		// Формируем одноразовое значение из штампа времени и номера запроса
		return fmk::format("%llu-%llu", static_cast <unsigned long long> (fmk::timestamp <uint64_t> (fmk::chrono_t::SECONDS)), static_cast <unsigned long long> (counter.fetch_add(1, memory_order_relaxed) + 1));
	}
	/**
	 * @brief Функция получения текстового имени версии HTTP
	 *
	 * @param version версия HTTP протокола
	 * @return        текстовое имя версии HTTP
	 *
	 */
	static __AWH_INLINE__ string __awh_http_version__(const proto::http::version_t version) noexcept {
		// Версия HTTP/2
		if(version == proto::http::version_t::HTTP2)
			// Выводим имя HTTP/2
			return "HTTP/2";
		// Версия HTTP/3
		if(version == proto::http::version_t::HTTP3)
			// Выводим имя HTTP/3
			return "HTTP/3";
		// Версия HTTP/1.0
		if(version == proto::http::version_t::HTTP1_0)
			// Выводим имя HTTP/1.0
			return "HTTP/1.0";
		// Версия HTTP/1.1 по умолчанию
		return "HTTP/1.1";
	}
	/**
	 * @brief Функция дописывания текста тела сообщения к выводу отладки
	 *
	 * @param text   накапливаемый текст вывода
	 * @param buffer буфер тела сообщения
	 * @param size   размер буфера тела сообщения
	 *
	 */
	static __AWH_INLINE__ void __awh_debug_body__(string & text, const void * buffer, const size_t size) noexcept {
		// Дописываем сведения о размере тела сообщения
		text.append("\r\n<body ").append(fmk::itoa <uint64_t> (static_cast <uint64_t> (size), 10)).append(" bytes>\r\n");
		// Пустое тело не выводим
		if((buffer == nullptr) || (size == 0))
			// Выходим из функции
			return;
		// Признак возможности вывода тела как обычного текста
		bool printable = (size <= 4096);
		/**
		 * Проверяем символы тела на печатаемость
		 */
		if(printable){
			// Буфер тела как строка
			const char * data = static_cast <const char *> (buffer);
			/**
			 * Перебираем октеты тела сообщения
			 */
			for(size_t i = 0; i < size; i++){
				// Очередной символ тела сообщения
				const uint8_t symbol = static_cast <uint8_t> (data[i]);
				// Непечатаемые символы запрещают прямой вывод тела
				if((symbol < 0x20) && (symbol != '\r') && (symbol != '\n') && (symbol != '\t')){
					// Запрещаем прямой вывод тела
					printable = false;
					// Прерываем проверку
					break;
				}
			}
		}
		// Выводим тело сообщения либо пометку об его опущении
		if(printable)
			// Дописываем тело сообщения
			text.append(static_cast <const char *> (buffer), size);
		// Непечатаемое либо крупное тело опускаем
		else text.append((size > 4096) ? "... (body preview omitted)\r\n" : "... (binary body omitted)\r\n");
	}
};

/**
 * @brief Конструктор состояния запроса
 *
 */
awh::client::Web::Front::State::State() noexcept :
 wirefin(false), flushing(false), decoding(false),
 bodyEnded(false), authRetry(false), completed(false),
 hasSource(false), pendingEnd(false), authRetried(false),
 redirecting(false), retargeting(false), headersDone(false),
 streamBound(false), decodeFailed(false), reconnecting(false),
 reproducible(false), trailersDone(false),
 redirects(0), redirectCode(0), rid(0), stream(0), pendingOffset(0),
 trailers(proto::http::proto_t::HTTP1),
 requestHeaders(proto::http::proto_t::HTTP1),
 responseHeaders(proto::http::proto_t::HTTP1),
 redirectLocation{""}, request(nullptr), response(nullptr) {}

/**
 * @brief Метод получения идентификатора запроса по транспортному потоку
 *
 * @param sid идентификатор транспортного потока
 * @return    идентификатор запроса
 *
 */
uint64_t awh::client::Web::Front::route(const uint64_t sid) const noexcept {
	// Ищем идентификатор запроса по транспортному потоку
	auto entry = this->_routes.find(sid);
	// Выводим идентификатор запроса либо сам поток
	return ((entry != this->_routes.end()) ? entry->second : sid);
}
/**
 * @brief Метод поиска состояния запроса
 *
 * @param rid идентификатор запроса
 * @return    состояние запроса либо nullptr
 *
 */
awh::client::Web::Front::state_t * awh::client::Web::Front::state(const uint64_t rid) noexcept {
	// Ищем состояние запроса по идентификатору
	auto entry = this->_requests.find(rid);
	// Выводим состояние запроса либо nullptr
	return ((entry != this->_requests.end()) ? entry->second.get() : nullptr);
}
/**
 * @brief Метод поиска состояния запроса по константному указателю
 *
 * @param rid идентификатор запроса
 * @return    состояние запроса либо nullptr
 *
 */
const awh::client::Web::Front::state_t * awh::client::Web::Front::state(const uint64_t rid) const noexcept {
	// Ищем состояние запроса по идентификатору
	auto entry = this->_requests.find(rid);
	// Выводим состояние запроса либо nullptr
	return ((entry != this->_requests.end()) ? entry->second.get() : nullptr);
}
/**
 * @brief Метод декодирования собранного тела ответа
 *
 * @param state состояние запроса
 * @return      признак успешного декодирования
 *
 */
bool awh::client::Web::Front::decode(state_t & state) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Декодируемые данные тела
		vector <uint8_t> data = state.rawBody;
		// Если заголовок кодирования тела задан
		if(state.responseHeaders.has("Content-Encoding")){
			// Список имён кодирований тела
			const vector <string> encodings = ::__awh_parse_encodings__(state.responseHeaders.at("Content-Encoding"));
			/**
			 * Декодируем кодирования в порядке, обратном применению
			 */
			for(auto item = encodings.rbegin(); item != encodings.rend(); ++item){
				// Пропускаем отсутствие кодирования
				if(*item == "identity")
					// Переходим к следующему кодированию
					continue;
				// Результат декодирования очередного слоя
				vector <uint8_t> decoded;
				// Ищем произвольный кодек по имени кодирования
				auto codec = this->_client._codecs.find(*item);
				// Если произвольный кодек найден
				if(codec != this->_client._codecs.end()){
					// Вызываем произвольный декодер тела
					if((codec->second.second == nullptr) || !codec->second.second(*item, data.data(), data.size(), decoded)){
						/**
						 * Если включён режим отладки
						 */
						#if defined(DEBUG_MODE)
							// Записываем ошибку в лог
							log::debug("Custom codec \"%s\" failed to decode response body of request ID=%llu", __PRETTY_FUNCTION__, {state.rid}, log::flag_t::WARNING, item->c_str(), static_cast <unsigned long long> (state.rid));
						/**
						 * Если режим отладки не включён
						 */
						#else
							// Записываем ошибку в лог
							log::print("Custom codec \"%s\" failed to decode response body of request ID=%llu", log::flag_t::WARNING, item->c_str(), static_cast <unsigned long long> (state.rid));
						#endif
						// Выводим отказ декодирования
						return false;
					}
				// Иначе используем встроенный компрессор
				} else {
					// Метод встроенного компрессора по имени кодирования
					const compressor::method_t method = ::__awh_encoding_method__(*item);
					// Проверяем, что метод настроен потребителем
					if((method == compressor::method_t::NONE) || (find(this->_client._compressors.begin(), this->_client._compressors.end(), method) == this->_client._compressors.end())){
						/**
						 * Если включён режим отладки
						 */
						#if defined(DEBUG_MODE)
							// Записываем ошибку в лог
							log::debug("Unsupported or disabled content encoding \"%s\" of response body of request ID=%llu", __PRETTY_FUNCTION__, {state.rid}, log::flag_t::WARNING, item->c_str(), static_cast <unsigned long long> (state.rid));
						/**
						 * Если режим отладки не включён
						 */
						#else
							// Записываем ошибку в лог
							log::print("Unsupported or disabled content encoding \"%s\" of response body of request ID=%llu", log::flag_t::WARNING, item->c_str(), static_cast <unsigned long long> (state.rid));
						#endif
						// Выводим отказ декодирования
						return false;
					}
					// Декодируем тело встроенным компрессором
					compressor::block_t block;
					// Декодируем очередной слой тела встроенным компрессором
					block.decompress(data.data(), data.size(), method, decoded);
					// Проверяем успешность декодирования
					if(decoded.empty() && !data.empty()){
						/**
						 * Если включён режим отладки
						 */
						#if defined(DEBUG_MODE)
							// Записываем ошибку в лог
							log::debug("Failed to decode response body of request ID=%llu using content encoding \"%s\"", __PRETTY_FUNCTION__, {state.rid}, log::flag_t::WARNING, static_cast <unsigned long long> (state.rid), item->c_str());
						/**
						 * Если режим отладки не включён
						 */
						#else
							// Записываем ошибку в лог
							log::print("Failed to decode response body of request ID=%llu using content encoding \"%s\"", log::flag_t::WARNING, static_cast <unsigned long long> (state.rid), item->c_str());
						#endif
						// Выводим отказ декодирования
						return false;
					}
				}
				// Переносим результат декодирования слоя
				data = ::move(decoded);
			}
		}
		// Запоминаем декодированное тело ответа
		state.body = ::move(data);
		// Выводим успешный результат декодирования
		return true;
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Failed to decode response body of request ID=%llu: %s", __PRETTY_FUNCTION__, {state.rid}, log::flag_t::CRITICAL, static_cast <unsigned long long> (state.rid), error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Failed to decode response body of request ID=%llu: %s", log::flag_t::CRITICAL, static_cast <unsigned long long> (state.rid), error.what());
		#endif
		// Выводим отказ декодирования
		return false;
	}
}
/**
 * @brief Метод сброса состояния ответа перед повторным запросом
 *
 * @param state состояние запроса
 *
 */
void awh::client::Web::Front::restore(state_t & state) noexcept {
	// Сбрасываем код перенаправления
	state.redirectCode = 0;
	// Сбрасываем признак активного потокового декодирования
	state.decoding = false;
	// Сбрасываем признак передачи конца тела
	state.bodyEnded = false;
	// Сбрасываем признак привязки к транспортному потоку
	state.streamBound = false;
	// Сбрасываем признак перенаправления
	state.redirecting = false;
	// Сбрасываем признак перенаправления с переподключением
	state.retargeting = false;
	// Сбрасываем признак получения заголовков
	state.headersDone = false;
	// Сбрасываем признак запущенного переподключения
	state.reconnecting = false;
	// Сбрасываем признак получения трейлеров
	state.trailersDone = false;
	// Сбрасываем признак отказа потокового декодирования
	state.decodeFailed = false;
	// Очищаем собранное тело прежнего ответа
	state.body.clear();
	// Очищаем сырое тело прежнего ответа
	state.rawBody.clear();
	// Очищаем трейлеры прежнего ответа
	state.trailers.clear();
	// Освобождаем потоковые декодеры тела ответа
	state.decoders.clear();
	// Освобождаем провайдер прежнего ответа
	state.response.reset();
	// Очищаем заголовки прежнего ответа
	state.responseHeaders.clear();
	// Сбрасываем адрес перенаправления
	state.redirectLocation.clear();
	// Снимаем привязку заголовков к прежнему провайдеру
	state.responseHeaders.provider(static_cast <const proto::http::provider_t *> (nullptr));
}
/**
 * @brief Метод отправки части тела запроса
 *
 * @param rid       идентификатор запроса
 * @param buffer    буфер части тела
 * @param size      размер части тела
 * @param endStream признак завершения запроса
 * @return          результат отправки
 *
 */
bool awh::client::Web::Front::flushData(state_t & state) noexcept {
	// Повторный вход из синхронного сигнала готовности парсера не допускаем
	if(state.flushing)
		// Выводим признак недосланных данных
		return !state.pending.empty();
	// Помечаем выполняемую досылку очереди тела
	state.flushing = true;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		/**
		 * Досылаем очередь до исчерпания или отказа парсера
		 */
		while(!state.pending.empty()){
			// Отправляем парсеру остаток очереди тела
			const size_t accepted = this->sendDataImpl(state, state.pending.data() + state.pendingOffset, state.pending.size() - state.pendingOffset, state.pendingEnd);
			// Учитываем принятые парсером октеты
			state.pendingOffset += accepted;
			// Если очередь не исчерпана - ждём готовности парсера
			if(state.pendingOffset < state.pending.size()){
				// Снимаем признак выполняемой досылки
				state.flushing = false;
				// Выводим признак недосланных данных
				return true;
			}
			// Очищаем исчерпанную очередь тела
			state.pending.clear();
			// Сбрасываем смещение очереди
			state.pendingOffset = 0;
			// Сбрасываем признак завершения очереди
			state.pendingEnd = false;
		}
		// Снимаем признак выполняемой досылки
		state.flushing = false;
		// Очередь тела исчерпана
		return false;
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Failed to flush request body queue of request ID=%llu: %s", __PRETTY_FUNCTION__, {state.rid}, log::flag_t::CRITICAL, static_cast <unsigned long long> (state.rid), error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Failed to flush request body queue of request ID=%llu: %s", log::flag_t::CRITICAL, static_cast <unsigned long long> (state.rid), error.what());
		#endif
		// Снимаем признак выполняемой досылки
		state.flushing = false;
		// Выводим отказ досылки
		return false;
	}
}
/**
 * @brief Метод запуска потокового декодирования тела ответа
 *
 * @param state состояние запроса
 * @return      признак включения потокового декодирования
 *
 */
bool awh::client::Web::Front::startDecoders(state_t & state) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Без заголовка кодирования тела потоковое декодирование не требуется
		if(!state.responseHeaders.has("Content-Encoding"))
			// Выводим отказ включения потокового декодирования
			return false;
		// Базовый компрессор для создания потоковых сессий
		compressor::block_t block;
		// Потоковые декодеры слоёв кодирования тела
		vector <compressor::stream_t> decoders;
		// Список имён кодирований тела в порядке применения
		const vector <string> encodings = ::__awh_parse_encodings__(state.responseHeaders.at("Content-Encoding"));
		/**
		 * Создаём потоковые декодеры в порядке, обратном применению кодирований
		 */
		for(auto item = encodings.rbegin(); item != encodings.rend(); ++item){
			// Пропускаем отсутствие кодирования
			if((* item) == "identity")
				// Переходим к следующему кодированию
				continue;
			// Произвольный кодек не поддерживает потоковое декодирование
			if(this->_client._codecs.find(* item) != this->_client._codecs.end())
				// Выводим отказ потокового декодирования
				return false;
			// Метод встроенного компрессора по имени кодирования
			const compressor::method_t method = ::__awh_encoding_method__(* item);
			// Проверяем, что метод настроен и поддерживает потоковый режим
			if((method == compressor::method_t::NONE) ||
			   (find(this->_client._compressors.begin(), this->_client._compressors.end(), method) == this->_client._compressors.end()) ||
			   !compressor::block_t::streamable(method))
				// Выводим отказ потокового декодирования
				return false;
			// Создаём потоковую сессию декодирования слоя
			compressor::stream_t decoder = block.stream(method, compressor::event_t::DECODE);
			// Если потоковая сессия не создана - выводим отказ потокового декодирования
			if(!decoder.valid())
				// Выводим отказ потокового декодирования
				return false;
			// Запоминаем потоковый декодер слоя
			decoders.push_back(::move(decoder));
		}
		// Без реальных слоёв кодирования потоковое декодирование не включаем
		if(decoders.empty())
			// Выводим отказ потокового декодирования
			return false;
		// Запоминаем потоковые декодеры тела ответа
		state.decoders = ::move(decoders);
		// Включаем признак потокового декодирования
		state.decoding = true;
		// Сбрасываем признак отказа потокового декодирования
		state.decodeFailed = false;
		// Выводим успешный запуск потокового декодирования
		return true;
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Failed to start streaming decoding of response body of request ID=%llu: %s", __PRETTY_FUNCTION__, {state.rid}, log::flag_t::CRITICAL, static_cast <unsigned long long> (state.rid), error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Failed to start streaming decoding of response body of request ID=%llu: %s", log::flag_t::CRITICAL, static_cast <unsigned long long> (state.rid), error.what());
		#endif
		// Выводим отказ потокового декодирования
		return false;
	}
}
/**
 * @brief Метод завершения потокового декодирования тела ответа
 *
 * @param state состояние запроса
 * @return      признак успешного завершения декодирования
 *
 */
bool awh::client::Web::Front::finishDecoders(state_t & state) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Хвост декодированных данных предыдущего слоя
		vector <uint8_t> input;
		/**
		 * Финализируем декодеры слоёв и прогоняем хвосты по цепочке
		 */
		for(size_t layer = 0; layer < state.decoders.size(); layer++){
			// Результат финализации очередного слоя
			vector <uint8_t> output;
			// Если это первый слой - запускаем его финализацию
			if(layer == 0)
				// Финализируем первый слой декодирования
				state.decoders[layer].finish(output);
			// Иначе подаём хвост предыдущего слоя и финализируем текущий
			else {
				// Подаём хвост предыдущего слоя в текущий декодер
				if(!input.empty())
					// Подаём хвост в текущий слой декодирования
					state.decoders[layer].push(input.data(), input.size(), output);
				// Если текущий декодер остался валиден - финализируем его
				if(state.decoders[layer].valid()){
					// Хвост финализации текущего слоя
					vector <uint8_t> tail;
					// Финализируем текущий слой декодирования
					state.decoders[layer].finish(tail);
					// Дописываем хвост финализации слоя к результату
					output.insert(output.end(), tail.begin(), tail.end());
				}
			}
			// Проверяем, что декодер слоя обработал поток до конца
			if(!state.decoders[layer].valid() || !state.decoders[layer].done()){
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					log::debug("Failed to finish decoding response body of request ID=%llu", __PRETTY_FUNCTION__, {state.rid}, log::flag_t::WARNING, static_cast <unsigned long long> (state.rid));
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог
					log::print("Failed to finish decoding response body of request ID=%llu", log::flag_t::WARNING, static_cast <unsigned long long> (state.rid));
				#endif
				// Выводим отказ завершения декодирования
				return false;
			}
			// Передаём результат слоя на вход следующего слоя
			input = ::move(output);
		}
		// Если получен хвост тела - дописываем его и отдаём потребителю с завершением
		if(!input.empty()){
			// Дописываем октеты хвоста в собранное тело ответа
			state.body.insert(state.body.end(), input.begin(), input.end());
			// Отдаём завершающий фрагмент тела потребителю
			this->emitBody(state, input.data(), input.size(), true);
		// Иначе отдаём потребителю пустой завершающий фрагмент тела
		} else
			// Отдаём завершение тела потребителю
			this->emitBody(state, nullptr, 0, true);
		// Выводим успешный результат завершения декодирования
		return true;
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Failed to finish decoding response body of request ID=%llu: %s", __PRETTY_FUNCTION__, {state.rid}, log::flag_t::CRITICAL, static_cast <unsigned long long> (state.rid), error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Failed to finish decoding response body of request ID=%llu: %s", log::flag_t::CRITICAL, static_cast <unsigned long long> (state.rid), error.what());
		#endif
		// Выводим отказ завершения декодирования
		return false;
	}
}
/**
 * @brief Метод подачи октетов тела ответа потоковым декодерам
 *
 * @param state состояние запроса
 * @param data  буфер октетов тела ответа
 * @param size  размер буфера октетов тела ответа
 * @return      признак успешного декодирования
 *
 */
bool awh::client::Web::Front::feedDecoders(state_t & state, const uint8_t * data, const size_t size) noexcept {
	// Если потоковое декодирование уже отказало - данные не обрабатываем
	if(state.decodeFailed)
		// Выводим отказ декодирования
		return false;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Входные октеты первого слоя декодирования
		vector <uint8_t> input;
		// Если данные переданы - заполняем вход первого слоя
		if((data != nullptr) && (size > 0))
			// Копируем принятые октеты тела во вход первого слоя
			input.assign(data, data + size);
		/**
		 * Прогоняем октеты по всем слоям декодирования
		 */
		for(size_t layer = 0; layer < state.decoders.size(); layer++){
			// Если вход очередного слоя пуст - декодировать нечего
			if(input.empty())
				// Прерываем обход слоёв декодирования
				break;
			// Результат декодирования очередного слоя
			vector <uint8_t> decoded;
			// Декодируем порцию данных очередным слоем
			state.decoders[layer].push(input.data(), input.size(), decoded);
			// Если декодер слоя отказал - фиксируем отказ потокового декодирования
			if(!state.decoders[layer].valid()){
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					log::debug("Failed to decode response body of request ID=%llu: stream decoder failed", __PRETTY_FUNCTION__, {state.rid, data, size}, log::flag_t::WARNING, static_cast <unsigned long long> (state.rid));
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог
					log::print("Failed to decode response body of request ID=%llu: stream decoder failed", log::flag_t::WARNING, static_cast <unsigned long long> (state.rid));
				#endif
				// Сбрасываем признак активного потокового декодирования
				state.decoding = false;
				// Помечаем отказ потокового декодирования
				state.decodeFailed = true;
				// Освобождаем потоковые декодеры
				state.decoders.clear();
				// Выводим отказ декодирования
				return false;
			}
			// Переносим результат слоя на вход следующего слоя
			input = ::move(decoded);
		}
		// Если декодированные данные получены - дописываем их в тело и отдаём потребителю
		if(!input.empty()){
			// Дописываем октеты в собранное тело ответа
			state.body.insert(state.body.end(), input.begin(), input.end());
			// Отдаём фрагмент тела потребителю
			this->emitBody(state, input.data(), input.size(), false);
		}
		// Выводим успешный результат декодирования
		return true;
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Failed to decode response body of request ID=%llu: %s", __PRETTY_FUNCTION__, {state.rid, data, size}, log::flag_t::CRITICAL, static_cast <unsigned long long> (state.rid), error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Failed to decode response body of request ID=%llu: %s", log::flag_t::CRITICAL, static_cast <unsigned long long> (state.rid), error.what());
		#endif
		// Сбрасываем признак активного потокового декодирования
		state.decoding = false;
		// Помечаем отказ потокового декодирования
		state.decodeFailed = true;
		// Освобождаем потоковые декодеры
		state.decoders.clear();
		// Выводим отказ декодирования
		return false;
	}
}
/**
 * @brief Метод завершения разбора ответа сервера
 *
 * @param rid идентификатор запроса
 *
 */
void awh::client::Web::Front::complete(const uint64_t rid) noexcept {
	// Ищем состояние запроса
	state_t * current = this->state(rid);
	// Без состояния запроса завершать нечего
	if((current == nullptr) || current->completed)
		// Выходим из метода
		return;
	// Если ответ требует повтора запроса после вызова авторизации
	if(current->authRetry){
		// Сбрасываем состояние парсера перед повторным запросом
		this->resetMessage();
		// Восстанавливаем состояние запроса для повторной отправки
		this->restore(* current);
		// Снимаем признак повторной отправки
		current->authRetry = false;
		// Отправляем заголовки повторного запроса
		const bool endStream = current->requestBody.empty();
		// Отправляем заголовки повторного запроса
		if(!this->sendHeadersImpl(* current, endStream)){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Failed to resend request ID=%llu after authorization challenge", __PRETTY_FUNCTION__, {rid}, log::flag_t::WARNING, static_cast <unsigned long long> (rid));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Failed to resend request ID=%llu after authorization challenge", log::flag_t::WARNING, static_cast <unsigned long long> (rid));
			#endif
			// Помечаем запрос завершённым при отказе отправки
			current->completed = true;
			// Выводим управление из метода
			return;
		}
		// Если тело запроса сохранено - отправляем его с завершением
		if(!endStream){
			// Отправляем сохранённое тело запроса
			const size_t accepted = this->sendDataImpl(*current, current->requestBody.data(), current->requestBody.size(), true);
			// Если парсер принял не всё тело - сохраняем остаток в очередь
			if(accepted < current->requestBody.size()){
				// Сохраняем недосланный остаток тела
				current->pending.assign(current->requestBody.begin() + accepted, current->requestBody.end());
				// Сбрасываем смещение очереди
				current->pendingOffset = 0;
				// Запоминаем завершение после очереди
				current->pendingEnd = true;
			}
		}
		// Выходим из метода — повторный запрос отправлен
		return;
	}
	// Если ответ является перенаправлением
	if(current->redirecting){
		// Сбрасываем состояние парсера перед повторным запросом
		this->resetMessage();
		// Если перенаправление требует переподключения к другому origin
		if(current->retargeting){
			// Если переподключение уже запущено - ждём его завершения
			if(current->reconnecting)
				// Выходим из метода до восстановления соединения
				return;
			// Помечаем запуск переподключения к новому origin
			current->reconnecting = true;
			// Откладываем переподключение до выхода из обработки текущего сообщения парсером
			const event::id_t tid = this->_timer.timeout(1);
			// Если таймер отложенного переподключения создан
			if(tid > 0)
				// Назначаем обработчик срабатывания таймера
				this->_timer.on <void (const event::id_t)> (tid, &front_t::retargetPending, this, _1);
			// Иначе запускаем переподключение немедленно
			else
				// Запускаем переподключение к новому origin
				this->retargetPending(0);
			// Выходим из метода — новый запрос отправим после переподключения
			return;
		// Иначе запускаем перенаправление на текущем соединении
		} else {
			// Запускаем перенаправление
			if(this->redirect(rid))
				// Выходим из метода — новый запрос уже отправлен
				return;
			// Если перенаправление не удалось - сбрасываем его признак
			current->redirecting = false;
		}
	}
	// Если выполнялось потоковое декодирование тела ответа
	if(current->decoding || current->decodeFailed){
		// Признак успешного завершения потокового декодирования
		bool decoded = !current->decodeFailed;
		// Получаем признак отсутствия выданных потребителю фрагментов тела
		const bool untouched = current->body.empty();
		// Если отказ ещё не зафиксирован - финализируем потоковые декодеры
		if(decoded)
			// Завершаем потоковые декодеры и отдаём хвост тела
			decoded = this->finishDecoders(*current);
		// Признак выполнения блочного декодирования после отказа потокового
		bool fallback = false;
		// Если потоковое декодирование отказало до выдачи тела и сырое тело накоплено
		if(!decoded && untouched && !current->rawBody.empty()){
			// Декодируем накопленное сырое тело блочным путём
			fallback = this->decode(*current);
			// Если блочное декодирование выполнено - считаем тело декодированным
			if(fallback)
				// Отмечаем успешное завершение декодирования
				decoded = true;
		}
		// Если декодирование не удалось - сообщаем об ошибке
		if(!decoded && this->_client._callback.is("error"))
			// Уведомляем потребителя об ошибке декодирования тела
			this->_client._callback.call <void (const uint16_t)> ("error", static_cast <uint16_t> (0));
		// Если завершить тело потребителю не удалось - отдаём пустое завершение
		if(!decoded)
			// Уведомляем потребителя о завершении тела
			this->emitBody(*current, nullptr, 0, true);
		// Иначе если сработал блочный путь - отдаём декодированное тело целиком
		else if(fallback)
			// Уведомляем потребителя о декодированном теле с завершением
			this->emitBody(*current, current->body.empty() ? nullptr : current->body.data(), current->body.size(), true);
		// Сбрасываем признак активного потокового декодирования
		current->decoding = false;
		// Сбрасываем признак отказа потокового декодирования
		current->decodeFailed = false;
		// Освобождаем потоковые декодеры тела ответа
		current->decoders.clear();
	// Иначе если тело ответа было сжато - декодируем его накоплением
	} else if(current->responseHeaders.has("Content-Encoding") && !current->bodyEnded) {
		// Декодируем собранное тело ответа
		const bool decoded = this->decode(*current);
		// Если декодирование не удалось - сообщаем об ошибке
		if(!decoded && this->_client._callback.is("error"))
			// Уведомляем потребителя об ошибке декодирования тела
			this->_client._callback.call <void (const uint16_t)> ("error", static_cast <uint16_t> (0));
		// Отдаём декодированное тело одним фрагментом с завершением
		this->emitBody(*current, current->body.empty() ? nullptr : current->body.data(), current->body.size(), true);
	}
	/**
	 * Если включён режим отладки
	 */
	#if defined(DEBUG_MODE)
		// Выводим тело ответа в стандартный поток вывода
		this->debugResponseBody(*current);
	#endif
	// Помечаем запрос завершённым
	current->completed = true;
	// Если коллбэк завершения установлен
	if(this->_client._callback.is("complete"))
		// Уведомляем потребителя о завершении ответа
		this->_client._callback.call <void (const uint64_t)> ("complete", rid);
}
/**
 * @brief Метод запуска перенаправления после завершения ответа
 *
 * @param rid идентификатор запроса
 * @return    признак запущенного перенаправления
 *
 */
bool awh::client::Web::Front::redirect(const uint64_t rid) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ищем состояние запроса
		state_t * current = this->state(rid);
		// Перенаправление возможно только при готовом состоянии и воспроизводимом теле
		if((current == nullptr) || !current->redirecting || !current->reproducible || (current->request == nullptr)){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Redirection of request ID=%llu is not possible: request is inactive or not reproducible", __PRETTY_FUNCTION__, {rid}, log::flag_t::WARNING, static_cast <unsigned long long> (rid));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Redirection of request ID=%llu is not possible: request is inactive or not reproducible", log::flag_t::WARNING, static_cast <unsigned long long> (rid));
			#endif
			// Выводим отказ перенаправления
			return false;
		}
		// Код перенаправления
		const uint16_t code = current->redirectCode;
		// Метод запроса
		const proto::http::method_t method = current->request->method;
		// Признак смены метода на GET
		bool getMode = false;
		// Если код перенаправления 303 - метод меняется на GET кроме HEAD
		if(code == 303)
			// Разрешаем смену метода на GET
			getMode = (method != proto::http::method_t::HEAD);
		// Если код перенаправления 301 или 302 и метод POST - метод меняется на GET
		else if(((code == 301) || (code == 302)) && (method == proto::http::method_t::POST))
			// Разрешаем смену метода на GET
			getMode = true;
		// Если требуется сменить метод на GET
		if(getMode){
			// Устанавливаем метод GET
			current->request->method = proto::http::method_t::GET;
			// Очищаем тело запроса
			current->requestBody.clear();
			// Очищаем тип содержимого прежнего запроса
			current->requestHeaders.erase("Content-Type");
			// Очищаем заголовки тела прежнего запроса
			current->requestHeaders.erase("Content-Length");
			// Очищаем кодирование тела прежнего запроса
			current->requestHeaders.erase("Content-Encoding");
		}
		// Увеличиваем счётчик выполненных перенаправлений
		current->redirects++;
		// Обновляем путь запроса из разрешённого адреса
		const string target = current->uri.print(uri_t::item_t::REQUEST);
		// Запоминаем новый путь запроса
		current->request->uri = (target.empty() ? "/" : target);
		// Обновляем заголовок Host из нового адреса
		const string host = current->uri.print(uri_t::item_t::HOST);
		// Если хост нового адреса задан - обновляем заголовок Host
		if(!host.empty())
			// Устанавливаем новый заголовок Host
			current->requestHeaders.emplace("Host", string(host), proto::http::headers_t::mode_t::REPLACE);
		// Если тело сохранено - обновляем его длину
		if(!current->requestBody.empty())
			// Устанавливаем длину тела запроса
			current->requestHeaders.emplace("Content-Length", ::to_string(current->requestBody.size()), proto::http::headers_t::mode_t::REPLACE);
		// Синхронизируем заголовки с обновлённым провайдером запроса
		current->requestHeaders.provider(current->request.get());
		// Если схема авторизации задана и не требует вызова сервера - обновляем заголовки авторизации
		if((this->_client._scheme != proto::http::auth_t::type_t::NONE) && (this->_client._scheme != proto::http::auth_t::type_t::DIGEST)){
			// Обновляем заголовки HTTP-авторизации для нового запроса
			if(!this->authenticate(*current)){
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					log::debug("Failed to update authorization headers for redirected request ID=%llu", __PRETTY_FUNCTION__, {rid}, log::flag_t::WARNING, static_cast <unsigned long long> (rid));
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог
					log::print("Failed to update authorization headers for redirected request ID=%llu", log::flag_t::WARNING, static_cast <unsigned long long> (rid));
				#endif
				// Выводим отказ перенаправления
				return false;
			}
		}
		// Сбрасываем состояние прежнего ответа
		this->restore(* current);
		// Отправляем заголовки нового запроса
		const bool endStream = current->requestBody.empty();
		// Отправляем заголовки запроса
		if(!this->sendHeadersImpl(*current, endStream)){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Failed to send redirected request ID=%llu", __PRETTY_FUNCTION__, {rid}, log::flag_t::WARNING, static_cast <unsigned long long> (rid));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Failed to send redirected request ID=%llu", log::flag_t::WARNING, static_cast <unsigned long long> (rid));
			#endif
			// Помечаем завершение запроса
			current->completed = true;
			// Выводим отказ перенаправления
			return false;
		}
		// Если тело запроса сохранено - отправляем его с завершением
		if(!endStream){
			// Отправляем сохранённое тело запроса
			const size_t accepted = this->sendDataImpl(*current, current->requestBody.data(), current->requestBody.size(), true);
			// Если парсер принял не всё тело - сохраняем остаток в очередь
			if(accepted < current->requestBody.size()){
				// Сохраняем недосланный остаток тела
				current->pending.assign(current->requestBody.begin() + accepted, current->requestBody.end());
				// Сбрасываем смещение очереди
				current->pendingOffset = 0;
				// Запоминаем завершение после очереди
				current->pendingEnd = true;
			}
		}
		// Выводим успешный запуск перенаправления
		return true;
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Failed to follow redirect of request ID=%llu: %s", __PRETTY_FUNCTION__, {rid}, log::flag_t::CRITICAL, static_cast <unsigned long long> (rid), error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Failed to follow redirect of request ID=%llu: %s", log::flag_t::CRITICAL, static_cast <unsigned long long> (rid), error.what());
		#endif
		// Выводим отказ перенаправления
		return false;
	}
}
/**
 * @brief Метод отправки октетов в транспорт с досылкой остатка
 *
 * @param buffer буфер отправляемых октетов
 * @param size   размер буфера отправляемых октетов
 *
 */
void awh::client::Web::Front::write(const void * buffer, const size_t size) noexcept {
	// Без октетов отправлять нечего
	if((buffer == nullptr) || (size == 0))
		// Выходим из метода
		return;
	// Если ранее остались недосланные октеты - дописываем новые в очередь
	if(!this->_outgoing.empty())
		// Дописываем октеты в конец очереди
		this->_outgoing.insert(this->_outgoing.end(), static_cast <const uint8_t *> (buffer), static_cast <const uint8_t *> (buffer) + size);
	// Иначе отправляем октеты в транспорт напрямую
	else {
		// Отправляем октеты транспортному клиенту
		const size_t sent = this->_client.transportSend(buffer, size);
		// Если транспорт принял не все октеты - сохраняем остаток
		if(sent < size)
			// Сохраняем недосланный остаток в очередь
			this->_outgoing.insert(this->_outgoing.end(), static_cast <const uint8_t *> (buffer) + sent, static_cast <const uint8_t *> (buffer) + size);
	}
}
/**
 * @brief Метод вывода HTTP-сообщения в стандартный поток вывода
 *
 * @param banner заголовок направления сообщения
 * @param text   текст HTTP-сообщения
 *
 */
void awh::client::Web::Front::debug(const string & banner, const string & text) noexcept {
	// Выводим заголовок сообщения в стандартный поток вывода
	std::cout << "\x1B[33m\x1B[1m^^^^^^^^^ " << banner << " ^^^^^^^^^\x1B[0m" << std::endl;
	// Выводим текст сообщения в стандартный поток вывода
	std::cout << text << std::endl << std::flush;
}
/**
 * @brief Метод вывода запроса в стандартный поток вывода
 *
 * @param state состояние запроса
 *
 */
void awh::client::Web::Front::debugRequest(const state_t & state) noexcept {
	// Без провайдера запроса вывод не строится
	if(state.request == nullptr)
		// Выходим из метода
		return;
	// Текст запроса для вывода
	string text = "";
	// Абсолютный адрес запроса
	string url = state.uri.print(uri_t::item_t::URI);
	// Если абсолютный адрес не собран - выводим цель запроса
	if(url.empty())
		// Заменяем адрес целью провайдера
		url = state.request->uri;
	// Метод запроса
	const string method = string(proto::http::methodName(state.request.get()));
	// Формируем стартовую строку запроса
	text.append(method).append(1, ' ').append(url).append(1, ' ').append(::__awh_http_version__(state.request->version)).append("\r\n");
	/**
	 * Перебираем заголовки запроса
	 */
	for(const auto & header : state.requestHeaders)
		// Дописываем строку заголовка запроса
		text.append(header.name).append(": ").append(header.value).append("\r\n");
	// Выводим запрос в стандартный поток вывода
	this->debug("REQUEST", text);
}
/**
 * @brief Метод вывода ответа в стандартный поток вывода
 *
 * @param state состояние запроса
 *
 */
void awh::client::Web::Front::debugResponse(const state_t & state) noexcept {
	// Без провайдера ответа вывод не строится
	if(state.response == nullptr)
		// Выходим из метода
		return;
	// Сообщение ответа сервера
	string message = state.response->message;
	// Если сообщение не задано - берём стандартное по коду ответа
	if(message.empty())
		// Подставляем стандартное сообщение ответа
		message = string(proto::http::statusMessage(state.response->code));
	// Текст ответа для вывода
	string text = "";
	// Формируем строку состояния ответа
	text.append(::__awh_http_version__(state.response->version)).append(1, ' ').append(fmk::itoa <uint16_t> (state.response->code, 10)).append(1, ' ').append(message).append("\r\n");
	/**
	 * Перебираем заголовки ответа
	 */
	for(const auto & header : state.responseHeaders)
		// Дописываем строку заголовка ответа
		text.append(header.name).append(": ").append(header.value).append("\r\n");
	// Выводим ответ в стандартный поток вывода
	this->debug("RESPONSE", text);
}
/**
 * @brief Метод вывода тела ответа в стандартный поток вывода
 *
 * @param state состояние запроса
 *
 */
void awh::client::Web::Front::debugResponseBody(const state_t & state) noexcept {
	// Собранное либо сырое тело ответа
	const vector <uint8_t> & body = (!state.body.empty() ? state.body : state.rawBody);
	// Текст тела ответа для вывода
	string text = "";
	// Дописываем тело ответа
	::__awh_debug_body__(text, (body.empty() ? nullptr : body.data()), body.size());
	// Выводим тело ответа в стандартный поток вывода
	this->debug("RESPONSE BODY", text);
}
/**
 * @brief Метод вывода тела запроса в стандартный поток вывода
 *
 * @param buffer буфер тела запроса
 * @param size   размер буфера тела запроса
 *
 */
void awh::client::Web::Front::debugRequestBody(const void * buffer, const size_t size) noexcept {
	// Пустое тело запроса не выводим
	if((buffer == nullptr) || (size == 0))
		// Выходим из метода
		return;
	// Текст тела запроса для вывода
	string text = "";
	// Дописываем тело запроса
	::__awh_debug_body__(text, buffer, size);
	// Выводим тело запроса в стандартный поток вывода
	this->debug("REQUEST BODY", text);
}
/**
 * @brief Метод вывода блока заголовков в стандартный поток вывода
 *
 * @param banner  заголовок блока
 * @param headers заголовки для вывода
 *
 */
void awh::client::Web::Front::debugHeaders(const string & banner, const proto::http::headers_t & headers) noexcept {
	// Пустой блок заголовков не выводим
	if(headers.empty())
		// Выходим из метода
		return;
	// Текст блока заголовков для вывода
	string text = "";
	/**
	 * Перебираем заголовки блока
	 */
	for(const auto & header : headers)
		// Дописываем строку заголовка
		text.append(header.name).append(": ").append(header.value).append("\r\n");
	// Выводим блок заголовков в стандартный поток вывода
	this->debug(banner, text);
}
/**
 * @brief Метод подготовки заголовков запроса к отправке
 *
 * @param state состояние запроса
 * @return      результат подготовки заголовков
 *
 */
bool awh::client::Web::Front::prepareHeaders(state_t & state) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Если заголовок Host не задан - дописываем его из адреса запроса
		if(!state.requestHeaders.has("Host")){
			// Значение заголовка Host из адреса запроса
			const string host = state.uri.print(uri_t::item_t::HOST);
			// Дописываем заголовок Host при непустом адресе
			if(!host.empty())
				// Устанавливаем заголовок Host
				state.requestHeaders.emplace("Host", string(host), proto::http::headers_t::mode_t::REPLACE);
		}
		// Если настроены кодеки и заголовок Accept-Encoding не задан
		if(!state.requestHeaders.has("Accept-Encoding") && (!this->_client._compressors.empty() || !this->_client._codecs.empty())){
			// Имя кодирования очередного встроенного метода
			string encoding = "";
			// Список имён поддерживаемых кодирований
			string encodings = "";
			/**
			 * Перебираем встроенные методы компрессии
			 */
			for(const compressor::method_t method : this->_client._compressors){
				// Очищаем имя кодирования очередного встроенного метода
				encoding.clear();
				/**
				 * Определяем имя кодирования встроенного метода
				 */
				switch(static_cast <uint8_t> (method)){
					// Метод GZip
					case static_cast <uint8_t> (compressor::method_t::GZIP):
						// Имя кодирования gzip
						encoding = "gzip";
					break;
					// Метод Zlib
					case static_cast <uint8_t> (compressor::method_t::ZLIB):
					// Метод Deflate
					case static_cast <uint8_t> (compressor::method_t::DEFLATE):
						// Имя кодирования deflate
						encoding = "deflate";
					break;
					// Метод Brotli
					case static_cast <uint8_t> (compressor::method_t::BROTLI):
						// Имя кодирования br
						encoding = "br";
					break;
					// Метод ZStandard
					case static_cast <uint8_t> (compressor::method_t::ZSTD):
						// Имя кодирования zstd
						encoding = "zstd";
					break;
					// Метод LZ4
					case static_cast <uint8_t> (compressor::method_t::LZ4):
						// Имя кодирования lz4
						encoding = "lz4";
					break;
					// Метод BZip2
					case static_cast <uint8_t> (compressor::method_t::BZIP2):
						// Имя кодирования bzip2
						encoding = "bzip2";
					break;
					// Метод LZMA
					case static_cast <uint8_t> (compressor::method_t::LZMA):
						// Имя кодирования lzma
						encoding = "lzma";
					break;
					// Метод Snappy
					case static_cast <uint8_t> (compressor::method_t::SNAPPY):
						// Имя кодирования snappy
						encoding = "snappy";
					break;
					// Прочие методы
					default:
						// Имя кодирования не задано
						encoding = "";
					break;
				}
				// Дописываем имя кодирования при его наличии
				if(!encoding.empty()){
					// Дописываем разделитель перечисления
					if(!encodings.empty())
						// Разделяем кодирования запятой
						encodings.append(", ");
					// Дописываем имя кодирования
					encodings.append(encoding);
				}
			}
			/**
			 * Перебираем произвольные кодеки компрессии
			 */
			for(const auto & item : this->_client._codecs){
				// Дописываем разделитель перечисления
				if(!encodings.empty())
					// Разделяем кодирования запятой
					encodings.append(", ");
				// Дописываем имя произвольного кодирования
				encodings.append(item.first);
			}
			// Устанавливаем заголовок Accept-Encoding при наличии кодирований
			if(!encodings.empty())
				// Дописываем заголовок Accept-Encoding
				state.requestHeaders.emplace("Accept-Encoding", ::move(encodings), proto::http::headers_t::mode_t::REPLACE);
		}
		// Если схема авторизации задана и не требует вызова сервера - формируем заголовки авторизации
		if((this->_client._scheme != proto::http::auth_t::type_t::NONE) && (this->_client._scheme != proto::http::auth_t::type_t::DIGEST))
			// Формируем заголовки HTTP-авторизации запроса
			this->authenticate(state);
		// Выводим успешный результат подготовки заголовков
		return true;
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Failed to prepare request headers of request ID=%llu: %s", __PRETTY_FUNCTION__, {state.rid}, log::flag_t::CRITICAL, static_cast <unsigned long long> (state.rid), error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Failed to prepare request headers of request ID=%llu: %s", log::flag_t::CRITICAL, static_cast <unsigned long long> (state.rid), error.what());
		#endif
		// Выводим отказ подготовки заголовков
		return false;
	}
}
/**
 * @brief Метод копирования заголовков запроса с клонированием провайдера
 *
 * @param headers заголовки исходного запроса
 * @param state   состояние запроса
 * @return        результат копирования
 *
 */
bool awh::client::Web::Front::apply(const proto::http::headers_t & headers, state_t & state) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Провайдер исходных заголовков
		const proto::http::provider_t * provider = headers.provider();
		// Без провайдера запроса отправка невозможна
		if((provider == nullptr) || (provider->direct != proto::http::direct_t::REQUEST)){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Request headers provider is missing or has a wrong direction for request ID=%llu", __PRETTY_FUNCTION__, {state.rid}, log::flag_t::WARNING, static_cast <unsigned long long> (state.rid));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Request headers provider is missing or has a wrong direction for request ID=%llu", log::flag_t::WARNING, static_cast <unsigned long long> (state.rid));
			#endif
			// Выводим отказ подготовки
			return false;
		}
		// Клонируем провайдер исходного запроса
		unique_ptr <proto::http::provider_t> clone = provider->clone();
		// Переносим клонированный провайдер в состояние запроса
		state.request = unique_ptr <proto::http::request_t> (static_cast <proto::http::request_t *> (clone.release()));
		// Копируем заголовки исходного запроса
		state.requestHeaders = headers;
		// Привязываем заголовки к собственному провайдеру запроса
		state.requestHeaders.provider(state.request.get());
		// Выводим успешный результат
		return true;
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Failed to apply request headers of request ID=%llu: %s", __PRETTY_FUNCTION__, {state.rid}, log::flag_t::CRITICAL, static_cast <unsigned long long> (state.rid), error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Failed to apply request headers of request ID=%llu: %s", log::flag_t::CRITICAL, static_cast <unsigned long long> (state.rid), error.what());
		#endif
		// Выводим отказ подготовки
		return false;
	}
}
/**
 * @brief Метод формирования заголовков HTTP-авторизации запроса
 *
 * @param state     состояние запроса
 * @param challenge вызов авторизации сервера
 * @return          признак успешного формирования заголовков
 *
 */
bool awh::client::Web::Front::authenticate(state_t & state, const string_view challenge) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Без схемы авторизации заголовки формировать нечего
		if(this->_client._scheme == proto::http::auth_t::type_t::NONE)
			// Выводим успешный результат
			return true;
		// Модуль HTTP-авторизации клиентской стороны
		proto::http::auth_t auth(proto::http::auth_t::owner_t::CLIENT);
		// Устанавливаем схему и алгоритм хэширования авторизации
		auth.type(this->_client._scheme, this->_client._hash);
		// Устанавливаем учётные данные клиента
		auth.user(this->_client._user);
		// Устанавливаем пароль клиента
		auth.pass(this->_client._pass);
		// Устанавливаем токен доступа BEARER
		auth.token(this->_client._token);
		// Устанавливаем метку подписи HMAC
		auth.label(this->_client._label);
		// Устанавливаем секретный ключ подписи HMAC
		auth.key(this->_client._key);
		// Устанавливаем идентификатор ключа подписи HMAC
		auth.keyId(this->_client._keyId);
		// Если схема авторизации — подпись HMAC
		if(this->_client._scheme == proto::http::auth_t::type_t::HMAC)
			// Устанавливаем одноразовое значение подписи HMAC
			auth.signNonce(::__awh_hmac_nonce__());
		// Метод запроса в текстовом виде
		const string method = ((state.request != nullptr) ? string(proto::http::methodName(state.request.get())) : string());
		// Устанавливаем метод запроса
		auth.method(method);
		// Устанавливаем путь запроса
		auth.uri((state.request != nullptr) ? state.request->uri : "/");
		// Если схема авторизации — подпись HMAC
		if(this->_client._scheme == proto::http::auth_t::type_t::HMAC){
			// Полномочия цели запроса из заголовка Host либо адреса
			const string authority = (state.requestHeaders.has("Host") ? state.requestHeaders.at("Host") : state.uri.print(uri_t::item_t::HOST));
			// Добавляем покрываемый подписью компонент метода запроса
			auth.component("@method", method);
			// Добавляем покрываемый подписью компонент полномочий цели
			auth.component("@authority", authority);
			// Добавляем покрываемый подписью компонент пути цели
			auth.component("@path", (state.request != nullptr) ? state.request->uri : "/");
		}
		// Если передан вызов авторизации сервера - разбираем его
		if(!challenge.empty() && !auth.parse(string(challenge))){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Failed to parse authorization challenge of request ID=%llu", __PRETTY_FUNCTION__, {state.rid, challenge}, log::flag_t::WARNING, static_cast <unsigned long long> (state.rid));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Failed to parse authorization challenge of request ID=%llu", log::flag_t::WARNING, static_cast <unsigned long long> (state.rid));
			#endif
			// Выводим отказ разбора вызова авторизации
			return false;
		}
		// Заголовки HTTP-авторизации запроса
		vector <pair <string, string>> headers;
		// Формируем заголовки HTTP-авторизации запроса
		auth.headers(headers);
		/**
		 * Перебираем сформированные заголовки авторизации
		 */
		for(const auto & header : headers)
			// Устанавливаем заголовок HTTP-авторизации запроса
			state.requestHeaders.emplace(header.first, header.second, proto::http::headers_t::mode_t::REPLACE);
		// Если заголовки авторизации не сформированы - сообщаем об ошибке
		if(headers.empty()){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Authorization headers are not generated for request ID=%llu", __PRETTY_FUNCTION__, {state.rid, challenge}, log::flag_t::WARNING, static_cast <unsigned long long> (state.rid));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Authorization headers are not generated for request ID=%llu", log::flag_t::WARNING, static_cast <unsigned long long> (state.rid));
			#endif
			// Выводим отказ формирования заголовков
			return false;
		}
		// Выводим успешный результат формирования заголовков
		return true;
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Failed to form authorization headers of request ID=%llu: %s", __PRETTY_FUNCTION__, {state.rid, challenge}, log::flag_t::CRITICAL, static_cast <unsigned long long> (state.rid), error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Failed to form authorization headers of request ID=%llu: %s", log::flag_t::CRITICAL, static_cast <unsigned long long> (state.rid), error.what());
		#endif
		// Выводим отказ формирования заголовков
		return false;
	}
}
/**
 * @brief Метод разбора и подготовки адреса запроса
 *
 * @param headers заголовки запроса с провайдером
 * @param state   состояние подготавливаемого запроса
 * @return        результат подготовки
 *
 */
bool awh::client::Web::Front::prepare(const proto::http::headers_t & headers, state_t & state) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Копируем заголовки с клонированием провайдера запроса
		if(!this->apply(headers, state))
			// Выводим отказ подготовки
			return false;
		// Исходный адрес запроса
		const string & source = state.request->uri;
		// Признак абсолютного адреса запроса
		const bool absolute = (source.find("://") != string::npos);
		// Признак разбора адреса запроса
		bool parsed = false;
		// Если адрес запроса абсолютный
		if(absolute){
			// Очищаем адрес от прежнего содержимого
			state.uri.clear();
			// Разбираем абсолютный адрес запроса
			parsed = (state.uri.parse(source) != uri_t::type_t::NONE);
		// Иначе адрес задан относительно цели соединения
		} else {
			// Идентификатор события соединения клиента
			const event::id_t eid = static_cast <event::id_t> (this->_client._id.eid);
			// Хост цели соединения
			const string host = (
				(this->_client._params.protocol == event::protocol_t::QUIC) ?
				this->_client._unit->quic.getTarget(eid) :
				this->_client._unit->client.getTarget(eid)
			);
			// Порт цели соединения
			const uint16_t port = (
				(this->_client._params.protocol == event::protocol_t::QUIC) ?
				this->_client._unit->quic.getTargetPort(eid) :
				this->_client._unit->client.getTargetPort(eid)
			);
			// Схема запроса по защищённости соединения
			const string scheme = ((this->_client._id.ctl > 0) ? "https" : "http");
			// Собираем абсолютный адрес из цели соединения и пути запроса
			string address = fmk::format("%s://%s:%u%s%s", scheme.c_str(), host.c_str(), port, (source.empty() || (source.front() == '/')) ? "" : "/", source.c_str());
			// Очищаем адрес от прежнего содержимого
			state.uri.clear();
			// Разбираем собранный абсолютный адрес
			parsed = (state.uri.parse(address) != uri_t::type_t::NONE);
		}
		// Без разобранного адреса запрос отправить нельзя
		if(!parsed || state.uri.host().empty()){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Failed to parse request URI \"%s\" of request ID=%llu", __PRETTY_FUNCTION__, {state.rid}, log::flag_t::WARNING, source.c_str(), static_cast <unsigned long long> (state.rid));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Failed to parse request URI \"%s\" of request ID=%llu", log::flag_t::WARNING, source.c_str(), static_cast <unsigned long long> (state.rid));
			#endif
			// Выводим отказ подготовки
			return false;
		}
		// Запоминаем метод запроса
		const proto::http::method_t method = state.request->method;
		// Признак расширенного CONNECT (RFC 8441) с протоколом туннеля
		const bool extended = ((method == proto::http::method_t::CONNECT) && !state.request->protocol.empty());
		// Признак метода без тела
		const bool idle = ((method == proto::http::method_t::GET) || (method == proto::http::method_t::HEAD));
		// Собираем путь запроса для строки запроса
		const string target = (((method == proto::http::method_t::CONNECT) && !extended) ? state.uri.print(uri_t::item_t::HOST) : state.uri.print(uri_t::item_t::REQUEST));
		// Запоминаем путь запроса в провайдере
		state.request->uri = (target.empty() ? "/" : target);
		// Синхронизируем заголовки с обновлённым провайдером запроса
		state.requestHeaders.provider(state.request.get());
		// Если метода без тела ещё нет - сохраняем признак
		(void) idle;
		// Выводим успешный результат подготовки
		return true;
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Failed to prepare request ID=%llu: %s", __PRETTY_FUNCTION__, {state.rid}, log::flag_t::CRITICAL, static_cast <unsigned long long> (state.rid), error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Failed to prepare request ID=%llu: %s", log::flag_t::CRITICAL, static_cast <unsigned long long> (state.rid), error.what());
		#endif
		// Выводим отказ подготовки
		return false;
	}
}
/**
 * @brief Метод передачи фрагмента тела в коллбэк потребителя
 *
 * @param state состояние запроса
 * @param data  буфер фрагмента тела
 * @param size  размер фрагмента тела
 * @param end   признак завершения тела
 *
 */
void awh::client::Web::Front::emitBody(state_t & state, const uint8_t * data, const size_t size, const bool end) noexcept {
	// Если коллбэк тела установлен
	if(this->_client._callback.is("body"))
		// Уведомляем потребителя о фрагменте тела ответа
		this->_client._callback.call <void (const uint64_t, const uint8_t *, const size_t, const bool)> ("body", state.rid, data, size, end);
	// Если фрагмент завершает тело - помечаем завершение
	if(end)
		// Запоминаем передачу конца тела
		state.bodyEnded = true;
}
/**
 * @brief Метод обработки фрагмента тела ответа сервера
 *
 * @param rid       идентификатор запроса
 * @param buffer    буфер фрагмента тела
 * @param size      размер фрагмента тела
 * @param endStream признак завершения тела
 * @return          результат обработки
 *
 */
bool awh::client::Web::Front::data(const uint64_t rid, const void * buffer, const size_t size, const bool endStream) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ищем состояние запроса
		state_t * current = this->state(rid);
		// Без состояния запроса данные обработать нельзя
		if(current == nullptr){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Response body received for unknown request ID=%llu", __PRETTY_FUNCTION__, {rid, buffer, size, endStream}, log::flag_t::WARNING, static_cast <unsigned long long> (rid));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Response body received for unknown request ID=%llu", log::flag_t::WARNING, static_cast <unsigned long long> (rid));
			#endif
			// Выводим отказ обработки
			return false;
		}
		// Данные перенаправляемого либо повторяемого ответа потребителю не отдаются
		if(current->redirecting || current->authRetry)
			// Выводим успешный результат обработки
			return true;
		// Буфер принятых данных тела
		const uint8_t * bytes = static_cast <const uint8_t *> (buffer);
		// Если включено потоковое декодирование тела - передаём октеты потоковым декодерам
		if(current->decoding){
			// Если потребителю ещё не отдано тело - накапливаем сырое тело для отката
			if((bytes != nullptr) && (size > 0) && current->body.empty())
				// Дописываем принятые октеты в сырое тело
				current->rawBody.insert(current->rawBody.end(), bytes, bytes + size);
			// Передаём принятые октеты потоковым декодерам тела ответа
			this->feedDecoders(*current, bytes, size);
			// Выводим успешный результат обработки
			return true;
		}
		// Если потоковое декодирование завершилось отказом - данные не обрабатываем
		if(current->decodeFailed){
			// Если потребителю ещё не отдано тело - накапливаем сырое тело для отката
			if((bytes != nullptr) && (size > 0) && current->body.empty())
				// Дописываем принятые октеты в сырое тело
				current->rawBody.insert(current->rawBody.end(), bytes, bytes + size);
			// Выводим успешный результат обработки
			return true;
		}
		// Если данные переданы - накапливаем сырое тело
		if((bytes != nullptr) && (size > 0))
			// Дописываем принятые октеты в сырое тело
			current->rawBody.insert(current->rawBody.end(), bytes, bytes + size);
		// Если ответ не сжат - отдаём тело потребителю по мере поступления
		if(!current->responseHeaders.has("Content-Encoding")){
			// Если данные переданы - дописываем их в собранное тело
			if((bytes != nullptr) && (size > 0))
				// Дописываем октеты в собранное тело
				current->body.insert(current->body.end(), bytes, bytes + size);
			// Отдаём фрагмент тела потребителю
			this->emitBody(*current, bytes, size, endStream);
		// Если ответ сжат - отдаём завершение тела при наличии данных
		} else if(endStream && !current->bodyEnded && ((bytes != nullptr) && (size > 0)))
			// Запоминаем завершение тела без немедленной отдачи сжатых данных
			current->bodyEnded = false;
		// Выводим успешный результат обработки
		return true;
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Failed to process response body of request ID=%llu: %s", __PRETTY_FUNCTION__, {rid, buffer, size, endStream}, log::flag_t::CRITICAL, static_cast <unsigned long long> (rid), error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Failed to process response body of request ID=%llu: %s", log::flag_t::CRITICAL, static_cast <unsigned long long> (rid), error.what());
		#endif
		// Выводим отказ обработки
		return false;
	}
}
/**
 * @brief Метод обработки провайдера заголовков ответа сервера
 *
 * @param rid       идентификатор запроса
 * @param provider  провайдер ответа либо nullptr для трейлеров
 * @param endStream признак завершения сообщения
 * @return          результат обработки
 *
 */
bool awh::client::Web::Front::provider(const uint64_t rid, const proto::http::provider_t * provider, [[maybe_unused]] const bool endStream) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ищем состояние запроса
		state_t * current = this->state(rid);
		// Без состояния запроса провайдер обработать нельзя
		if(current == nullptr){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Response headers received for unknown request ID=%llu", __PRETTY_FUNCTION__, {rid, provider, endStream}, log::flag_t::WARNING, static_cast <unsigned long long> (rid));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Response headers received for unknown request ID=%llu", log::flag_t::WARNING, static_cast <unsigned long long> (rid));
			#endif
			// Выводим отказ обработки
			return false;
		}
		// Если пришёл провайдер трейлеров
		if(provider == nullptr){
			// Помечаем получение трейлеров ответа
			current->trailersDone = true;
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Выводим трейлеры ответа в стандартный поток вывода
				this->debugHeaders("RESPONSE TRAILERS", current->trailers);
			#endif
			// Если коллбэк трейлеров установлен
			if(this->_client._callback.is("trailers"))
				// Уведомляем потребителя о полученных трейлерах ответа
				this->_client._callback.call <void (const uint64_t, const proto::http::headers_t &)> ("trailers", rid, current->trailers);
			// Выводим успешный результат обработки
			return true;
		}
		// Провайдер должен быть ответом сервера
		if((provider->direct != proto::http::direct_t::RESPONSE) || current->headersDone)
			// Выводим успешный результат обработки
			return true;
		// Клонируем провайдер ответа сервера
		unique_ptr <proto::http::provider_t> clone = provider->clone();
		// Помечаем получение заголовков ответа
		current->headersDone = true;
		// Переносим клонированный провайдер в состояние запроса
		current->response = unique_ptr <proto::http::response_t> (static_cast <proto::http::response_t *> (clone.release()));
		// Привязываем заголовки ответа к провайдеру
		current->responseHeaders.provider(current->response.get());
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Выводим ответ в стандартный поток вывода
			this->debugResponse(*current);
		#endif
		// Код состояния ответа сервера
		const uint16_t code = current->response->code;
		// Если сервер вызвал DIGEST-авторизацию и повтор ещё не выполнялся
		if((code == 401) && (this->_client._scheme == proto::http::auth_t::type_t::DIGEST) && !current->authRetried && current->reproducible && current->responseHeaders.has("www-authenticate")){
			// Разбираем вызов авторизации и формируем заголовки повторного запроса
			if(this->authenticate(*current, current->responseHeaders.at("www-authenticate"))){
				// Помечаем необходимость повторной отправки после вызова авторизации
				current->authRetry = true;
				// Помечаем выполненную попытку авторизации
				current->authRetried = true;
				// Выводим успешный результат обработки без уведомления потребителя
				return true;
			}
		}
		// Если коллбэк строки ответа установлен
		if(this->_client._callback.is("response"))
			// Уведомляем потребителя о строке статуса ответа
			this->_client._callback.call <void (const uint64_t, const uint16_t, const string &)> ("response", rid, code, current->response->message);
		// Если коллбэк заголовков ответа установлен
		if(this->_client._callback.is("headers"))
			// Уведомляем потребителя о полученных заголовках ответа
			this->_client._callback.call <void (const uint64_t, const proto::http::headers_t &)> ("headers", rid, current->responseHeaders);
		// Признак ответа перенаправления
		const bool redirected = ((code == 301) || (code == 302) || (code == 303) || (code == 307) || (code == 308));
		// Если ответ является перенаправлением, адрес перенаправления задан и перенаправления включены
		if(redirected && current->responseHeaders.has("Location") && (this->_client._redirects > 0)){
			// Если лимит перенаправлений исчерпан или тело запроса невоспроизводимо - сообщаем о пропуске
			if((current->redirects >= this->_client._redirects) || !current->reproducible){
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					log::debug("Automatic redirect of request ID=%llu is skipped: redirect limit exceeded or request body is not reproducible", __PRETTY_FUNCTION__, {rid, provider, endStream}, log::flag_t::WARNING, static_cast <unsigned long long> (rid));
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем предупреждение в лог
					log::print("Automatic redirect of request ID=%llu is skipped: redirect limit exceeded or request body is not reproducible", log::flag_t::WARNING, static_cast <unsigned long long> (rid));
				#endif
			// Иначе разрешаем адрес перенаправления и запускаем перенаправление
			} else {
				// Адрес перенаправления из заголовка ответа
				const string location = current->responseHeaders.at("Location");
				// Проверяем и разрешаем адрес перенаправления относительно текущего адреса
				uri_t next = current->uri;
				// Если адрес перенаправления разрешён
				if(!location.empty() && next.resolve(location)){
					// Признак перенаправления на другой origin
					const bool crossOrigin = !current->uri.sameOrigin(next);
					// Запоминаем разрешённый адрес нового запроса
					current->uri = next;
					// Помечаем ответ как перенаправляемый
					current->redirecting = true;
					// Помечаем необходимость переподключения при смене origin
					current->retargeting = crossOrigin;
					// Запоминаем код перенаправления
					current->redirectCode = code;
					// Запоминаем адрес перенаправления
					current->redirectLocation = location;
					// Если коллбэк перенаправления установлен
					if(this->_client._callback.is("redirect"))
						// Уведомляем потребителя о перенаправлении
						this->_client._callback.call <void (const uint64_t, const uint32_t, const string &)> ("redirect", rid, static_cast <uint32_t> (code), location);
				// Если адрес перенаправления разрешить не удалось - сообщаем об ошибке
				} else {
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						log::debug("Failed to resolve redirect location \"%s\" of request ID=%llu", __PRETTY_FUNCTION__, {rid, provider, endStream}, log::flag_t::WARNING, location.c_str(), static_cast <unsigned long long> (rid));
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						log::print("Failed to resolve redirect location \"%s\" of request ID=%llu", log::flag_t::WARNING, location.c_str(), static_cast <unsigned long long> (rid));
					#endif
				}
			}
		}
		// Если ответ не является перенаправлением - включаем потоковое декодирование тела
		if(!current->redirecting)
			// Запускаем потоковое декодирование тела ответа при поддержке кодирований
			this->startDecoders(*current);
		// Выводим успешный результат обработки
		return true;
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Failed to process response headers of request ID=%llu: %s", __PRETTY_FUNCTION__, {rid, provider, endStream}, log::flag_t::CRITICAL, static_cast <unsigned long long> (rid), error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Failed to process response headers of request ID=%llu: %s", log::flag_t::CRITICAL, static_cast <unsigned long long> (rid), error.what());
		#endif
		// Выводим отказ обработки
		return false;
	}
}
/**
 * @brief Метод обработки фазы разбора ответа сервера
 *
 * @param rid   идентификатор запроса
 * @param phase фаза разбора
 * @param part  часть сообщения
 * @return      результат обработки
 *
 */
bool awh::client::Web::Front::phase(const uint64_t rid, const proto::http::parser_t::phase_t phase, const proto::http::parser_t::part_t part) noexcept {
	// Если сообщение полностью разобрано - завершаем запрос
	if((phase == proto::http::parser_t::phase_t::END) && (part == proto::http::parser_t::part_t::NONE))
		// Завершаем обработку ответа сервера
		this->complete(rid);
	// Если состояние запроса отсутствует - сообщаем об ошибке
	if(this->state(rid) == nullptr){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Response phase event received for unknown request ID=%llu", __PRETTY_FUNCTION__, {rid, static_cast <uint16_t> (phase), static_cast <uint16_t> (part)}, log::flag_t::WARNING, static_cast <unsigned long long> (rid));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем предупреждение в лог
			log::print("Response phase event received for unknown request ID=%llu", log::flag_t::WARNING, static_cast <unsigned long long> (rid));
		#endif
		// Прерываем разбор ответа сервера
		return false;
	}
	// Продолжаем разбор
	return true;
}
/**
 * @brief Метод обработки заголовка ответа сервера
 *
 * @param rid   идентификатор запроса
 * @param name  имя заголовка
 * @param value значение заголовка
 * @param part  часть сообщения
 * @return      результат обработки
 *
 */
bool awh::client::Web::Front::header(const uint64_t rid, const string_view name, const string_view value, const proto::http::parser_t::part_t part) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ищем состояние запроса
		state_t * current = this->state(rid);
		// Без состояния запроса заголовок обработать нельзя
		if(current == nullptr){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Response header received for unknown request ID=%llu", __PRETTY_FUNCTION__, {rid, name, value, static_cast <uint16_t> (part)}, log::flag_t::WARNING, static_cast <unsigned long long> (rid));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Response header received for unknown request ID=%llu", log::flag_t::WARNING, static_cast <unsigned long long> (rid));
			#endif
			// Выводим отказ обработки
			return false;
		}
		// Если заголовок относится к шапке ответа
		if((part == proto::http::parser_t::part_t::HEADERS) && !current->headersDone)
			// Дописываем заголовок ответа
			current->responseHeaders.emplace(string(name), string(value), proto::http::headers_t::mode_t::APPEND);
		// Если заголовок относится к трейлерам
		else if(part == proto::http::parser_t::part_t::TRAILER)
			// Дописываем трейлер ответа
			current->trailers.emplace(string(name), string(value), proto::http::headers_t::mode_t::APPEND);
		// Если заголовок относится к шапке ответа и коллбэк установлен
		if((part == proto::http::parser_t::part_t::HEADERS) && this->_client._callback.is("header"))
			// Уведомляем потребителя о полученном заголовке ответа
			this->_client._callback.call <void (const uint64_t, const string_view, const string_view)> ("header", rid, name, value);
		// Если трейлер относится к трейлерам и коллбэк установлен
		else if((part == proto::http::parser_t::part_t::TRAILER) && this->_client._callback.is("trailer"))
			// Уведомляем потребителя о полученном трейлере ответа
			this->_client._callback.call <void (const uint64_t, const string_view, const string_view)> ("trailer", rid, name, value);
		// Выводим успешный результат обработки
		return true;
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Failed to process response header of request ID=%llu: %s", __PRETTY_FUNCTION__, {rid, name, value, static_cast <uint16_t> (part)}, log::flag_t::CRITICAL, static_cast <unsigned long long> (rid), error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Failed to process response header of request ID=%llu: %s", log::flag_t::CRITICAL, static_cast <unsigned long long> (rid), error.what());
		#endif
		// Выводим отказ обработки
		return false;
	}
}
/**
 * @brief Метод сброса состояния парсера после завершения сообщения
 *
 */
void awh::client::Web::Front::resetMessage() noexcept {}
/**
 * @brief Метод подготовки фронта к работе поверх нового соединения
 *
 */
void awh::client::Web::Front::reconnect() noexcept {
	// Очищаем соответствие транспортных потоков прежнего соединения
	this->_routes.clear();
	// Освобождаем очередь октетов прежнего соединения
	this->_outgoing.clear();
}
/**
 * @brief Метод обработки освобождения очереди отправки соединения
 *
 * @param room объём освободившейся очереди отправки
 *
 */
void awh::client::Web::Front::available([[maybe_unused]] const size_t room) noexcept {
	// Если очередь недосланных октетов не пуста
	if(!this->_outgoing.empty()){
		// Отправляем накопленные октеты транспортному клиенту
		const size_t sent = this->_client.transportSend(this->_outgoing.data(), this->_outgoing.size());
		// Если часть очереди отправлена - удаляем отправленную часть
		if(sent > 0)
			// Удаляем отправленные октеты из очереди
			this->_outgoing.erase(this->_outgoing.begin(), this->_outgoing.begin() + sent);
	}
}
/**
 * @brief Метод отправки PING
 *
 * @param token токен проверки
 * @return      признак постановки PING к отправке
 *
 */
bool awh::client::Web::Front::ping([[maybe_unused]] const uint64_t token) noexcept {
	/**
	 * Если включён режим отладки
	 */
	#if defined(DEBUG_MODE)
		// Записываем ошибку в лог
		log::debug("PING is not supported by the current protocol front", __PRETTY_FUNCTION__, {token}, log::flag_t::WARNING);
	/**
	 * Если режим отладки не включён
	 */
	#else
		// Записываем предупреждение о неподдерживаемом методе в лог
		log::print("PING is not supported by the current protocol front", log::flag_t::WARNING);
	#endif
	// Базовый фронт PING не поддерживает
	return false;
}
/**
 * @brief Метод закрытия соединения фронта
 *
 * @param code   код закрытия
 * @param reason причина закрытия
 *
 */
void awh::client::Web::Front::close([[maybe_unused]] const uint64_t code, [[maybe_unused]] string_view reason) noexcept {}
/**
 * @brief Метод обработки готовности потока к отправке
 *
 * @param sid  идентификатор потока
 * @param room объём доступного окна потока
 *
 */
void awh::client::Web::Front::writable([[maybe_unused]] const uint64_t sid, [[maybe_unused]] const size_t room) noexcept {}
/**
 * @brief Метод обработки данных потока QUIC
 *
 * @param sid  идентификатор потока
 * @param data данные потока
 * @param fin  признак завершения потока
 *
 */
void awh::client::Web::Front::stream([[maybe_unused]] const uint64_t sid, [[maybe_unused]] const string & data, [[maybe_unused]] const bool fin) noexcept {}
/**
 * @brief Метод возобновления отложенного перенаправления после переподключения
 *
 */
void awh::client::Web::Front::resume() noexcept {
	/**
	 * Перебираем состояния запросов соединения
	 */
	for(auto & item : this->_requests){
		// Получаем состояние очередного запроса
		state_t * current = item.second.get();
		// Пропускаем запросы, не ожидающие переподключения
		if((current == nullptr) || !current->retargeting || !current->reconnecting)
			// Переходим к следующему запросу
			continue;
		// Снимаем признак ожидания переподключения
		current->reconnecting = false;
		// Запускаем отложенное перенаправление
		if(!this->redirect(current->rid)){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Failed to resume cross-origin redirect of request ID=%llu", __PRETTY_FUNCTION__, {}, log::flag_t::WARNING, static_cast <unsigned long long> (current->rid));
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем предупреждение об отказе возобновления перенаправления
				log::print("Failed to resume cross-origin redirect of request ID=%llu", log::flag_t::WARNING, static_cast <unsigned long long> (current->rid));
			#endif
			// Снимаем признак перенаправления с переподключением
			current->retargeting = false;
			// Сбрасываем признак перенаправления ответа
			current->redirecting = false;
			// Отдаём исходный ответ перенаправления как конечный
			this->complete(current->rid);
		}
	}
}
/**
 * @brief Метод проверки наличия незавершённых запросов
 *
 * @return признак наличия незавершённых запросов
 *
 */
bool awh::client::Web::Front::pending() const noexcept {
	/**
	 * Перебираем состояния запросов соединения
	 */
	for(const auto & item : this->_requests){
		// Получаем состояние очередного запроса
		const state_t * current = item.second.get();
		// Если запрос ещё не завершён — соединение занято
		if((current != nullptr) && !current->completed)
			// Выводим признак наличия незавершённого запроса
			return true;
	}
	// Незавершённых запросов нет
	return false;
}
/**
 * @brief Метод переноса состояний запросов из прежнего фронта при смене протокола
 *
 * @param previous прежний протокольный фронт соединения
 *
 */
void awh::client::Web::Front::adopt(front_t & previous) noexcept {
	/**
	 * Переносим состояния запросов прежнего соединения
	 */
	for(auto & item : previous._requests)
		// Переносим состояние запроса в новый фронт
		this->_requests.emplace(item.first, ::move(item.second));
	// Очищаем таблицу прежнего фронта
	previous._requests.clear();
	// Сохраняем счётчик выданных идентификаторов запросов
	if(previous._nextRid > this->_nextRid)
		// Переносим счётчик идентификаторов запросов
		this->_nextRid = previous._nextRid;
}
/**
 * @brief Метод завершения отложенного перенаправления при отказе переподключения
 *
 */
void awh::client::Web::Front::retargetFailed() noexcept {
	/**
	 * Перебираем состояния запросов соединения
	 */
	for(auto & item : this->_requests){
		// Получаем состояние очередного запроса
		state_t * current = item.second.get();
		// Пропускаем запросы, не ожидающие переподключения
		if((current == nullptr) || !current->retargeting || !current->reconnecting)
			// Переходим к следующему запросу
			continue;
		// Снимаем признак перенаправления с переподключением
		current->retargeting = false;
		// Сбрасываем признак перенаправления ответа
		current->redirecting = false;
		// Снимаем признак запущенного переподключения
		current->reconnecting = false;
		// Отдаём исходный ответ перенаправления как конечный
		this->complete(current->rid);
	}
}
/**
 * @brief Метод запуска отложенного переподключения к другому origin
 *
 * @param tid идентификатор сработавшего таймера
 *
 */
void awh::client::Web::Front::retargetPending([[maybe_unused]] const event::id_t tid) noexcept {
	/**
	 * Перебираем состояния запросов соединения
	 */
	for(auto & item : this->_requests){
		// Получаем состояние очередного запроса
		state_t * current = item.second.get();
		// Пропускаем запросы, не ожидающие переподключения
		if((current == nullptr) || !current->retargeting || !current->reconnecting)
			// Переходим к следующему запросу
			continue;
		// Запускаем переподключение клиента к новому origin
		if(this->_client.retargetOrigin(current->uri.host(), current->uri.port()))
			// Переходим к следующему запросу — новый запрос отправим после переподключения
			continue;
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Failed to reconnect for cross-origin redirect of request ID=%llu", __PRETTY_FUNCTION__, {tid}, log::flag_t::WARNING, static_cast <unsigned long long> (current->rid));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем предупреждение об отказе переподключения
			log::print("Failed to reconnect for cross-origin redirect of request ID=%llu", log::flag_t::WARNING, static_cast <unsigned long long> (current->rid));
		#endif
		// Снимаем признак перенаправления с переподключением
		current->retargeting = false;
		// Сбрасываем признак перенаправления ответа
		current->redirecting = false;
		// Снимаем признак запущенного переподключения
		current->reconnecting = false;
		// Отдаём исходный ответ перенаправления как конечный
		this->complete(current->rid);
	}
}
/**
 * @brief Метод начала поточной отправки запроса
 *
 * @param headers   заголовки запроса
 * @param endStream признак завершения запроса
 * @return          идентификатор запроса
 *
 */
uint64_t awh::client::Web::Front::sendHeaders(const proto::http::headers_t & headers, const bool endStream) noexcept {
	// Идентификатор нового запроса
	const uint64_t rid = this->allocate();
	// Без идентификатора запрос не создать
	if(rid == 0){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Failed to allocate identifier of a new request", __PRETTY_FUNCTION__, {endStream}, log::flag_t::CRITICAL);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Failed to allocate identifier of a new request", log::flag_t::CRITICAL);
		#endif
		// Выводим отказ отправки
		return 0;
	}
	// Создаём состояние нового запроса
	auto state = make_unique <state_t> ();
	// Запоминаем идентификатор запроса
	state->rid = rid;
	// Подготавливаем адрес и заголовки запроса
	if(!this->prepare(headers, * state))
		// Выводим отказ отправки
		return 0;
	// Запрос без тела воспроизводим при перенаправлении
	state->reproducible = endStream;
	// Подготавливаем заголовки запроса
	if(!this->prepareHeaders(* state))
		// Выводим отказ отправки
		return 0;
	// Запоминаем состояние запроса
	state_t * current = state.get();
	// Переносим состояние в таблицу запросов
	this->_requests.emplace(rid, ::move(state));
	// Отправляем заголовки запроса
	if(!this->sendHeadersImpl(*current, endStream)){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Failed to send request headers of request ID=%llu", __PRETTY_FUNCTION__, {endStream}, log::flag_t::WARNING, static_cast <unsigned long long> (rid));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Failed to send request headers of request ID=%llu", log::flag_t::WARNING, static_cast <unsigned long long> (rid));
		#endif
		// Удаляем состояние неотправленного запроса
		this->_requests.erase(rid);
		// Выводим отказ отправки
		return 0;
	}
	// Выводим идентификатор отправленного запроса
	return rid;
}
/**
 * @brief Метод выделения идентификатора нового запроса
 *
 * @return идентификатор запроса
 *
 */
uint64_t awh::client::Web::Front::send(const proto::http::headers_t & headers, const void * buffer, const size_t size) noexcept {
	// Идентификатор нового запроса
	const uint64_t rid = this->allocate();
	// Без идентификатора запрос не создать
	if(rid == 0){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Failed to allocate identifier of a new request", __PRETTY_FUNCTION__, {buffer, size}, log::flag_t::CRITICAL);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Failed to allocate identifier of a new request", log::flag_t::CRITICAL);
		#endif
		// Выводим отказ отправки
		return 0;
	}
	// Создаём состояние нового запроса
	auto state = make_unique <state_t> ();
	// Запоминаем идентификатор запроса
	state->rid = rid;
	// Подготавливаем адрес и заголовки запроса
	if(!this->prepare(headers, * state))
		// Выводим отказ отправки
		return 0;
	// Если тело запроса передано - запоминаем его для возможных повторов
	if((buffer != nullptr) && (size > 0)){
		// Отмечаем воспроизводимость тела запроса
		state->reproducible = true;
		// Запоминаем тело фиксированного запроса
		state->requestBody.assign(static_cast <const uint8_t *> (buffer), static_cast <const uint8_t *> (buffer) + size);
	}
	// Если тело не передано - запрос воспроизводим
	if(state->requestBody.empty())
		// Отмечаем воспроизводимость запроса
		state->reproducible = true;
	// Подготавливаем заголовки запроса
	if(!this->prepareHeaders(* state))
		// Выводим отказ отправки
		return 0;
	// Если тело запроса задано и длина тела не указана - дописываем длину
	if(!state->requestBody.empty() && !state->requestHeaders.has("Content-Length") && !state->requestHeaders.has("Transfer-Encoding"))
		// Устанавливаем длину тела запроса
		state->requestHeaders.emplace("Content-Length", ::to_string(state->requestBody.size()), proto::http::headers_t::mode_t::REPLACE);
	// Сохраняем состояние запроса и отправляем заголовки
	state_t * current = state.get();
	// Переносим состояние в таблицу запросов
	this->_requests.emplace(rid, ::move(state));
	// Признак отсутствия тела запроса
	const bool endStream = current->requestBody.empty();
	// Отправляем заголовки запроса
	if(!this->sendHeadersImpl(*current, endStream)){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Failed to send request ID=%llu", __PRETTY_FUNCTION__, {buffer, size}, log::flag_t::WARNING, static_cast <unsigned long long> (rid));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Failed to send request ID=%llu", log::flag_t::WARNING, static_cast <unsigned long long> (rid));
		#endif
		// Удаляем состояние неотправленного запроса
		this->_requests.erase(rid);
		// Выводим отказ отправки
		return 0;
	}
	// Если тело запроса задано - отправляем его с завершением
	if(!endStream){
		// Отправляем тело запроса с завершением
		const size_t accepted = this->sendDataImpl(*current, current->requestBody.data(), current->requestBody.size(), true);
		// Если парсер принял не всё тело - сохраняем остаток в очередь
		if(accepted < current->requestBody.size()){
			// Сохраняем недосланный остаток тела
			current->pending.assign(current->requestBody.begin() + accepted, current->requestBody.end());
			// Сбрасываем смещение очереди
			current->pendingOffset = 0;
			// Запоминаем завершение после очереди
			current->pendingEnd = true;
		}
	}
	// Выводим идентификатор отправленного запроса
	return rid;
}
/**
 * @brief Метод завершения поточной отправки запроса
 *
 * @param rid идентификатор запроса
 * @return    результат завершения
 *
 */
bool awh::client::Web::Front::sendEnd(const uint64_t rid) noexcept {
	// Завершаем отправку запроса пустым фрагментом тела
	return this->sendData(rid, nullptr, 0, true);
}
/**
 * @brief Метод отправки трейлеров запроса
 *
 * @param rid      идентификатор запроса
 * @param trailers трейлеры запроса
 * @return         результат отправки
 *
 */
bool awh::client::Web::Front::sendTrailers(const uint64_t rid, const proto::http::headers_t & trailers) noexcept {
	// Ищем состояние запроса
	state_t * current = this->state(rid);
	// Без состояния запроса отправлять нечего
	if((current == nullptr) || current->completed){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Cannot send trailers: request ID=%llu is not active", __PRETTY_FUNCTION__, {rid}, log::flag_t::WARNING, static_cast <unsigned long long> (rid));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Cannot send trailers: request ID=%llu is not active", log::flag_t::WARNING, static_cast <unsigned long long> (rid));
		#endif
		// Выводим отказ отправки
		return false;
	}
	// Отправляем трейлеры запроса
	return this->sendTrailersImpl(*current, trailers);
}
/**
 * @brief Метод отправки части тела запроса
 *
 * @param rid       идентификатор запроса
 * @param buffer    буфер части тела
 * @param size      размер части тела
 * @param endStream признак завершения запроса
 * @return          результат отправки
 *
 */
bool awh::client::Web::Front::sendData(const uint64_t rid, const void * buffer, const size_t size, const bool endStream) noexcept {
	// Ищем состояние запроса
	state_t * current = this->state(rid);
	// Без состояния запроса отправлять нечего
	if((current == nullptr) || current->completed){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Cannot send request body: request ID=%llu is not active", __PRETTY_FUNCTION__, {rid, buffer, size, endStream}, log::flag_t::WARNING, static_cast <unsigned long long> (rid));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Cannot send request body: request ID=%llu is not active", log::flag_t::WARNING, static_cast <unsigned long long> (rid));
		#endif
		// Выводим отказ отправки
		return false;
	}
	// Если очередь тела не пуста - дописываем данные в её конец
	if(!current->pending.empty()){
		// Если переданы новые октеты - дописываем их в очередь
		if((buffer != nullptr) && (size > 0))
			// Дописываем октеты в очередь тела
			current->pending.insert(current->pending.end(), static_cast <const uint8_t *> (buffer), static_cast <const uint8_t *> (buffer) + size);
		// Обновляем признак завершения после очереди
		current->pendingEnd = (current->pendingEnd || endStream);
	// Иначе формируем новую очередь из переданных октетов
	} else if((buffer != nullptr) && (size > 0)) {
		// Запоминаем переданные октеты тела
		current->pending.assign(static_cast <const uint8_t *> (buffer), static_cast <const uint8_t *> (buffer) + size);
		// Сбрасываем смещение очереди
		current->pendingOffset = 0;
		// Запоминаем признак завершения после очереди
		current->pendingEnd = endStream;
	// Если данных нет, но нужно завершение - отправляем его напрямую
	} else if(endStream)
		// Отправляем пустой завершающий фрагмент тела
		return (this->sendDataImpl(* current, nullptr, 0, true) == 0);
	// Досылаем очередь тела до исчерпания или отказа парсера
	this->flushData(*current);
	// Данные приняты к доставке
	return true;
}
/**
 * @brief Метод назначения вытягивающего источника тела запроса
 *
 * @param rid    идентификатор запроса
 * @param source источник тела запроса
 * @return       результат назначения
 *
 */
bool awh::client::Web::Front::dataSource(const uint64_t rid, const web_t::body_source_t & source) noexcept {
	// Ищем состояние запроса
	state_t * current = this->state(rid);
	// Без состояния запроса источник не назначить
	if((current == nullptr) || current->completed || !source){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Cannot assign request body source: request ID=%llu is not active or source is empty", __PRETTY_FUNCTION__, {rid}, log::flag_t::WARNING, static_cast <unsigned long long> (rid));
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Cannot assign request body source: request ID=%llu is not active or source is empty", log::flag_t::WARNING, static_cast <unsigned long long> (rid));
		#endif
		// Выводим отказ назначения
		return false;
	}
	// Запоминаем источник тела запроса
	current->source = source;
	// Отмечаем наличие вытягивающего источника
	current->hasSource = true;
	// Назначаем источник телу запроса
	return this->sourceImpl(*current);
}
/**
 * @brief Метод получения разобранного адреса запроса
 *
 * @param rid идентификатор запроса
 * @return    разобранный адрес запроса
 *
 */
awh::uri_t awh::client::Web::Front::requestURI(const uint64_t rid) const noexcept {
	// Ищем состояние запроса
	const state_t * current = this->state(rid);
	// Выводим разобранный адрес запроса при наличии состояния
	return ((current != nullptr) ? current->uri : uri_t());
}
/**
 * @brief Метод получения собранного тела ответа
 *
 * @param rid идентификатор запроса
 * @return    тело ответа либо nullptr
 *
 */
const vector <uint8_t> * awh::client::Web::Front::body(const uint64_t rid) const noexcept {
	// Ищем состояние запроса
	const state_t * current = this->state(rid);
	// Выводим тело ответа при получении заголовков
	return (((current != nullptr) && current->headersDone) ? &current->body : nullptr);
}
/**
 * @brief Метод получения собранных заголовков ответа
 *
 * @param rid идентификатор запроса
 * @return    заголовки ответа либо nullptr
 *
 */
const awh::proto::http::headers_t * awh::client::Web::Front::headers(const uint64_t rid) const noexcept {
	// Ищем состояние запроса
	const state_t * current = this->state(rid);
	// Выводим заголовки ответа при их получении
	return (((current != nullptr) && current->headersDone) ? &current->responseHeaders : nullptr);
}
/**
 * @brief Метод получения собранных трейлеров ответа
 *
 * @param rid идентификатор запроса
 * @return    трейлеры ответа либо nullptr
 *
 */
const awh::proto::http::headers_t * awh::client::Web::Front::trailers(const uint64_t rid) const noexcept {
	// Ищем состояние запроса
	const state_t * current = this->state(rid);
	// Выводим трейлеры ответа при их получении
	return (((current != nullptr) && current->trailersDone) ? &current->trailers : nullptr);
}
/**
 * @brief Метод получения провайдера ответа
 *
 * @param rid идентификатор запроса
 * @return    провайдер ответа либо nullptr
 *
 */
const awh::proto::http::provider_t * awh::client::Web::Front::response(const uint64_t rid) const noexcept {
	// Ищем состояние запроса
	const state_t * current = this->state(rid);
	// Выводим провайдер ответа при его получении
	return (((current != nullptr) && current->headersDone) ? current->response.get() : nullptr);
}
/**
 * @brief Конструктор класса сервера для работы с протоколом WebSocket
 *
 * @param client фасад клиента WEB
 *
 */
awh::client::Web::Front::Front(web_t & client) noexcept :
 _client(client), _nextRid(0) {}
/**
 * @brief Деструктор: очищает сервера для работы с протоколом WebSocket
 *
 */
awh::client::Web::Front::~Front() noexcept {
	// Снимаем таймер отложенного переподключения
	this->_timer.clear();
}

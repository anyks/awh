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
};

/**
 * @brief Конструктор состояния запроса
 *
 */
awh::client::Web::Front::State::State() noexcept :
 wirefin(false), flushing(false), bodyEnded(false),
 authRetry(false), completed(false), hasSource(false),
 pendingEnd(false), authRetried(false), redirecting(false),
 headersDone(false), streamBound(false), reproducible(false),
 trailersDone(false), redirects(0), redirectCode(0), rid(0),
 stream(0), pendingOffset(0), trailers(proto::http::proto_t::HTTP1),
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
			// Начало очередного имени кодирования
			size_t begin = 0;
			// Список имён кодирований тела
			vector <string> encodings;
			// Значение заголовка кодирования тела
			const string encoding = state.responseHeaders.at("Content-Encoding");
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
					if((codec->second.second == nullptr) || !codec->second.second(*item, data.data(), data.size(), decoded))
						// Выводим отказ декодирования
						return false;
				// Иначе используем встроенный компрессор
				} else {
					// Метод встроенного компрессора по имени кодирования
					const compressor::method_t method = ::__awh_encoding_method__(*item);
					// Проверяем, что метод настроен потребителем
					if((method == compressor::method_t::NONE) || (find(this->_client._compressors.begin(), this->_client._compressors.end(), method) == this->_client._compressors.end()))
						// Выводим отказ декодирования
						return false;
					// Декодируем тело встроенным компрессором
					compressor::Block block;
					// Декодируем очередной слой тела встроенным компрессором
					block.decompress(data.data(), data.size(), method, decoded);
					// Проверяем успешность декодирования
					if(decoded.empty() && !data.empty())
						// Выводим отказ декодирования
						return false;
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
	} catch(const exception &) {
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
	// Сбрасываем признак передачи конца тела
	state.bodyEnded = false;
	// Сбрасываем признак привязки к транспортному потоку
	state.streamBound = false;
	// Сбрасываем признак перенаправления
	state.redirecting = false;
	// Сбрасываем признак получения заголовков
	state.headersDone = false;
	// Сбрасываем признак получения трейлеров
	state.trailersDone = false;
	// Освобождаем провайдер прежнего ответа
	state.response.reset();
	// Очищаем собранное тело прежнего ответа
	state.body.clear();
	// Очищаем сырое тело прежнего ответа
	state.rawBody.clear();
	// Очищаем трейлеры прежнего ответа
	state.trailers.clear();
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
	} catch(const exception &) {
		// Снимаем признак выполняемой досылки
		state.flushing = false;
		// Выводим отказ досылки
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
		this->restore(*current);
		// Снимаем признак повторной отправки
		current->authRetry = false;
		// Отправляем заголовки повторного запроса
		const bool endStream = current->requestBody.empty();
		// Отправляем заголовки повторного запроса
		if(!this->sendHeadersImpl(*current, endStream)){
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
		// Запускаем перенаправление
		if(this->redirect(rid))
			// Выходим из метода — новый запрос уже отправлен
			return;
		// Если перенаправление не удалось - сбрасываем его признак
		current->redirecting = false;
	}
	// Если тело ответа было сжато - декодируем его
	if(current->responseHeaders.has("Content-Encoding") && !current->bodyEnded){
		// Декодируем собранное тело ответа
		const bool decoded = this->decode(*current);
		// Если декодирование не удалось - сообщаем об ошибке
		if(!decoded && this->_client._callback.is("error"))
			// Уведомляем потребителя об ошибке декодирования тела
			this->_client._callback.call <void (const uint16_t)> ("error", static_cast <uint16_t> (0));
		// Отдаём декодированное тело одним фрагментом с завершением
		this->emitBody(*current, current->body.empty() ? nullptr : current->body.data(), current->body.size(), true);
	}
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
		if((current == nullptr) || !current->redirecting || !current->reproducible || (current->request == nullptr))
			// Выводим отказ перенаправления
			return false;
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
		// Сбрасываем состояние прежнего ответа
		this->restore(*current);
		// Отправляем заголовки нового запроса
		const bool endStream = current->requestBody.empty();
		// Отправляем заголовки запроса
		if(!this->sendHeadersImpl(*current, endStream)){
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
	} catch(const exception &) {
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
	std::cout << "\x1B[33m\x1B[1m" << banner << "\x1B[0m" << std::endl;
	// Выводим текст сообщения в стандартный поток вывода
	std::cout << text << std::endl << std::flush;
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
			for(const awh::compressor::method_t method : this->_client._compressors){
				// Очищаем имя кодирования очередного встроенного метода
				encoding.clear();
				/**
				 * Определяем имя кодирования встроенного метода
				 */
				switch(static_cast <uint8_t> (method)){
					// Метод GZip
					case static_cast <uint8_t> (awh::compressor::method_t::GZIP):
						// Имя кодирования gzip
						encoding = "gzip";
					break;
					// Метод Zlib
					case static_cast <uint8_t> (awh::compressor::method_t::ZLIB):
					// Метод Deflate
					case static_cast <uint8_t> (awh::compressor::method_t::DEFLATE):
						// Имя кодирования deflate
						encoding = "deflate";
					break;
					// Метод Brotli
					case static_cast <uint8_t> (awh::compressor::method_t::BROTLI):
						// Имя кодирования br
						encoding = "br";
					break;
					// Метод ZStandard
					case static_cast <uint8_t> (awh::compressor::method_t::ZSTD):
						// Имя кодирования zstd
						encoding = "zstd";
					break;
					// Метод LZ4
					case static_cast <uint8_t> (awh::compressor::method_t::LZ4):
						// Имя кодирования lz4
						encoding = "lz4";
					break;
					// Метод BZip2
					case static_cast <uint8_t> (awh::compressor::method_t::BZIP2):
						// Имя кодирования bzip2
						encoding = "bzip2";
					break;
					// Метод LZMA
					case static_cast <uint8_t> (awh::compressor::method_t::LZMA):
						// Имя кодирования lzma
						encoding = "lzma";
					break;
					// Метод Snappy
					case static_cast <uint8_t> (awh::compressor::method_t::SNAPPY):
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
	} catch(const exception &) {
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
		if((provider == nullptr) || (provider->direct != proto::http::direct_t::REQUEST))
			// Выводим отказ подготовки
			return false;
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
	} catch(const exception &) {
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
		if(!challenge.empty() && !auth.parse(string(challenge)))
			// Выводим отказ разбора вызова авторизации
			return false;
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
		// Выводим успешный результат формирования заголовков
		return !headers.empty();
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception &) {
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
		if(!parsed || state.uri.host().empty())
			// Выводим отказ подготовки
			return false;
		// Запоминаем метод запроса
		const proto::http::method_t method = state.request->method;
		// Признак метода без тела
		const bool idle = ((method == proto::http::method_t::GET) || (method == proto::http::method_t::HEAD));
		// Собираем путь запроса для строки запроса
		const string target = state.uri.print(uri_t::item_t::REQUEST);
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
	} catch(const exception &) {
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
		if(current == nullptr)
			// Выводим отказ обработки
			return false;
		// Данные перенаправляемого либо повторяемого ответа потребителю не отдаются
		if(current->redirecting || current->authRetry)
			// Выводим успешный результат обработки
			return true;
		// Буфер принятых данных тела
		const uint8_t * bytes = static_cast <const uint8_t *> (buffer);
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
	} catch(const exception &) {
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
		if(current == nullptr)
			// Выводим отказ обработки
			return false;
		// Если пришёл провайдер трейлеров
		if(provider == nullptr){
			// Помечаем получение трейлеров ответа
			current->trailersDone = true;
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
		// Если автоматические перенаправления включены и лимит ещё не исчерпан
		if((this->_client._redirects > 0) && (current->redirects < this->_client._redirects) && current->reproducible){
			// Признак ответа перенаправления
			const bool redirected = ((code == 301) || (code == 302) || (code == 303) || (code == 307) || (code == 308));
			// Если ответ является перенаправлением и адрес перенаправления задан
			if(redirected && current->responseHeaders.has("Location")){
				// Адрес перенаправления из заголовка ответа
				const string location = current->responseHeaders.at("Location");
				// Проверяем и разрешаем адрес перенаправления относительно текущего адреса
				uri_t next = current->uri;
				// Если адрес перенаправления разрешён
				if(!location.empty() && next.resolve(location)){
					// Запоминаем разрешённый адрес нового запроса
					current->uri = next;
					// Помечаем ответ как перенаправляемый
					current->redirecting = true;
					// Запоминаем код перенаправления
					current->redirectCode = code;
					// Запоминаем адрес перенаправления
					current->redirectLocation = location;
					// Если коллбэк перенаправления установлен
					if(this->_client._callback.is("redirect"))
						// Уведомляем потребителя о перенаправлении
						this->_client._callback.call <void (const uint64_t, const uint32_t, const string &)> ("redirect", rid, static_cast <uint32_t> (code), location);
				}
			}
		}
		// Выводим успешный результат обработки
		return true;
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception &) {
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
	// Продолжаем разбор
	return (this->state(rid) != nullptr);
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
		if(current == nullptr)
			// Выводим отказ обработки
			return false;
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
	} catch(const exception &) {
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
	if(rid == 0)
		// Выводим отказ отправки
		return 0;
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
	if(rid == 0)
		// Выводим отказ отправки
		return 0;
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
	if((current == nullptr) || current->completed)
		// Выводим отказ отправки
		return false;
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
	if((current == nullptr) || current->completed)
		// Выводим отказ отправки
		return false;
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
	if((current == nullptr) || current->completed || !source)
		// Выводим отказ назначения
		return false;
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
 * @brief Конструктор
 *
 * @param client фасад клиента WEB
 *
 */
awh::client::Web::Front::Front(web_t & client) noexcept :
 _client(client), _nextRid(0) {}
/**
 * @brief Деструктор
 *
 */
awh::client::Web::Front::~Front() noexcept = default;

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
 * @brief Реализация базового протокольного фронта сервера WEB (HTTP)
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартные заголовочные файлы
 */
#include <algorithm>
#include <cctype>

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
		string result = "";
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
awh::server::Web::Front::State::State() noexcept :
 wirefin(false), flushing(false), rejected(false),
 bodyEnded(false), completed(false), hasSource(false),
 pendingEnd(false), headersDone(false), trailersDone(false),
 sid(0), pendingOffset(0),
 trailers(proto::http::proto_t::HTTP1),
 requestHeaders(proto::http::proto_t::HTTP1),
 request(nullptr) {}

/**
 * @brief Метод создания нового состояния запроса
 *
 * @param sid идентификатор потока
 * @return    состояние запроса
 *
 */
awh::server::Web::Front::state_t & awh::server::Web::Front::create(const uint64_t sid) noexcept {
	// Создаём новое состояние запроса
	auto current = make_unique <state_t> ();
	// Запоминаем идентификатор потока запроса
	current->sid = sid;
	// Заменяем состояние потока новым запросом
	auto & result = this->_streams[sid] = ::move(current);
	// Выводим созданное состояние
	return * result;
}
/**
 * @brief Метод поиска состояния запроса
 *
 * @param sid идентификатор потока
 * @return    состояние запроса либо nullptr
 *
 */
awh::server::Web::Front::state_t * awh::server::Web::Front::state(const uint64_t sid) noexcept {
	// Ищем состояние запроса по идентификатору потока
	auto entry = this->_streams.find(sid);
	// Выводим состояние запроса либо nullptr
	return ((entry != this->_streams.end()) ? entry->second.get() : nullptr);
}
/**
 * @brief Метод поиска состояния запроса по константному указателю
 *
 * @param sid идентификатор потока
 * @return    состояние запроса либо nullptr
 *
 */
const awh::server::Web::Front::state_t * awh::server::Web::Front::state(const uint64_t sid) const noexcept {
	// Ищем состояние запроса по идентификатору потока
	auto entry = this->_streams.find(sid);
	// Выводим состояние запроса либо nullptr
	return ((entry != this->_streams.end()) ? entry->second.get() : nullptr);
}
/**
 * @brief Метод декодирования собранного тела запроса
 *
 * @param state состояние запроса
 * @return      признак успешного декодирования
 *
 */
bool awh::server::Web::Front::decode(state_t & state) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Декодируемые данные тела
		vector <uint8_t> data = state.rawBody;
		// Если заголовок кодирования тела задан
		if(state.requestHeaders.has("Content-Encoding")){
			// Начало очередного имени кодирования
			size_t begin = 0;
			// Список имён кодирований тела
			vector <string> encodings;
			// Значение заголовка кодирования тела
			const string encoding = state.requestHeaders.at("Content-Encoding");
			/**
			 * Разбираем перечисление кодирований тела через запятую
			 */
			for(;;){
				// Позиция ближайшего разделителя перечисления
				const size_t comma = encoding.find(',', begin);
				// Извлекаем очередное имя кодирования
				string item = __awh_lower_encoding__(string_view(encoding).substr(begin, (comma == string::npos) ? string::npos : (comma - begin)));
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
				auto codec = this->_server._codecs.find(*item);
				// Если произвольный кодек найден
				if(codec != this->_server._codecs.end()){
					// Вызываем произвольный декодер тела
					if((codec->second.second == nullptr) || !codec->second.second(*item, data.data(), data.size(), decoded))
						// Выводим отказ декодирования
						return false;
				// Иначе используем встроенный компрессор
				} else {
					// Метод встроенного компрессора по имени кодирования
					const compressor::method_t method = __awh_encoding_method__(*item);
					// Проверяем, что метод настроен потребителем
					if((method == compressor::method_t::NONE) || (find(this->_server._compressors.begin(), this->_server._compressors.end(), method) == this->_server._compressors.end()))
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
		// Запоминаем декодированное тело запроса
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
 * @brief Метод досылки очереди тела ответа
 *
 * @param state состояние запроса
 * @return      признак сохранения недосланных данных
 *
 */
bool awh::server::Web::Front::flushData(state_t & state) noexcept {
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
			const size_t accepted = this->sendDataImpl(state.sid, state.pending.data() + state.pendingOffset, state.pending.size() - state.pendingOffset, state.pendingEnd);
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
 * @brief Метод проверки HTTP-авторизации запроса
 *
 * @param state     состояние запроса
 * @param challenge вызов авторизации для ответа 401
 * @return          результат проверки авторизации
 *
 */
bool awh::server::Web::Front::authorize(const state_t & state, string & challenge) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Без схемы авторизации проверка не требуется
		if(this->_server._scheme == proto::http::auth_t::type_t::NONE)
			// Выводим успешный результат проверки
			return true;
		// Модуль HTTP-авторизации серверной стороны
		proto::http::auth_t auth(proto::http::auth_t::owner_t::SERVER);
		// Устанавливаем схему и алгоритм хэширования авторизации
		auth.type(this->_server._scheme, this->_server._hash);
		// Устанавливаем режим строгости проверки учётных данных
		auth.mode(this->_server._mode);
		// Устанавливаем название сервера вызова авторизации
		auth.realm(this->_server._realm);
		// Метод запроса в текстовом виде
		const string method = ((state.request != nullptr) ? string(proto::http::methodName(state.request.get())) : "GET");
		// Устанавливаем метод запроса
		auth.method(method);
		// Устанавливаем путь запроса
		auth.uri((state.request != nullptr) ? state.request->uri : "/");
		// Если схема авторизации — подпись HMAC
		if(this->_server._scheme == proto::http::auth_t::type_t::HMAC){
			// Полномочия цели запроса из заголовка Host либо адреса
			const string authority = (state.requestHeaders.has("Host") ? state.requestHeaders.at("Host") : state.uri.print(uri_t::item_t::HOST));
			// Добавляем покрываемый подписью компонент метода запроса
			auth.component("@method", method);
			// Добавляем покрываемый подписью компонент полномочий цели
			auth.component("@authority", authority);
			// Добавляем покрываемый подписью компонент пути цели
			auth.component("@path", (state.request != nullptr) ? state.request->uri : "/");
		}
		// Передаём функцию проверки пары логин/пароль BASIC
		auth.callbackCheckUser(this->_server._callbacks.checkUser);
		// Передаём функции проверки учётных данных серверу авторизации
		auth.callbackCheckToken(this->_server._callbacks.checkToken);
		// Передаём функцию извлечения секретного ключа HMAC
		auth.callbackExtractKey(this->_server._callbacks.extractKey);
		// Передаём функцию извлечения пароля DIGEST
		auth.callbackExtractPass(this->_server._callbacks.extractPass);
		// Если заголовок учётных данных передан - разбираем его
		if(state.requestHeaders.has("authorization"))
			// Разбираем учётные данные клиента
			auth.parse(state.requestHeaders.at("authorization"));
		// Если заголовок входа подписи передан - разбираем его
		if(state.requestHeaders.has("signature-input"))
			// Разбираем вход подписи клиента
			auth.parse("Signature-Input", state.requestHeaders.at("signature-input"));
		// Если заголовок подписи передан - разбираем его
		if(state.requestHeaders.has("signature"))
			// Разбираем подпись клиента
			auth.parse("Signature", state.requestHeaders.at("signature"));
		// Проверяем учётные данные запроса
		const bool checked = auth.check();
		// Формируем вызов авторизации для ответа 401
		challenge = auth.header();
		// Выводим результат проверки авторизации
		return checked;
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception &) {
		// Выводим отказ проверки авторизации
		return false;
	}
}
/**
 * @brief Метод подготовки разобранного адреса запроса
 *
 * @param state состояние запроса
 *
 */
void awh::server::Web::Front::parseURI(state_t & state) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Без провайдера запроса адрес не разобрать
		if(state.request == nullptr)
			// Выходим из метода
			return;
		// Исходный путь запроса
		const string & target = state.request->uri;
		// Очищаем адрес запроса от прежнего содержимого
		state.uri.clear();
		// Признак абсолютного адреса запроса
		const bool absolute = (target.find("://") != string::npos);
		// Если адрес запроса абсолютный
		if(absolute)
			// Разбираем абсолютный адрес запроса
			state.uri.parse(target);
		// Иначе адрес запроса относительный либо authority-form
		else {
			// Схема запроса по защищённости соединения
			const string scheme = ((this->_server._id.cts > 0) ? "https" : "http");
			// Адрес хоста из заголовка Host
			const string host = (state.requestHeaders.has("Host") ? state.requestHeaders.at("Host") : "");
			// Признак пути запроса от корня
			const bool rooted = (!target.empty() && (target.front() == '/'));
			// Собираем абсолютный адрес из хоста и пути запроса
			if(rooted && !host.empty()){
				// Собираем полный адрес запроса
				const string address = fmk::format("%s://%s%s", scheme.c_str(), host.c_str(), target.c_str());
				// Очищаем адрес от прежнего содержимого
				state.uri.clear();
				// Разбираем собранный адрес запроса
				if(state.uri.parse(address) != uri_t::type_t::NONE)
					// Адрес запроса успешно разобран
					return;
			}
			// Разбираем адрес запроса самостоятельно
			state.uri.clear();
			// Пытаемся разобрать исходный адрес запроса
			state.uri.parse(target);
			// Если разобрать исходный адрес не удалось и задан хост
			if((state.uri.host().empty()) && !host.empty())
				// Устанавливаем хост из заголовка запроса
				state.uri.host(host);
		}
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception &) {}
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
void awh::server::Web::Front::emitBody(state_t & state, const uint8_t * data, const size_t size, const bool end) noexcept {
	// Если коллбэк тела установлен
	if(this->_server._callback.is("body"))
		// Уведомляем потребителя о фрагменте тела запроса
		this->_server._callback.call <void (const event::id_t, const uint64_t, const uint8_t *, const size_t, const bool)> ("body", this->_eid, state.sid, data, size, end);
	// Если фрагмент завершает тело - помечаем завершение
	if(end)
		// Запоминаем передачу конца тела
		state.bodyEnded = true;
}
/**
 * @brief Метод подготовки заголовков ответа к отправке
 *
 * @param state   состояние запроса
 * @param headers заголовки ответа
 * @return        заголовки ответа после подготовки
 *
 */
awh::proto::http::headers_t awh::server::Web::Front::prepare([[maybe_unused]] const state_t & state, const proto::http::headers_t & headers) const noexcept {
	// Подготовленные заголовки ответа
	proto::http::headers_t result(headers);
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Если заголовок Vary не задан и настроены кодеки компрессии — дописываем Vary
		if(!result.has("Vary") && (!this->_server._compressors.empty() || !this->_server._codecs.empty()))
			// Устанавливаем заголовок Vary
			result.emplace("Vary", string("Accept-Encoding"), proto::http::headers_t::mode_t::REPLACE);
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception &) {}
	// Выводим подготовленные заголовки ответа
	return result;
}
/**
 * @brief Метод компрессии тела ответа выбранным кодеком
 *
 * @param state    состояние запроса
 * @param buffer   буфер тела ответа
 * @param size     размер буфера тела ответа
 * @param encoding имя выбранного кодирования
 * @param result   буфер сжатого тела ответа
 * @return         признак выполненной компрессии
 *
 */
bool awh::server::Web::Front::encode(const state_t & state, const void * buffer, const size_t size, string & encoding, vector <uint8_t> & result) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Если тело не передано или заголовок Accept-Encoding отсутствует
		if((buffer == nullptr) || (size == 0) || !state.requestHeaders.has("Accept-Encoding"))
			// Выводим отказ компрессии
			return false;
		// Значение заголовка Accept-Encoding запроса
		const string accept = state.requestHeaders.at("Accept-Encoding");
		// Начало очередного имени кодирования
		size_t begin = 0;
		/**
		 * Перебираем имена кодирований из Accept-Encoding
		 */
		for(;;){
			// Позиция ближайшего разделителя перечисления
			const size_t comma = accept.find(',', begin);
			// Очередное имя кодирования вместе с параметрами
			string item = accept.substr(begin, (comma == string::npos) ? string::npos : (comma - begin));
			// Позиция параметров качества кодирования
			const size_t semicolon = item.find(';');
			// Отбрасываем параметры качества кодирования
			if(semicolon != string::npos)
				// Оставляем только имя кодирования
				item.resize(semicolon);
			// Имя кодирования в нижнем регистре
			const string name = ::__awh_lower_encoding__(item);
			// Пропускаем пустые имена и отсутствие кодирования
			if(!name.empty() && (name != "identity")){
				// Ищем произвольный кодек по имени кодирования
				auto codec = this->_server._codecs.find(name);
				// Если произвольный кодек найден и умеет сжимать
				if((codec != this->_server._codecs.end()) && codec->second.first){
					// Сжимаем тело произвольным кодеком
					if(codec->second.first(name, buffer, size, result)){
						// Запоминаем имя выбранного кодирования
						encoding = name;
						// Выводим успешную компрессию
						return true;
					}
				// Иначе пробуем встроенный компрессор
				} else {
					// Метод встроенного компрессора по имени кодирования
					const compressor::method_t method = ::__awh_encoding_method__(name);
					// Если метод настроен потребителем - сжимаем тело
					if((method != compressor::method_t::NONE) && (find(this->_server._compressors.begin(), this->_server._compressors.end(), method) != this->_server._compressors.end())){
						// Сжимаем тело встроенным компрессором
						compressor::block_t block;
						// Сжимаем тело ответа встроенным компрессором
						block.compress(buffer, size, method, result);
						// Если сжатие выполнено - запоминаем имя кодирования
						if(!result.empty()){
							// Запоминаем имя выбранного кодирования
							encoding = name;
							// Выводим успешную компрессию
							return true;
						}
					}
				}
			}
			// Если перечисление исчерпано - выходим
			if(comma == string::npos)
				// Выходим из перебора кодирований
				break;
			// Переходим к следующему имени кодирования
			begin = comma + 1;
		}
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception &) {}
	// Выводим отказ компрессии
	return false;
}
/**
 * @brief Метод завершения разбора запроса
 *
 * @param sid идентификатор потока
 *
 */
void awh::server::Web::Front::complete(const uint64_t sid) noexcept {
	// Ищем состояние запроса
	state_t * current = this->state(sid);
	// Без состояния запроса завершать нечего
	if((current == nullptr) || current->completed)
		// Выходим из метода
		return;
	// Отклонённый по авторизации запрос потребителю не отдаётся
	if(current->rejected){
		// Помечаем запрос завершённым
		current->completed = true;
		// Выходим из метода
		return;
	}
	// Если тело запроса было сжато - декодируем его
	if(current->requestHeaders.has("Content-Encoding") && !current->bodyEnded){
		// Декодируем собранное тело запроса
		const bool decoded = this->decode(*current);
		// Если декодирование не удалось - сообщаем об ошибке
		if(!decoded && this->_server._callback.is("error"))
			// Уведомляем потребителя об ошибке декодирования тела
			this->_server._callback.call <void (const uint16_t)> ("error", static_cast <uint16_t> (0));
		// Отдаём декодированное тело одним фрагментом с завершением
		this->emitBody(*current, current->body.empty() ? nullptr : current->body.data(), current->body.size(), true);
	}
	// Помечаем запрос завершённым
	current->completed = true;
	// Если коллбэк завершения установлен
	if(this->_server._callback.is("complete"))
		// Уведомляем потребителя о завершении запроса
		this->_server._callback.call <void (const event::id_t, const uint64_t)> ("complete", this->_eid, sid);
}
/**
 * @brief Метод отправки октетов в транспорт с досылкой остатка
 *
 * @param buffer буфер отправляемых октетов
 * @param size   размер буфера отправляемых октетов
 *
 */
void awh::server::Web::Front::write(const void * buffer, const size_t size) noexcept {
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
		// Отправляем октеты соединению
		const size_t sent = this->_server.server_t::send(this->_eid, buffer, size);
		// Если транспорт принял не все октеты - сохраняем остаток
		if(sent < size)
			// Сохраняем недосланный остаток в очередь
			this->_outgoing.insert(this->_outgoing.end(), static_cast <const uint8_t *> (buffer) + sent, static_cast <const uint8_t *> (buffer) + size);
	}
}
/**
 * @brief Метод обработки фрагмента тела запроса
 *
 * @param sid       идентификатор потока
 * @param buffer    буфер фрагмента тела
 * @param size      размер фрагмента тела
 * @param endStream признак завершения тела
 * @return          результат обработки
 *
 */
bool awh::server::Web::Front::data(const uint64_t sid, const void * buffer, const size_t size, const bool endStream) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ищем состояние запроса
		state_t * current = this->state(sid);
		// Без состояния запроса данные обработать нельзя
		if(current == nullptr)
			// Выводим отказ обработки
			return false;
		// Данные отклонённого по авторизации запроса потребителю не отдаются
		if(current->rejected)
			// Выводим успешный результат обработки
			return true;
		// Буфер принятых данных тела
		const uint8_t * bytes = static_cast <const uint8_t *> (buffer);
		// Если данные переданы - накапливаем сырое тело
		if((bytes != nullptr) && (size > 0))
			// Дописываем принятые октеты в сырое тело
			current->rawBody.insert(current->rawBody.end(), bytes, bytes + size);
		// Если запрос не сжат - отдаём тело потребителю по мере поступления
		if(!current->requestHeaders.has("Content-Encoding")){
			// Если данные переданы - дописываем их в собранное тело
			if((bytes != nullptr) && (size > 0))
				// Дописываем октеты в собранное тело
				current->body.insert(current->body.end(), bytes, bytes + size);
			// Отдаём фрагмент тела потребителю
			this->emitBody(*current, bytes, size, endStream);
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
 * @brief Метод обработки провайдера заголовков запроса
 *
 * @param sid       идентификатор потока
 * @param provider  провайдер запроса либо nullptr для трейлеров
 * @param endStream признак завершения сообщения
 * @return          результат обработки
 *
 */
bool awh::server::Web::Front::provider(const uint64_t sid, const proto::http::provider_t * provider, [[maybe_unused]] const bool endStream) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ищем состояние запроса
		state_t * current = this->state(sid);
		// Без состояния запроса провайдер обработать нельзя
		if(current == nullptr)
			// Выводим отказ обработки
			return false;
		// Если пришёл провайдер трейлеров
		if(provider == nullptr){
			// Помечаем получение трейлеров запроса
			current->trailersDone = true;
			// Если коллбэк трейлеров установлен
			if(this->_server._callback.is("trailers"))
				// Уведомляем потребителя о полученных трейлерах запроса
				this->_server._callback.call <void (const event::id_t, const uint64_t, const proto::http::headers_t &)> ("trailers", this->_eid, sid, current->trailers);
			// Выводим успешный результат обработки
			return true;
		}
		// Провайдер должен быть запросом клиента
		if((provider->direct != proto::http::direct_t::REQUEST) || current->headersDone)
			// Выводим успешный результат обработки
			return true;
		// Клонируем провайдер запроса клиента
		unique_ptr <proto::http::provider_t> clone = provider->clone();
		// Переносим клонированный провайдер в состояние запроса
		current->request = unique_ptr <proto::http::request_t> (static_cast <proto::http::request_t *> (clone.release()));
		// Привязываем заголовки запроса к провайдеру
		current->requestHeaders.provider(current->request.get());
		// Помечаем получение заголовков запроса
		current->headersDone = true;
		// Подготавливаем разобранный адрес запроса
		this->parseURI(*current);
		// Проверяем HTTP-авторизацию запроса
		string challenge = "";
		// Если авторизация запроса не пройдена - отвечаем вызовом авторизации
		if(!this->authorize(*current, challenge)){
			// Помечаем запрос отклонённым по авторизации
			current->rejected = true;
			// Заголовки ответа с вызовом авторизации
			proto::http::headers_t response(make_unique <proto::http::response_t> (this->_server._version, static_cast <uint16_t> (401), string("Unauthorized")));
			// Дописываем вызов авторизации при его наличии
			if(!challenge.empty())
				// Устанавливаем заголовок вызова авторизации
				response.emplace("WWW-Authenticate", challenge, proto::http::headers_t::mode_t::REPLACE);
			// Устанавливаем пустую длину тела ответа
			response.emplace("Content-Length", string("0"), proto::http::headers_t::mode_t::REPLACE);
			// Отправляем ответ с вызовом авторизации
			this->sendHeadersImpl(sid, response, true);
			// Выводим успешный результат обработки отказа авторизации
			return true;
		}
		// Если коллбэк строки запроса установлен
		if(this->_server._callback.is("request"))
			// Уведомляем потребителя о полученном запросе
			this->_server._callback.call <void (const event::id_t, const uint64_t, const proto::http::method_t, const uri_t &)> ("request", this->_eid, sid, current->request->method, current->uri);
		// Если коллбэк заголовков запроса установлен
		if(this->_server._callback.is("headers"))
			// Уведомляем потребителя о полученных заголовках запроса
			this->_server._callback.call <void (const event::id_t, const uint64_t, const proto::http::headers_t &)> ("headers", this->_eid, sid, current->requestHeaders);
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
 * @brief Метод обработки фазы разбора запроса
 *
 * @param sid   идентификатор потока
 * @param phase фаза разбора
 * @param part  часть сообщения
 * @return      результат обработки
 *
 */
bool awh::server::Web::Front::phase(const uint64_t sid, const proto::http::parser_t::phase_t phase, const proto::http::parser_t::part_t part) noexcept {
	// Если сообщение полностью разобрано - завершаем запрос
	if((phase == proto::http::parser_t::phase_t::END) && (part == proto::http::parser_t::part_t::NONE))
		// Завершаем обработку запроса
		this->complete(sid);
	// Продолжаем разбор запроса
	return true;
}
/**
 * @brief Метод обработки заголовка или трейлера запроса
 *
 * @param sid   идентификатор потока
 * @param name  имя заголовка
 * @param value значение заголовка
 * @param part  часть сообщения
 * @return      результат обработки
 *
 */
bool awh::server::Web::Front::header(const uint64_t sid, const string_view name, const string_view value, const proto::http::parser_t::part_t part) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ищем состояние запроса
		state_t * current = this->state(sid);
		// Если запрос ещё не заведён или предыдущий завершён - заводим новый
		if((current == nullptr) || (current->completed && (part == proto::http::parser_t::part_t::HEADERS)))
			// Создаём новое состояние запроса
			current = &this->create(sid);
		// Если состояние запроса отсутствует
		if(current == nullptr)
			// Выводим отказ обработки
			return false;
		// Если заголовок относится к шапке запроса
		if((part == proto::http::parser_t::part_t::HEADERS) && !current->headersDone)
			// Дописываем заголовок запроса
			current->requestHeaders.emplace(string(name), string(value), proto::http::headers_t::mode_t::APPEND);
		// Если заголовок относится к трейлерам запроса
		else if(part == proto::http::parser_t::part_t::TRAILER)
			// Дописываем трейлер запроса
			current->trailers.emplace(string(name), string(value), proto::http::headers_t::mode_t::APPEND);
		// Если заголовок относится к шапке запроса и коллбэк установлен
		if((part == proto::http::parser_t::part_t::HEADERS) && this->_server._callback.is("header"))
			// Уведомляем потребителя о полученном заголовке запроса
			this->_server._callback.call <void (const event::id_t, const uint64_t, const string_view, const string_view)> ("header", this->_eid, sid, name, value);
		// Если трейлер относится к трейлерам запроса и коллбэк установлен
		else if((part == proto::http::parser_t::part_t::TRAILER) && this->_server._callback.is("trailer"))
			// Уведомляем потребителя о полученном трейлере запроса
			this->_server._callback.call <void (const event::id_t, const uint64_t, const string_view, const string_view)> ("trailer", this->_eid, sid, name, value);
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
 * @brief Метод вывода HTTP-сообщения в стандартный поток вывода
 *
 * @param banner заголовок направления сообщения
 * @param text   текст HTTP-сообщения
 *
 */
void awh::server::Web::Front::debug(const string & banner, const string & text) noexcept {
	// Выводим заголовок сообщения в стандартный поток вывода
	std::cout << "\x1B[33m\x1B[1m" << banner << "\x1B[0m" << std::endl;
	// Выводим текст сообщения в стандартный поток вывода
	std::cout << text << std::endl << std::flush;
}
/**
 * @brief Метод сброса состояния парсера после завершения сообщения
 *
 */
void awh::server::Web::Front::resetMessage() noexcept {}
/**
 * @brief Метод отправки PING
 *
 * @param token токен проверки
 * @return      признак постановки PING в отправку
 *
 */
bool awh::server::Web::Front::ping([[maybe_unused]] const uint64_t token) noexcept {
	// Базовый фронт PING не поддерживает
	return false;
}
/**
 * @brief Метод обработки освобождения очереди отправки соединения
 *
 * @param room объём освободившейся очереди отправки
 *
 */
void awh::server::Web::Front::available([[maybe_unused]] const size_t room) noexcept {
	// Если очередь недосланных октетов не пуста
	if(!this->_outgoing.empty()){
		// Отправляем накопленные октеты соединению
		const size_t sent = this->_server.server_t::send(this->_eid, this->_outgoing.data(), this->_outgoing.size());
		// Если часть очереди отправлена - удаляем отправленную часть
		if(sent > 0)
			// Удаляем отправленные октеты из очереди
			this->_outgoing.erase(this->_outgoing.begin(), this->_outgoing.begin() + sent);
	}
}
/**
 * @brief Метод закрытия соединения фронта
 *
 * @param code   код закрытия
 * @param reason причина закрытия
 *
 */
void awh::server::Web::Front::close([[maybe_unused]] const uint64_t code, [[maybe_unused]] string_view reason) noexcept {}
/**
 * @brief Метод обработки готовности потока к отправке
 *
 * @param sid  идентификатор потока
 * @param room объём доступного окна потока
 *
 */
void awh::server::Web::Front::writable([[maybe_unused]] const uint64_t sid, [[maybe_unused]] const size_t room) noexcept {}
/**
 * @brief Метод обработки данных потока QUIC
 *
 * @param sid  идентификатор потока
 * @param data данные потока
 * @param fin  признак завершения потока
 *
 */
void awh::server::Web::Front::stream([[maybe_unused]] const uint64_t sid, [[maybe_unused]] const string & data, [[maybe_unused]] const bool fin) noexcept {}
/**
 * @brief Метод назначения вытягивающего источника тела ответа
 *
 * @param sid    идентификатор потока
 * @param source источник тела ответа
 * @return       результат назначения
 *
 */
bool awh::server::Web::Front::dataSource(const uint64_t sid, const web_t::body_source_t & source) noexcept {
	// Ищем состояние запроса
	state_t * current = this->state(sid);
	// Без состояния запроса источник не назначить
	if((current == nullptr) || !source)
		// Выводим отказ назначения
		return false;
	// Запоминаем источник тела ответа
	current->source = source;
	// Отмечаем наличие вытягивающего источника
	current->hasSource = true;
	// Назначаем источник телу ответа
	return this->sourceImpl(*current);
}
/**
 * @brief Метод завершения поточной отправки ответа
 *
 * @param sid идентификатор потока
 * @return    результат завершения
 *
 */
bool awh::server::Web::Front::sendEnd(const uint64_t sid) noexcept {
	// Завершаем отправку ответа пустым фрагментом тела
	return this->sendData(sid, nullptr, 0, true);
}
/**
 * @brief Метод отправки трейлеров ответа
 *
 * @param sid      идентификатор потока
 * @param trailers трейлеры ответа
 * @return         результат отправки
 *
 */
bool awh::server::Web::Front::sendTrailers(const uint64_t sid, const proto::http::headers_t & trailers) noexcept {
	// Ищем состояние запроса
	state_t * current = this->state(sid);
	// Без состояния запроса отправлять нечего
	if(current == nullptr)
		// Выводим отказ отправки
		return false;
	// Отправляем трейлеры ответа
	return this->sendTrailersImpl(sid, trailers);
}
/**
 * @brief Метод отправки части тела ответа
 *
 * @param sid       идентификатор потока
 * @param buffer    буфер части тела
 * @param size      размер части тела
 * @param endStream признак завершения ответа
 * @return          результат отправки
 *
 */
bool awh::server::Web::Front::sendData(const uint64_t sid, const void * buffer, const size_t size, const bool endStream) noexcept {
	// Ищем состояние запроса
	state_t * current = this->state(sid);
	// Без состояния запроса отправлять нечего
	if(current == nullptr)
		// Выводим отказ отправки
		return false;
	// Если очередь тела не пуста - дописываем данные в её конец
	if(!current->pending.empty()){
		// Если переданы новые октеты - дописываем их в очередь
		if((buffer != nullptr) && (size > 0))
			// Дописываем октеты в очередь тела
			current->pending.insert(current->pending.end(), static_cast <const uint8_t *> (buffer), static_cast <const uint8_t *> (buffer) + size);
		// Обновляем признак завершения после очереди
		current->pendingEnd = current->pendingEnd || endStream;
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
		return (this->sendDataImpl(sid, nullptr, 0, true) == 0);
	// Досылаем очередь тела до исчерпания или отказа парсера
	this->flushData(*current);
	// Данные приняты к доставке
	return true;
}
/**
 * @brief Метод начала поточной отправки ответа
 *
 * @param sid       идентификатор потока
 * @param headers   заголовки ответа
 * @param endStream признак завершения ответа
 * @return          результат отправки
 *
 */
bool awh::server::Web::Front::sendHeaders(const uint64_t sid, const proto::http::headers_t & headers, const bool endStream) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ищем состояние запроса
		state_t * current = this->state(sid);
		// Без состояния запроса ответ отправить нельзя
		if((current == nullptr) || (headers.provider() == nullptr) || (headers.provider()->direct != proto::http::direct_t::RESPONSE))
			// Выводим отказ отправки
			return false;
		// Подготовленные заголовки ответа
		proto::http::headers_t prepared = this->prepare(*current, headers);
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Выводим заголовки ответа в стандартный поток вывода
			this->debug("RESPONSE", prepared.print());
		#endif
		// Отправляем заголовки ответа
		return this->sendHeadersImpl(sid, prepared, endStream);
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception &) {
		// Выводим отказ отправки
		return false;
	}
}
/**
 * @brief Метод отправки ответа фиксированным буфером
 *
 * @param sid     идентификатор потока
 * @param headers заголовки ответа
 * @param buffer  буфер тела ответа
 * @param size    размер тела ответа
 * @return        результат отправки
 *
 */
bool awh::server::Web::Front::send(const uint64_t sid, const proto::http::headers_t & headers, const void * buffer, const size_t size) noexcept {
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Ищем состояние запроса
		state_t * current = this->state(sid);
		// Без состояния запроса ответ отправить нельзя
		if((current == nullptr) || (headers.provider() == nullptr) || (headers.provider()->direct != proto::http::direct_t::RESPONSE))
			// Выводим отказ отправки
			return false;
		// Подготовленные заголовки ответа
		proto::http::headers_t prepared = this->prepare(*current, headers);
		// Имя выбранного кодирования тела
		string encoding = "";
		// Размер отправляемого тела
		size_t length = size;
		// Указатель на отправляемое тело
		const void * body = buffer;
		// Сжатое тело ответа
		vector <uint8_t> compressed;
		// Если тело задано и кодирование не указано - пробуем сжать тело
		if((body != nullptr) && (length > 0) && !prepared.has("Content-Encoding") && !prepared.has("Transfer-Encoding") && this->encode(*current, body, length, encoding, compressed)){
			// Подставляем сжатое тело для отправки
			body = compressed.data();
			// Подставляем размер сжатого тела
			length = compressed.size();
			// Устанавливаем заголовок кодирования тела
			prepared.emplace("Content-Encoding", encoding, proto::http::headers_t::mode_t::REPLACE);
		}
		// Устанавливаем длину тела ответа при отсутствии явного кадрирования
		if(!prepared.has("Content-Length") && !prepared.has("Transfer-Encoding"))
			// Устанавливаем длину тела ответа
			prepared.emplace("Content-Length", ::to_string(length), proto::http::headers_t::mode_t::REPLACE);
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Выводим заголовки ответа в стандартный поток вывода
			this->debug("RESPONSE", prepared.print());
		#endif
		// Отправляем заголовки ответа
		if(!this->sendHeadersImpl(sid, prepared, (length == 0)))
			// Выводим отказ отправки
			return false;
		// Если тело ответа задано - отправляем его с завершением
		if(length > 0){
			// Отправляем тело ответа с завершением
			const size_t accepted = this->sendDataImpl(sid, body, length, true);
			// Если парсер принял не всё тело - сохраняем остаток в очередь
			if(accepted < length){
				// Сохраняем недосланный остаток тела
				current->pending.assign(static_cast <const uint8_t *> (body) + accepted, static_cast <const uint8_t *> (body) + length);
				// Сбрасываем смещение очереди
				current->pendingOffset = 0;
				// Запоминаем завершение после очереди
				current->pendingEnd = true;
			}
		}
		// Выводим успешный результат отправки
		return true;
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception &) {
		// Выводим отказ отправки
		return false;
	}
}
/**
 * @brief Метод получения разобранного адреса запроса
 *
 * @param sid идентификатор потока
 * @return    разобранный адрес запроса
 *
 */
awh::uri_t awh::server::Web::Front::requestURI(const uint64_t sid) const noexcept {
	// Ищем состояние запроса
	const state_t * current = this->state(sid);
	// Выводим разобранный адрес запроса при наличии состояния
	return ((current != nullptr) ? current->uri : uri_t());
}
/**
 * @brief Метод получения собранного тела запроса
 *
 * @param sid идентификатор потока
 * @return    тело запроса либо nullptr
 *
 */
const vector <uint8_t> * awh::server::Web::Front::body(const uint64_t sid) const noexcept {
	// Ищем состояние запроса
	const state_t * current = this->state(sid);
	// Выводим тело запроса при получении заголовков
	return (((current != nullptr) && current->headersDone) ? &current->body : nullptr);
}
/**
 * @brief Метод получения собранных заголовков запроса
 *
 * @param sid идентификатор потока
 * @return    заголовки запроса либо nullptr
 *
 */
const awh::proto::http::headers_t * awh::server::Web::Front::headers(const uint64_t sid) const noexcept {
	// Ищем состояние запроса
	const state_t * current = this->state(sid);
	// Выводим заголовки запроса при их получении
	return (((current != nullptr) && current->headersDone) ? &current->requestHeaders : nullptr);
}
/**
 * @brief Метод получения собранных трейлеров запроса
 *
 * @param sid идентификатор потока
 * @return    трейлеры запроса либо nullptr
 *
 */
const awh::proto::http::headers_t * awh::server::Web::Front::trailers(const uint64_t sid) const noexcept {
	// Ищем состояние запроса
	const state_t * current = this->state(sid);
	// Выводим трейлеры запроса при их получении
	return (((current != nullptr) && current->trailersDone) ? &current->trailers : nullptr);
}
/**
 * @brief Метод получения провайдера запроса
 *
 * @param sid идентификатор потока
 * @return    провайдер запроса либо nullptr
 *
 */
const awh::proto::http::provider_t * awh::server::Web::Front::request(const uint64_t sid) const noexcept {
	// Ищем состояние запроса
	const state_t * current = this->state(sid);
	// Выводим провайдер запроса при его получении
	return (((current != nullptr) && current->headersDone) ? current->request.get() : nullptr);
}
/**
 * @brief Конструктор
 *
 * @param server фасад сервера WEB
 * @param eid    идентификатор события соединения
 *
 */
awh::server::Web::Front::Front(web_t & server, const event::id_t eid) noexcept :
 _server(server), _eid(eid) {}
/**
 * @brief Деструктор
 *
 */
awh::server::Web::Front::~Front() noexcept = default;

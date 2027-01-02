/**
 * @file front.cpp
 * @date 2026-12-01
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
 * @brief Реализация базового протокольного фронта мультиплексированного соединения
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Подключаем внутренний заголовочный файл модуля
 */
#include "internal/front.hpp"

/**
 * Используем стандартное пространство имён
 */
using namespace std;

/**
 * @brief Метод поиска состояния потока
 *
 * @param sid идентификатор потока, ноль для активного потока
 * @return    состояние потока либо nullptr
 *
 */
awh::server::HttpProxy::peer_t::stream_t * awh::server::HttpProxy::Front::state(const uint32_t sid) noexcept {
	// Идентификатор потока для поиска состояния
	const uint32_t streamId = ((sid != 0) ? sid : this->_sid);
	// Ищем состояние потока по идентификатору
	auto stream = this->_streams.find(streamId);
	// Возвращаем состояние потока либо nullptr
	return ((stream != this->_streams.end()) ? &stream->second : nullptr);
}
/**
 * @brief Метод поиска состояния потока
 *
 * @param sid идентификатор потока, ноль для активного потока
 * @return    состояние потока либо nullptr
 *
 */
const awh::server::HttpProxy::peer_t::stream_t * awh::server::HttpProxy::Front::state(const uint32_t sid) const noexcept {
	// Идентификатор потока для поиска состояния
	const uint32_t streamId = ((sid != 0) ? sid : this->_sid);
	// Ищем состояние потока по идентификатору
	auto stream = this->_streams.find(streamId);
	// Возвращаем состояние потока либо nullptr
	return ((stream != this->_streams.end()) ? &stream->second : nullptr);
}
/**
 * @brief Метод освобождения ресурсов всех потоков соединения
 *
 */
void awh::server::HttpProxy::Front::close() noexcept {
	/**
	 * Останавливаем исходящие соединения всех потоков соединения
	 */
	for(auto & item : this->_streams){
		// Состояние запроса потока
		request_t & state = item.second;
		// Если исходящий клиент потока создан — удаляем его и связи
		if(state.eid != 0){
			// Удаляем исходящего клиента целевого узла
			this->_server._client.destroy(state.eid);
			// Удаляем связь исходящего клиента с пиром
			this->_server._clients.erase(state.eid);
			// Удаляем связь исходящего клиента с потоком
			this->_server._clientStreams.erase(state.eid);
			// Обнуляем идентификатор исходящего клиента
			state.eid = 0;
		}
		// Если для потока создан DNS-запрос — удаляем связь с резолвером
		if(state.did != 0){
			// Удаляем связь DNS-запроса с потоком
			this->_server.dropResolve(state.did);
			// Обнуляем идентификатор DNS-запроса
			state.did = 0;
		}
		// Если за потоком закреплён клиент вышестоящего прокси — откладываем его разрушение
		if(state.upstream != nullptr)
			// Завершаем клиента вышестоящего прокси
			this->_server.dropUpstream(state);
	}
	// Разрушаем все состояния потоков соединения
	this->_streams.clear();
	// Разрушаем отложенные состояния потоков предыдущего прохода
	this->_retired.clear();
}
/**
 * @brief Метод обслуживания отложенных состояний потоков
 *
 */
void awh::server::HttpProxy::Front::sweep() noexcept {
	// Если накоплены состояния потоков предыдущего прохода — разрушаем их
	if(!this->_retired.empty())
		// Разрушаем состояния вне функций обратного вызова парсера
		this->_retired.clear();
	/**
	 * Обходим состояния потоков и переносим помеченные записи в отложенное хранилище
	 */
	for(auto i = this->_streams.begin(); i != this->_streams.end();){
		// Если поток не выведен из работы — переходим к следующему состоянию
		if(!i->second.retired){
			// Переходим к следующему состоянию потока
			i++;
			// Продолжаем обход
			continue;
		}
		// Состояние потока, выведенного из работы
		request_t & state = i->second;
		// Если исходящий источник приостановлен из-за backpressure — возобновляем его
		if(i->second.paused){
			// Если соединение цели идёт через вышестоящий прокси — возобновляем его клиента
			if(state.upstream != nullptr)
				// Возобновляем клиента вышестоящего прокси
				state.upstream->resume();
			// Если исходящий клиент создан — возобновляем прямое соединение
			else if(state.eid != 0)
				// Возобновляем прямой исходящий клиент
				this->_server._client.resume(state.eid);
			// Снимаем признак приостановки источника
			i->second.paused = false;
		}
		// Если исходящий клиент потока ещё связан с пиром — удаляем его
		if(state.eid != 0){
			// Ищем связь исходящего клиента с пиром
			auto client = this->_server._clients.find(state.eid);
			// Если связь найдена — удаляем исходящего клиента
			if(client != this->_server._clients.end()){
				// Удаляем исходящего клиента целевого узла
				this->_server._client.destroy(state.eid);
				// Удаляем связь исходящего клиента с пиром
				this->_server._clients.erase(client);
			}
			// Удаляем привязку исходящего клиента к потоку
			this->_server._clientStreams.erase(state.eid);
			// Обнуляем идентификатор исходящего клиента
			state.eid = 0;
		}
		// Если для потока создан DNS-запрос — удаляем связь с резолвером
		if(state.did != 0){
			// Удаляем связь DNS-запроса с потоком
			this->_server.dropResolve(state.did);
			// Обнуляем идентификатор DNS-запроса
			state.did = 0;
		}
		// Если за потоком закреплён клиент вышестоящего прокси — завершаем его
		if(state.upstream != nullptr)
			// Завершаем клиента вышестоящего прокси и его резолвер
			this->_server.dropUpstream(state);
		// Переносим состояние потока в хранилище отложенного разрушения
		this->_retired.push_back(::move(i->second));
		// Откладываем разрушение состояния потока из карты соединения
		i = this->_streams.erase(i);
	}
}
/**
 * @brief Метод получения признака активного обмена
 *
 * @return признак активного обмена
 *
 */
bool awh::server::HttpProxy::Front::active() const noexcept {
	// Возвращаем признак активного обмена
	return this->_active;
}
/**
 * @brief Метод получения числа обслуживаемых потоков
 *
 * @return число обслуживаемых потоков
 *
 */
size_t awh::server::HttpProxy::Front::size() const noexcept {
	// Возвращаем число обслуживаемых потоков
	return this->_streams.size();
}
/**
 * @brief Метод получения идентификатора активного потока
 *
 * @return идентификатор активного потока
 *
 */
uint32_t awh::server::HttpProxy::Front::sid() const noexcept {
	// Возвращаем идентификатор активного потока
	return this->_sid;
}
/**
 * @brief Метод отложенного закрытия потока
 *
 * @param sid идентификатор потока
 *
 */
void awh::server::HttpProxy::Front::retire(const uint32_t sid) noexcept {
	// Ищем состояние потока
	peer_t::stream_t * stream = this->state(sid);
	// Если состояние потока не найдено — закрывать нечего
	if(stream == nullptr)
		// Выходим из функции
		return;
	// Если поток уже выведен из работы — повторная пометка не нужна
	if(stream->retired)
		// Выходим из функции
		return;
	// Помечаем поток ожидающим безопасного разрушения
	stream->retired = true;
	// Если закрываемый поток был активным — снимаем активный идентификатор
	if(this->_sid == stream->sid)
		// Сбрасываем активный идентификатор потока
		this->_sid = 0;
}
/**
 * @brief Метод проверки признака отложенного закрытия потока
 *
 * @param sid идентификатор потока, ноль для активного потока
 * @return    признак отложенного закрытия потока
 *
 */
bool awh::server::HttpProxy::Front::retired(const uint32_t sid) const noexcept {
	// Ищем состояние потока
	const peer_t::stream_t * stream = this->state(sid);
	// Возвращаем признак отложенного закрытия потока
	return ((stream != nullptr) && stream->retired);
}
/**
 * @brief Метод выбора состояния запроса потока
 *
 * @param sid идентификатор потока, ноль для активного потока
 * @return    состояние запроса либо nullptr
 *
 */
awh::server::HttpProxy::request_t * awh::server::HttpProxy::Front::request(const uint32_t sid) noexcept {
	// Ищем состояние потока по идентификатору
	peer_t::stream_t * stream = this->state(sid);
	// Если поток не найден либо выведен из работы — состояние запроса отсутствует
	if((stream == nullptr) || stream->retired)
		// Возвращаем отсутствие состояния запроса
		return nullptr;
	// Возвращаем состояние запроса найденного потока
	return stream;
}
/**
 * @brief Метод дочистки неотправленного хвоста исходящих кадров
 *
 */
void awh::server::HttpProxy::Front::drain() noexcept {}
/**
 * @brief Метод обработки готовности потока принимать данные
 *
 * @param sid идентификатор потока транспорта
 *
 */
void awh::server::HttpProxy::Front::writable([[maybe_unused]] const uint64_t sid) noexcept {}
/**
 * @brief Метод обработки датаграммы приложения
 *
 * @param data данные датаграммы
 *
 */
void awh::server::HttpProxy::Front::message([[maybe_unused]] const string & data) noexcept {}
/**
 * @brief Метод обработки истечения таймаута соединения
 *
 * @param action тип действия истёкшего таймаута
 * @return       признак завершения соединения
 *
 */
bool awh::server::HttpProxy::Front::timeout([[maybe_unused]] const event::action_t action) noexcept {
	// Базовый фронт таймауты соединения не обслуживает
	return false;
}
/**
 * @brief Метод выдачи заголовков потокового ответа кадрами
 *
 * @param peer параметры пира
 * @param sid  идентификатор потока, ноль для активного потока
 * @return     результат выдачи заголовков
 *
 */
bool awh::server::HttpProxy::Front::streamHead([[maybe_unused]] peer_t & peer, [[maybe_unused]] const uint32_t sid) noexcept {
	// Базовый фронт потоковые заголовки кадрами не выдаёт
	return false;
}
/**
 * @brief Метод обработки собранных данных потока
 *
 * @param sid  идентификатор потока транспорта
 * @param data данные потока
 * @param fin  признак завершения потока
 *
 */
void awh::server::HttpProxy::Front::stream([[maybe_unused]] const uint64_t sid, [[maybe_unused]] const string & data, [[maybe_unused]] const bool fin) noexcept {}
/**
 * @brief Метод маршрутизации полезной нагрузки UDP
 *
 * @param sid    идентификатор потока
 * @param buffer буфер полезной нагрузки
 * @param size   размер полезной нагрузки
 * @return       признак обслуживания полезной нагрузки фронтом
 *
 */
bool awh::server::HttpProxy::Front::datagram([[maybe_unused]] const uint32_t sid, [[maybe_unused]] const void * buffer, [[maybe_unused]] const size_t size) noexcept {
	// Базовый фронт полезную нагрузку UDP не обслуживает
	return false;
}
/**
 * @brief Конструктор класса сервера для работы с протоколом WebSocket
 *
 * @param server фасад прокси-сервера
 * @param eid    идентификатор события соединения
 *
 */
awh::server::HttpProxy::Front::Front(http_proxy_t & server, const event::id_t eid) noexcept :
 _active(false), _failed(false), _sid(0), _nsid(1), _eid(eid), _server(server) {}
/**
 * @brief Деструктор: очищает сервера для работы с протоколом WebSocket
 *
 */
awh::server::HttpProxy::Front::~Front() noexcept {
	// Освобождаем состояния потоков без обращения к ресурсам фасада при его разрушении
	this->_streams.clear();
	// Освобождаем отложенные состояния потоков
	this->_retired.clear();
}

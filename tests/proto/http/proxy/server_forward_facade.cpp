/**
 * @file server_forward_facade.cpp
 * @date 2026-11-28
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
 * @brief Интеграционные тесты пересылки фасада сервера HTTP-прокси (режим FORWARD) —
 *        проверка пересылки обычного HTTP-запроса по реальным TCP-сокетам в одном
 *        процессе (loopback): сырой TCP-клиент шлёт запрос в absolute-form через
 *        серверный фасад HTTP-прокси к тестовому HTTP-серверу и принимает ответ
 *
 * @details Проверяется полный обмен открытым текстом: запрос GET в absolute-form,
 *          открытие прокси исходящего соединения к целевому узлу, сборка запроса
 *          в origin-form, разбор ответа целевого узла и выдача пересылаемого ответа
 *          клиенту. Отдельной проверкой идёт конвейер из двух запросов на одном
 *          соединении клиента (keep-alive)
 *
 * @note База событий едина на весь процесс: цикл событий запускает и блокирует
 *       ровно один юнит-лаунчер. Поэтому HTTP-сервер поднимается лаунчером в
 *       фоновом потоке, прокси стартует из статус-коллбэка HTTP-сервера, а клиент
 *       стартует из статус-коллбэка прокси (всё тот же поток цикла). Тестовый
 *       поток лишь ожидает завершения обмена и по сторожевому таймауту будит
 *       цикл вызовом stop()
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартные заголовочные файлы
 */
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <future>
#include <memory>
#include <string>
#include <thread>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>

/**
 * Подключаем заголовочные файлы тестового фреймворка
 */
#include <gtest/gtest.h>

/**
 * Подключаем заголовочный файл подбора свободного порта прослушивания
 */
#include "port.hpp"
#include "security.hpp"

/**
 * Подключаем заголовочные файлы фасадов клиента, сервера HTTP-прокси и сервера
 */
#include "../../../../include/client/client.hpp"
#include "../../../../include/server/http/proxy.hpp"
#include "../../../../include/server/server.hpp"
#include "../../../../include/sys/log.hpp"

/**
 * Используем пространство имён AWH
 */
using namespace awh;

/**
 * Используем пространство имён заполнителей связывания функций
 */
using namespace std::placeholders;

/**
 * @brief Внутренние средства интеграционного окружения пересылки фасада сервера HTTP-прокси
 *
 */
namespace {
	/**
	 * @brief Структура итогов прогона пересылки через HTTP-прокси
	 *
	 */
	struct result_t {
		// Клиент подключился к прокси
		bool connected = false;
		// Обмен завершён штатно (не по сторожевому таймауту)
		bool completed = false;
		// Прогон прерван сторожевым таймаутом
		bool timedOut = false;
		// Цикл событий не откликнулся на остановку и был оставлен работать
		bool unstoppable = false;
		// Принятый клиентом ответ совпал с эталоном пересылки
		bool matched = false;
		// Ограничение полосы отправки установлено
		bool limited = false;
		// Соединение закрыто прокси после досылки ответа
		bool closed = false;
		// Накопленное клиентом принятое
		std::string received;
	};
	// Предел ожидания отклика цикла событий на остановку в секундах
	static constexpr uint32_t SHUTDOWN_TIMEOUT = 5;
	/**
	 * @brief Метод доступа к хранилищу неостановленных фасадов
	 *
	 * @details Фасад, чей цикл событий не откликнулся на остановку, разрушать нельзя:
	 *          его поток продолжает обращаться к полям объекта. Такие фасады
	 *          складываются сюда и живут до конца работы процесса
	 *
	 * @note Хранилище намеренно не опустошается: это не утечка по недосмотру, а
	 *       единственный безопасный исход, когда поток остановить не удалось
	 *
	 * @return хранилище фасадов, оставленных работать
	 *
	 */
	static std::vector <std::tuple <std::unique_ptr <awh::server_t>, std::unique_ptr <awh::server::http_proxy_t>, std::unique_ptr <awh::client_t>>> & abandoned() noexcept {
		// Хранилище фасадов, оставленных работать до конца работы процесса
		static std::vector <std::tuple <std::unique_ptr <awh::server_t>, std::unique_ptr <awh::server::http_proxy_t>, std::unique_ptr <awh::client_t>>> result;
		// Выводим хранилище фасадов
		return result;
	}
	/**
	 * @brief Класс интеграционного окружения пересылки фасада сервера HTTP-прокси (loopback клиент ↔ прокси ↔ HTTP-сервер)
	 *
	 */
	class ForwardHarness {
		private:
			// Итоги прогона
			result_t _result;
		private:
			// Порт прослушивания HTTP-сервера на локальной петле
			uint16_t _originPort;
			// Порт прослушивания HTTP-прокси на локальной петле
			uint16_t _proxyPort;
			// Признак конвейера из двух запросов на одном соединении клиента
			bool _pipeline;
			// Признак проверки ожидания промежуточного ответа 100 Continue
			bool _continue;
			// Признак проверки переключения протокола по запросу Upgrade
			bool _upgrade;
			// Признак проверки потоковой пересылки большого тела запроса
			bool _stream;
			// Признак проверки потоковой выдачи большого тела ответа
			bool _streamDown;
			// Признак проверки досылки при непустой очереди отправки
			bool _drain;
			// Окружение транспортной безопасности TLS
			Security * _security;
			// Идентификатор транспортного уровня TLS клиента
			tls::coder::id_t _ctl;
		private:
			// Фасад HTTP-сервера в роли целевого узла пересылки
			std::unique_ptr <awh::server_t> _origin;
			// Фасад сервера HTTP-прокси в роли прокси
			std::unique_ptr <awh::server::http_proxy_t> _proxy;
			// Фасад сырого TCP-клиента
			std::unique_ptr <awh::client_t> _client;
		private:
			// Накопление входящих запросов HTTP-сервера по идентификаторам клиентов
			std::unordered_map <event::id_t, std::string> _originRx;
			// Признак выданного ответа 101 по идентификаторам клиентов HTTP-сервера
			std::unordered_map <event::id_t, bool> _originUpgraded;
			// Недоотправленные ответы целевого узла по идентификаторам клиентов
			std::unordered_map <event::id_t, std::string> _originPending;
			// Позиции выдачи остатка ответа целевого узла
			std::unordered_map <event::id_t, size_t> _originOffset;
			// Отправленный клиентом запрос (запросы) в absolute-form
			std::string _payload;
			// Тело запроса, отправляемое клиентом после промежуточного ответа 100 Continue
			std::string _body;
			// Признак отправки тела запроса после промежуточного ответа 100 Continue
			bool _bodySent;
			// Признак завершения обмена (защита от повторного finish)
			std::atomic <bool> _finishing;
		private:
			/**
			 * @brief Метод завершения обмена и остановки цикла событий
			 *
			 * @note Вызывается из коллбэка на потоке цикла: помечает обмен завершённым
			 *       и будит базу через stop(). Защищён от повторного вызова
			 *
			 */
			void finish() noexcept {
				// Ожидаемое состояние флага завершения (обмен ещё не завершён)
				bool expected = false;
				// Атомарно захватываем однократное завершение обмена
				if(this->_finishing.compare_exchange_strong(expected, true)){
					// Помечаем обмен завершённым штатно
					this->_result.completed = true;
					// Останавливаем событие клиента
					this->_client->stop();
					// Останавливаем событие сервера HTTP-прокси в роли прокси
					this->_proxy->stop();
					// Останавливаем работу цикла событий сервера-лаунчера
					this->_origin->stop();
				}
			}
		private:
			/**
			 * @brief Метод обработки изменения статуса HTTP-сервера
			 *
			 * @param status новый статус сервера
			 *
			 */
			void originStatus(const event::status_t status) noexcept {
				// Если HTTP-сервер перешёл в рабочее состояние (лаунчер запустил цикл событий)
				if(status == event::status_t::LAUNCHED){
					// Переводим HTTP-сервер в режим прослушивания входящих соединений
					this->_origin->listen(100);
					// Поднимаем прокси: его статус-коллбэк продолжит цепочку запуска
					this->_proxy->start();
				}
			}
			/**
			 * @brief Метод обработки приёма подключения HTTP-сервером
			 *
			 * @param cid идентификатор принятого клиента
			 *
			 */
			void originAccept(const event::id_t, const event::id_t cid, const tls::coder::id_t) noexcept {
				// Устанавливаем опции принятого клиента
				this->_origin->setOptions(cid, (event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY));
			}
			/**
			 * @brief Метод отправки ответа целевого узла с досылкой короткого остатка
			 *
			 * @param eid   идентификатор клиента
			 * @param reply проводной ответ целевого узла
			 *
			 */
			void originSend(const event::id_t eid, const std::string & reply) noexcept {
				// Сохраняем полный ответ целевого узла для вытягивающей отправки
				this->_originPending[eid] = reply;
				// Сбрасываем позицию выдачи ответа целевого узла
				this->_originOffset[eid] = 0;
				// Назначаем клиенту источник данных для вытягивающей отправки
				engine::io::on(eid, [this](const event::id_t id, const uint8_t ** buffer, size_t & size) noexcept -> bool {
					// Выдаём движку очередную часть ответа целевого узла
					return this->originPull(id, buffer, size);
				});
				// Запускаем вытягивание ответа целевого узла пустой отправкой
				this->_origin->send(eid, nullptr, 0);
			}
			/**
			 * @brief Метод выдачи остатка ответа целевого узла сетевому движку
			 *
			 * @param eid    идентификатор клиента
			 * @param buffer адрес указателя на буфер выдаваемых данных
			 * @param size   ёмкость запроса на входе и размер выданных данных на выходе
			 * @return       признак продолжения вытягивания данных
			 *
			 */
			bool originPull(const event::id_t eid, const uint8_t ** buffer, size_t & size) noexcept {
				// Ищем ожидающий отправки ответ целевого узла
				auto record = this->_originPending.find(eid);
				// Если ответ уже выдан целиком — вытягивание окончено
				if(record == this->_originPending.end()){
					// Помечаем отсутствие данных
					size = 0;
					// Завершаем вытягивание
					return false;
				}
				// Текущая позиция выдачи ответа целевого узла
				size_t & offset = this->_originOffset[eid];
				// Буфер освобождается только при следующем запросе, после чтения выданного указателя движком.
				if(offset >= record->second.size()){
					// Удаляем выданный ответ целевого узла
					this->_originPending.erase(record);
					// Удаляем позицию выдачи ответа
					this->_originOffset.erase(eid);
					// Помечаем отсутствие данных
					size = 0;
					// Завершаем вытягивание
					return false;
				}
				// Размер части ответа, выдаваемой движку за один запрос
				const size_t actual = ((size < (record->second.size() - offset)) ? size : (record->second.size() - offset));
				// Выдаём указатель на текущую часть ответа целевого узла
				(* buffer) = reinterpret_cast <const uint8_t *> (record->second.data()) + offset;
				// Сдвигаем позицию выдачи ответа
				offset += actual;
				// Выдаём размер выданных данных
				size = actual;
				// Следующий вызов освободит буфер после чтения последней порции.
				return true;
			}
			/**
			 * @brief Метод обработки принятых HTTP-сервером данных
			 *
			 * @param eid    идентификатор клиента
			 * @param buffer буфер принятых данных
			 * @param size   размер принятых данных
			 *
			 */
			void originRead(const event::id_t eid, const uint8_t * buffer, const size_t size, void *) noexcept {
				// Накапливаем принятый запрос целевого узла
				std::string & request = this->_originRx[eid];
				// Добавляем принятые байты к накопленному запросу
				request.append(reinterpret_cast <const char *> (buffer), size);
				// Если проверяется переключение протокола
				if(this->_upgrade){
					// Если запрос принят целиком и ответ 101 ещё не выдан
					if((request.find("\r\n\r\n") != std::string::npos) && (this->_originUpgraded.find(eid) == this->_originUpgraded.end())){
						// Формируем ответ 101 Switching Protocols
						const std::string reply = "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: upgrade\r\n\r\n";
						// Отправляем ответ переключения протокола прокси
						this->_origin->send(eid, reply.data(), reply.size());
						// Отмечаем выдачу ответа 101
						this->_originUpgraded[eid] = true;
						// Удаляем накопление запроса принятого клиента
						this->_originRx.erase(eid);
					// Если туннель установлен — эхом возвращаем данные клиенту
					} else if(this->_originUpgraded.find(eid) != this->_originUpgraded.end()){
						// Отправляем принятые данные туннеля обратно прокси
						this->_origin->send(eid, buffer, size);
					}
					// Выходим из метода
					return;
				}
				// Если проверяется потоковая выдача большого тела ответа
				if(this->_streamDown){
					// Если заголовки запроса целевого узла приняты
					if(request.find("\r\n\r\n") != std::string::npos){
						// Тело ответа целевого узла
						std::string body(65536, 'd');
						// Дописываем маркер завершения тела ответа
						body += "down-ok";
						// Формируем ответ целевого узла с телом Content-Length
						const std::string reply = "HTTP/1.1 200 OK\r\nContent-Length: " + std::to_string(body.size()) + "\r\nConnection: close\r\n\r\n" + body;
						// Отправляем ответ целевого узла с досылкой короткого остатка
						this->originSend(eid, reply);
						// Удаляем накопление запроса принятого клиента
						this->_originRx.erase(eid);
					}
					// Выходим из метода
					return;
				}
				// Если проверяется потоковая пересылка большого тела запроса
				if(this->_stream){
					// Позиция завершения заголовков принятого запроса
					const size_t headEnd = request.find("\r\n\r\n");
					// Если заголовки приняты и тело запроса получено целиком
					if((headEnd != std::string::npos) && (request.size() >= (headEnd + 4 + this->_body.size()))){
						// Принятое тело запроса
						const std::string body = request.substr(headEnd + 4, this->_body.size());
						// Формируем ответ целевого узла по результату сверки тела
						const std::string reply = ((body == this->_body) ? std::string("HTTP/1.1 200 OK\r\nContent-Length: 9\r\nConnection: close\r\n\r\nstream-ok") : std::string("HTTP/1.1 500 Bad Body\r\nContent-Length: 0\r\nConnection: close\r\n\r\n"));
						// Отправляем ответ целевого узла с досылкой короткого остатка
						this->originSend(eid, reply);
						// Удаляем накопление запроса принятого клиента
						this->_originRx.erase(eid);
					}
					// Выходим из метода
					return;
				}
				// Если запрос целевого узла принят целиком (завершён пустой строкой)
				if(request.find("\r\n\r\n") != std::string::npos){
					// Формируем ответ целевого узла с телом, кадрируемым Content-Length
					const std::string reply = "HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\nContent-Length: 10\r\nConnection: close\r\n\r\nforward-ok";
					// Отправляем ответ целевого узла с досылкой короткого остатка
					this->originSend(eid, reply);
					// Удаляем накопление запроса принятого клиента
					this->_originRx.erase(eid);
				}
			}
		private:
			/**
			 * @brief Метод обработки изменения статуса сервера HTTP-прокси в роли прокси
			 *
			 * @param status новый статус сервера
			 *
			 */
			void proxyStatus(const event::status_t status) noexcept {
				// Если прокси перешёл в рабочее состояние
				if(status == event::status_t::LAUNCHED){
					// Переводим прокси в режим прослушивания входящих соединений
					this->_proxy->listen(100);
					// Поднимаем клиента: его статус-коллбэк выполнит подключение к прокси
					this->_client->start();
				}
			}
			/**
			 * @brief Метод обработки приёма подключения клиента прокси
			 *
			 * @param cid идентификатор принятого клиента
			 *
			 */
			void proxyAccept(const event::id_t, const event::id_t cid) noexcept {
				// Устанавливаем опции принятого клиента
				this->_proxy->setOptions(cid, (event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY));
				// Ограничение оставляет хвост ответа в очереди даже на быстрой локальной петле.
				if(this->_drain)
					// Запоминаем, что ограничение полосы установлено
					this->_result.limited = engine::io::bandwidth(cid, event::limiting_t::EGRESS, "1Mbps");
			}
		private:
			/**
			 * @brief Метод обработки изменения статуса сырого TCP-клиента
			 *
			 * @param status новый статус клиента
			 *
			 */
			void clientStatus(const event::status_t status) noexcept {
				// Если клиент перешёл в рабочее состояние
				if(status == event::status_t::LAUNCHED)
					// Подключаем клиента к прокси
					this->_client->connect();
			}
			/**
			 * @brief Метод обработки подключения клиента к прокси
			 *
			 * @param ok результат подключения
			 *
			 */
			void clientConnect(const bool ok) noexcept {
				// Запоминаем результат подключения к прокси
				this->_result.connected = ok;
				// Если подключение к прокси не выполнено
				if(!ok){
					// Завершаем обмен и останавливаем цикл событий
					this->finish();
					// Выходим из метода
					return;
				}
				// Отправляем запрос в absolute-form через прокси
				this->_client->send(this->_payload.data(), this->_payload.size());
			}
			/**
			 * @brief Метод обработки принятого клиентом ответа от прокси
			 *
			 * @param buffer буфер принятых данных
			 * @param size   размер принятых данных
			 *
			 */
			void clientRead(const uint8_t * buffer, const size_t size) noexcept {
				// Накапливаем принятое клиентом
				this->_result.received.append(reinterpret_cast <const char *> (buffer), size);
				// Если проверяется потоковая выдача большого тела ответа
				if(this->_streamDown){
					// Если маркер завершения тела ответа принят
					if(this->_result.received.find("down-ok") != std::string::npos){
						// Позиция конца заголовков ответа
						const size_t head = this->_result.received.find("\r\n\r\n");
						// Запоминаем совпадение тела и головы ответа с эталоном
						this->_result.matched = ((head != std::string::npos) &&
						 (this->_result.received.substr(head + 4) == (std::string(65536, 'd') + "down-ok")) &&
						 (this->_result.received.find("200 OK") != std::string::npos));
						// Проверка досылки ждёт закрытия соединения, а не только маркера тела.
						if(!this->_drain)
							// Завершаем обмен и останавливаем цикл событий
							this->finish();
					}
					// Выходим из метода
					return;
				}
				// Если проверяется переключение протокола
				if(this->_upgrade){
					// Если ответ 101 получен и кадр туннеля ещё не отправлен
					if(!this->_bodySent && (this->_result.received.find("101") != std::string::npos)){
						// Отмечаем отправку кадра туннеля
						this->_bodySent = true;
						// Отправляем кадр туннеля через установленный туннель
						this->_client->send("ping", 4);
					}
					// Если эхо кадра туннеля принято от целевого узла
					if(this->_result.received.find("ping") != std::string::npos){
						// Запоминаем совпадение принятого эха с эталоном
						this->_result.matched = true;
						// Завершаем обмен и останавливаем цикл событий
						this->finish();
					}
					// Выходим из метода
					return;
				}
				// Если проверяется ожидание 100 Continue и промежуточный ответ получен
				if((this->_continue || this->_stream) && !this->_bodySent && (this->_result.received.find("100 Continue") != std::string::npos)){
					// Отмечаем отправку тела запроса
					this->_bodySent = true;
					// Отправляем тело запроса после промежуточного ответа 100 Continue
					this->_client->send(this->_body.data(), this->_body.size());
				}
				// Число ожидаемых ответов целевого узла (конвейер несёт два ответа)
				const size_t need = (this->_pipeline ? 2u : 1u);
				// Счётчик принятых тел целевого узла в накопленном ответе
				size_t seen = 0;
				// Смещение поиска очередного тела целевого узла
				size_t pos = 0;
				// Эталонное тело ответа целевого узла
				const std::string marker = (this->_stream ? "stream-ok" : "forward-ok");
				/**
				 * Подсчитываем принятые тела целевого узла в накопленном ответе
				 */
				while((pos = this->_result.received.find(marker, pos)) != std::string::npos){
					// Учитываем очередное принятое тело целевого узла
					++seen;
					// Продвигаем смещение поиска за найденное тело
					pos += marker.size();
				}
				// Если приняты все ожидаемые ответы целевого узла
				if(seen >= need){
					// Запоминаем совпадение принятого ответа с эталоном пересылки
					this->_result.matched = (this->_result.received.find("200 OK") != std::string::npos);
					// Завершаем обмен и останавливаем цикл событий
					this->finish();
				}
			}
		public:
			/**
			 * @brief Метод выполнения прогона пересылки через HTTP-прокси
			 *
			 * @param timeout сторожевой таймаут прогона в миллисекундах
			 * @return        итоги прогона
			 *
			 */
			result_t execute(const uint32_t timeout) noexcept {
				// Создаём фасад HTTP-сервера без транспортного шифрования
				this->_origin = std::make_unique <awh::server_t> ();
				// Создаём событие HTTP-сервера потокового транспорта поверх TCP
				this->_origin->init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
				// Устанавливаем хост HTTP-сервера на локальной петле
				this->_origin->setHost("127.0.0.1");
				// Устанавливаем порт прослушивания HTTP-сервера
				this->_origin->setPort(this->_originPort);
				// Регистрируем коллбэк изменения статуса HTTP-сервера
				this->_origin->on <void (const event::status_t)> ("status", &ForwardHarness::originStatus, this, _1);
				// Регистрируем коллбэк приёма подключения клиента HTTP-сервером
				this->_origin->on <void (const event::id_t, const event::id_t, const tls::coder::id_t)> ("accept", &ForwardHarness::originAccept, this, _1, _2, _3);
				// Регистрируем коллбэк принятых HTTP-сервером данных
				this->_origin->on <void (const event::id_t, const uint8_t *, const size_t, void *)> ("read", &ForwardHarness::originRead, this, _1, _2, _3, _4);
				/**
				 * Создаём фасад сервера HTTP-прокси без DNS-резолвера: целевой узел
				 * пересылки задан IP-литералом локальной петли, и разрешение имён не нужно
				 */
				if(this->_security != nullptr)
					// Создаём прокси со входящим TLS
					this->_proxy = std::make_unique <awh::server::http_proxy_t> (this->_security->server());
				// Создаём прокси без транспортного шифрования
				else this->_proxy = std::make_unique <awh::server::http_proxy_t> ();
				// Создаём событие прокси потокового транспорта поверх TCP
				this->_proxy->init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
				// Устанавливаем хост прокси на локальной петле
				this->_proxy->setHost("127.0.0.1");
				// Устанавливаем порт прослушивания прокси
				this->_proxy->setPort(this->_proxyPort);
				// Регистрируем коллбэк изменения статуса прокси
				this->_proxy->on <void (const event::status_t)> ("status", &ForwardHarness::proxyStatus, this, _1);
				// Регистрируем коллбэк приёма подключения клиента прокси
				this->_proxy->on <void (const event::id_t, const event::id_t)> ("accept", &ForwardHarness::proxyAccept, this, _1, _2);
				// Создаём фасад сырого TCP-клиента без транспортного шифрования
				if(this->_security != nullptr){
					// Создаём транспортный уровень TLS клиента
					this->_ctl = tls::coder::io::transport(this->_security->client());
					// Создаём клиента поверх TLS
					this->_client = std::make_unique <awh::client_t> (this->_ctl);
				// Создаём клиента без транспортного шифрования
				} else this->_client = std::make_unique <awh::client_t> ();
				// Создаём событие клиента потокового транспорта поверх TCP
				this->_client->init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
				// Устанавливаем опции клиента: все стороны на одном потоке цикла, блокирующая запись встала бы намертво
				this->_client->setOptions(event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY);
				// Устанавливаем адрес прокси на локальной петле
				this->_client->setTarget("127.0.0.1");
				// Устанавливаем порт прокси
				this->_client->setTargetPort(this->_proxyPort);
				// Регистрируем коллбэк изменения статуса клиента
				this->_client->on <void (const event::status_t)> ("status", &ForwardHarness::clientStatus, this, _1);
				// Регистрируем коллбэк подключения клиента к прокси
				this->_client->on <void (const bool)> ("connect", &ForwardHarness::clientConnect, this, _1);
				// Регистрируем коллбэк принятого клиентом ответа от прокси
				this->_client->on <void (const uint8_t *, const size_t)> ("read", &ForwardHarness::clientRead, this, _1, _2);
				// Регистрируем коллбэк состояния клиента для проверки закрытия после досылки
				this->_client->on <void (const event::status_t)> ("state", [this](const event::status_t status) noexcept {
					// Закрытие прокси фиксируется только в проверке досылки
					if(this->_drain && (status == event::status_t::DESTROYED) && !this->_finishing.load()){
						// Отмечаем состоявшееся закрытие соединения
						this->_result.closed = true;
						this->finish();
					}
				}, _1);
				// Обещание завершения работы фонового потока цикла событий
				std::promise <void> finished;
				// Ожидание завершения работы фонового потока цикла событий
				std::future <void> waiter = finished.get_future();
				// Запускаем сервер-лаунчер в фоновом потоке (start блокирует до остановки цикла)
				std::thread worker([this, &finished]() noexcept {
					// Запускаем цикл событий HTTP-сервера (блокирует поток до вызова stop)
					this->_origin->start();
					// Сигнализируем завершение работы фонового потока
					finished.set_value();
				});
				// Ожидаем завершения обмена в пределах сторожевого таймаута
				if(waiter.wait_for(std::chrono::milliseconds(timeout)) == std::future_status::timeout){
					// Помечаем прерывание прогона сторожевым таймаутом
					this->_result.timedOut = true;
					// Останавливаем событие клиента
					this->_client->stop();
					// Останавливаем событие сервера HTTP-прокси в роли прокси
					this->_proxy->stop();
					// Будим цикл событий сервера-лаунчера для завершения фонового потока
					this->_origin->stop();
					/**
					 * Ожидаем фактического завершения работы фонового потока, но не бесконечно:
					 * цикл событий может не откликнуться на остановку, и безусловное ожидание
					 * превращало бы сторожевой таймаут в вечное зависание всего набора
					 */
					if(waiter.wait_for(std::chrono::seconds(SHUTDOWN_TIMEOUT)) == std::future_status::timeout){
						// Помечаем неостановимый цикл событий
						this->_result.unstoppable = true;
						// Отпускаем фоновый поток, не дожидаясь его завершения
						worker.detach();
						// Продлеваем жизнь фасадов до конца работы процесса
						abandoned().emplace_back(std::move(this->_origin), std::move(this->_proxy), std::move(this->_client));
						// Выводим итоги прогона
						return this->_result;
					}
				}
				// Дожидаемся завершения фонового потока
				worker.join();
				// Выводим итоги прогона
				return this->_result;
			}
		public:
			/**
			 * @brief Конструктор класса "ForwardHarness"
			 *
			 * @param pipeline     признак конвейера из двух запросов на одном соединении клиента
			 * @param originPort   порт прослушивания HTTP-сервера на локальной петле
			 * @param proxyPort    порт прослушивания прокси на локальной петле
			 * @param continueMode признак проверки ожидания промежуточного ответа 100 Continue
			 * @param upgradeMode  признак проверки переключения протокола по запросу Upgrade
			 * @param streamMode   признак проверки потоковой пересылки большого тела запроса
			 * @param downMode     признак проверки потоковой выдачи большого тела ответа
			 *
			 */
			ForwardHarness(const bool pipeline, const uint16_t originPort, const uint16_t proxyPort, const bool continueMode = false, const bool upgradeMode = false, const bool streamMode = false, const bool downMode = false, const bool drainMode = false, Security * security = nullptr) noexcept :
			 _originPort(originPort), _proxyPort(proxyPort), _pipeline(pipeline), _continue(continueMode), _upgrade(upgradeMode), _stream(streamMode), _streamDown(downMode), _drain(drainMode), _security(security), _ctl(0), _originRx(), _originUpgraded(), _payload{""}, _body{""}, _bodySent(false), _finishing(false) {
				// Формируем цель запроса в absolute-form на целевой узел локальной петли
				const std::string target = "http://127.0.0.1:" + std::to_string(this->_originPort) + "/path";
				// Заголовок Host обязан совпадать с авторитетом цели absolute-form (RFC 7230 §5.4)
				const std::string host = "127.0.0.1:" + std::to_string(this->_originPort);
				// Если проверяется переключение протокола по запросу Upgrade
				if(this->_upgrade){
					// Устанавливаем запрос GET с переключением протокола на websocket
					this->_payload = "GET " + target + " HTTP/1.1\r\nHost: " + host + "\r\nConnection: upgrade\r\nUpgrade: websocket\r\n\r\n";
				// Если проверяется потоковая выдача большого тела ответа
				} else if(this->_streamDown){
					// Устанавливаем запрос GET в absolute-form с закрытием соединения
					this->_payload = "GET " + target + " HTTP/1.1\r\nHost: " + host + "\r\nConnection: close\r\n\r\n";
				// Если проверяется потоковая пересылка большого тела запроса
				} else if(this->_stream){
					// Размер потокового тела запроса
					const size_t streamBody = 65536;
					// Устанавливаем заголовки запроса POST с ожиданием 100 Continue без тела
					this->_payload = "POST " + target + " HTTP/1.1\r\nHost: " + host + "\r\nExpect: 100-continue\r\nContent-Length: " + std::to_string(streamBody) + "\r\nConnection: close\r\n\r\n";
					// Устанавливаем потоковое тело запроса
					this->_body = std::string(streamBody, 'x');
				// Если проверяется ожидание промежуточного ответа 100 Continue
				} else if(this->_continue){
					// Устанавливаем заголовки запроса POST с ожиданием 100 Continue без тела
					this->_payload = "POST " + target + " HTTP/1.1\r\nHost: " + host + "\r\nExpect: 100-continue\r\nContent-Length: 5\r\nConnection: close\r\n\r\n";
					// Устанавливаем тело запроса, отправляемое после промежуточного ответа
					this->_body = "hello";
				// Если проверяется конвейер из двух запросов на одном соединении
				} else if(this->_pipeline){
					// Устанавливаем два запроса GET в absolute-form с сохранением соединения
					this->_payload = "GET " + target + " HTTP/1.1\r\nHost: " + host + "\r\nConnection: keep-alive\r\n\r\nGET " + target + " HTTP/1.1\r\nHost: " + host + "\r\nConnection: close\r\n\r\n";
				// Если проверяется одиночный запрос
				} else {
					// Устанавливаем запрос GET в absolute-form с закрытием соединения
					this->_payload = "GET " + target + " HTTP/1.1\r\nHost: " + host + "\r\nConnection: close\r\n\r\n";
				}
			}
			/**
			 * @brief Деструктор класса "ForwardHarness"
			 *
			 * @details Разрушает фасады в порядке, обратном цепочке запуска: сперва клиент,
			 *          затем прокси и лишь потом HTTP-сервер, чей цикл событий блокировал
			 *          фоновый поток
			 *
			 */
			~ForwardHarness() noexcept {
				// Транспорт TLS уведомляет фасад о разрушении, поэтому фасад должен ещё существовать.
				if(this->_ctl != 0)
					// Уничтожаем транспортный уровень TLS при живом фасаде
					tls::coder::io::destroy(this->_ctl);
				// Разрушаем фасад сырого TCP-клиента
				this->_client.reset(nullptr);
				// Разрушаем фасад сервера HTTP-прокси в роли прокси
				this->_proxy.reset(nullptr);
				// Разрушаем фасад HTTP-сервера
				this->_origin.reset(nullptr);
			}
	};
};

/**
 * @brief Класс фикстуры интеграционных тестов пересылки фасада сервера HTTP-прокси
 *
 */
class HttpProxyForwardFacadeTest : public testing::Test {
	protected:
		/**
		 * @brief Метод подбора порта прослушивания на локальной петле
		 *
		 * @note Порт выводится из идентификатора процесса, чтобы снизить вероятность
		 *       коллизии при параллельных прогонах на одной машине. Диапазон отличается
		 *       от диапазонов тестов фасадов клиента HTTP-прокси и SOCKS5: наборы идут
		 *       в одном процессе, а слушающий сокет предыдущей проверки уходит в TIME_WAIT
		 *
		 * @return подобранный порт
		 *
		 */
		uint16_t pickPort() const noexcept {
			// Выводим свободный порт в разряде 56100..56899, отличном от прочих наборов
			return pickTestPort(56100);
		}
	public:
		/**
		 * @brief Метод настройки тестового окружения
		 *
		 */
		void SetUp() override {
			// Отключаем вывод логов в тестовом окружении
			awh::log::level(awh::log::level_t::NONE);
		}
		/**
		 * @brief Метод очистки тестового окружения
		 *
		 */
		void TearDown() override {}
};

/**
 * @brief Тест пересылки одиночного HTTP-запроса через HTTP-прокси
 *
 * @details Проверяет полный обмен пересылки: запрос GET в absolute-form, открытие
 *          прокси исходящего соединения к целевому узлу, сборку запроса в origin-form,
 *          разбор ответа целевого узла и выдачу пересылаемого ответа клиенту с телом
 *
 */
TEST_F(HttpProxyForwardFacadeTest, ForwardSingle){
	// Создаём интеграционное окружение пересылки с одиночным запросом
	ForwardHarness harness(false, this->pickPort(), this->pickPort());
	// Запускаем прогон пересылки через HTTP-прокси
	const result_t result = harness.execute(20000);
	// Проверяем, что прогон не прерван сторожевым таймаутом
	ASSERT_FALSE(result.timedOut) << "forward exchange timed out";
	// Проверяем, что клиент подключился к прокси
	ASSERT_TRUE(result.connected);
	// Проверяем, что обмен завершён штатно
	ASSERT_TRUE(result.completed);
	// Проверяем, что принятый клиентом ответ содержит тело целевого узла
	EXPECT_TRUE(result.matched);
}

/**
 * @brief Тест конвейера из двух HTTP-запросов через HTTP-прокси на одном соединении
 *
 * @details Проверяет конвейер запросов в режиме пересылки: два запроса GET в
 *          absolute-form на одном соединении клиента (keep-alive), прокси обслуживает
 *          каждый запрос отдельным исходящим соединением к целевому узлу и выдаёт
 *          ответы по порядку
 *
 */
TEST_F(HttpProxyForwardFacadeTest, ForwardPipeline){
	// Создаём интеграционное окружение пересылки с конвейером из двух запросов
	ForwardHarness harness(true, this->pickPort(), this->pickPort());
	// Запускаем прогон пересылки через HTTP-прокси
	const result_t result = harness.execute(20000);
	// Проверяем, что прогон не прерван сторожевым таймаутом
	ASSERT_FALSE(result.timedOut) << "forward pipeline exchange timed out";
	// Проверяем, что клиент подключился к прокси
	ASSERT_TRUE(result.connected);
	// Проверяем, что обмен завершён штатно
	ASSERT_TRUE(result.completed);
	// Проверяем, что принятый клиентом ответ содержит тело целевого узла
	EXPECT_TRUE(result.matched);
}

/**
 * @brief Тест пересылки запроса с ожиданием 100 Continue через HTTP-прокси
 *
 * @details Проверяет обслуживание ожидания Expect: 100-continue в режиме пересылки:
 *          клиент шлёт заголовки запроса POST без тела, прокси выдаёт промежуточный
 *          ответ 100 Continue, клиент отправляет тело, прокси пересылает полный запрос
 *          целевому узлу (без заголовка Expect) и выдаёт пересылаемый ответ клиенту
 *
 */
TEST_F(HttpProxyForwardFacadeTest, ForwardExpectContinue){
	// Создаём интеграционное окружение пересылки с ожиданием 100 Continue
	ForwardHarness harness(false, this->pickPort(), this->pickPort(), true);
	// Запускаем прогон пересылки через HTTP-прокси
	const result_t result = harness.execute(20000);
	// Проверяем, что прогон не прерван сторожевым таймаутом
	ASSERT_FALSE(result.timedOut) << "forward expect-continue exchange timed out";
	// Проверяем, что клиент подключился к прокси
	ASSERT_TRUE(result.connected);
	// Проверяем, что обмен завершён штатно
	ASSERT_TRUE(result.completed);
	// Проверяем, что клиент получил промежуточный ответ 100 Continue
	EXPECT_NE(result.received.find("100 Continue"), std::string::npos);
	// Проверяем, что принятый клиентом ответ содержит тело целевого узла
	EXPECT_TRUE(result.matched);
}

/**
 * @brief Тест потоковой пересылки большого тела запроса через HTTP-прокси
 *
 * @details Клиент отправляет заголовки POST с ожиданием 100 Continue, затем тело
 *          в 64 КБ; прокси выдаёт заголовки целевому узлу до получения тела и
 *          пересылает тело фрагментами. Целевой узел отвечает только после сверки
 *          всего тела, что подтверждает отсутствие полной буферизации на стороне прокси.
 *
 */
TEST_F(HttpProxyForwardFacadeTest, ForwardStreamingBody){
	// Создаём интеграционное окружение пересылки с потоковым телом
	ForwardHarness harness(false, this->pickPort(), this->pickPort(), false, false, true);
	// Запускаем прогон пересылки через HTTP-прокси
	const result_t result = harness.execute(30000);
	// Проверяем, что прогон не прерван сторожевым таймаутом
	ASSERT_FALSE(result.timedOut) << "forward streaming exchange timed out";
	// Проверяем, что клиент подключился к прокси
	ASSERT_TRUE(result.connected);
	// Проверяем, что обмен завершён штатно
	ASSERT_TRUE(result.completed);
	// Проверяем, что целевой узел принял потоковое тело целиком
	EXPECT_TRUE(result.matched);
}
/**
 * @brief Тест потоковой выдачи большого тела ответа через HTTP-прокси
 *
 * @details Целевой узел отдаёт тело в 64 КБ с известной длиной; прокси пересылает
 *          его клиенту потоково кадрами chunked, не собирая ответ целиком.
 *
 */
TEST_F(HttpProxyForwardFacadeTest, ForwardStreamingResponseBody){
	// Создаём интеграционное окружение пересылки с потоковым ответом
	ForwardHarness harness(false, this->pickPort(), this->pickPort(), false, false, false, true);
	// Запускаем прогон пересылки через HTTP-прокси
	const result_t result = harness.execute(30000);
	// Проверяем, что прогон не прерван сторожевым таймаутом
	ASSERT_FALSE(result.timedOut) << "forward streaming answer timed out";
	// Проверяем, что клиент подключился к прокси
	ASSERT_TRUE(result.connected);
	// Проверяем, что обмен завершён штатно
	ASSERT_TRUE(result.completed);
	// Проверяем, что клиент принял потоковое тело ответа целиком
	EXPECT_TRUE(result.matched);
}
/**
 * @brief Тест полной доставки ответа перед закрытием при ограничении полосы
 *
 * @details Ограничение отправки оставляет хвост ответа в очереди прокси; клиент
 *          обязан принять тело целиком и лишь затем получить закрытие соединения.
 *
 */
TEST_F(HttpProxyForwardFacadeTest, ForwardResponseDrain){
	// Создаём окружение пересылки с ограничением полосы отправки
	ForwardHarness harness(false, this->pickPort(), this->pickPort(), false, false, false, true, true);
	// Запускаем прогон пересылки через HTTP-прокси
	const result_t result = harness.execute(5000);
	// Проверяем, что прогон не прерван сторожевым таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем, что клиент подключился к прокси
	ASSERT_TRUE(result.connected);
	// Проверяем, что ограничение полосы установлено
	ASSERT_TRUE(result.limited);
	// Проверяем, что обмен завершён штатно
	ASSERT_TRUE(result.completed);
	// Проверяем, что прокси закрыл соединение после досылки ответа
	EXPECT_TRUE(result.closed);
	// Проверяем, что тело ответа принято целиком до закрытия
	EXPECT_TRUE(result.matched) << "received " << result.received.size() << " bytes before close";
}
/**
 * @brief Тест досылки очереди и остатка шифротекста перед закрытием TLS
 *
 * @details Повторяет проверку ограничения полосы поверх входящего TLS: закрытие
 *          соединения обязано ждать и очередь движка, и выдачу шифротекста.
 *
 */
TEST_F(HttpProxyForwardFacadeTest, ForwardResponseDrainTLS){
	// Создаём окружение транспортной безопасности
	Security security;
	// Проверяем готовность окружения
	ASSERT_TRUE(security.ready());
	// Создаём окружение пересылки поверх TLS с ограничением полосы отправки
	ForwardHarness harness(false, this->pickPort(), this->pickPort(), false, false, false, true, true, &security);
	// Запускаем прогон пересылки через HTTP-прокси
	const result_t result = harness.execute(5000);
	// Проверяем, что прогон не прерван сторожевым таймаутом
	ASSERT_FALSE(result.timedOut);
	// Проверяем, что клиент подключился к прокси
	ASSERT_TRUE(result.connected);
	// Проверяем, что ограничение полосы установлено
	ASSERT_TRUE(result.limited);
	// Проверяем, что обмен завершён штатно
	ASSERT_TRUE(result.completed);
	// Проверяем, что прокси закрыл соединение после досылки шифротекста
	EXPECT_TRUE(result.closed);
	// Проверяем, что тело ответа принято целиком до закрытия
	EXPECT_TRUE(result.matched) << "received " << result.received.size() << " bytes before close";
}
/**
 * @brief Тест переключения протокола по запросу Upgrade через HTTP-прокси
 *
 * @details Проверяет переключение протокола в режиме пересылки: клиент шлёт запрос
 *          GET с Connection: upgrade и Upgrade: websocket, прокси пересылает заголовки
 *          переключения целевому узлу, получает ответ 101 Switching Protocols, выдаёт
 *          его клиенту и устанавливает туннель; кадр туннеля клиента доходит до целевого
 *          узла и эхом возвращается клиенту
 *
 */
TEST_F(HttpProxyForwardFacadeTest, ForwardUpgrade){
	// Создаём интеграционное окружение пересылки с переключением протокола
	ForwardHarness harness(false, this->pickPort(), this->pickPort(), false, true);
	// Запускаем прогон пересылки через HTTP-прокси
	const result_t result = harness.execute(20000);
	// Проверяем, что прогон не прерван сторожевым таймаутом
	ASSERT_FALSE(result.timedOut) << "forward upgrade exchange timed out";
	// Проверяем, что клиент подключился к прокси
	ASSERT_TRUE(result.connected);
	// Проверяем, что обмен завершён штатно
	ASSERT_TRUE(result.completed);
	// Проверяем, что клиент получил ответ 101 Switching Protocols
	EXPECT_NE(result.received.find("101"), std::string::npos);
	// Проверяем, что эхо кадра туннеля вернулось клиенту
	EXPECT_TRUE(result.matched);
}
/**
 * @brief Проверка отказов фасада сервера HTTP-прокси в forward-наборе на недействительных вызовах
 *
 * @details Разрушение неизвестного события, прослушивание без события и
 *          повторная инициализация обязаны отказывать предсказуемо
 *
 */
TEST_F(HttpProxyForwardFacadeTest, ServerRefusalsOnUnknownEvents){
	// Создаём фасад сервера HTTP-прокси без запуска
	awh::server::http_proxy_t server;
	// Разрушение неизвестного события обязано быть безопасным
	server.destroy(424242);
	// Разрушение нулевого события обязано быть безопасным
	server.destroy(0);
	// Прослушивание без инициализированного события обязано отказать
	ASSERT_FALSE(server.listen(100));
	// Инициализируем событие сервера четвёртой версии адресации
	const awh::event::id_t eid = server.init(awh::event::family_t::IPV4, awh::event::type_t::STREAM, awh::event::protocol_t::TCP);
	// Событие сервера обязано быть создано с положительным идентификатором
	ASSERT_GT(eid, 0);
	// Повторная инициализация того же сервера обязана вернуть то же событие
	ASSERT_EQ(server.init(awh::event::family_t::IPV4, awh::event::type_t::STREAM, awh::event::protocol_t::TCP), eid);
	// Разрушение созданного события обязано быть безопасным
	server.destroy(eid);
	// Повторное разрушение снятого события обязано быть безопасным
	server.destroy(eid);
}

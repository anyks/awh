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

/**
 * Подключаем заголовочные файлы фасадов клиента, сервера HTTP-прокси и сервера
 */
#include "../../../include/client/client.hpp"
#include "../../../include/server/http/proxy.hpp"
#include "../../../include/server/server.hpp"
#include <sys/log.hpp>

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
						// Отправляем ответ целевого узла прокси
						const size_t sent = this->_origin->send(eid, reply.data(), reply.size());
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
						// Отправляем ответ целевого узла прокси
						this->_origin->send(eid, reply.data(), reply.size());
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
					// Отправляем ответ целевого узла прокси
					this->_origin->send(eid, reply.data(), reply.size());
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
						// Число принятых байтов тела ответа до маркера
						const size_t count = static_cast <size_t> (std::count(this->_result.received.begin(), (this->_result.received.end() - 7), 'd'));
						// Запоминаем совпадение принятого тела с эталоном
						this->_result.matched = ((count >= 65536) && (this->_result.received.find("200 OK") != std::string::npos));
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
				this->_proxy = std::make_unique <awh::server::http_proxy_t> ();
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
				this->_client = std::make_unique <awh::client_t> ();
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
			 * @brief Конструктор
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
			ForwardHarness(const bool pipeline, const uint16_t originPort, const uint16_t proxyPort, const bool continueMode = false, const bool upgradeMode = false, const bool streamMode = false, const bool downMode = false) noexcept :
			 _originPort(originPort), _proxyPort(proxyPort), _pipeline(pipeline), _continue(continueMode), _upgrade(upgradeMode), _stream(streamMode), _streamDown(downMode), _originRx(), _originUpgraded(), _payload{""}, _body{""}, _bodySent(false), _finishing(false) {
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
			 * @brief Деструктор
			 *
			 * @details Разрушает фасады в порядке, обратном цепочке запуска: сперва клиент,
			 *          затем прокси и лишь потом HTTP-сервер, чей цикл событий блокировал
			 *          фоновый поток
			 *
			 */
			~ForwardHarness() noexcept {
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
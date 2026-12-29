/**
 * @file server_upstream.cpp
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
 * @brief Интеграционные тесты цепочек фасада сервера HTTP-прокси через вышестоящий
 *        прокси — проверка туннеля CONNECT и пересылки FORWARD по реальным
 *        TCP-сокетам в одном процессе (loopback): клиент подключается к серверному
 *        фасаду HTTP-прокси, который строит исходящее соединение не напрямую, а
 *        через вышестоящий прокси SOCKS5 либо HTTP к тестовому целевому узлу
 *
 * @details Проверяется полная цепочка из трёх хопов: клиент ↔ прокси ↔ вышестоящий
 *          прокси ↔ целевой узел. Для туннеля CONNECT целевой узел работает эхо,
 *          для пересылки FORWARD — HTTP-сервером с телом фиксированной длины.
 *          Отдельными проверками идёт авторизация на вышестоящем прокси (пара
 *          имя/пароль SOCKS5 и схема Basic HTTP) и отказ авторизации: вышестоящий
 *          прокси отклоняет учётные данные, и клиент обязан откликнуться неудачей
 *          подключения, а не зависнуть. Конвейер из двух запросов FORWARD проверяет
 *          переоткрытие туннеля вышестоящего прокси на одном соединении клиента.
 *          Пересылка FORWARD через вышестоящий HTTP-прокси проверяется на всех
 *          способах кадрирования тела ответа: Content-Length, chunked с трейлерами
 *          и закрытие соединения (для последнего вышестоящее звено перекачивает
 *          байты прозрачно, не разбирая HTTP)
 *
 * @note База событий едина на весь процесс: цикл событий запускает и блокирует
 *       ровно один юнит-лаунчер. Поэтому целевой узел поднимается лаунчером в
 *       фоновом потоке, вышестоящий прокси стартует из статус-коллбэка целевого
 *       узла, прокси стартует из статус-коллбэка вышестоящего прокси, а клиент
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
 * Подключаем заголовочные файлы фасадов клиента HTTP-прокси, серверов HTTP-прокси, SOCKS5 и сервера
 */
#include "../../../../include/client/http/proxy.hpp"
#include "../../../../include/server/http/proxy.hpp"
#include "../../../../include/server/socks5.hpp"
#include "../../../../include/server/server.hpp"
#include "../../../../include/unit/dns/dns.hpp"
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
 * @brief Внутренние средства интеграционного окружения цепочек фасада сервера HTTP-прокси
 *
 */
namespace {
	/**
	 * @brief Структура итогов прогона обмена через цепочку прокси
	 *
	 */
	struct result_t {
		// Клиент установил соединение через цепочку прокси
		bool connected = false;
		// Обмен завершён штатно (не по сторожевому таймауту)
		bool completed = false;
		// Прогон прерван сторожевым таймаутом
		bool timedOut = false;
		// Цикл событий не откликнулся на остановку и был оставлен работать
		bool unstoppable = false;
		// Принятое клиентом побайтово совпало с эталоном
		bool matched = false;
		// Возвращённое клиентским send() число октетов
		size_t sendReturn = 0;
		// Накопленное клиентом принятое
		std::string received;
		// Контроль проброса настроек пира к вышестоящему фасаду проведён
		bool routingChecked = false;
		// Установка опций пира принята вышестоящим фасадом
		bool optionsApplied = false;
		// Установка отдельной опции пира принята вышестоящим фасадом
		bool optionApplied = false;
		// Опции события вышестоящего фасада
		uint16_t peerOptions = 0;
		// Хост целевой машины пира
		std::string peerTarget;
		// Порт целевой машины пира
		uint16_t peerTargetPort = 0;
		// Порт целевого узла, заданный окружением цепочки
		uint16_t originPort = 0;
		// Объектный адрес целевой машины пира извлечён
		bool peerTargetObject = false;
		// Хост цели, запрошенный у вышестоящего прокси SOCKS5
		std::string middleHost;
		// Порт цели, запрошенный у вышестоящего прокси SOCKS5
		uint16_t middlePort = 0;
		// Тип адреса цели в запросе SOCKS5
		uint8_t socksAtyp = 0;
		// Сообщение об ошибке фасада прокси
		std::string proxyError;
	};
	// Предел ожидания отклика цикла событий на остановку в секундах
	static constexpr uint32_t SHUTDOWN_TIMEOUT = 5;
	/**
	 * @brief Способы кадрирования тела ответа целевого узла
	 *
	 */
	enum class reply_t : uint8_t {
		LENGTH  = 0x00, // Тело кадрируется заголовком Content-Length
		CHUNKED = 0x01, // Тело кадрируется механизмом chunked с трейлерами
		CLOSE   = 0x02  // Тело кадрируется закрытием соединения (сырое перекачивающее звено)
	};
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
	static std::vector <std::tuple <std::unique_ptr <awh::server_t>, std::unique_ptr <awh::server_t>, std::unique_ptr <awh::server_t>, std::unique_ptr <awh::server::http_proxy_t>, std::unique_ptr <awh::client_t>, std::unique_ptr <awh::unit::dns_t>, std::unique_ptr <awh::client_t>>> & abandoned() noexcept {
		// Хранилище фасадов, оставленных работать до конца работы процесса
		static std::vector <std::tuple <std::unique_ptr <awh::server_t>, std::unique_ptr <awh::server_t>, std::unique_ptr <awh::server_t>, std::unique_ptr <awh::server::http_proxy_t>, std::unique_ptr <awh::client_t>, std::unique_ptr <awh::unit::dns_t>, std::unique_ptr <awh::client_t>>> result;
		// Выводим хранилище фасадов
		return result;
	}
	/**
	 * @brief Класс интеграционного окружения цепочки прокси (loopback клиент ↔ прокси ↔ вышестоящий прокси ↔ целевой узел)
	 *
	 */
	class UpstreamHarness {
		private:
			// Итоги прогона
			result_t _result;
		private:
			// Порт прослушивания целевого узла на локальной петле
			uint16_t _originPort;
			// Порт прослушивания вышестоящего прокси на локальной петле
			uint16_t _middlePort;
			// Порт прослушивания HTTP-прокси на локальной петле
			uint16_t _proxyPort;
			// Тип вышестоящего прокси цепочки (SOCKS5 либо HTTP)
			server::http_proxy_t::upstream_type_t _upstream;
			// Признак туннеля CONNECT (иначе — пересылка FORWARD)
			bool _tunnel;
			// Признак конвейера из двух запросов FORWARD на одном соединении клиента
			bool _pipeline;
			// Признак требования авторизации на вышестоящем прокси
			bool _middleAuth;
			// Признак предъявления прокси верной пары имя/пароль вышестоящему прокси
			bool _authOk;
			// Способ кадрирования тела ответа целевого узла
			reply_t _reply;
			// Порт недоступного вышестоящего звена (0 — звено доступно)
			uint16_t _downPort;
			// Признак задания цели туннеля доменным именем (иначе — литералом локальной петли)
			bool _hostName;
			// Порт прослушивания второго вышестоящего прокси на локальной петле
			uint16_t _middle2Port;
			// Тип второго вышестоящего прокси цепочки (NONE — одиночное звено)
			server::http_proxy_t::upstream_type_t _hop2;
			// Признак предъявления учётных данных второму звену цепочки
			bool _hopCreds;
		private:
			// Объект DNS-резолвера клиента туннеля (обязан переживать фасад клиента)
			std::unique_ptr <awh::unit::dns_t> _dns;
		private:
			// Фасад сервера в роли целевого узла цепочки
			std::unique_ptr <awh::server_t> _origin;
			// Фасад вышестоящего прокси (SOCKS5 либо HTTP)
			std::unique_ptr <awh::server_t> _middle;
			// Фасад второго вышестоящего прокси цепочки (SOCKS5 либо HTTP)
			std::unique_ptr <awh::server_t> _middle2;
			// Фасад сервера HTTP-прокси в роли прокси с настроенной цепочкой
			std::unique_ptr <awh::server::http_proxy_t> _proxy;
			// Фасад клиента цепочки (клиент HTTP-прокси для туннеля либо сырой TCP для пересылки)
			std::unique_ptr <awh::client_t> _client;
			// Фасад клиента перекачки сырого вышестоящего звена к целевому узлу
			std::unique_ptr <awh::client_t> _relay;
			// Идентификатор принятого соединения сырого вышестоящего звена
			event::id_t _relayCid;
		private:
			// Отправленный клиентом запрос (эталон эха сквозь туннель)
			std::string _payload;
			// Ожидаемое принятое клиентом (эхо запроса сквозь туннель)
			std::string _expected;
			// Накопление входящих запросов целевого узла по идентификаторам клиентов
			std::unordered_map <event::id_t, std::string> _originRx;
			// Накопление данных для перекачки до подключения клиента к целевому узлу
			std::string _relayRx;
			// Признак установленного соединения клиента перекачки с целевым узлом
			bool _relayReady;
			// Накопление кадров SOCKS5 от клиента цепочки
			std::string _socksRx;
			// Признак разобранного приветствия SOCKS5
			bool _socksReady;
			// Признак разобранного запроса SOCKS5
			bool _socksDone;
		private:
			// Флаг однократной остановки цикла (защита от повторного stop)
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
					// Если создан клиент перекачки сырого звена
					if(this->_relay != nullptr)
						// Останавливаем событие клиента перекачки
						this->_relay->stop();
					// Останавливаем событие клиента цепочки
					this->_client->stop();
					// Останавливаем событие сервера HTTP-прокси в роли прокси
					this->_proxy->stop();
					// Останавливаем событие вышестоящего прокси
					this->_middle->stop();
					// Если создан второй вышестоящий прокси — останавливаем его событие
					if(this->_middle2 != nullptr)
						// Останавливаем событие второго вышестоящего прокси
						this->_middle2->stop();
					// Останавливаем работу цикла событий сервера-лаунчера
					this->_origin->stop();
				}
			}
		private:
			/**
			 * @brief Метод обработки изменения статуса целевого узла
			 *
			 * @param status новый статус сервера
			 *
			 */
			void originStatus(const event::status_t status) noexcept {
				// Если целевой узел перешёл в рабочее состояние (лаунчер запустил цикл событий)
				if(status == event::status_t::LAUNCHED){
					// Переводим целевой узел в режим прослушивания входящих соединений
					this->_origin->listen(100);
					// Если цепочка несёт второе звено — поднимаем его первым
					if(this->_middle2 != nullptr)
						// Поднимаем второй вышестоящий прокси: его коллбэк продолжит цепочку запуска
						this->_middle2->start();
					// Иначе поднимаем единственное звено цепочки
					else this->_middle->start();
				}
			}
			/**
			 * @brief Метод обработки изменения статуса второго вышестоящего прокси
			 *
			 * @param status новый статус сервера
			 *
			 */
			void middle2Status(const event::status_t status) noexcept {
				// Если второй вышестоящий прокси перешёл в рабочее состояние
				if(status == event::status_t::LAUNCHED){
					// Переводим второй вышестоящий прокси в режим прослушивания входящих соединений
					this->_middle2->listen(100);
					// Поднимаем первое звено цепочки: его коллбэк продолжит цепочку запуска
					this->_middle->start();
				}
			}
			/**
			 * @brief Метод обработки приёма подключения вторым вышестоящим прокси
			 *
			 * @param cid идентификатор принятого клиента
			 *
			 */
			void middle2Accept(const event::id_t, const event::id_t cid) noexcept {
				// Устанавливаем опции принятого клиента
				this->_middle2->setOptions(cid, (event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY));
			}
			/**
			 * @brief Метод обработки приёма подключения целевым узлом
			 *
			 * @note Сокет принятого клиента переводится в неблокирующий режим по устройству
			 *       самой проверки: все стороны обмена живут в одном процессе на одном
			 *       потоке цикла, и блокирующая запись встала бы намертво
			 *
			 * @param cid идентификатор принятого клиента
			 *
			 */
			void originAccept(const event::id_t, const event::id_t cid, const tls::coder::id_t) noexcept {
				// Устанавливаем опции принятого клиента
				this->_origin->setOptions(cid, (event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY));
			}
			/**
			 * @brief Метод обработки принятых целевым узлом данных
			 *
			 * @param eid    идентификатор клиента
			 * @param buffer буфер принятых данных
			 * @param size   размер принятых данных
			 *
			 */
			void originRead(const event::id_t eid, const uint8_t * buffer, const size_t size, void *) noexcept {
				// Если проверяется туннель — возвращаем принятое эхом отправителю
				if(this->_tunnel){
					// Отправляем принятые данные туннеля обратно через цепочку
					this->_origin->send(eid, buffer, size);
					// Выходим из метода
					return;
				}
				// Накапливаем принятый запрос целевого узла
				std::string & request = this->_originRx[eid];
				// Добавляем принятые байты к накопленному запросу
				request.append(reinterpret_cast <const char *> (buffer), size);
				// Если запрос целевого узла принят целиком (завершён пустой строкой)
				if(request.find("\r\n\r\n") != std::string::npos){
					// Формируем ответ целевого узла с телом, кадрируемым Content-Length
					std::string reply = "HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\nContent-Length: 10\r\nConnection: close\r\n\r\nforward-ok";
					// Если тело ответа кадрируется механизмом chunked с трейлерами
					if(this->_reply == reply_t::CHUNKED)
						// Формируем ответ целевого узла с двумя чанками тела и трейлером
						reply = "HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\nTransfer-Encoding: chunked\r\nConnection: close\r\n\r\n5\r\nforwa\r\n5\r\nrd-ok\r\n0\r\nX-Check: trailer-ok\r\n\r\n";
					// Если тело ответа кадрируется закрытием соединения
					if(this->_reply == reply_t::CLOSE)
						// Формируем ответ целевого узла без заголовков кадрирования тела
						reply = "HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\nConnection: close\r\n\r\nforward-ok";
					// Отправляем ответ целевого узла через цепочку
					this->_origin->send(eid, reply.data(), reply.size());
					// Если тело ответа кадрируется закрытием соединения
					if(this->_reply == reply_t::CLOSE)
						// Закрываем соединение целевого узла (завершаем кадрирование тела)
						this->_origin->destroy(eid);
					// Удаляем накопление запроса принятого клиента
					this->_originRx.erase(eid);
				}
			}
		private:
			/**
			 * @brief Метод обработки изменения статуса вышестоящего прокси
			 *
			 * @param status новый статус сервера
			 *
			 */
			void middleStatus(const event::status_t status) noexcept {
				// Если вышестоящий прокси перешёл в рабочее состояние
				if(status == event::status_t::LAUNCHED){
					// Переводим вышестоящий прокси в режим прослушивания входящих соединений
					this->_middle->listen(100);
					// Поднимаем прокси: его статус-коллбэк продолжит цепочку запуска
					this->_proxy->start();
				}
			}
			/**
			 * @brief Метод обработки приёма подключения вышестоящим прокси
			 *
			 * @param cid идентификатор принятого клиента
			 *
			 */
			void middleAccept(const event::id_t, const event::id_t cid) noexcept {
				// Устанавливаем опции принятого клиента
				this->_middle->setOptions(cid, (event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY));
			}

			/**
			 * @brief Метод обработки приёма подключения сырым перекачивающим звеном
			 *
			 * @note Сырое звено не разбирает HTTP: принятое соединение перекачивается
			 *       побайтово к целевому узлу отдельным клиентом, чтобы ответ,
			 *       кадрируемый закрытием соединения, дошёл до прокси без изменений
			 *
			 * @param cid идентификатор принятого клиента
			 *
			 */
			void middleAcceptRaw(const event::id_t, const event::id_t cid, const tls::coder::id_t) noexcept {
				// Устанавливаем опции принятого клиента
				this->_middle->setOptions(cid, (event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY));
				// Запоминаем идентификатор принятого соединения для перекачки
				this->_relayCid = cid;
				// Создаём фасад клиента перекачки к целевому узлу без транспортного шифрования
				this->_relay = std::make_unique <awh::client_t> ();
				// Создаём событие клиента перекачки потокового транспорта поверх TCP
				this->_relay->init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
				// Устанавливаем опции клиента перекачки
				this->_relay->setOptions(event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY);
				// Устанавливаем адрес целевого узла на локальной петле
				this->_relay->setTarget("127.0.0.1");
				// Устанавливаем порт целевого узла
				this->_relay->setTargetPort(this->_originPort);
				// Регистрируем коллбэк изменения статуса клиента перекачки
				this->_relay->on <void (const event::status_t)> ("status", &UpstreamHarness::relayStatus, this, _1);
				// Регистрируем коллбэк установки соединения клиентом перекачки
				this->_relay->on <void (const bool)> ("connect", &UpstreamHarness::relayConnect, this, _1);
				// Регистрируем коллбэк принятых клиентом перекачки данных
				this->_relay->on <void (const uint8_t *, const size_t)> ("read", &UpstreamHarness::relayRead, this, _1, _2);
				// Запускаем клиента перекачки (подключение выполняется на статусе LAUNCHED)
				this->_relay->start();
			}
			/**
			 * @brief Метод обработки принятых сырым перекачивающим звеном данных
			 *
			 * @param buffer буфер принятых данных
			 * @param size   размер принятых данных
			 *
			 */
			void middleReadRaw(const event::id_t, const uint8_t * buffer, const size_t size, void *) noexcept {
				// Если соединение клиента перекачки с целевым узлом установлено
				if(this->_relayReady)
					// Перекачиваем данные принятого соединения целевому узлу
					this->_relay->send(buffer, size);
				// Соединение с целевым узлом ещё устанавливается
				else
					// Добавляем принятые байты к накоплению для перекачки
					this->_relayRx.append(reinterpret_cast <const char *> (buffer), size);
			}
			/**
			 * @brief Метод обработки данных сырого SOCKS5-звена с разбором запроса цели
			 *
			 * @details Звено отвечает на рукопожатие SOCKS5 и разбирает запрос CONNECT,
			 *          фиксируя тип адреса цели и доменное имя в итогах прогона,
			 *          после чего перекачивает прикладные данные целевому узлу
			 *
			 * @param eid    идентификатор принятого соединения
			 * @param buffer буфер принятых данных
			 * @param size   размер принятых данных
			 *
			 */
			void middleSocksRead(const event::id_t eid, const uint8_t * buffer, const size_t size, void *) noexcept {
				// Если рукопожатие и запрос SOCKS5 разобраны — перекачиваем прикладные данные
				if(this->_socksDone){
					// Перекачиваем данные принятого соединения целевому узлу
					this->middleReadRaw(0, buffer, size, nullptr);
					// Выходим из метода
					return;
				}
				// Накапливаем кадры SOCKS5 от клиента цепочки
				this->_socksRx.append(reinterpret_cast <const char *> (buffer), size);
				/**
				 * Разбираем накопление, пока в нём есть полные кадры
				 */
				while(!this->_socksRx.empty()){
					// Если приветствие SOCKS5 ещё не разобрано
					if(!this->_socksReady){
						// Проверяем полноту заголовка приветствия
						if(this->_socksRx.size() < 2)
							// Выходим до получения полного кадра
							return;
						// Полная длина приветствия с перечнем методов
						const size_t need = 2 + static_cast <size_t> (static_cast <uint8_t> (this->_socksRx[1]));
						// Проверяем полноту кадра приветствия с перечнем методов
						if(this->_socksRx.size() < need)
							// Выходим до получения полного кадра
							return;
						// Формируем ответ о выборе метода без аутентификации
						const uint8_t reply[2] = {0x05, 0x00};
						// Отправляем клиенту цепочки выбор метода без аутентификации
						this->_middle->send(eid, reply, sizeof(reply));
						// Вырезаем приветствие из накопления
						this->_socksRx.erase(0, need);
						// Помечаем приветствие разобранным
						this->_socksReady = true;
						// Переходим к разбору запроса
						continue;
					}
					// Проверяем полноту заголовка запроса CONNECT
					if(this->_socksRx.size() < 5)
						// Выходим до получения полного кадра
						return;
					// Тип адреса цели запроса
					const uint8_t atyp = static_cast <uint8_t> (this->_socksRx[3]);
					// Длина адресной части запроса
					size_t addr = 0;
					/**
					 * Определяем длину адресной части по типу адреса цели
					 */
					switch(atyp){
						// Если цель задана литералом IPv4
						case 0x01: {
							// Длина адреса IPv4
							addr = 4;
						} break;
						// Если цель задана доменным именем
						case 0x03: {
							// Длина доменного имени с байтом длины
							addr = 1 + static_cast <size_t> (static_cast <uint8_t> (this->_socksRx[4]));
						} break;
						// Если цель задана литералом IPv6
						case 0x04: {
							// Длина адреса IPv6
							addr = 16;
						} break;
						// Иначе тип адреса не поддерживается
						default: {
							// Формируем ответ об отказе на неподдерживаемый тип адреса
							const uint8_t error[10] = {0x05, 0x08, 0x00, 0x01, 0, 0, 0, 0, 0, 0};
							// Отправляем клиенту цепочки отказ на неподдерживаемый тип адреса
							this->_middle->send(eid, error, sizeof(error));
							// Закрываем принятое соединение звена
							this->_middle->destroy(eid);
							// Выходим из метода
							return;
						}
					}
					// Полная длина запроса с портом цели
					const size_t need = 4 + addr + 2;
					// Проверяем полноту кадра запроса с портом цели
					if(this->_socksRx.size() < need)
						// Выходим до получения полного кадра
						return;
					// Фиксируем тип адреса цели запроса
					this->_result.socksAtyp = atyp;
					// Если цель запроса передана доменным именем
					if(atyp == 0x03){
						// Извлекаем доменное имя цели
						this->_result.middleHost = this->_socksRx.substr(5, addr - 1);
						// Извлекаем порт цели из сетевого порядка байт
						this->_result.middlePort = static_cast <uint16_t> ((static_cast <uint8_t> (this->_socksRx[need - 2]) << 8) | static_cast <uint8_t> (this->_socksRx[need - 1]));
					}
					// Формируем ответ об успехе установки соединения на нулевой адрес
					const uint8_t success[10] = {0x05, 0x00, 0x00, 0x01, 0, 0, 0, 0, 0, 0};
					// Отправляем клиенту цепочки ответ об успехе установки соединения
					this->_middle->send(eid, success, sizeof(success));
					// Вырезаем запрос из накопления
					this->_socksRx.erase(0, need);
					// Помечаем запрос разобранным
					this->_socksDone = true;
					// Перекачиваем остаток накопления целевому узлу
					this->middleReadRaw(0, reinterpret_cast <const uint8_t *> (this->_socksRx.data()), this->_socksRx.size(), nullptr);
					// Очищаем накопление после перекачки остатка
					this->_socksRx.clear();
					// Выходим из метода
					return;
				}
			}
			/**
			 * @brief Метод обработки изменения статуса клиента перекачки
			 *
			 * @param status новый статус клиента
			 *
			 */
			void relayStatus(const event::status_t status) noexcept {
				// Если клиент перекачки перешёл в рабочее состояние
				if(status == event::status_t::LAUNCHED)
					// Подключаем клиента перекачки к целевому узлу
					this->_relay->connect();
				// Если соединение с целевым узлом разрушено вне завершения обмена
				if((status == event::status_t::DESTROYED) && !this->_finishing.load())
					// Закрываем принятое соединение сырого звена (передаём закрытие дальше по цепочке)
					this->_middle->destroy(this->_relayCid);
			}
			/**
			 * @brief Метод обработки установки соединения клиентом перекачки
			 *
			 * @param ok результат установки соединения
			 *
			 */
			void relayConnect(const bool ok) noexcept {
				// Если соединение с целевым узлом не установлено
				if(!ok){
					// Закрываем принятое соединение сырого звена
					this->_middle->destroy(this->_relayCid);
					// Выходим из метода
					return;
				}
				// Помечаем соединение клиента перекачки с целевым узлом установленным
				this->_relayReady = true;
				// Если накоплены данные для перекачки
				if(!this->_relayRx.empty()){
					// Отправляем накопленные данные целевому узлу
					this->_relay->send(this->_relayRx.data(), this->_relayRx.size());
					// Очищаем накопление данных для перекачки
					this->_relayRx.clear();
				}
			}
			/**
			 * @brief Метод обработки принятых клиентом перекачки данных целевого узла
			 *
			 * @param buffer буфер принятых данных
			 * @param size   размер принятых данных
			 *
			 */
			void relayRead(const uint8_t * buffer, const size_t size) noexcept {
				// Перекачиваем данные целевого узла принятому соединению сырого звена
				this->_middle->send(this->_relayCid, buffer, size);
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
					// Поднимаем клиента цепочки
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
				const bool applied = this->_proxy->setOptions(cid, (event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY));
				// Если вышестоящий фасад ещё не закреплён за пиром — контроль преждевременен
				if(this->_proxy->getTargetPort(cid) == 0)
					// Выходим из метода, не снимая показания
					return;
				// Помечаем, что контроль проброса настроек пира выполнен
				this->_result.routingChecked = true;
				// Запоминаем порт целевого узла, заданный окружением цепочки
				this->_result.originPort = this->_originPort;
				// Сохраняем результат установки опций вышестоящему фасаду
				this->_result.optionsApplied = applied;
				// Сохраняем опции события вышестоящего фасада
				this->_result.peerOptions = this->_proxy->getOptions(cid);
				// Сохраняем хост целевой машины пира
				this->_result.peerTarget = this->_proxy->getTarget(cid);
				// Сохраняем порт целевой машины пира
				this->_result.peerTargetPort = this->_proxy->getTargetPort(cid);
				// Создаём объект для извлечения адреса целевой машины пира
				std::unique_ptr <awh::net::addr_t> target;
				// Извлекаем объектный адрес целевой машины пира
				this->_result.peerTargetObject = this->_proxy->getTarget(cid, target);
			}
			/**
			 * @brief Метод обработки установки соединения через вышестоящий прокси
			 *
			 * @param eid идентификатор события сервера
			 * @param cid идентификатор пира
			 * @param ok  результат установки соединения
			 *
			 */
			void proxyConnect(const event::id_t, const event::id_t cid, const bool ok) noexcept {
				// Если соединение через вышестоящий прокси не установлено — контроль не проводим
				if(!ok)
					// Выходим из метода, не снимая показания
					return;
				// Проверяем установку отдельной опции вышестоящему фасаду на готовом соединении
				this->_result.optionApplied = this->_proxy->setOption(cid, event::options::TCP_NO_DELAY, true);
			}
			/**
			 * @brief Метод обработки ошибки фасада прокси
			 *
			 * @param message текст ошибки
			 *
			 */
			void proxyError(const event::id_t, const event::error_t, const std::string & message) noexcept {
				// Запоминаем текст ошибки фасада прокси
				this->_result.proxyError = message;
			}
		private:
			/**
			 * @brief Метод обработки изменения статуса клиента цепочки
			 *
			 * @param status новый статус клиента
			 *
			 */
			void clientStatus(const event::status_t status) noexcept {
				// Если сырой TCP-клиент перешёл в рабочее состояние — подключаем его к прокси
				if(!this->_tunnel && (status == event::status_t::LAUNCHED))
					// Подключаем клиента к прокси (клиент HTTP-прокси подключается сам)
					this->_client->connect();
			}
			/**
			 * @brief Метод обработки установки соединения клиентом через цепочку
			 *
			 * @param ok результат установки соединения
			 *
			 */
			void clientConnect(const bool ok) noexcept {
				// Запоминаем результат установки соединения через цепочку
				this->_result.connected = ok;
				// Если соединение через цепочку не установлено
				if(!ok){
					// Завершаем обмен и останавливаем цикл событий
					this->finish();
					// Выходим из метода
					return;
				}
				// Отправляем запрос пользователя через цепочку
				this->_result.sendReturn = this->_client->send(this->_payload.data(), this->_payload.size());
			}
			/**
			 * @brief Метод обработки принятого клиентом ответа через цепочку
			 *
			 * @param buffer буфер принятых данных
			 * @param size   размер принятых данных
			 *
			 */
			void clientRead(const uint8_t * buffer, const size_t size) noexcept {
				// Накапливаем принятое клиентом
				this->_result.received.append(reinterpret_cast <const char *> (buffer), size);
				// Если вышестоящее звено недоступно — ждём ответ 502 и завершаем обмен по нему
				if(this->_downPort != 0){
					// Если принят ответ о недоступности вышестоящего звена
					if(this->_result.received.find("502 Bad Gateway") != std::string::npos){
						// Запоминаем совпадение с ожидаемым отказом
						this->_result.matched = true;
						// Завершаем обмен и останавливаем цикл событий
						this->finish();
					}
					// Выходим из метода
					return;
				}
				// Если проверяется туннель — сверяем эхо с эталоном
				if(this->_tunnel){
					// Если клиент принял всё ожидаемое целиком
					if(this->_result.received.size() >= this->_expected.size()){
						// Запоминаем совпадение принятого клиентом с эталоном
						this->_result.matched = (this->_result.received == this->_expected);
						// Завершаем обмен и останавливаем цикл событий
						this->finish();
					}
					// Выходим из метода
					return;
				}
				// Число ожидаемых ответов целевого узла (конвейер несёт два ответа)
				const size_t need = (this->_pipeline ? 2u : 1u);
				// Счётчик принятых тел целевого узла в накопленном ответе
				size_t seen = 0;
				// Смещение поиска очередного тела целевого узла
				size_t pos = 0;
				/**
				 * Подсчитываем принятые тела целевого узла в накопленном ответе
				 */
				while((pos = this->_result.received.find("forward-ok", pos)) != std::string::npos){
					// Учитываем очередное принятое тело целевого узла
					++seen;
					// Продвигаем смещение поиска за найденное тело
					pos += 10;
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
			 * @brief Метод выполнения прогона обмена через цепочку прокси
			 *
			 * @param timeout сторожевой таймаут прогона в миллисекундах
			 * @return        итоги прогона
			 *
			 */
			result_t execute(const uint32_t timeout) noexcept {
				// Создаём фасад целевого узла без транспортного шифрования
				this->_origin = std::make_unique <awh::server_t> ();
				// Создаём событие целевого узла потокового транспорта поверх TCP
				this->_origin->init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
				// Устанавливаем хост целевого узла на локальной петле
				this->_origin->setHost("127.0.0.1");
				// Устанавливаем порт прослушивания целевого узла
				this->_origin->setPort(this->_originPort);
				// Регистрируем коллбэк изменения статуса целевого узла
				this->_origin->on <void (const event::status_t)> ("status", &UpstreamHarness::originStatus, this, _1);
				// Регистрируем коллбэк приёма подключения клиента целевым узлом
				this->_origin->on <void (const event::id_t, const event::id_t, const tls::coder::id_t)> ("accept", &UpstreamHarness::originAccept, this, _1, _2, _3);
				// Регистрируем коллбэк принятых целевым узлом данных
				this->_origin->on <void (const event::id_t, const uint8_t *, const size_t, void *)> ("read", &UpstreamHarness::originRead, this, _1, _2, _3, _4);
				// Если нужен сырой SOCKS5-разбор либо тело ответа кадрируется закрытием — создаём сырое перекачивающее звено
				if((this->_reply == reply_t::CLOSE) || this->_hostName){
					// Создаём фасад сервера сырого вышестоящего звена без транспортного шифрования
					auto middle = std::make_unique <awh::server_t> ();
					// Создаём событие сырого звена потокового транспорта поверх TCP
					middle->init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
					// Устанавливаем хост сырого звена на локальной петле
					middle->setHost("127.0.0.1");
					// Устанавливаем порт прослушивания сырого звена
					middle->setPort(this->_middlePort);
					// Регистрируем коллбэк изменения статуса сырого звена
					middle->on <void (const event::status_t)> ("status", &UpstreamHarness::middleStatus, this, _1);
					// Регистрируем коллбэк приёма подключения клиента сырым звеном
					middle->on <void (const event::id_t, const event::id_t, const tls::coder::id_t)> ("accept", &UpstreamHarness::middleAcceptRaw, this, _1, _2, _3);
					// Регистрируем коллбэк принятых сырым звеном данных
					middle->on <void (const event::id_t, const uint8_t *, const size_t, void *)> ("read", (this->_hostName ? &UpstreamHarness::middleSocksRead : &UpstreamHarness::middleReadRaw), this, _1, _2, _3, _4);
					// Передаём фасад сырого вышестоящего звена в базовый указатель
					this->_middle = std::move(middle);
				// Иначе создаём фасад вышестоящего прокси по типу цепочки
				} else {
					/**
					 * Создаём фасад вышестоящего прокси по типу цепочки: SOCKS5 либо HTTP.
					 * Авторизация на вышестоящем прокси настраивается на конкретном фасаде
					 * до передачи его в базовый указатель
					 */
					switch(static_cast <uint8_t> (this->_upstream)){
						// Если цепочка идёт через вышестоящий прокси SOCKS5
						case static_cast <uint8_t> (server::http_proxy_t::upstream_type_t::SOCKS5): {
							// Создаём фасад сервера SOCKS5 без транспортного шифрования
							auto middle = std::make_unique <awh::server::socks5_t> ();
							// Если вышестоящий прокси требует авторизацию
							if(this->_middleAuth){
								// Регистрируем коллбэк сверки пары имя/пароль вышестоящего прокси
								middle->on <bool (const std::string &, const std::string &)> ("auth", [](const std::string & user, const std::string & pass) noexcept -> bool {
									// Выводим результат сверки предъявленной пары с эталонной
									return ((user == "testuser") && (pass == "testpass"));
								}, _1, _2);
							}
							// Создаём событие вышестоящего прокси потокового транспорта поверх TCP
							middle->init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
							// Устанавливаем хост вышестоящего прокси на локальной петле
							middle->setHost("127.0.0.1");
							// Устанавливаем порт прослушивания вышестоящего прокси
							middle->setPort(this->_middlePort);
							// Регистрируем коллбэк изменения статуса вышестоящего прокси
							middle->on <void (const event::status_t)> ("status", &UpstreamHarness::middleStatus, this, _1);
							// Регистрируем коллбэк приёма подключения клиента вышестоящим прокси
							middle->on <void (const event::id_t, const event::id_t)> ("accept", &UpstreamHarness::middleAccept, this, _1, _2);
							// Передаём фасад вышестоящего прокси SOCKS5 в базовый указатель
							this->_middle = std::move(middle);
						} break;
						// Если цепочка идёт через вышестоящий HTTP-прокси
						default: {
							// Создаём фасад сервера HTTP-прокси без транспортного шифрования
							auto middle = std::make_unique <awh::server::http_proxy_t> ();
							// Если вышестоящий прокси требует авторизацию
							if(this->_middleAuth){
								// Устанавливаем область авторизации вышестоящего прокси
								middle->realm("test");
								// Устанавливаем схему авторизации Basic на вышестоящем прокси
								middle->scheme(awh::proto::http::auth_t::type_t::BASIC);
								// Устанавливаем проверку пары логин/пароль вышестоящего прокси
								middle->callbackCheckUser([](const std::string & user, const std::string & pass) noexcept -> bool {
									// Выводим результат сверки предъявленной пары с эталонной
									return ((user == "testuser") && (pass == "testpass"));
								});
							}
							// Создаём событие вышестоящего прокси потокового транспорта поверх TCP
							middle->init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
							// Устанавливаем хост вышестоящего прокси на локальной петле
							middle->setHost("127.0.0.1");
							// Устанавливаем порт прослушивания вышестоящего прокси
							middle->setPort(this->_middlePort);
							// Регистрируем коллбэк изменения статуса вышестоящего прокси
							middle->on <void (const event::status_t)> ("status", &UpstreamHarness::middleStatus, this, _1);
							// Регистрируем коллбэк приёма подключения клиента вышестоящим прокси
							middle->on <void (const event::id_t, const event::id_t)> ("accept", &UpstreamHarness::middleAccept, this, _1, _2);
							// Передаём фасад вышестоящего HTTP-прокси в базовый указатель
							this->_middle = std::move(middle);
						} break;
					}
				}
				// Если цепочка несёт второе звено — создаём фасад второго вышестоящего прокси
				if(this->_hop2 != server::http_proxy_t::upstream_type_t::NONE){
					// Если второе звено работает по протоколу SOCKS5
					if(this->_hop2 == server::http_proxy_t::upstream_type_t::SOCKS5){
						// Создаём фасад сервера SOCKS5 без транспортного шифрования
						auto middle = std::make_unique <awh::server::socks5_t> ();
						// Создаём событие второго звена потокового транспорта поверх TCP
						middle->init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
						// Устанавливаем хост второго звена на локальной петле
						middle->setHost("127.0.0.1");
						// Устанавливаем порт прослушивания второго звена
						middle->setPort(this->_middle2Port);
						// Регистрируем коллбэк изменения статуса второго звена
						middle->on <void (const event::status_t)> ("status", &UpstreamHarness::middle2Status, this, _1);
						// Регистрируем коллбэк приёма подключения клиента вторым звеном
						middle->on <void (const event::id_t, const event::id_t)> ("accept", &UpstreamHarness::middle2Accept, this, _1, _2);
						// Передаём фасад второго звена SOCKS5 в базовый указатель
						this->_middle2 = std::move(middle);
					// Если второе звено работает по протоколу HTTP
					} else {
						// Создаём фасад сервера HTTP-прокси без транспортного шифрования
						auto middle = std::make_unique <awh::server::http_proxy_t> ();
						// Если второе звено требует авторизацию
						if(this->_middleAuth){
							// Устанавливаем схему авторизации Basic на втором звене
							middle->scheme(awh::proto::http::auth_t::type_t::BASIC);
							// Устанавливаем проверку пары логин/пароль на втором звене
							middle->callbackCheckUser([](const std::string & user, const std::string & pass) noexcept -> bool {
								// Выводим результат сверки предъявленной пары с эталонной
								return ((user == "testuser") && (pass == "testpass"));
							});
						}
						// Создаём событие второго звена потокового транспорта поверх TCP
						middle->init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
						// Устанавливаем хост второго звена на локальной петле
						middle->setHost("127.0.0.1");
						// Устанавливаем порт прослушивания второго звена
						middle->setPort(this->_middle2Port);
						// Регистрируем коллбэк изменения статуса второго звена
						middle->on <void (const event::status_t)> ("status", &UpstreamHarness::middle2Status, this, _1);
						// Регистрируем коллбэк приёма подключения клиента вторым звеном
						middle->on <void (const event::id_t, const event::id_t)> ("accept", &UpstreamHarness::middle2Accept, this, _1, _2);
						// Передаём фасад второго звена HTTP в базовый указатель
						this->_middle2 = std::move(middle);
					}
				}
				/**
				 * Создаём фасад сервера HTTP-прокси без DNS-резолвера: целевой узел
				 * цепочки задан IP-литералом локальной петли, и разрешение имён не нужно
				 */
				this->_proxy = std::make_unique <awh::server::http_proxy_t> ();
				// Создаём событие прокси потокового транспорта поверх TCP
				this->_proxy->init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
				// Устанавливаем хост прокси на локальной петле
				this->_proxy->setHost("127.0.0.1");
				// Устанавливаем порт прослушивания прокси
				this->_proxy->setPort(this->_proxyPort);
				// Если цепочка несёт второе звено — настраиваем двухзвенную цепочку
				if(this->_hop2 != server::http_proxy_t::upstream_type_t::NONE){
					// Звенья цепочки в порядке прохождения
					std::vector <server::http_proxy_t::upstream_t> hops;
					// Добавляем первое звено цепочки
					hops.emplace_back(this->_upstream, "127.0.0.1", (this->_downPort != 0 ? this->_downPort : this->_middlePort));
					// Добавляем второе звено цепочки
					hops.emplace_back(this->_hop2, "127.0.0.1", this->_middle2Port);
					// Если учётные данные второго звена заданы — предъявляем их звену
					if(this->_hopCreds){
						// Устанавливаем имя пользователя второго звена
						hops.back().user = "testuser";
						// Устанавливаем пароль второго звена
						hops.back().pass = "testpass";
					}
					// Настраиваем цепочку через два вышестоящих прокси
					this->_proxy->upstream(hops);
				// Иначе настраиваем одиночное звено вышестоящего прокси
				} else this->_proxy->upstream(this->_upstream, "127.0.0.1", (this->_downPort != 0 ? this->_downPort : this->_middlePort));
				// Если вышестоящий прокси требует авторизацию — предъявляем пару имя/пароль
				if(this->_middleAuth)
					// Устанавливаем пару имя/пароль для вышестоящего прокси (верную либо заведомо неверную)
					this->_proxy->upstreamUser("testuser", (this->_authOk ? "testpass" : "wrongpass"));
				// Регистрируем коллбэк изменения статуса прокси
				this->_proxy->on <void (const event::status_t)> ("status", &UpstreamHarness::proxyStatus, this, _1);
				// Регистрируем коллбэк приёма подключения клиента прокси
				this->_proxy->on <void (const event::id_t, const event::id_t)> ("accept", &UpstreamHarness::proxyAccept, this, _1, _2);
				// Регистрируем коллбэк установки соединения через вышестоящий прокси
				this->_proxy->on <void (const event::id_t, const event::id_t, const bool)> ("connect", &UpstreamHarness::proxyConnect, this, _1, _2, _3);
				// Регистрируем коллбэк ошибок фасада прокси
				this->_proxy->on <void (const event::id_t, const event::error_t, const std::string &)> ("error", &UpstreamHarness::proxyError, this, _1, _2, _3);
				/**
				 * Создаём фасад клиента цепочки: для туннеля CONNECT — клиент HTTP-прокси
				 * на собственном DNS-резолвере, для пересылки FORWARD — сырой TCP-клиент,
				 * отправляющий запрос в absolute-form
				 */
				if(this->_tunnel){
					// Создаём DNS-резолвер клиента туннеля (обязан переживать фасад клиента)
					this->_dns = std::make_unique <awh::unit::dns_t> (awh::event::family_t::IPV4);
					// Создаём фасад клиента HTTP-прокси без транспортного шифрования
					auto client = std::make_unique <awh::client::http_proxy_t> (this->_dns.get());
					// Устанавливаем конечную точку туннеля литералом локальной петли либо неразрешимым доменным именем
					client->endpoint((this->_hostName ? "remote.test" : "127.0.0.1"), this->_originPort);
					// Передаём фасад клиента HTTP-прокси в базовый указатель
					this->_client = std::move(client);
				// Если проверяется пересылка FORWARD — создаём сырой TCP-клиент
				} else {
					// Создаём фасад сырого TCP-клиента без транспортного шифрования
					this->_client = std::make_unique <awh::client_t> ();
				}
				// Создаём событие клиента потокового транспорта поверх TCP
				this->_client->init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
				// Устанавливаем опции клиента: все стороны на одном потоке цикла, блокирующая запись встала бы намертво
				this->_client->setOptions(event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY);
				// Устанавливаем адрес прокси на локальной петле
				this->_client->setTarget("127.0.0.1");
				// Устанавливаем порт прокси
				this->_client->setTargetPort(this->_proxyPort);
				// Регистрируем коллбэк изменения статуса клиента цепочки
				this->_client->on <void (const event::status_t)> ("status", &UpstreamHarness::clientStatus, this, _1);
				// Регистрируем коллбэк установки соединения клиентом через цепочку
				this->_client->on <void (const bool)> ("connect", &UpstreamHarness::clientConnect, this, _1);
				// Регистрируем коллбэк принятого клиентом ответа через цепочку
				this->_client->on <void (const uint8_t *, const size_t)> ("read", &UpstreamHarness::clientRead, this, _1, _2);
				// Обещание завершения работы фонового потока цикла событий
				std::promise <void> finished;
				// Ожидание завершения работы фонового потока цикла событий
				std::future <void> waiter = finished.get_future();
				// Запускаем сервер-лаунчер в фоновом потоке (start блокирует до остановки цикла)
				std::thread worker([this, &finished]() noexcept {
					// Запускаем цикл событий целевого узла (блокирует поток до вызова stop)
					this->_origin->start();
					// Сигнализируем завершение работы фонового потока
					finished.set_value();
				});
				// Ожидаем завершения обмена в пределах сторожевого таймаута
				if(waiter.wait_for(std::chrono::milliseconds(timeout)) == std::future_status::timeout){
					// Помечаем прерывание прогона сторожевым таймаутом
					this->_result.timedOut = true;
					// Если создан клиент перекачки сырого звена
					if(this->_relay != nullptr)
						// Останавливаем событие клиента перекачки
						this->_relay->stop();
					// Останавливаем событие клиента цепочки
					this->_client->stop();
					// Останавливаем событие сервера HTTP-прокси в роли прокси
					this->_proxy->stop();
					// Останавливаем событие вышестоящего прокси
					this->_middle->stop();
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
						abandoned().emplace_back(std::move(this->_origin), std::move(this->_middle), std::move(this->_middle2), std::move(this->_proxy), std::move(this->_client), std::move(this->_dns), std::move(this->_relay));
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
			 * @brief Конструктор класса "UpstreamHarness"
			 *
			 * @param upstream   тип вышестоящего прокси цепочки (SOCKS5 либо HTTP)
			 * @param tunnel     признак туннеля CONNECT (иначе — пересылка FORWARD)
			 * @param pipeline   признак конвейера из двух запросов FORWARD
			 * @param middleAuth признак требования авторизации на вышестоящем прокси
			 * @param authOk     признак предъявления прокси верной пары имя/пароль
			 * @param originPort порт прослушивания целевого узла на локальной петле
			 * @param middlePort порт прослушивания вышестоящего прокси на локальной петле
			 * @param proxyPort  порт прослушивания прокси на локальной петле
			 * @param reply      способ кадрирования тела ответа целевого узла
			 * @param downPort   порт недоступного вышестоящего звена (0 — звено доступно)
			 * @param hostName   признак задания цели туннеля доменным именем
			 * @param hop2       тип второго вышестоящего прокси цепочки (NONE — одиночное звено)
			 * @param middle2Port порт прослушивания второго вышестоящего прокси
			 * @param hopCreds   признак предъявления учётных данных второму звену
			 *
			 */
			UpstreamHarness(const server::http_proxy_t::upstream_type_t upstream, const bool tunnel, const bool pipeline, const bool middleAuth, const bool authOk, const uint16_t originPort, const uint16_t middlePort, const uint16_t proxyPort, const reply_t reply = reply_t::LENGTH, const uint16_t downPort = 0, const bool hostName = false, const server::http_proxy_t::upstream_type_t hop2 = server::http_proxy_t::upstream_type_t::NONE, const uint16_t middle2Port = 0, const bool hopCreds = false) noexcept :
			 _originPort(originPort), _middlePort(middlePort), _proxyPort(proxyPort), _upstream(upstream), _tunnel(tunnel), _pipeline(pipeline), _middleAuth(middleAuth), _authOk(authOk), _reply(reply), _downPort(downPort), _hostName(hostName), _middle2Port(middle2Port), _hop2(hop2), _hopCreds(hopCreds),
			 _dns(nullptr), _origin(nullptr), _middle(nullptr), _middle2(nullptr), _proxy(nullptr), _client(nullptr), _relay(nullptr), _relayCid(0), _payload{""}, _expected{""}, _originRx(), _relayRx(""), _relayReady(false), _socksRx(""), _socksReady(false), _socksDone(false), _finishing(false) {
				// Если проверяется туннель CONNECT
				if(this->_tunnel){
					// Устанавливаем запрос пользователя сквозь туннель
					this->_payload = "GET / HTTP/1.1\r\nHost: tunnel.target\r\nConnection: close\r\n\r\n";
					// Устанавливаем эталон принятого: эхо запроса сквозь туннель
					this->_expected = this->_payload;
				// Если проверяется пересылка FORWARD
				} else {
					// Формируем цель запроса в absolute-form на целевой узел локальной петли
					const std::string target = "http://127.0.0.1:" + std::to_string(this->_originPort) + "/path";
					// Заголовок Host обязан совпадать с авторитетом цели absolute-form (RFC 7230 §5.4)
					const std::string host = "127.0.0.1:" + std::to_string(this->_originPort);
					// Если проверяется конвейер из двух запросов на одном соединении
					if(this->_pipeline){
						// Устанавливаем два запроса GET в absolute-form с сохранением соединения
						this->_payload = "GET " + target + " HTTP/1.1\r\nHost: " + host + "\r\nConnection: keep-alive\r\n\r\nGET " + target + " HTTP/1.1\r\nHost: " + host + "\r\nConnection: close\r\n\r\n";
					// Если проверяется одиночный запрос
					} else {
						// Устанавливаем запрос GET в absolute-form с закрытием соединения
						this->_payload = "GET " + target + " HTTP/1.1\r\nHost: " + host + "\r\nConnection: close\r\n\r\n";
					}
				}
			}
			/**
			 * @brief Деструктор класса "UpstreamHarness"
			 *
			 * @details Разрушает фасады в порядке, обратном цепочке запуска: сперва клиент,
			 *          затем прокси, вышестоящий прокси и лишь потом целевой узел, чей цикл
			 *          событий блокировал фоновый поток. DNS-резолвер разрушается после клиента
			 *
			 */
			~UpstreamHarness() noexcept {
				// Разрушаем фасад клиента цепочки
				this->_client.reset(nullptr);
				// Разрушаем фасад клиента перекачки сырого звена
				this->_relay.reset(nullptr);
				// Разрушаем фасад сервера HTTP-прокси в роли прокси
				this->_proxy.reset(nullptr);
				// Разрушаем фасад вышестоящего прокси
				this->_middle.reset(nullptr);
				// Разрушаем фасад второго вышестоящего прокси
				this->_middle2.reset(nullptr);
				// Разрушаем фасад целевого узла
				this->_origin.reset(nullptr);
				// Разрушаем DNS-резолвер клиента туннеля
				this->_dns.reset(nullptr);
			}
	};
};

/**
 * @brief Класс фикстуры интеграционных тестов цепочек фасада сервера HTTP-прокси
 *
 */
class HttpProxyUpstreamTest : public testing::Test {
	protected:
		/**
		 * @brief Метод подбора порта прослушивания на локальной петле
		 *
		 * @note Порт выводится из идентификатора процесса, чтобы снизить вероятность
		 *       коллизии при параллельных прогонах на одной машине. Диапазон отличается
		 *       от диапазонов прочих тестов фасадов HTTP-прокси и SOCKS5: наборы идут
		 *       в одном процессе, а слушающий сокет предыдущей проверки уходит в TIME_WAIT
		 *
		 * @return подобранный порт
		 *
		 */
		uint16_t pickPort() const noexcept {
			// Выводим свободный порт в разряде 58100..58899, отличном от прочих наборов
			return pickTestPort(58100);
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
 * @brief Тест туннеля CONNECT через цепочку с вышестоящим прокси SOCKS5
 *
 * @details Проверяет полную цепочку из трёх хопов без авторизации: клиент выдаёт
 *          запрос CONNECT прокси, прокси строит туннель через вышестоящий прокси
 *          SOCKS5 к целевому узлу и перекачивает прикладные данные сквозь оба
 *          туннеля в пространстве пользователя, побайтово сверяя эхо
 *
 */
TEST_F(HttpProxyUpstreamTest, TunnelViaSocks5){
	// Создаём интеграционное окружение цепочки с открытым вышестоящим прокси SOCKS5
	UpstreamHarness harness(server::http_proxy_t::upstream_type_t::SOCKS5, true, false, false, true, this->pickPort(), this->pickPort(), this->pickPort());
	// Запускаем прогон обмена через цепочку прокси
	const result_t result = harness.execute(20000);
	// Проверяем, что прогон не прерван сторожевым таймаутом
	ASSERT_FALSE(result.timedOut) << "tunnel via socks5 upstream exchange timed out";
	// Проверяем, что туннель через цепочку установлен
	ASSERT_TRUE(result.connected);
	// Проверяем, что обмен завершён штатно
	ASSERT_TRUE(result.completed);
	// Проверяем, что клиентский send() принял запрос целиком
	EXPECT_GT(result.sendReturn, 0u);
	// Проверяем, что принятое клиентом эхо туннеля побайтово совпало с запросом
	EXPECT_TRUE(result.matched);
}

/**
 * @brief Тест туннеля CONNECT через цепочку с авторизацией на вышестоящем прокси SOCKS5
 *
 * @details Вышестоящий прокси SOCKS5 требует пару имя/пароль (RFC 1929), прокси
 *          предъявляет верные учётные данные из настройки цепочки. Проверяется
 *          установка туннеля сквозь оба хопа и побайтовое эхо прикладных данных
 *
 */
TEST_F(HttpProxyUpstreamTest, TunnelViaSocks5Auth){
	// Создаём интеграционное окружение цепочки с авторизацией на вышестоящем прокси SOCKS5
	UpstreamHarness harness(server::http_proxy_t::upstream_type_t::SOCKS5, true, false, true, true, this->pickPort(), this->pickPort(), this->pickPort());
	// Запускаем прогон обмена через цепочку прокси
	const result_t result = harness.execute(20000);
	// Проверяем, что прогон не прерван сторожевым таймаутом
	ASSERT_FALSE(result.timedOut) << "tunnel via socks5 upstream with auth exchange timed out";
	// Проверяем, что туннель через цепочку установлен
	ASSERT_TRUE(result.connected);
	// Проверяем, что обмен завершён штатно
	ASSERT_TRUE(result.completed);
	// Проверяем, что клиентский send() принял запрос целиком
	EXPECT_GT(result.sendReturn, 0u);
	// Проверяем, что принятое клиентом эхо туннеля побайтово совпало с запросом
	EXPECT_TRUE(result.matched);
}

/**
 * @brief Тест передачи доменного имени цели вышестоящему прокси SOCKS5 без локального разрешения
 *
 * @details Клиент запрашивает туннель к неразрешимому имени remote.test, а прокси
 *          не имеет DNS-резолвера вовсе. Сырое вышестоящее звено разбирает запрос
 *          SOCKS5 и подтверждает, что имя передано неразрешённым (ATYP=3 RFC 1928)
 *          с сохранением порта цели: разрешение имён остаётся выходному узлу
 *          цепочки, и через него доступны имена, видимые лишь за цепочкой
 *
 */
TEST_F(HttpProxyUpstreamTest, TunnelViaSocks5Hostname){
	// Создаём интеграционное окружение цепочки с целью-неразрешимым доменным именем
	UpstreamHarness harness(server::http_proxy_t::upstream_type_t::SOCKS5, true, false, false, true, this->pickPort(), this->pickPort(), this->pickPort(), reply_t::LENGTH, 0, true);
	// Запускаем прогон обмена через цепочку прокси
	const result_t result = harness.execute(20000);
	// Проверяем, что прогон не прерван сторожевым таймаутом
	ASSERT_FALSE(result.timedOut) << "tunnel via socks5 upstream with hostname target timed out";
	// Проверяем, что вышестоящий прокси получил доменное имя цели неразрешённым
	EXPECT_EQ(result.middleHost, "remote.test") << result.proxyError;
	// Проверяем, что тип адреса цели в запросе SOCKS5 соответствует доменному имени
	EXPECT_EQ(result.socksAtyp, 0x03);
	// Проверяем, что вышестоящий прокси получил порт цели
	EXPECT_EQ(result.middlePort, result.originPort) << "middle port " << result.middlePort << ", origin port " << result.originPort;
	// Проверяем, что туннель через цепочку установлен
	ASSERT_TRUE(result.connected);
	// Проверяем, что обмен завершён штатно
	ASSERT_TRUE(result.completed);
	// Проверяем, что принятое клиентом эхо туннеля побайтово совпало с запросом
	EXPECT_TRUE(result.matched);
}

/**
 * @brief Тест туннеля CONNECT через цепочку с вышестоящим HTTP-прокси
 *
 * @details Проверяет полную цепочку из трёх хопов без авторизации: клиент выдаёт
 *          запрос CONNECT прокси, прокси выдаёт свой запрос CONNECT вышестоящему
 *          HTTP-прокси и перекачивает прикладные данные сквозь оба туннеля,
 *          побайтово сверяя эхо целевого узла
 *
 */
TEST_F(HttpProxyUpstreamTest, TunnelViaHttp){
	// Создаём интеграционное окружение цепочки с открытым вышестоящим HTTP-прокси
	UpstreamHarness harness(server::http_proxy_t::upstream_type_t::HTTP, true, false, false, true, this->pickPort(), this->pickPort(), this->pickPort());
	// Запускаем прогон обмена через цепочку прокси
	const result_t result = harness.execute(20000);
	// Проверяем, что прогон не прерван сторожевым таймаутом
	ASSERT_FALSE(result.timedOut) << "tunnel via http upstream exchange timed out";
	// Проверяем, что туннель через цепочку установлен
	ASSERT_TRUE(result.connected);
	// Проверяем, что обмен завершён штатно
	ASSERT_TRUE(result.completed);
	// Проверяем, что клиентский send() принял запрос целиком
	EXPECT_GT(result.sendReturn, 0u);
	// Проверяем, что принятое клиентом эхо туннеля побайтово совпало с запросом
	EXPECT_TRUE(result.matched);
}

/**
 * @brief Тест туннеля CONNECT через цепочку с авторизацией Basic на вышестоящем HTTP-прокси
 *
 * @details Вышестоящий HTTP-прокси требует авторизацию Basic, прокси предъявляет
 *          верные учётные данные из настройки цепочки и проходит цикл вызова 407.
 *          Проверяется установка туннеля сквозь оба хопа и побайтовое эхо
 *
 */
TEST_F(HttpProxyUpstreamTest, TunnelViaHttpAuth){
	// Создаём интеграционное окружение цепочки с авторизацией Basic на вышестоящем HTTP-прокси
	UpstreamHarness harness(server::http_proxy_t::upstream_type_t::HTTP, true, false, true, true, this->pickPort(), this->pickPort(), this->pickPort());
	// Запускаем прогон обмена через цепочку прокси
	const result_t result = harness.execute(20000);
	// Проверяем, что прогон не прерван сторожевым таймаутом
	ASSERT_FALSE(result.timedOut) << "tunnel via http upstream with auth exchange timed out";
	// Проверяем, что туннель через цепочку установлен
	ASSERT_TRUE(result.connected);
	// Проверяем, что обмен завершён штатно
	ASSERT_TRUE(result.completed);
	// Проверяем, что клиентский send() принял запрос целиком
	EXPECT_GT(result.sendReturn, 0u);
	// Проверяем, что принятое клиентом эхо туннеля побайтово совпало с запросом
	EXPECT_TRUE(result.matched);
}

/**
 * @brief Тест отказа авторизации на вышестоящем прокси SOCKS5
 *
 * @details Прокси предъявляет вышестоящему прокси SOCKS5 заведомо неверный пароль,
 *          вышестоящий прокси отклоняет пару имя/пароль. Прокси обязан выдать
 *          клиенту ответ о недоступности целевого узла, а клиент — откликнуться
 *          неудачей установки туннеля, а не зависнуть в ожидании ответа CONNECT
 *
 */
TEST_F(HttpProxyUpstreamTest, TunnelViaSocks5AuthFailure){
	// Создаём интеграционное окружение цепочки с заведомо неверным паролем для вышестоящего прокси
	UpstreamHarness harness(server::http_proxy_t::upstream_type_t::SOCKS5, true, false, true, false, this->pickPort(), this->pickPort(), this->pickPort());
	// Запускаем прогон обмена через цепочку прокси
	const result_t result = harness.execute(20000);
	// Проверяем, что прогон не прерван сторожевым таймаутом
	ASSERT_FALSE(result.timedOut) << "upstream auth failure was not reported by the client";
	// Проверяем, что обмен завершён штатно
	ASSERT_TRUE(result.completed);
	// Проверяем, что клиент откликнулся неудачей установки туннеля
	EXPECT_FALSE(result.connected);
	// Проверяем, что клиент не отправлял прикладные данные без установленного туннеля
	EXPECT_EQ(result.sendReturn, 0u);
}

/**
 * @brief Тест пересылки FORWARD через цепочку с вышестоящим прокси SOCKS5
 *
 * @details Клиент отправляет запрос GET в absolute-form, прокси разбирает его,
 *          строит туннель через вышестоящий прокси SOCKS5 к целевому узлу и
 *          пересылает запрос в origin-form. Ответ целевого узла с телом,
 *          кадрируемым Content-Length, возвращается клиенту сквозь цепочку
 *
 */
TEST_F(HttpProxyUpstreamTest, ForwardViaSocks5){
	// Создаём интеграционное окружение цепочки пересылки с вышестоящим прокси SOCKS5
	UpstreamHarness harness(server::http_proxy_t::upstream_type_t::SOCKS5, false, false, false, true, this->pickPort(), this->pickPort(), this->pickPort());
	// Запускаем прогон обмена через цепочку прокси
	const result_t result = harness.execute(20000);
	// Проверяем, что прогон не прерван сторожевым таймаутом
	ASSERT_FALSE(result.timedOut) << "forward via socks5 upstream exchange timed out";
	// Проверяем, что соединение клиента с прокси установлено
	ASSERT_TRUE(result.connected);
	// Проверяем, что обмен завершён штатно
	ASSERT_TRUE(result.completed);
	// Проверяем, что клиентский send() принял запрос целиком
	EXPECT_GT(result.sendReturn, 0u);
	// Проверяем, что принятый клиентом ответ совпал с эталоном пересылки
	EXPECT_TRUE(result.matched);
}

/**
 * @brief Тест конвейера FORWARD из двух запросов через цепочку с вышестоящим прокси SOCKS5
 *
 * @details Клиент отправляет два запроса GET в absolute-form на одном соединении.
 *          Прокси обслуживает первый запрос через туннель вышестоящего прокси,
 *          закрывает его после ответа и переоткрывает новый туннель для второго
 *          запроса конвейера. Оба ответа целевого узла обязаны дойти до клиента
 *
 */
TEST_F(HttpProxyUpstreamTest, ForwardViaSocks5Pipeline){
	// Создаём интеграционное окружение цепочки пересылки с конвейером из двух запросов
	UpstreamHarness harness(server::http_proxy_t::upstream_type_t::SOCKS5, false, true, false, true, this->pickPort(), this->pickPort(), this->pickPort());
	// Запускаем прогон обмена через цепочку прокси
	const result_t result = harness.execute(20000);
	// Проверяем, что прогон не прерван сторожевым таймаутом
	ASSERT_FALSE(result.timedOut) << "forward pipeline via socks5 upstream exchange timed out";
	// Проверяем, что соединение клиента с прокси установлено
	ASSERT_TRUE(result.connected);
	// Проверяем, что обмен завершён штатно
	ASSERT_TRUE(result.completed);
	// Проверяем, что клиентский send() принял конвейер целиком
	EXPECT_GT(result.sendReturn, 0u);
	// Проверяем, что принятые клиентом ответы совпали с эталоном пересылки
	EXPECT_TRUE(result.matched);
}

/**
 * @brief Тест пересылки FORWARD через цепочку с вышестоящим HTTP-прокси
 *
 * @details Клиент отправляет запрос GET в absolute-form, прокси разбирает его и
 *          пересылает вышестоящему HTTP-прокси в режиме FORWARD (без CONNECT).
 *          Ответ целевого узла с телом, кадрируемым Content-Length, собирается
 *          из событий клиентского фасада и возвращается клиенту сквозь цепочку
 *
 */
TEST_F(HttpProxyUpstreamTest, ForwardViaHttp){
	// Создаём интеграционное окружение цепочки пересылки с вышестоящим HTTP-прокси
	UpstreamHarness harness(server::http_proxy_t::upstream_type_t::HTTP, false, false, false, true, this->pickPort(), this->pickPort(), this->pickPort());
	// Запускаем прогон обмена через цепочку прокси
	const result_t result = harness.execute(20000);
	// Проверяем, что прогон не прерван сторожевым таймаутом
	ASSERT_FALSE(result.timedOut) << "forward via http upstream exchange timed out";
	// Проверяем, что соединение клиента с прокси установлено
	ASSERT_TRUE(result.connected);
	// Проверяем, что обмен завершён штатно
	ASSERT_TRUE(result.completed);
	// Проверяем, что клиентский send() принял запрос целиком
	EXPECT_GT(result.sendReturn, 0u);
	// Проверяем, что принятый клиентом ответ совпал с эталоном пересылки
	EXPECT_TRUE(result.matched);
}

/**
 * @brief Тест пересылки FORWARD через цепочку с авторизацией Basic на вышестоящем HTTP-прокси
 *
 * @details Вышестоящий HTTP-прокси требует авторизацию Basic, клиентский фасад
 *          прокси проходит цикл вызова 407 с верными учётными данными из настройки
 *          цепочки. Ответ целевого узла обязан дойти до клиента сквозь оба хопа
 *
 */
TEST_F(HttpProxyUpstreamTest, ForwardViaHttpAuth){
	// Создаём интеграционное окружение цепочки пересылки с авторизацией Basic на вышестоящем прокси
	UpstreamHarness harness(server::http_proxy_t::upstream_type_t::HTTP, false, false, true, true, this->pickPort(), this->pickPort(), this->pickPort());
	// Запускаем прогон обмена через цепочку прокси
	const result_t result = harness.execute(20000);
	// Проверяем, что прогон не прерван сторожевым таймаутом
	ASSERT_FALSE(result.timedOut) << "forward via http upstream with auth exchange timed out";
	// Проверяем, что соединение клиента с прокси установлено
	ASSERT_TRUE(result.connected);
	// Проверяем, что обмен завершён штатно
	ASSERT_TRUE(result.completed);
	// Проверяем, что клиентский send() принял запрос целиком
	EXPECT_GT(result.sendReturn, 0u);
	// Проверяем, что принятый клиентом ответ совпал с эталоном пересылки
	EXPECT_TRUE(result.matched);
}

/**
 * @brief Тест конвейера FORWARD из двух запросов через цепочку с вышестоящим HTTP-прокси
 *
 * @details Клиент отправляет два запроса GET в absolute-form на одном соединении.
 *          Прокси обслуживает первый запрос через клиент вышестоящего HTTP-прокси,
 *          останавливает его после ответа и открывает новый для второго запроса
 *          конвейера. Оба ответа целевого узла обязаны дойти до клиента
 *
 */
TEST_F(HttpProxyUpstreamTest, ForwardViaHttpPipeline){
	// Создаём интеграционное окружение цепочки пересылки с конвейером из двух запросов
	UpstreamHarness harness(server::http_proxy_t::upstream_type_t::HTTP, false, true, false, true, this->pickPort(), this->pickPort(), this->pickPort());
	// Запускаем прогон обмена через цепочку прокси
	const result_t result = harness.execute(20000);
	// Проверяем, что прогон не прерван сторожевым таймаутом
	ASSERT_FALSE(result.timedOut) << "forward pipeline via http upstream exchange timed out";
	// Проверяем, что соединение клиента с прокси установлено
	ASSERT_TRUE(result.connected);
	// Проверяем, что обмен завершён штатно
	ASSERT_TRUE(result.completed);
	// Проверяем, что клиентский send() принял конвейер целиком
	EXPECT_GT(result.sendReturn, 0u);
	// Проверяем, что принятые клиентом ответы совпали с эталоном пересылки
	EXPECT_TRUE(result.matched);
}

/**
 * @brief Тест пересылки FORWARD через вышестоящий HTTP-прокси с кадрированием chunked
 *
 * @details Целевой узел отвечает телом, кадрируемым механизмом chunked, с трейлером.
 *          Прокси восстанавливает проводное представление чанков из декодированных
 *          фрагментов клиентского фасада, завершает тело нулевым чанком с трейлерами
 *          по признаку завершения ответа и выдаёт клиенту тело вместе с трейлером
 *
 */
TEST_F(HttpProxyUpstreamTest, ForwardViaHttpChunked){
	// Создаём интеграционное окружение цепочки пересылки с кадрированием тела chunked
	UpstreamHarness harness(server::http_proxy_t::upstream_type_t::HTTP, false, false, false, true, this->pickPort(), this->pickPort(), this->pickPort(), reply_t::CHUNKED);
	// Запускаем прогон обмена через цепочку прокси
	const result_t result = harness.execute(20000);
	// Проверяем, что прогон не прерван сторожевым таймаутом
	ASSERT_FALSE(result.timedOut) << "forward via http upstream with chunked body exchange timed out";
	// Проверяем, что соединение клиента с прокси установлено
	ASSERT_TRUE(result.connected);
	// Проверяем, что обмен завершён штатно
	ASSERT_TRUE(result.completed);
	// Проверяем, что клиентский send() принял запрос целиком
	EXPECT_GT(result.sendReturn, 0u);
	// Проверяем, что принятый клиентом ответ совпал с эталоном пересылки
	EXPECT_TRUE(result.matched);
	// Проверяем, что трейлер ответа целевого узла дошёл до клиента сквозь цепочку
	EXPECT_NE(result.received.find("trailer-ok"), std::string::npos);
}

/**
 * @brief Тест пересылки FORWARD через вышестоящий HTTP-прокси с кадрированием закрытием
 *
 * @details Вышестоящее звено перекачивает байты прозрачно, целевой узел отвечает
 *          телом без заголовков кадрирования и закрывает соединение. Прокси обязан
 *          завершить сборку ответа по закрытию соединения вышестоящего прокси и
 *          выдать тело клиенту, а не зависнуть в ожидании конца тела
 *
 */
TEST_F(HttpProxyUpstreamTest, ForwardViaHttpClose){
	// Создаём интеграционное окружение цепочки пересылки с кадрированием тела закрытием
	UpstreamHarness harness(server::http_proxy_t::upstream_type_t::HTTP, false, false, false, true, this->pickPort(), this->pickPort(), this->pickPort(), reply_t::CLOSE);
	// Запускаем прогон обмена через цепочку прокси
	const result_t result = harness.execute(20000);
	// Проверяем, что прогон не прерван сторожевым таймаутом
	ASSERT_FALSE(result.timedOut) << "forward via http upstream with close-framed body exchange timed out, received: " << result.received;
	// Проверяем, что соединение клиента с прокси установлено
	ASSERT_TRUE(result.connected);
	// Проверяем, что обмен завершён штатно
	ASSERT_TRUE(result.completed);
	// Проверяем, что клиентский send() принял запрос целиком
	EXPECT_GT(result.sendReturn, 0u);
	// Проверяем, что принятый клиентом ответ совпал с эталоном пересылки
	EXPECT_TRUE(result.matched);
}

/**
 * @brief Тест проброса настроек пира к фасаду вышестоящего SOCKS5-прокси
 *
 * @details Проверяет, что публичные getOptions/setOptions/setOption/getTarget/
 *          getTargetPort и объектная перегрузка getTarget фасада сервера при
 *          работе через вышестоящий прокси обращаются к закреплённому за пиром
 *          клиенту вышестоящего прокси, а не к неактивному слоту прямого
 *          исходящего соединения. Целевая машина пира возвращается без подмены
 *          адресом вышестоящего прокси
 *
 */
TEST_F(HttpProxyUpstreamTest, RoutingViaSocks5){
	// Создаём интеграционное окружение туннеля через вышестоящий прокси SOCKS5
	UpstreamHarness harness(server::http_proxy_t::upstream_type_t::SOCKS5, true, false, false, true, this->pickPort(), this->pickPort(), this->pickPort());
	// Запускаем прогон обмена через цепочку прокси
	const result_t result = harness.execute(20000);
	// Проверяем, что прогон не прерван сторожевым таймаутом
	ASSERT_FALSE(result.timedOut) << "routing via socks5 upstream exchange timed out";
	// Проверяем, что туннель через цепочку установлен
	ASSERT_TRUE(result.connected);
	// Проверяем, что контроль проброса настроек выполнен
	ASSERT_TRUE(result.routingChecked);
	// Проверяем, что опции пира приняты вышестоящим фасадом
	EXPECT_TRUE(result.optionsApplied);
	// Проверяем, что отдельная опция пира принята вышестоящим фасадом
	EXPECT_TRUE(result.optionApplied);
	// Проверяем, что опции события вышестоящего фасада читаются
	EXPECT_NE(result.peerOptions, 0u);
	EXPECT_NE(result.peerOptions & event::options::TCP_NO_DELAY, 0u);
	// Проверяем, что возвращена целевая машина пира, а не адрес вышестоящего прокси
	EXPECT_EQ(result.peerTarget, "127.0.0.1");
	EXPECT_EQ(result.peerTargetPort, result.originPort);
	// Проверяем, что объектный адрес целевой машины пира извлечён
	EXPECT_TRUE(result.peerTargetObject);
}

/**
 * @brief Тест отказа недоступного вышестоящего звена
 *
 * @details Вышестоящий прокси цепочки поднят, но прокси настроен на порт,
 *          на котором никто не слушает: исходящее соединение через вышестоящий
 *          прокси не устанавливается. Сервер обязан выдать клиенту ответ
 *          502 Bad Gateway, а не оставить обмен виснуть до сторожевого таймаута
 *
 */
TEST_F(HttpProxyUpstreamTest, ForwardViaHttpUpstreamDown){
	// Подбираем заведомо свободный порт для недоступного вышестоящего звена
	const uint16_t downPort = pickTestPort(58900);
	// Создаём интеграционное окружение пересылки с недоступным вышестоящим звеном
	UpstreamHarness harness(server::http_proxy_t::upstream_type_t::HTTP, false, false, false, true, this->pickPort(), this->pickPort(), this->pickPort(), reply_t::LENGTH, downPort);
	// Запускаем прогон обмена через цепочку прокси
	const result_t result = harness.execute(20000);
	// Проверяем, что прогон не прерван сторожевым таймаутом
	ASSERT_FALSE(result.timedOut) << "upstream-down exchange timed out, received: " << result.received;
	// Проверяем, что соединение клиента с прокси установлено
	ASSERT_TRUE(result.connected);
	// Проверяем, что обмен завершён штатно
	ASSERT_TRUE(result.completed);
	// Проверяем, что клиент получил ответ о недоступности вышестоящего звена
	EXPECT_TRUE(result.matched);
	// Проверяем, что ответ начинается со статуса 502 Bad Gateway
	EXPECT_EQ(result.received.rfind("HTTP/1.1 502 Bad Gateway", 0), 0u);
}

/**
 * @brief Тест проброса настроек пира к фасаду вышестоящего HTTP-прокси
 *
 * @details Те же проверки, что и RoutingViaSocks5, но в режиме пересылки
 *          FORWARD: вышестоящий HTTP-прокси восстанавливает проводное
 *          представление ответа, а публичные методы обязаны работать с
 *          закреплённым за пиром клиентом вышестоящего прокси
 *
 */
TEST_F(HttpProxyUpstreamTest, RoutingViaHttp){
	// Создаём интеграционное окружение пересылки через вышестоящий HTTP-прокси
	UpstreamHarness harness(server::http_proxy_t::upstream_type_t::HTTP, false, false, false, true, this->pickPort(), this->pickPort(), this->pickPort());
	// Запускаем прогон обмена через цепочку прокси
	const result_t result = harness.execute(20000);
	// Проверяем, что прогон не прерван сторожевым таймаутом
	ASSERT_FALSE(result.timedOut) << "routing via http upstream exchange timed out";
	// Проверяем, что соединение клиента с прокси установлено
	ASSERT_TRUE(result.connected);
	// Проверяем, что обмен завершён штатно
	ASSERT_TRUE(result.completed);
	// Проверяем, что контроль проброса настроек выполнен
	ASSERT_TRUE(result.routingChecked);
	// Проверяем, что опции пира приняты вышестоящим фасадом
	EXPECT_TRUE(result.optionsApplied);
	// Проверяем, что отдельная опция пира принята вышестоящим фасадом
	EXPECT_TRUE(result.optionApplied);
	// Проверяем, что опции события вышестоящего фасада читаются
	EXPECT_NE(result.peerOptions, 0u);
	EXPECT_NE(result.peerOptions & event::options::TCP_NO_DELAY, 0u);
	// Проверяем, что возвращена целевая машина пира, а не адрес вышестоящего прокси
	EXPECT_EQ(result.peerTarget, "127.0.0.1");
	EXPECT_EQ(result.peerTargetPort, result.originPort);
	// Проверяем, что объектный адрес целевой машины пира извлечён
	EXPECT_TRUE(result.peerTargetObject);
}
/**
 * @brief Тест туннеля CONNECT через двухзвенную цепочку SOCKS5 → SOCKS5
 *
 * @details Клиент выдаёт CONNECT прокси, прокси поднимает трубу через первое
 *          звено SOCKS5 ко второму, ведёт переговоры со вторым звеном поверх
 *          этой трубы и получает эхо цели сквозь два туннеля подряд
 *
 */
TEST_F(HttpProxyUpstreamTest, TunnelViaSocks5Chain){
	// Создаём окружение двухзвенной цепочки SOCKS5 → SOCKS5
	UpstreamHarness harness(server::http_proxy_t::upstream_type_t::SOCKS5, true, false, false, true, this->pickPort(), this->pickPort(), this->pickPort(), reply_t::LENGTH, 0, false, server::http_proxy_t::upstream_type_t::SOCKS5, this->pickPort());
	// Запускаем прогон обмена через цепочку прокси
	const result_t result = harness.execute(20000);
	// Проверяем, что прогон не прерван сторожевым таймаутом
	ASSERT_FALSE(result.timedOut) << "tunnel via socks5 chain exchange timed out";
	// Проверяем, что туннель через цепочку установлен
	ASSERT_TRUE(result.connected);
	// Проверяем, что обмен завершён штатно
	ASSERT_TRUE(result.completed);
	// Проверяем, что принятое клиентом эхо туннеля побайтово совпало с запросом
	EXPECT_TRUE(result.matched);
}

/**
 * @brief Тест туннеля CONNECT через двухзвенную цепочку SOCKS5 → HTTP
 *
 * @details Клиент выдаёт CONNECT прокси, прокси поднимает трубу через первое
 *          звено SOCKS5 ко второму звену HTTP и запрашивает у него CONNECT
 *          к цели; переговоры второго звена ведутся поверх трубы первого
 *
 */
TEST_F(HttpProxyUpstreamTest, TunnelViaHttpChain){
	// Создаём окружение двухзвенной цепочки SOCKS5 → HTTP
	UpstreamHarness harness(server::http_proxy_t::upstream_type_t::SOCKS5, true, false, false, true, this->pickPort(), this->pickPort(), this->pickPort(), reply_t::LENGTH, 0, false, server::http_proxy_t::upstream_type_t::HTTP, this->pickPort());
	// Запускаем прогон обмена через цепочку прокси
	const result_t result = harness.execute(20000);
	// Проверяем, что прогон не прерван сторожевым таймаутом
	ASSERT_FALSE(result.timedOut) << "tunnel via http chain exchange timed out";
	// Проверяем, что туннель через цепочку установлен
	ASSERT_TRUE(result.connected);
	// Проверяем, что обмен завершён штатно
	ASSERT_TRUE(result.completed);
	// Проверяем, что принятое клиентом эхо туннеля побайтово совпало с запросом
	EXPECT_TRUE(result.matched);
}

/**
 * @brief Тест пересылки FORWARD через двухзвенную цепочку SOCKS5 → SOCKS5
 *
 * @details Запрос в absolute-form пересылается через две трубы SOCKS5 подряд;
 *          ответ целевого узла возвращается клиенту без искажений
 *
 */
TEST_F(HttpProxyUpstreamTest, ForwardViaSocks5Chain){
	// Создаём окружение пересылки через двухзвенную цепочку SOCKS5 → SOCKS5
	UpstreamHarness harness(server::http_proxy_t::upstream_type_t::SOCKS5, false, false, false, true, this->pickPort(), this->pickPort(), this->pickPort(), reply_t::LENGTH, 0, false, server::http_proxy_t::upstream_type_t::SOCKS5, this->pickPort());
	// Запускаем прогон обмена через цепочку прокси
	const result_t result = harness.execute(20000);
	// Проверяем, что прогон не прерван сторожевым таймаутом
	ASSERT_FALSE(result.timedOut) << "forward via socks5 chain exchange timed out";
	// Проверяем, что соединение клиента с прокси установлено
	ASSERT_TRUE(result.connected);
	// Проверяем, что обмен завершён штатно
	ASSERT_TRUE(result.completed);
	// Проверяем, что принятый ответ совпал с эталоном пересылки
	EXPECT_TRUE(result.matched);
}

/**
 * @brief Тест отказа первого звена двухзвенной цепочки
 *
 * @details Первое звено цепочки недоступно; прокси обязан выдать клиенту ответ
 *          о недоступности целевого узла, а клиент — откликнуться неудачей
 *          установки туннеля, а не зависнуть в ожидании ответа
 *
 */
TEST_F(HttpProxyUpstreamTest, ChainUpstreamDown){
	// Создаём окружение цепочки с заведомо недоступным первым звеном
	UpstreamHarness harness(server::http_proxy_t::upstream_type_t::SOCKS5, true, false, false, true, this->pickPort(), this->pickPort(), this->pickPort(), reply_t::LENGTH, this->pickPort(), false, server::http_proxy_t::upstream_type_t::SOCKS5, this->pickPort());
	// Запускаем прогон обмена через цепочку прокси
	const result_t result = harness.execute(20000);
	// Проверяем, что прогон не прерван сторожевым таймаутом
	ASSERT_FALSE(result.timedOut) << "chain with down upstream hung";
	// Проверяем, что соединение через цепочку не установлено
	EXPECT_FALSE(result.connected);
}

/**
 * @brief Тест отказа второго звена двухзвенной цепочки SOCKS5 → HTTP
 *
 * @details Первое звено SOCKS5 трубу к второму звену поднимает, но второе звено
 *          HTTP требует авторизацию, а учётные данные звена не заданы. Переговоры
 *          цепочки обязаны завершиться отказом, а клиент — откликнуться неудачей
 *          установки туннеля, а не зависнуть в ожидании ответа
 *
 */
TEST_F(HttpProxyUpstreamTest, ChainHopAuthRejected){
	// Создаём окружение цепочки SOCKS5 → HTTP с требованием авторизации на звеньях
	UpstreamHarness harness(server::http_proxy_t::upstream_type_t::SOCKS5, true, false, true, true, this->pickPort(), this->pickPort(), this->pickPort(), reply_t::LENGTH, 0, false, server::http_proxy_t::upstream_type_t::HTTP, this->pickPort());
	// Запускаем прогон обмена через цепочку прокси
	const result_t result = harness.execute(20000);
	// Проверяем, что прогон не прерван сторожевым таймаутом
	ASSERT_FALSE(result.timedOut) << "chain with rejected hop authorization hung";
	// Проверяем, что соединение через цепочку не установлено
	EXPECT_FALSE(result.connected);
}

/**
 * @brief Тест туннеля CONNECT через цепочку SOCKS5 → HTTP с авторизацией на звеньях
 *
 * @details Первое звено SOCKS5 и второе звено HTTP требуют пары имя/пароль;
 *          прокси предъявляет учётные данные каждому звену из настроек цепочки
 *          и получает эхо цели сквозь два туннеля подряд
 *
 */
TEST_F(HttpProxyUpstreamTest, TunnelViaHttpChainAuth){
	// Создаём окружение цепочки с авторизацией и верными данными обоих звеньев
	UpstreamHarness harness(server::http_proxy_t::upstream_type_t::SOCKS5, true, false, true, true, this->pickPort(), this->pickPort(), this->pickPort(), reply_t::LENGTH, 0, false, server::http_proxy_t::upstream_type_t::HTTP, this->pickPort(), true);
	// Запускаем прогон обмена через цепочку прокси
	const result_t result = harness.execute(20000);
	// Проверяем, что прогон не прерван сторожевым таймаутом
	ASSERT_FALSE(result.timedOut) << "tunnel via http chain with auth exchange timed out";
	// Проверяем, что туннель через цепочку установлен
	ASSERT_TRUE(result.connected);
	// Проверяем, что обмен завершён штатно
	ASSERT_TRUE(result.completed);
	// Проверяем, что принятое клиентом эхо туннеля побайтово совпало с запросом
	EXPECT_TRUE(result.matched);
}

/**
 * @brief Проверка отказов фасада сервера HTTP-прокси в upstream-наборе на недействительных вызовах
 *
 * @details Разрушение неизвестного события, прослушивание без события и
 *          повторная инициализация обязаны отказывать предсказуемо
 *
 */
TEST_F(HttpProxyUpstreamTest, ServerRefusalsOnUnknownEvents){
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

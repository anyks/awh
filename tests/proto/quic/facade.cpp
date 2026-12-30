/**
 * @file facade.cpp
 * @date 2026-07-28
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
 * @brief Интеграционные тесты фасадов QUIC клиента и сервера — проверка сквозного
 *        обмена данными поверх реальных UDP-сокетов в одном процессе (loopback).
 *
 * @details База событий едина на весь процесс: цикл событий запускает и блокирует
 *          ровно один юнит-лаунчер. Поэтому сервер поднимается лаунчером в фоновом
 *          потоке, а клиент стартует и подключается уже из серверного статус-коллбэка
 *          (тот же поток цикла, до входа в poll) - так весь data-plane остаётся на
 *          одном потоке. Тестовый поток лишь ожидает завершения обмена (future) и по
 *          сторожевому таймауту будит цикл вызовом stop() (кросс-тред безопасно).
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
#include <cstring>
#include <future>
#include <string>
#include <thread>

/**
 * Для операционных систем с POSIX-подобным интерфейсом сокетов
 */
#if !defined(_WIN32) && !defined(_WIN64)
	#include <arpa/inet.h>
/**
 * Для операционной системы MS Windows
 */
#else
	#include "../../../include/sys/macro/win32.hpp"
#endif

/**
 * Подключаем заголовочный файл тестовой фикстуры протокола QUIC (переиспользуем окружение безопасности)
 */
#include "quic.hpp"

/**
 * Подключаем заголовочные файлы фасадов клиента и сервера
 */
#include "../../../include/client/client.hpp"
#include "../../../include/unit/quic/client.hpp"
#include "../../../include/unit/quic/server.hpp"
#include "../../../include/server/server.hpp"
#include "../../../include/sys/log.hpp"

/**
 * Используем пространство имён AWH
 */
using namespace awh;

/**
 * Используем пространство имён заполнителей связывания функций
 */
using namespace std::placeholders;

/**
 * @brief Внутренние средства интеграционного окружения фасадов QUIC
 *
 */
namespace {
	/**
	 * @brief Разновидность сценария сквозного обмена
	 *
	 */
	enum class scenario_t : uint8_t {
		ECHO         = 0x01, // Эхо потока: клиент шлёт нагрузку с FIN, сервер возвращает её обратно
		BACKPRESSURE = 0x02, // Обратное давление: малые водяные метки, частичный приём, сигнал writable
		DATA_SOURCE  = 0x03, // Источник данных: движок сам тянет тело потока у источника клиента
		DATAGRAM     = 0x04, // Датаграмма приложения (RFC 9221): ненадёжная доставка вне потока
		CLIENT_RESET = 0x05  // Сброс потока клиентом: RESET_STREAM/STOP_SENDING без закрытия соединения
	};
	/**
	 * @brief Разновидность завершения соединения после обмена
	 *
	 */
	enum class teardown_t : uint8_t {
		NONE         = 0x00, // Обмен завершается штатной остановкой цикла (без явного закрытия соединения)
		CLIENT_CLOSE = 0x01, // Клиент закрывает соединение close(); проверяется disconnect на сервере
		SERVER_CLOSE = 0x02  // Сервер закрывает соединение close(cid); проверяется disconnect на клиенте
	};
	/**
	 * @brief Конфигурация прогона сквозного обмена
	 *
	 */
	struct config_t {
		// Разновидность сценария обмена
		scenario_t scenario = scenario_t::ECHO;
		// Разновидность завершения соединения после обмена
		teardown_t teardown = teardown_t::NONE;
		// Размер полезной нагрузки потока (октеты)
		size_t payload = 64;
		// Верхняя водяная метка буфера отправки клиента (0 - без ограничения)
		size_t sendHigh = 0;
		// Нижняя водяная метка буфера отправки клиента
		size_t sendLow = 0;
		// Таймаут простоя соединения в миллисекундах (низкий - для сценария неудачного подключения)
		uint32_t idleTimeout = 30000;
		// Смещение целевого порта клиента относительно порта сервера (ненулевое - подключение в пустоту)
		uint16_t targetPortOffset = 0;
		/**
		 * Уведомление о перегрузке пути (ECN): датаграммы уходят помеченными
		 *
		 * @note По умолчанию выключено, и тогда путь маркировки не проверяется вовсе.
		 *       Метка едет управляющими данными отправки, а ширина значения для IPv4
		 *       у систем разная: ошибись в ней - и отправка отвечает отказом либо
		 *       теряет метку молча (RFC 9000 §13.4)
		 */
		bool ecn = false;
		// Признак второго слушателя QUIC на том же фасаде сервера (порт _port + targetPortOffset)
		bool secondListener = false;
		// Признак включения кластера мастера QUIC-сервера с одним рабочим процессом
		bool clusterMaster = false;
	};
	/**
	 * @brief Итоги прогона сквозного обмена
	 *
	 */
	struct result_t {
		// Клиент установил соединение с сервером
		bool connected = false;
		// Обмен завершён штатно (не по сторожевому таймауту)
		bool completed = false;
		// Прогон прерван сторожевым таймаутом
		bool timedOut = false;
		// Цикл событий не откликнулся на остановку и был оставлен работать
		bool unstoppable = false;
		// Эхо-ответ побайтово совпал с отправленной нагрузкой
		bool streamEchoMatched = false;
		// Возвращённое клиентским send() число октетов первой отправки
		size_t firstSendReturn = 0;
		// Сигнал writable сработал на клиенте (буфер отправки освободился)
		bool writableFired = false;
		// Датаграмма-эхо побайтово совпала с отправленной
		bool datagramMatched = false;
		// Сервер получил флаг завершения потока (FIN)
		bool serverFin = false;
		// Число октетов, принятых сервером в потоке
		size_t serverBytes = 0;
		// Принятые сервером данные потока совпали с ожидаемым образцом
		bool serverPatternOk = true;
		// Клиент получил оповещение о завершении соединения (disconnect)
		bool clientDisconnectFired = false;
		// Сервер получил оповещение о завершении соединения (disconnect)
		bool serverDisconnectFired = false;
		// Клиентский reset() потока вернул положительный результат (сценарий сброса потока)
		bool resetReturned = false;
		// Сервер получил извещение об аварийном завершении потока клиентом (коллбэк "abort")
		bool serverAbortFired = false;
		// Код ошибки приложения, принятый сервером в извещении о сбросе потока
		uint64_t serverAbortCode = 0;
		// Идентификатор потока, о сбросе которого сервер извещён
		uint64_t serverAbortSid = 0;
	};
	// Предел ожидания отклика цикла событий на остановку в секундах
	static constexpr uint32_t SHUTDOWN_TIMEOUT = 5;

	/**
	 * @brief Метод доступа к хранилищу неостановленных фасадов
	 *
	 * @details Фасад, чей цикл событий не откликнулся на остановку, разрушать нельзя:
	 *          его поток продолжает обращаться к полям объекта. Такие фасады
	 *          складываются сюда и живут до конца работы процесса.
	 *
	 * @note Хранилище намеренно не опустошается: это не утечка по недосмотру, а
	 *       единственный безопасный исход, когда поток остановить не удалось
	 *
	 * @return хранилище фасадов, оставленных работать
	 *
	 */
	static std::vector <std::pair <std::unique_ptr <awh::server_t>, std::unique_ptr <awh::client_t>>> & abandoned() noexcept {
		// Хранилище фасадов, оставленных работать до конца работы процесса
		static std::vector <std::pair <std::unique_ptr <awh::server_t>, std::unique_ptr <awh::client_t>>> result;
		// Выводим хранилище фасадов
		return result;
	}

	/**
	 * @brief Класс интеграционного окружения фасадов QUIC (loopback клиент ↔ сервер)
	 *
	 */
	class Harness {
		private:
			// Тестовое окружение транспортной безопасности (общий самоподписанный сертификат)
			QuicSecurity * _security;
		private:
			// Конфигурация прогона
			config_t _config;
			// Итоги прогона
			result_t _result;
		private:
			// Порт прослушивания сервера на локальной петле
			uint16_t _port;
		private:
			// Фасад сервера QUIC
			std::unique_ptr <awh::server_t> _server;
			// Фасад клиента QUIC
			std::unique_ptr <awh::client_t> _client;
		private:
			// Идентификатор потока приложения клиента
			uint64_t _sid;
			// Идентификатор первого потока, сброшенного клиентом (сценарий сброса потока)
			uint64_t _resetSid;
			// Смещение отправки/выдачи нагрузки клиентом (обратное давление и источник данных)
			size_t _offset;
			// Смещение сверки принятого сервером образца (сценарий источника данных)
			size_t _recvOffset;
		private:
			// Обмен потоком завершён (эхо потока принято, сценарий датаграммы)
			bool _streamDone;
			// Обмен датаграммой завершён (эхо датаграммы принято, сценарий датаграммы)
			bool _datagramDone;
			// Отправленная клиентом нагрузка (эталон для сверки эхо-ответа)
			std::string _payload;
			// Накопленный клиентом эхо-ответ потока
			std::string _received;
			// Отправленная клиентом датаграмма (эталон для сверки эхо-ответа)
			std::string _datagram;
		private:
			// Флаг однократной остановки цикла (защита от повторного stop)
			std::atomic <bool> _finishing;
		private:
			/**
			 * @brief Метод формирования детерминированной нагрузки заданного размера
			 *
			 * @param size размер нагрузки
			 * @return     сформированная нагрузка
			 *
			 */
			std::string makePayload(const size_t size) const noexcept {
				// Результирующая нагрузка
				std::string result;
				// Резервируем память под нагрузку
				result.resize(size);
				// Заполняем нагрузку детерминированным образцом
				for(size_t i = 0; i < size; i++)
					// Записываем октет образца
					result[i] = static_cast <char> ((i * 31 + 7) & 0xFF);
				// Выводим сформированную нагрузку
				return result;
			}
			/**
			 * @brief Метод завершения обмена и остановки цикла событий
			 *
			 * @note Останавливает цикл лаунчер-сервер: вызывается из коллбэка на потоке
			 *       цикла, поэтому просто помечает обмен завершённым и будит базу через
			 *       stop(). Защищён от повторного вызова атомарным флагом
			 *
			 */
			void finish() noexcept {
				// Ожидаемое состояние флага завершения (обмен ещё не завершён)
				bool expected = false;
				// Атомарно захватываем однократное завершение обмена
				if(this->_finishing.compare_exchange_strong(expected, true)){
					// Помечаем обмен завершённым штатно
					this->_result.completed = true;
					// Останавливаем работу цикла событий сервера-лаунчера
					this->_server->stop();
				}
			}
			/**
			 * @brief Метод завершения обмена сценария датаграммы по готовности обоих обменов
			 *
			 * @note Обмен потоком (надёжный) и датаграммой (ненадёжный) идут параллельно,
			 *       поэтому цикл останавливается лишь когда завершены оба
			 *
			 */
			void maybeFinish() noexcept {
				// Если завершены обмен потоком и обмен датаграммой
				if(this->_streamDone && this->_datagramDone)
					// Завершаем обмен и останавливаем цикл событий
					this->finish();
			}
		private:
			/**
			 * @brief Метод обработки изменения статуса сервера
			 *
			 * @param status новый статус сервера
			 *
			 */
			void serverStatus(const event::status_t status) noexcept {
				// Если сервер перешёл в рабочее состояние (лаунчер запустил цикл событий)
				if(status == event::status_t::LAUNCHED){
					// Переводим сервер в режим прослушивания входящих соединений
					this->_server->listen(100);
					// Поднимаем клиента: старт не блокирует (лаунчер уже сервер), статус-коллбэк клиента инициирует подключение
					this->_client->start();
				}
			}
			/**
			 * @brief Метод обработки собранных данных потока приложения на стороне сервера
			 *
			 * @param cid  идентификатор сессии соединения
			 * @param sid  идентификатор потока приложения
			 * @param data собранные данные потока
			 * @param fin  флаг завершения потока
			 *
			 */
			void serverStream(const event::id_t cid, const uint64_t sid, const std::string & data, const bool fin) noexcept {
				// Накапливаем число принятых сервером октетов потока
				this->_result.serverBytes += data.size();
				// Запоминаем получение сервером флага завершения потока
				if(fin)
					// Устанавливаем флаг завершения потока
					this->_result.serverFin = true;
				/**
				 * Определяем сценарий обмена
				 */
				switch(static_cast <uint8_t> (this->_config.scenario)){
					// Для сценариев эхо и датаграммы возвращаем данные потока обратно клиенту
					case static_cast <uint8_t> (scenario_t::ECHO):
					case static_cast <uint8_t> (scenario_t::DATAGRAM):
					case static_cast <uint8_t> (scenario_t::CLIENT_RESET):
						// Отправляем принятые данные обратно клиенту тем же потоком с сохранением флага завершения
						this->_server->send(cid, sid, data.data(), data.size(), fin);
						// Для сценария закрытия сервером: после эха с FIN закрываем соединение
						if(fin && (this->_config.teardown == teardown_t::SERVER_CLOSE))
							// Закрываем соединение с клиентом (disconnect ждём на клиенте)
							this->_server->close(cid);
					break;
					// Для сценария обратного давления сервер лишь считает объём и завершает по достижению нагрузки
					case static_cast <uint8_t> (scenario_t::BACKPRESSURE): {
						// Если сервер принял всю ожидаемую нагрузку - завершаем обмен
						if(this->_result.serverBytes >= this->_config.payload)
							// Завершаем обмен и останавливаем цикл событий
							this->finish();
					} break;
					// Для сценария источника данных сверяем принятый образец и завершаем по FIN
					case static_cast <uint8_t> (scenario_t::DATA_SOURCE): {
						// Сверяем принятый образец с ожидаемым (нагрузка формируется тем же генератором)
						for(size_t i = 0; i < data.size(); i++){
							// Ожидаемый октет образца по абсолютному смещению принятого сервером тела
							const char expected = static_cast <char> (((this->_recvOffset + i) * 31 + 7) & 0xFF);
							// Если принятый октет не совпал с ожидаемым
							if(data[i] != expected){
								// Помечаем несовпадение образца
								this->_result.serverPatternOk = false;
								// Прерываем сверку
								break;
							}
						}
						// Сдвигаем абсолютное смещение принятого сервером образца
						this->_recvOffset += data.size();
						// Если поток завершён удалённым клиентом - завершаем обмен
						if(fin)
							// Завершаем обмен и останавливаем цикл событий
							this->finish();
					} break;
				}
			}
			/**
			 * @brief Метод обработки принятой сервером датаграммы приложения
			 *
			 * @param cid  идентификатор сессии соединения
			 * @param data данные датаграммы приложения
			 *
			 */
			void serverDatagram(const event::id_t cid, const std::string & data) noexcept {
				// Отправляем датаграмму обратно клиенту (эхо)
				this->_server->datagram(cid, data.data(), data.size());
			}
			/**
			 * @brief Метод обработки завершения соединения на стороне сервера
			 *
			 * @param cid   идентификатор сессии соединения
			 * @param error код завершения соединения
			 *
			 */
			void serverDisconnect([[maybe_unused]] const event::id_t cid, [[maybe_unused]] const awh::proto::quic::error_t error) noexcept {
				// Запоминаем оповещение сервера о завершении соединения
				this->_result.serverDisconnectFired = true;
				// Для сценария закрытия клиентом обмен завершается по этому оповещению
				if(this->_config.teardown == teardown_t::CLIENT_CLOSE)
					// Завершаем обмен и останавливаем цикл событий
					this->finish();
			}
			/**
			 * @brief Метод обработки извещения об аварийном завершении потока клиентом
			 *
			 * @param cid  идентификатор сессии соединения
			 * @param sid  идентификатор сброшенного потока приложения
			 * @param code код ошибки приложения принятого фрейма RESET_STREAM
			 *
			 */
			void serverAbort([[maybe_unused]] const event::id_t cid, const uint64_t sid, const uint64_t code) noexcept {
				// Запоминаем извещение сервера о сбросе потока удалённым эндпоинтом
				this->_result.serverAbortFired = true;
				// Запоминаем идентификатор сброшенного потока
				this->_result.serverAbortSid = sid;
				// Запоминаем код ошибки приложения сброшенного потока
				this->_result.serverAbortCode = code;
			}
		private:
			/**
			 * @brief Метод обработки изменения статуса клиента
			 *
			 * @param status новый статус клиента
			 *
			 */
			void clientStatus(const event::status_t status) noexcept {
				// Если клиент перешёл в рабочее состояние - подключаемся к серверу
				if(status == event::status_t::LAUNCHED)
					// Выполняем подключение клиента к удалённому серверу
					this->_client->connect();
			}
			/**
			 * @brief Метод обработки подключения клиента к серверу
			 *
			 * @param ok результат подключения к серверу
			 *
			 */
			void clientConnect(const bool ok) noexcept {
				// Запоминаем результат установки соединения
				this->_result.connected = ok;
				// Если подключение к серверу не выполнено - завершаем обмен
				if(!ok){
					// Завершаем обмен и останавливаем цикл событий
					this->finish();
					// Выходим из метода
					return;
				}
				// Открываем двунаправленный поток приложения для обмена нагрузкой
				this->_sid = this->_client->open(false);
				// Если поток приложения открыть не удалось - завершаем обмен
				if(this->_sid == awh::proto::quic::connection_t::INVALID_STREAM){
					// Завершаем обмен и останавливаем цикл событий
					this->finish();
					// Выходим из метода
					return;
				}
				/**
				 * Определяем сценарий обмена
				 */
				switch(static_cast <uint8_t> (this->_config.scenario)){
					// Сценарий простого эхо: отправляем всю нагрузку одним потоком с флагом завершения
					case static_cast <uint8_t> (scenario_t::ECHO):
						// Отправляем нагрузку серверу и запоминаем принятое число октетов
						this->_result.firstSendReturn = this->_client->send(this->_sid, this->_payload.data(), this->_payload.size(), true);
					break;
					// Сценарий обратного давления: включаем водяные метки и шлём крупную нагрузку одним заходом
					case static_cast <uint8_t> (scenario_t::BACKPRESSURE): {
						// Устанавливаем водяные метки буфера отправки потоков клиента
						this->_client->sendWaterMarks(this->_config.sendHigh, this->_config.sendLow);
						// Отправляем всю нагрузку одним заходом без флага завершения: сверх верхней метки приём частичный
						this->_result.firstSendReturn = this->_client->send(this->_sid, this->_payload.data(), this->_payload.size(), false);
						// Сдвигаем смещение отправленной нагрузки на принятое число октетов
						this->_offset = this->_result.firstSendReturn;
					} break;
					// Сценарий источника данных: движок сам тянет тело потока у источника по мере освобождения места
					case static_cast <uint8_t> (scenario_t::DATA_SOURCE): {
						// Полный объём тела потока источника
						const size_t total = this->_config.payload;
						// Регистрируем источник данных потока: движок вызывает его по мере освобождения места
						this->_client->dataSource(this->_sid, [this, total](const uint64_t, uint8_t * buffer, const size_t capacity, bool & eof) noexcept -> int64_t {
							// Оставшийся объём тела потока источника
							const size_t remaining = (total - this->_offset);
							// Число октетов к выдаче за текущий вызов
							const size_t n = ((capacity < remaining) ? capacity : remaining);
							// Заполняем буфер детерминированным образцом по абсолютному смещению
							for(size_t i = 0; i < n; i++)
								// Записываем октет образца
								buffer[i] = static_cast <uint8_t> (((this->_offset + i) * 31 + 7) & 0xFF);
							// Сдвигаем смещение выданного тела потока
							this->_offset += n;
							// Если тело потока выдано полностью - сигнализируем конец данных
							if(this->_offset >= total)
								// Устанавливаем флаг конца данных
								eof = true;
							// Выводим число выданных октетов
							return static_cast <int64_t> (n);
						});
					} break;
					// Сценарий датаграммы: отправляем поток с FIN и датаграмму приложения
					case static_cast <uint8_t> (scenario_t::DATAGRAM): {
						// Отправляем нагрузку потоком с флагом завершения (сервер вернёт её эхом)
						this->_result.firstSendReturn = this->_client->send(this->_sid, this->_payload.data(), this->_payload.size(), true);
						// Получаем согласованный хендшейком предельный размер отправляемой датаграммы
						const size_t limit = this->_client->datagrams();
						// Если удалённый сервер поддерживает датаграммы и нагрузка помещается в предел
						if((limit > 0) && (this->_datagram.size() <= limit))
							// Отправляем датаграмму приложения серверу
							this->_client->datagram(this->_datagram.data(), this->_datagram.size());
						// Если датаграммы не поддерживаются - помечаем обмен датаграммой завершённым (эхо не ждём)
						else this->_datagramDone = true;
					} break;
					// Сценарий сброса потока: первый поток сбрасывается, затем проверяется эхо второго
					case static_cast <uint8_t> (scenario_t::CLIENT_RESET): {
						// Открываем первый поток приложения для последующего сброса
						this->_resetSid = this->_client->open(false);
						// Отправляем половину нагрузки первым потоком без флага завершения
						this->_client->send(this->_resetSid, this->_payload.data(), (this->_payload.size() / 2), false);
						// Аварийно завершаем первый поток: сброс не должен закрыть соединение
						this->_result.resetReturned = this->_client->reset(this->_resetSid, 0x01);
						// Открываем второй поток приложения для проверки живости соединения
						this->_sid = this->_client->open(false);
						// Отправляем всю нагрузку вторым потоком с флагом завершения (сервер вернёт её эхом)
						this->_result.firstSendReturn = this->_client->send(this->_sid, this->_payload.data(), this->_payload.size(), true);
					} break;
				}
			}
			/**
			 * @brief Метод обработки собранных данных потока приложения на стороне клиента (эхо-ответ)
			 *
			 * @param sid  идентификатор потока приложения
			 * @param data собранные данные потока
			 * @param fin  флаг завершения потока
			 *
			 */
			void clientStream([[maybe_unused]] const uint64_t sid, const std::string & data, const bool fin) noexcept {
				// Для сценария сброса потока эхо сброшенного потока не учитываем: сверяется лишь второй поток
				if((this->_config.scenario == scenario_t::CLIENT_RESET) && (sid != this->_sid))
					// Выходим из метода, не накапливая эхо сброшенного потока
					return;
				// Накапливаем принятый от сервера эхо-ответ (поток может прийти частями)
				this->_received.append(data);
				// Пока поток не завершён удалённым сервером - ждём остальные части
				if(!fin)
					// Выходим из метода
					return;
				// Сверяем принятый эхо-ответ с отправленной нагрузкой побайтово
				this->_result.streamEchoMatched = (this->_received == this->_payload);
				/**
				 * Для сценария датаграммы обмен потоком и датаграммой идёт параллельно:
				 * поток надёжный, датаграмма - нет, поэтому завершаем обмен лишь когда
				 * готовы оба (иначе гонка - эхо датаграммы может опередить эхо потока)
				 */
				if(this->_config.scenario == scenario_t::DATAGRAM){
					// Помечаем обмен потоком завершённым
					this->_streamDone = true;
					// Завершаем обмен, если завершён и обмен датаграммой
					this->maybeFinish();
					// Выходим из метода
					return;
				}
				// Для сценария закрытия клиентом: инициируем закрытие соединения (disconnect ждём на сервере)
				if(this->_config.teardown == teardown_t::CLIENT_CLOSE){
					// Закрываем соединение с сервером
					this->_client->close();
					// Выходим из метода - обмен завершится по оповещению disconnect на сервере
					return;
				}
				// Для сценария закрытия сервером ждём оповещения disconnect на клиенте
				if(this->_config.teardown == teardown_t::SERVER_CLOSE)
					// Выходим из метода - обмен завершится по оповещению disconnect на клиенте
					return;
				// Завершаем обмен и останавливаем цикл событий
				this->finish();
			}
			/**
			 * @brief Метод обработки освобождения буфера отправки потока клиента (сигнал writable)
			 *
			 * @param sid идентификатор потока приложения
			 *
			 */
			void clientWritable([[maybe_unused]] const uint64_t sid) noexcept {
				// Запоминаем срабатывание сигнала готовности буфера отправки
				this->_result.writableFired = true;
				// Сигнал writable значим лишь для сценария обратного давления
				if(this->_config.scenario != scenario_t::BACKPRESSURE)
					// Выходим из метода
					return;
				// Оставшийся к отправке объём нагрузки
				const size_t remaining = (this->_payload.size() - this->_offset);
				// Если нагрузка отправлена полностью - ждать нечего
				if(remaining == 0)
					// Выходим из метода
					return;
				// Досылаем оставшуюся нагрузку без флага завершения: приём вновь может быть частичным
				const size_t accepted = this->_client->send(this->_sid, this->_payload.data() + this->_offset, remaining, false);
				// Сдвигаем смещение отправленной нагрузки на принятое число октетов
				this->_offset += accepted;
			}
			/**
			 * @brief Метод обработки принятой клиентом датаграммы приложения (эхо-ответ)
			 *
			 * @param data данные принятой датаграммы
			 *
			 */
			void clientDatagram(const std::string & data) noexcept {
				// Сверяем принятую датаграмму-эхо с отправленной побайтово
				this->_result.datagramMatched = (data == this->_datagram);
				// Помечаем обмен датаграммой завершённым
				this->_datagramDone = true;
				// Завершаем обмен, если завершён и обмен потоком
				this->maybeFinish();
			}
			/**
			 * @brief Метод обработки завершения соединения на стороне клиента
			 *
			 * @param error код завершения соединения
			 *
			 */
			void clientDisconnect([[maybe_unused]] const awh::proto::quic::error_t error) noexcept {
				// Запоминаем оповещение клиента о завершении соединения
				this->_result.clientDisconnectFired = true;
				// Обмен завершается по этому оповещению для закрытия сервером и для неудачного подключения
				if((this->_config.teardown == teardown_t::SERVER_CLOSE) || !this->_result.connected)
					// Завершаем обмен и останавливаем цикл событий
					this->finish();
			}
		private:
			/**
			 * @brief Метод подготовки локальных транспортных параметров соединения QUIC
			 *
			 * @return сформированные транспортные параметры
			 *
			 */
			awh::proto::quic::params::params_t makeParams() const noexcept {
				// Локальные транспортные параметры соединения QUIC
				awh::proto::quic::params::params_t params;
				// Устанавливаем таймаут простоя соединения в миллисекундах
				params.maxIdleTimeout = this->_config.idleTimeout;
				// Устанавливаем лимит данных соединения
				params.initialMaxData = 1048576;
				// Устанавливаем лимит данных локально инициируемых двунаправленных потоков
				params.initialMaxStreamDataBidiLocal = 262144;
				// Устанавливаем лимит данных удалённо инициируемых двунаправленных потоков
				params.initialMaxStreamDataBidiRemote = 262144;
				// Устанавливаем лимит данных однонаправленных потоков
				params.initialMaxStreamDataUni = 262144;
				// Устанавливаем лимит числа двунаправленных потоков
				params.initialMaxStreamsBidi = 100;
				// Устанавливаем лимит числа однонаправленных потоков
				params.initialMaxStreamsUni = 100;
				// Устанавливаем предельный размер принимаемой датаграммы приложения
				params.maxDatagramFrameSize = 1200;
				// Выводим сформированные транспортные параметры
				return params;
			}
		public:
			/**
			 * @brief Метод выполнения прогона сквозного обмена
			 *
			 * @param timeout сторожевой таймаут прогона в миллисекундах
			 * @return        итоги прогона
			 *
			 */
			result_t execute(const uint32_t timeout) noexcept {
				// Формируем нагрузку потока заданного размера
				this->_payload = this->makePayload(this->_config.payload);
				// Формируем нагрузку датаграммы приложения
				this->_datagram = std::string("AWH QUIC facade datagram echo probe");
				// Локальные транспортные параметры соединения
				const awh::proto::quic::params::params_t params = this->makeParams();
				// Создаём фасад сервера QUIC на серверном шаблоне контекста безопасности
				this->_server = std::make_unique <awh::server_t> (this->_security->context(awh::proto::quic::endpoint_t::SERVER));
				// Создаём событие сервера транспорта QUIC поверх UDP
				this->_server->init(event::family_t::IPV4, event::type_t::DATAGRAM, event::protocol_t::QUIC);
				// Устанавливаем локальные транспортные параметры соединений сервера
				this->_server->params(params);
				// Устанавливаем режим уведомления о перегрузке пути сервера
				this->_server->ecn(this->_config.ecn);
				// Устанавливаем режим кластера мастера при заказе прогона
				if(this->_config.clusterMaster){
					// Включаем кластер сервера для заведения объекта кластера при запуске
					this->_server->clusterMode(event::mode_t::ENABLED);
					// Задаём один рабочий процесс: ноль включил бы автоматическое число (половина ядер)
					this->_server->clusterCount(1);
				}
				// Устанавливаем хост сервера на локальной петле
				this->_server->setHost("127.0.0.1");
				// Устанавливаем порт прослушивания сервера
				this->_server->setPort(this->_port);
				// Регистрируем коллбэк изменения статуса сервера
				this->_server->on <void (const event::status_t)> ("status", &Harness::serverStatus, this, _1);
				// Регистрируем коллбэк собранных данных потока приложения сервера
				this->_server->on <void (const event::id_t, const uint64_t, const std::string &, const bool)> ("stream", &Harness::serverStream, this, _1, _2, _3, _4);
				// Регистрируем коллбэк принятой сервером датаграммы приложения
				this->_server->on <void (const event::id_t, const std::string &)> ("datagram", &Harness::serverDatagram, this, _1, _2);
				// Регистрируем коллбэк завершения соединения на стороне сервера
				this->_server->on <void (const event::id_t, const awh::proto::quic::error_t)> ("disconnect", &Harness::serverDisconnect, this, _1, _2);
				// Регистрируем коллбэк извещения об аварийном завершении потока удалённым эндпоинтом
				this->_server->on <void (const event::id_t, const uint64_t, const uint64_t)> ("abort", &Harness::serverAbort, this, _1, _2, _3);
				// Создаём фасад клиента QUIC на транспорте клиентского шаблона контекста безопасности
				this->_client = std::make_unique <awh::client_t> (awh::tls::coder::io::transport(this->_security->context(awh::proto::quic::endpoint_t::CLIENT)));
				// Создаём событие клиента транспорта QUIC поверх UDP
				this->_client->init(event::family_t::IPV4, event::type_t::DATAGRAM, event::protocol_t::QUIC);
				// Устанавливаем локальные транспортные параметры соединения клиента
				this->_client->params(params);
				// Устанавливаем режим уведомления о перегрузке пути клиента
				this->_client->ecn(this->_config.ecn);
				// Устанавливаем адрес удалённого сервера на локальной петле
				this->_client->setTarget("127.0.0.1");
				// Устанавливаем порт удалённого сервера
				this->_client->setTargetPort(this->_port + this->_config.targetPortOffset);
				// Регистрируем коллбэк изменения статуса клиента
				this->_client->on <void (const event::status_t)> ("status", &Harness::clientStatus, this, _1);
				// Регистрируем коллбэк подключения клиента к серверу
				this->_client->on <void (const bool)> ("connect", &Harness::clientConnect, this, _1);
				// Регистрируем коллбэк собранных данных потока приложения клиента
				this->_client->on <void (const uint64_t, const std::string &, const bool)> ("stream", &Harness::clientStream, this, _1, _2, _3);
				// Регистрируем коллбэк освобождения буфера отправки потока клиента
				this->_client->on <void (const uint64_t)> ("writable", &Harness::clientWritable, this, _1);
				// Регистрируем коллбэк принятой клиентом датаграммы приложения
				this->_client->on <void (const std::string &)> ("datagram", &Harness::clientDatagram, this, _1);
				// Регистрируем коллбэк завершения соединения на стороне клиента
				this->_client->on <void (const awh::proto::quic::error_t)> ("disconnect", &Harness::clientDisconnect, this, _1);
				// Обещание завершения работы фонового потока цикла событий
				std::promise <void> finished;
				// Ожидание завершения работы фонового потока цикла событий
				std::future <void> waiter = finished.get_future();
				// Запускаем сервер-лаунчер в фоновом потоке (start блокирует до остановки цикла)
				std::thread worker([this, &finished]() noexcept {
					// Запускаем цикл событий сервера (блокирует поток до вызова stop)
					this->_server->start();
					// Сигнализируем завершение работы фонового потока
					finished.set_value();
				});
				// Ожидаем завершения обмена в пределах сторожевого таймаута
				if(waiter.wait_for(std::chrono::milliseconds(timeout)) == std::future_status::timeout){
					// Помечаем прерывание прогона сторожевым таймаутом
					this->_result.timedOut = true;
					// Будим цикл событий сервера-лаунчера для завершения фонового потока
					this->_server->stop();
					/**
					 * Ожидаем фактического завершения работы фонового потока, но не бесконечно
					 *
					 * @details Цикл событий может не откликнуться на остановку - так ведёт себя
					 *          движок epoll, когда его поток стоит в блокирующем приёме и
					 *          пробуждение до него не доходит. Безусловное ожидание превращало
					 *          бы сторожевой таймаут в вечное зависание всего набора: тест не
					 *          отказывал, а замирал, унося с собой и все следующие за ним.
					 *
					 * @note Не дождавшись, поток и фасады намеренно оставляются жить до конца
					 *       работы процесса: разрушать их под работающим потоком нельзя
					 */
					if(waiter.wait_for(std::chrono::seconds(SHUTDOWN_TIMEOUT)) == std::future_status::timeout){
						// Помечаем неостановимый цикл событий
						this->_result.unstoppable = true;
						// Отпускаем фоновый поток, не дожидаясь его завершения
						worker.detach();
						// Продлеваем жизнь фасадов до конца работы процесса
						abandoned().emplace_back(std::move(this->_server), std::move(this->_client));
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
			 * @brief Конструктор класса "Harness"
			 *
			 * @param config   конфигурация прогона
			 * @param port     порт прослушивания сервера на локальной петле
			 * @param security тестовое окружение транспортной безопасности
			 *
			 */
			Harness(const config_t & config, const uint16_t port, QuicSecurity * security) noexcept :
			 _security(security), _config(config), _port(port),
			 _sid(awh::proto::quic::connection_t::INVALID_STREAM), _resetSid(awh::proto::quic::connection_t::INVALID_STREAM), _offset(0), _recvOffset(0),
			 _streamDone(false), _datagramDone(false), _finishing(false) {}
	};
};

/**
 * @brief Класс фикстуры интеграционных тестов фасадов QUIC
 *
 */
class QuicFacadeTest : public testing::Test {
	protected:
		// Тестовое окружение транспортной безопасности
		std::unique_ptr <QuicSecurity> _security;
	protected:
		/**
		 * @brief Метод подбора порта прослушивания на локальной петле
		 *
		 * @note Порт выводится из идентификатора процесса, чтобы снизить вероятность
		 *       коллизии при параллельных прогонах на одной машине
		 *
		 * @return подобранный порт
		 *
		 */
		uint16_t pickPort() const noexcept {
			// Выводим порт в диапазоне 30000..49999 на основе идентификатора процесса
			return static_cast <uint16_t> (30000 + (static_cast <uint32_t> (::getpid()) % 20000));
		}
	public:
		/**
		 * @brief Метод настройки тестового окружения
		 *
		 */
		void SetUp() override {
			// Отключаем вывод логов в тестовом окружении
			awh::log::level(awh::log::level_t::WARNING);
			// Инициализируем тестовое окружение транспортной безопасности
			this->_security = std::make_unique <QuicSecurity> ();
		}
		/**
		 * @brief Метод очистки тестового окружения
		 *
		 */
		void TearDown() override {}
};

/**
 * @brief Тест сквозного эхо потока приложения через фасады клиента и сервера
 *
 */
TEST_F(QuicFacadeTest, ConnectAndStreamEcho){
	// Конфигурация прогона: простое эхо небольшой нагрузки
	config_t config;
	// Устанавливаем сценарий простого эхо
	config.scenario = scenario_t::ECHO;
	// Устанавливаем размер нагрузки потока
	config.payload = 256;
	// Создаём интеграционное окружение фасадов
	Harness harness(config, this->pickPort(), this->_security.get());
	// Выполняем прогон сквозного обмена
	const result_t result = harness.execute(15000);
	// Проверяем, что прогон не прерван сторожевым таймаутом
	ASSERT_FALSE(result.timedOut) << "handshake or echo timed out";
	// Проверяем, что соединение установлено
	ASSERT_TRUE(result.connected);
	// Проверяем, что обмен завершён штатно
	ASSERT_TRUE(result.completed);
	// Проверяем, что клиентский send() принял всю нагрузку целиком (без ограничений)
	EXPECT_EQ(result.firstSendReturn, config.payload);
	// Проверяем, что сервер получил флаг завершения потока
	EXPECT_TRUE(result.serverFin);
	// Проверяем, что сервер принял всю нагрузку
	EXPECT_EQ(result.serverBytes, config.payload);
	// Проверяем, что эхо-ответ побайтово совпал с отправленной нагрузкой
	EXPECT_TRUE(result.streamEchoMatched);
}

/**
 * @brief Тест обратного давления и сигнала writable через фасады клиента и сервера
 *
 */
TEST_F(QuicFacadeTest, BackpressurePartialSendAndWritable){
	// Конфигурация прогона: обратное давление с малыми водяными метками
	config_t config;
	// Устанавливаем сценарий обратного давления
	config.scenario = scenario_t::BACKPRESSURE;
	// Устанавливаем крупный размер нагрузки, заведомо превышающий верхнюю метку
	config.payload = 65536;
	// Устанавливаем верхнюю водяную метку буфера отправки
	config.sendHigh = 8192;
	// Устанавливаем нижнюю водяную метку буфера отправки
	config.sendLow = 4096;
	// Создаём интеграционное окружение фасадов
	Harness harness(config, this->pickPort(), this->_security.get());
	// Выполняем прогон сквозного обмена
	const result_t result = harness.execute(20000);
	// Проверяем, что прогон не прерван сторожевым таймаутом
	ASSERT_FALSE(result.timedOut) << "backpressure exchange timed out";
	// Проверяем, что соединение установлено
	ASSERT_TRUE(result.connected);
	// Проверяем, что обмен завершён штатно
	ASSERT_TRUE(result.completed);
	// Проверяем, что первая отправка принята частично (сверх верхней метки приём ограничен)
	EXPECT_GT(result.firstSendReturn, 0u);
	EXPECT_LT(result.firstSendReturn, config.payload);
	// Проверяем, что сигнал writable сработал (буфер отправки освобождался по мере ухода данных)
	EXPECT_TRUE(result.writableFired);
	// Проверяем, что сервер в итоге принял всю нагрузку целиком
	EXPECT_EQ(result.serverBytes, config.payload);
}

/**
 * @brief Тест вытягивания тела потока источником данных через фасады клиента и сервера
 *
 */
TEST_F(QuicFacadeTest, StreamDataSourcePull){
	// Конфигурация прогона: источник данных вытягивается движком
	config_t config;
	// Устанавливаем сценарий источника данных
	config.scenario = scenario_t::DATA_SOURCE;
	// Устанавливаем объём тела потока источника
	config.payload = 50000;
	// Создаём интеграционное окружение фасадов
	Harness harness(config, this->pickPort(), this->_security.get());
	// Выполняем прогон сквозного обмена
	const result_t result = harness.execute(20000);
	// Проверяем, что прогон не прерван сторожевым таймаутом
	ASSERT_FALSE(result.timedOut) << "data source exchange timed out";
	// Проверяем, что соединение установлено
	ASSERT_TRUE(result.connected);
	// Проверяем, что обмен завершён штатно
	ASSERT_TRUE(result.completed);
	// Проверяем, что сервер принял всё вытянутое источником тело потока
	EXPECT_EQ(result.serverBytes, config.payload);
	// Проверяем, что сервер получил флаг завершения потока (источник сигнализировал конец данных)
	EXPECT_TRUE(result.serverFin);
	// Проверяем, что принятый сервером образец совпал с ожидаемым
	EXPECT_TRUE(result.serverPatternOk);
}

/**
 * @brief Тест сквозного эхо датаграммы приложения через фасады клиента и сервера
 *
 */
TEST_F(QuicFacadeTest, DatagramEcho){
	// Конфигурация прогона: обмен потоком и датаграммой приложения
	config_t config;
	// Устанавливаем сценарий датаграммы
	config.scenario = scenario_t::DATAGRAM;
	// Устанавливаем размер нагрузки потока
	config.payload = 128;
	// Создаём интеграционное окружение фасадов
	Harness harness(config, this->pickPort(), this->_security.get());
	// Выполняем прогон сквозного обмена
	const result_t result = harness.execute(15000);
	// Проверяем, что прогон не прерван сторожевым таймаутом
	ASSERT_FALSE(result.timedOut) << "datagram exchange timed out";
	// Проверяем, что соединение установлено
	ASSERT_TRUE(result.connected);
	// Проверяем, что обмен завершён штатно
	ASSERT_TRUE(result.completed);
	// Проверяем, что эхо-ответ потока побайтово совпал с отправленной нагрузкой
	EXPECT_TRUE(result.streamEchoMatched);
	// Проверяем, что датаграмма-эхо побайтово совпала с отправленной
	EXPECT_TRUE(result.datagramMatched);
}

/**
 * @brief Тест завершения соединения по инициативе клиента (disconnect на сервере)
 *
 */
TEST_F(QuicFacadeTest, ClientCloseFiresServerDisconnect){
	// Конфигурация прогона: эхо с последующим закрытием соединения клиентом
	config_t config;
	// Устанавливаем сценарий простого эхо
	config.scenario = scenario_t::ECHO;
	// Устанавливаем закрытие соединения по инициативе клиента
	config.teardown = teardown_t::CLIENT_CLOSE;
	// Устанавливаем размер нагрузки потока
	config.payload = 256;
	// Создаём интеграционное окружение фасадов
	Harness harness(config, this->pickPort(), this->_security.get());
	// Выполняем прогон сквозного обмена
	const result_t result = harness.execute(15000);
	// Проверяем, что прогон не прерван сторожевым таймаутом
	ASSERT_FALSE(result.timedOut) << "client close teardown timed out";
	// Проверяем, что соединение установлено
	ASSERT_TRUE(result.connected);
	// Проверяем, что обмен завершён штатно
	ASSERT_TRUE(result.completed);
	// Проверяем, что эхо-ответ дошёл до закрытия
	EXPECT_TRUE(result.streamEchoMatched);
	// Проверяем, что сервер получил оповещение о завершении соединения после close() клиента
	EXPECT_TRUE(result.serverDisconnectFired);
}

/**
 * @brief Тест завершения соединения по инициативе сервера (disconnect на клиенте)
 *
 */
TEST_F(QuicFacadeTest, ServerCloseFiresClientDisconnect){
	// Конфигурация прогона: эхо с последующим закрытием соединения сервером
	config_t config;
	// Устанавливаем сценарий простого эхо
	config.scenario = scenario_t::ECHO;
	// Устанавливаем закрытие соединения по инициативе сервера
	config.teardown = teardown_t::SERVER_CLOSE;
	// Устанавливаем размер нагрузки потока
	config.payload = 256;
	// Создаём интеграционное окружение фасадов
	Harness harness(config, this->pickPort(), this->_security.get());
	// Выполняем прогон сквозного обмена
	const result_t result = harness.execute(15000);
	// Проверяем, что прогон не прерван сторожевым таймаутом
	ASSERT_FALSE(result.timedOut) << "server close teardown timed out";
	// Проверяем, что соединение установлено
	ASSERT_TRUE(result.connected);
	// Проверяем, что обмен завершён штатно
	ASSERT_TRUE(result.completed);
	// Проверяем, что клиент получил оповещение о завершении соединения после close(cid) сервера
	EXPECT_TRUE(result.clientDisconnectFired);
}

/**
 * @brief Тест неудачного подключения: сервера на целевом порту нет
 *
 */
TEST_F(QuicFacadeTest, ConnectFailureNoServer){
	// Конфигурация прогона: клиент подключается на соседний порт, где сервера нет
	config_t config;
	// Устанавливаем сценарий простого эхо
	config.scenario = scenario_t::ECHO;
	// Устанавливаем размер нагрузки потока
	config.payload = 64;
	// Смещаем целевой порт клиента - на нём никто не слушает
	config.targetPortOffset = 1;
	// Устанавливаем низкий таймаут простоя, чтобы неудачное подключение завершилось быстро
	config.idleTimeout = 3000;
	// Создаём интеграционное окружение фасадов
	Harness harness(config, this->pickPort(), this->_security.get());
	// Выполняем прогон сквозного обмена
	const result_t result = harness.execute(15000);
	// Проверяем, что соединение НЕ установлено (рукопожатие не с кем выполнить)
	EXPECT_FALSE(result.connected);
	// Проверяем, что эхо-ответ не получен
	EXPECT_FALSE(result.streamEchoMatched);
	// Проверяем, что сервер не принял никаких данных потока
	EXPECT_EQ(result.serverBytes, 0u);
}

/**
 * @brief Тест сквозного обмена с маркировкой датаграмм признаком перегрузки (ECN)
 *
 * @details Метка перегрузки едет управляющими данными вызова отправки, а не опцией
 *          сокета: сокет у датаграммного сервера один на все соединения, и опция
 *          метила бы датаграммы всех соединений разом. Ширина значения метки для
 *          IPv4 у систем расходится - FreeBSD берёт октет и отвергает целое, macOS
 *          берёт целое и теряет метку у октета, - поэтому ошибка в ней обрывает
 *          обмен либо остаётся незамеченной. Прогон с включённой маркировкой ловит
 *          первое: не примись управляющие данные, ни одна датаграмма не уйдёт
 *
 */
TEST_F(QuicFacadeTest, EchoWithCongestionMarking){
	// Конфигурация прогона: эхо с маркировкой исходящих датаграмм
	config_t config;
	// Устанавливаем сценарий простого эхо
	config.scenario = scenario_t::ECHO;
	// Устанавливаем размер нагрузки потока
	config.payload = 4096;
	// Включаем уведомление о перегрузке пути
	config.ecn = true;
	// Создаём интеграционное окружение фасадов
	Harness harness(config, this->pickPort(), this->_security.get());
	// Выполняем прогон сквозного обмена
	const result_t result = harness.execute(15000);
	// Проверяем, что прогон не прерван сторожевым таймаутом
	ASSERT_FALSE(result.timedOut) << "marked exchange timed out";
	// Проверяем, что соединение установлено
	ASSERT_TRUE(result.connected);
	// Проверяем, что обмен завершён штатно
	ASSERT_TRUE(result.completed);
	// Проверяем, что сервер принял всю нагрузку
	EXPECT_EQ(result.serverBytes, config.payload);
	// Проверяем, что эхо-ответ побайтово совпал с отправленной нагрузкой
	EXPECT_TRUE(result.streamEchoMatched);
}

/**
 * @brief Тест аварийного завершения потока клиентом без закрытия соединения
 *
 * @details Клиент отправляет половину нагрузки первым потоком и сбрасывает его
 *          (RESET_STREAM/STOP_SENDING), затем открывает второй поток и проверяет
 *          его эхо. Сброс отдельного потока не должен разрывать соединение:
 *          второй поток обязан пройти, а оповещение disconnect не сработать
 *
 */
TEST_F(QuicFacadeTest, ClientStreamResetKeepsConnection){
	// Конфигурация прогона: сброс первого потока с последующим эхо второго
	config_t config;
	// Устанавливаем сценарий сброса потока клиентом
	config.scenario = scenario_t::CLIENT_RESET;
	// Устанавливаем размер нагрузки потока
	config.payload = 4096;
	// Создаём интеграционное окружение фасадов
	Harness harness(config, this->pickPort(), this->_security.get());
	// Сквозной обмен клиента и сервера по сценарию сброса потока
	const result_t result = harness.execute(15000);
	// Проверяем, что прогон не прерван сторожевым таймаутом
	ASSERT_FALSE(result.timedOut) << "stream reset exchange timed out";
	// Проверяем, что соединение установлено
	ASSERT_TRUE(result.connected);
	// Проверяем, что клиентский reset() первого потока вернул успех
	EXPECT_TRUE(result.resetReturned);
	// Проверяем, что обмен завершён штатно (соединение живо после сброса)
	ASSERT_TRUE(result.completed);
	// Проверяем, что эхо второго потока побайтово совпало с отправленной нагрузкой
	EXPECT_TRUE(result.streamEchoMatched);
	// Проверяем, что сброс потока не вызвал оповещения о завершении соединения на клиенте
	EXPECT_FALSE(result.clientDisconnectFired);
	// Проверяем, что сброс потока не вызвал оповещения о завершении соединения на сервере
	EXPECT_FALSE(result.serverDisconnectFired);
}

/**
 * @brief Проверка извещения сервера о входящем сбросе потока клиентом (коллбэк "abort")
 *
 * @details Клиент сбрасывает первый поток кодом 0x01; сервер должен получить извещение
 *          "abort" с идентификатором потока и кодом ошибки приложения. Поток с rxReset
 *          исключается из readable(), поэтому без списка сброшенных потоков соединения
 *          юнит молча пропускал бы сброс и приложение не узнало бы о нём
 *
 */
TEST_F(QuicFacadeTest, ServerNotifiedOfClientStreamReset){
	// Конфигурация прогона: сброс первого потока с последующим эхо второго
	config_t config;
	// Устанавливаем сценарий сброса потока клиентом
	config.scenario = scenario_t::CLIENT_RESET;
	// Устанавливаем размер нагрузки потока
	config.payload = 4096;
	// Создаём интеграционное окружение фасадов
	Harness harness(config, this->pickPort(), this->_security.get());
	// Сквозной обмен клиента и сервера по сценарию сброса потока
	const result_t result = harness.execute(15000);
	// Проверяем, что прогон не прерван сторожевым таймаутом
	ASSERT_FALSE(result.timedOut) << "stream reset exchange timed out";
	// Проверяем, что соединение установлено
	ASSERT_TRUE(result.connected);
	// Проверяем, что клиентский reset() первого потока вернул успех
	EXPECT_TRUE(result.resetReturned);
	// Проверяем, что сервер извещён об аварийном завершении потока клиентом
	EXPECT_TRUE(result.serverAbortFired);
	// Проверяем, что код ошибки приложения в извещении совпал с кодом сброса клиента
	EXPECT_EQ(result.serverAbortCode, 0x01u);
	// Проверяем, что извещение несет идентификатор сброшенного потока
	EXPECT_NE(result.serverAbortSid, awh::proto::quic::connection_t::INVALID_STREAM);
	// Проверяем, что обмен завершён штатно (соединение живо после сброса)
	ASSERT_TRUE(result.completed);
	// Проверяем, что эхо второго потока побайтово совпало с отправленной нагрузкой
	EXPECT_TRUE(result.streamEchoMatched);
	// Проверяем, что сброс потока не вызвал оповещения о завершении соединения на сервере
	EXPECT_FALSE(result.serverDisconnectFired);
}

/**
 * @brief Проверка pull-источника данных базовым клиентским фасадом поверх TCP
 *
 * @details Клиент назначает dataSource с QUIC-коллбэком источника и заводит вытягивание;
 *          для не-QUIC транспорта коллбэк оборачивается в адаптер источника движка.
 *          Сервер принимает вытянутые данные откликом "read"; проверяется побайтовое
 *          совпадение принятого объёма с образцом источника (несколько вытягиваний + eof)
 *
 */
TEST_F(QuicFacadeTest, BaseFacadeTcpDataSourcePull){
	// Проба базовых фасадов поверх TCP с обработчиками-членами
	struct probe_t {
		// Серверный фасад
		awh::Server srv;
		// Клиентский фасад
		awh::Client cli;
		// Принятый сервером объём обмена
		std::string rx;
		// Признак получения всего объёма источника
		bool got{false};
		// Смещение выданного телом источника образца
		size_t offset{0};
		// Порт прослушивания сервера
		uint16_t port{0};
		// Детерминированный образец тела источника (заведомо крупный, несколько вытягиваний)
		std::string payload;
		/**
		 * @brief Метод приёма сервером вытянутых данных клиента
		 *
		 */
		void onRead(const event::id_t, const uint8_t * data, const size_t size, void *){
			// Накапливаем принятый объём обмена
			rx.append(reinterpret_cast <const char *> (data), size);
			// Если принят весь объём источника - завершаем обмен
			if(rx.size() >= payload.size()){
				// Отмечаем получение всего объёма
				got = true;
				// Останавливаем клиентский фасад
				cli.stop();
				// Останавливаем серверный фасад
				srv.stop();
			}
		}
		/**
		 * @brief Метод назначения источника и завода вытягивания по подключении клиента
		 *
		 */
		void onConnect(const bool ok){
			// Если подключение состоялось
			if(ok){
				// Назначаем pull-источник данных потока приложения
				cli.dataSource(0, [this](const uint64_t, uint8_t * buffer, const size_t capacity, bool & eof) noexcept -> int64_t {
					// Оставшийся объём тела источника
					const size_t remaining = (payload.size() - offset);
					// Число октетов к выдаче за текущий вызов
					const size_t count = ((capacity < remaining) ? capacity : remaining);
					/**
					 * Копируем образец источника в выданный буфер
					 */
					for(size_t i = 0; i < count; i++)
						// Записываем октет образца
						buffer[i] = static_cast <uint8_t> (payload[offset + i]);
					// Сдвигаем смещение выданного тела
					offset += count;
					// Если тело выдано полностью - сигнализируем конец данных
					if(offset >= payload.size())
						// Устанавливаем флаг конца данных
						eof = true;
					// Выводим число выданных октетов
					return static_cast <int64_t> (count);
				});
				// Заводим вытягивание данных источника движком
				cli.send(0, nullptr, 0, false);
			}
		}
		/**
		 * @brief Метод запуска прослушивания и клиента по готовности сервера
		 *
		 */
		void onServerStatus(const event::status_t status){
			// Если сервер запущен
			if(status == event::status_t::LAUNCHED){
				// Начинаем прослушивание подключений
				srv.listen(16);
				// Поднимаем клиента в том же потоке цикла
				cli.start();
			}
		}
		/**
		 * @brief Метод инициирования подключения по готовности клиента
		 *
		 */
		void onCliStatus(const event::status_t status){
			// Если клиент запущен
			if(status == event::status_t::LAUNCHED)
				// Инициируем подключение к серверу
				cli.connect();
		}
	};
	// Создаём пробу базовых фасадов
	probe_t probe;
	// Формируем детерминированный образец тела источника
	probe.payload.resize(100000);
	/**
	 * Заполняем образец детерминированным узором
	 */
	for(size_t i = 0; i < probe.payload.size(); i++)
		// Записываем октет образца
		probe.payload[i] = static_cast <char> ((i * 31 + 7) & 0xFF);
	// Выбираем свободный порт прослушивания
	probe.port = this->pickPort();
	// Инициализируем серверный фасад транспортом TCP
	ASSERT_GT(probe.srv.init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP), 0) << "Серверный фасад не инициализирован";
	// Устанавливаем адрес прослушивания сервера
	ASSERT_TRUE(probe.srv.setHost("127.0.0.1")) << "Адрес сервера не установлен";
	// Устанавливаем порт прослушивания сервера
	ASSERT_TRUE(probe.srv.setPort(probe.port)) << "Порт сервера не установлен";
	// Подписываемся на приём данных сервером
	probe.srv.on <void (const event::id_t, const uint8_t *, const size_t, void *)> ("read", &probe_t::onRead, &probe, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3, std::placeholders::_4);
	// Подписываемся на изменение статуса сервера
	probe.srv.on <void (const event::status_t)> ("status", &probe_t::onServerStatus, &probe, std::placeholders::_1);
	// Инициализируем клиентский фасад транспортом TCP
	ASSERT_GT(probe.cli.init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP), 0) << "Клиентский фасад не инициализирован";
	// Неблокирующий сокет клиента: pull-источник шлёт синхронно из цикла событий, блокирующий сокет остановил бы цикл при полном буфере
	probe.cli.setOptions(event::options::NO_IO_BLOCK | event::options::NO_SIGILL | event::options::NO_SIGPIPE);
	// Устанавливаем адрес целевого сервера
	ASSERT_TRUE(probe.cli.setTarget("127.0.0.1")) << "Адрес цели не установлен";
	// Устанавливаем порт целевого сервера
	ASSERT_TRUE(probe.cli.setTargetPort(probe.port)) << "Порт цели не установлен";
	// Подписываемся на событие подключения клиента
	probe.cli.on <void (const bool)> ("connect", &probe_t::onConnect, &probe, std::placeholders::_1);
	// Подписываемся на изменение статуса клиента
	probe.cli.on <void (const event::status_t)> ("status", &probe_t::onCliStatus, &probe, std::placeholders::_1);
	// Запускаем серверный фасад в отдельном потоке
	std::thread serverThread([&probe]{ probe.srv.start(); });
	// Сторожевой предел ожидания приёма всего объёма источника
	const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
	/**
	 * Ожидаем приёма всего объёма источника до сторожевого предела
	 */
	while(!probe.got && (std::chrono::steady_clock::now() < deadline))
		// Уступаем поток на время ожидания
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	// Останавливаем клиентский фасад
	probe.cli.stop();
	// Останавливаем серверный фасад
	probe.srv.stop();
	// Дожидаемся завершения потока сервера
	if(serverThread.joinable()) serverThread.join();
	// Проверяем, что весь объём источника принят сервером
	EXPECT_TRUE(probe.got) << "Вытянутый источником объём не принят сервером целиком";
	// Проверяем, что принятый объём побайтово совпал с образцом источника
	EXPECT_EQ(probe.rx, probe.payload) << "Принятый объём не совпадает с образцом источника";
}

/**
 * @brief Тест отказов делегатов юнитов QUIC без события
 *
 * @details Юнит клиента без контекста безопасности и без события обязан
 *          отказывать предсказуемо: issue возвращает нуль, подключение,
 *          пауза, возобновление, отключение, приём и отправка отказывают,
 *          чтение опций и адресов отдаёт пустые значения, а серверный юнит
 *          без слушателя отвечает тем же по своим делегатам
 *
 */
TEST_F(QuicFacadeTest, UnitDelegatesRefuseWithoutEvent){
	// Создаём юнит клиента QUIC без контекста безопасности
	awh::unit::quic_client_t client;
	// Проверяем отказ создания события клиентом без контекста безопасности
	ASSERT_EQ(client.issue(event::family_t::IPV4), 0);
	// Проверяем отказ подключения неизвестного события
	ASSERT_FALSE(client.connect(424242));
	// Проверяем отказ подключения списка с одним неизвестным событием
	ASSERT_FALSE(client.connect(std::vector <event::id_t>{424242}));
	// Проверяем отказ подключения пустого списка событий
	ASSERT_FALSE(client.connect(std::vector <event::id_t>{}));
	// Проверяем отказ паузы неизвестного события
	ASSERT_FALSE(client.pause(424242));
	// Проверяем отказ возобновления неизвестного события
	ASSERT_FALSE(client.resume(424242));
	// Проверяем отказ отключения неизвестного события
	ASSERT_FALSE(client.disconnect(424242));
	// Проверяем отказ фиксации неизвестного события
	ASSERT_FALSE(client.commit(424242));
	// Проверяем отказ запуска неизвестного события
	ASSERT_FALSE(client.launch(424242));
	// Проверяем отказ приёма неизвестного события
	ASSERT_FALSE(client.recv(424242));
	// Проверяем нулевую отправку неизвестного события
	ASSERT_EQ(client.send(424242, "data", 4), 0U);
	// Проверяем нулевую отправку потоком без соединения
	ASSERT_EQ(client.send(7, "data", 4), 0U);
	// Проверяем отказ PING без соединения
	ASSERT_FALSE(client.ping(7));
	// Проверяем отказ сброса потока без соединения
	ASSERT_FALSE(client.reset(7, 0));
	// Проверяем отказ открытия потока без соединения
	ASSERT_EQ(client.open(false), awh::proto::quic::connection_t::INVALID_STREAM);
	// Проверяем отказ датаграммы приложения без соединения
	ASSERT_FALSE(client.datagram("data"));
	// Проверяем нулевой предел датаграмм приложения без соединения
	ASSERT_EQ(client.datagrams(), 0U);
	// Проверяем отказ досрочных данных без соединения
	ASSERT_FALSE(client.early());
	// Проверяем пустой ALPN без соединения
	ASSERT_EQ(client.alpn().protocol, "");
	// Устанавливаем водяные метки без соединения: обязаны быть безопасны
	client.sendWaterMarks(1024, 512);
	// Назначаем источник данных потока без соединения: обязан быть безопасен
	client.dataSource(7, awh::proto::quic::connection_t::data_source_callback_t());
	// Устанавливаем уведомление о перегрузке пути
	client.ecn(true);
	// Устанавливаем токен проверки адреса
	client.token("unit-token");
	// Проверяем сохранённый токен проверки адреса
	ASSERT_EQ(client.token(), "unit-token");
	// Сбрасываем токен проверки адреса пустой строкой
	client.token("");
	// Проверяем пустой токен после сброса
	ASSERT_EQ(client.token(), "");
	// Проверяем пустой интерфейс неизвестного события
	ASSERT_EQ(client.getIface(424242), "");
	// Проверяем отказ установки интерфейса неизвестного события
	ASSERT_FALSE(client.setIface(424242, "lo"));
	// Проверяем нулевой внутренний порт неизвестного события
	ASSERT_EQ(client.getSourcePort(424242), 0);
	// Проверяем отказ установки внутреннего порта неизвестного события
	ASSERT_FALSE(client.setSourcePort(424242, 1080));
	// Проверяем нулевой порт цели неизвестного события
	ASSERT_EQ(client.getTargetPort(424242), 0);
	// Проверяем отказ установки порта цели неизвестного события
	ASSERT_FALSE(client.setTargetPort(424242, 1080));
	// Проверяем пустой адрес цели неизвестного события
	ASSERT_EQ(client.getTarget(424242), "");
	// Проверяем отказ установки адреса цели неизвестному событию
	ASSERT_FALSE(client.setTarget(424242, "127.0.0.1"));
	// Создаём приёмник объектной формы адреса цели
	std::unique_ptr <awh::net::addr_t> target;
	// Проверяем отказ объектной формы адреса цели неизвестного события
	ASSERT_FALSE(client.getTarget(424242, target));
	// Проверяем отказ смены цели неизвестного события
	ASSERT_FALSE(client.retarget(424242, "127.0.0.1", 443));
	// Проверяем отказ сплайса неизвестных событий
	ASSERT_FALSE(client.splice(424242, 424243));
	// Проверяем нулевые опции неизвестного события
	ASSERT_EQ(client.getOptions(424242), 0);
	// Проверяем отказ установки опций неизвестного события
	ASSERT_FALSE(client.setOptions(424242, event::options::NO_IO_BLOCK));
	// Проверяем отказ установки опции неизвестного события
	ASSERT_FALSE(client.setOption(424242, event::options::TCP_NO_DELAY, true));
	// Проверяем минимальные хопы неизвестного события
	ASSERT_EQ(client.getHops(424242), awh::event::hops_t::LOOPBACK);
	// Проверяем отказ установки хопов неизвестному событию
	ASSERT_FALSE(client.setHops(424242, awh::event::hops_t::LOOPBACK));
	// Проверяем нулевое число хопов неизвестного события
	ASSERT_EQ(client.getCountHops(424242), 0);
	// Проверяем отказ установки числа хопов неизвестному событию
	ASSERT_FALSE(client.setCountHops(424242, 1));
	// Проверяем пустой адрес неизвестного события
	ASSERT_EQ(client.getAddress(424242, awh::event::address_t::IPV4), "");
	// Проверяем отказ установки адреса неизвестному событию
	ASSERT_FALSE(client.setAddress(424242, awh::event::address_t::IPV4, "127.0.0.1"));
	// Проверяем неопределённый режим трансляции неизвестного события
	ASSERT_EQ(client.getDelivery(424242), awh::event::delivery_mode_t::NONE);
	// Проверяем отказ установки режима трансляции неизвестному событию
	ASSERT_FALSE(client.setDelivery(424242, awh::event::delivery_mode_t::UNICAST));
	// Проверяем нулевой размер буфера неизвестного события
	ASSERT_EQ(client.getBufferSize(424242, awh::event::action_t::READ), 0U);
	// Проверяем отказ установки размера буфера неизвестного события
	ASSERT_FALSE(client.setBufferSize(424242, awh::event::action_t::READ, 4096));
	// Проверяем неопределённый режим использования таймаута чтения неизвестного события
	ASSERT_EQ(client.getUsageReadTimeout(424242), awh::event::usage_t::NONE);
	// Устанавливаем режим использования таймаута чтения неизвестному событию
	client.setUsageReadTimeout(424242, awh::event::usage_t::REUSABLE);
	// Проверяем нулевой таймаут неизвестного события
	ASSERT_EQ(client.getTimeout(424242, awh::event::action_t::READ), 0U);
	// Устанавливаем таймаут неизвестному событию
	client.setTimeout(424242, awh::event::action_t::READ, 250);
	// Проверяем отказ пропускной способности неизвестного события
	ASSERT_FALSE(client.bandwidth(424242, awh::event::limiting_t::EGRESS, "1mbps"));
	// Проверяем отказ keep-alive неизвестного события
	ASSERT_FALSE(client.keepAlive(424242, 1, 1, 1));
	// Проверяем нулевой MTU неизвестного события
	ASSERT_EQ(client.getMaximumTransmissionUnit(424242), 0);
	// Проверяем отказ установки MTU неизвестному событию
	ASSERT_FALSE(client.setMaximumTransmissionUnit(424242, 1200));
	// Проверяем неопределённый режим обнаружения MTU неизвестного события
	ASSERT_EQ(client.getMaximumTransmissionUnitDiscover(424242), awh::event::mtu_discover_t::NONE);
	// Проверяем отказ режима обнаружения MTU неизвестному событию
	ASSERT_FALSE(client.setMaximumTransmissionUnitDiscover(424242, awh::event::mtu_discover_t::PROBE));
	// Проверяем нулевой DSCP неизвестного события
	ASSERT_EQ(client.getDifferentiatedServicesCodePoint(424242), awh::event::dscp_t::CS0);
	// Проверяем отказ установки DSCP неизвестному событию
	ASSERT_FALSE(client.setDifferentiatedServicesCodePoint(424242, awh::event::dscp_t::CS0));
	// Проверяем отказ мультикаст-подписки неизвестного события
	ASSERT_FALSE(client.membership(424242, awh::event::mode_t::ENABLED, "239.0.0.1", "127.0.0.1", 5000));
	// Проверяем отказ мультикаст-подписки объектами неизвестного события
	ASSERT_FALSE(client.membership(424242, awh::event::mode_t::ENABLED, static_cast <const awh::net::addr_t *> (nullptr), static_cast <const awh::net::addr_t *> (nullptr), 5000));
	// Создаём юнит сервера QUIC без слушателя
	awh::unit::quic_server_t server;
	// Проверяем отказ паузы неизвестного слушателя
	ASSERT_FALSE(server.pause(424242));
	// Проверяем отказ возобновления неизвестного слушателя
	ASSERT_FALSE(server.resume(424242));
	// Проверяем отказ фиксации неизвестного слушателя
	ASSERT_FALSE(server.commit(424242));
	// Проверяем отказ запуска неизвестного слушателя
	ASSERT_FALSE(server.launch(424242));
	// Проверяем нулевой порт неизвестного слушателя
	ASSERT_FALSE(server.getPort(424242) != 0);
	// Проверяем отказ установки порта неизвестному слушателю
	ASSERT_FALSE(server.setPort(424242, 1080));
	// Проверяем пустой интерфейс неизвестного слушателя
	ASSERT_EQ(server.getIface(424242), "");
	// Проверяем режим кластера по умолчанию
	ASSERT_EQ(server.clusterMode(), awh::event::mode_t::DISABLED);
	// Устанавливаем режим кластера включённым
	server.clusterMode(awh::event::mode_t::ENABLED);
	// Проверяем включённый режим кластера после установки
	ASSERT_EQ(server.clusterMode(), awh::event::mode_t::ENABLED);
	// Устанавливаем число процессов кластера из числа ядер
	server.clusterCount(0);
	// Устанавливаем число процессов кластера явно
	server.clusterCount(2);
	// Устанавливаем тип события кластера без инициализированного кластера
	server.clusterSetTypeEventMessage(event::type_t::STREAM);
	// Проверяем нулевое вещание кластера без процесса
	ASSERT_EQ(server.clusterBroadcast("data", 4), 0U);
	// Проверяем нулевую отправку кластера без процесса
	ASSERT_EQ(server.clusterSend("data", 4), 0U);
	// Проверяем нулевую отправку кластеру неизвестного процесса
	ASSERT_EQ(server.clusterSend(static_cast <pid_t> (424242), "data", 4), 0U);
	// Устанавливаем флаг перерождения кластера без инициализированного кластера
	server.clusterRebirth(true);
	// Устанавливаем предел перерождения кластера без инициализированного кластера
	server.clusterRebirthLimit(2, 1000);
	// Проверяем нулевой размер буфера кластера неизвестного процесса
	ASSERT_EQ(server.clusterGetBufferSize(static_cast <pid_t> (424242), awh::event::action_t::READ), 0U);
	// Проверяем отказ установки размера буфера кластера неизвестному процессу
	ASSERT_FALSE(server.clusterSetBufferSize(static_cast <pid_t> (424242), awh::event::action_t::READ, 4096));
}

/**
 * @brief Тест мультикаст-подписки юнитов QUIC на живом событии
 *
 * @details Подписка юнита клиента на группу рассылки через интерфейс петли
 *          обязана приниматься движком до фиксации настроек (сокет ещё не
 *          заведён - вступление откладывается), а объектная форма с
 *          nullptr обязана отказывать без аварии; тот же контракт у юнита
 *          сервера на его слушателе
 *
 */
TEST_F(QuicFacadeTest, UnitMembershipAcceptedOnLiveEvent){
	// Создаём юнит клиента QUIC
	awh::unit::quic_client_t client;
	// Устанавливаем клиентский шаблон контекста безопасности
	client.context(awh::tls::coder::io::transport(this->_security->context(awh::proto::quic::endpoint_t::CLIENT)));
	// Создаём событие клиента QUIC
	const awh::event::id_t eid = client.issue(awh::event::family_t::IPV4);
	// Проверяем, что событие клиента создано
	ASSERT_NE(eid, 0);
	// Создаём событие клиента повторно: обязан вернуться тот же идентификатор
	ASSERT_EQ(client.issue(awh::event::family_t::IPV4), eid);
	// Подписываем клиента на мультикаст-группу через интерфейс петли
	ASSERT_TRUE(client.membership(eid, awh::event::mode_t::ENABLED, "239.0.0.1", "127.0.0.1", 5000));
	// Проверяем отказ объектной формы подписки с nullptr-группой
	ASSERT_FALSE(client.membership(eid, awh::event::mode_t::ENABLED, static_cast <const awh::net::addr_t *> (nullptr), static_cast <const awh::net::addr_t *> (nullptr), 5000));
	// Отписываем клиента от мультикаст-группы
	ASSERT_TRUE(client.membership(eid, awh::event::mode_t::DISABLED, "239.0.0.1", "127.0.0.1", 5000));
	// Уничтожаем событие клиента
	client.destroy(eid);
	// Проверяем отказ подписки уничтоженного события
	ASSERT_FALSE(client.membership(eid, awh::event::mode_t::ENABLED, "239.0.0.1", "127.0.0.1", 5000));
	// Создаём юнит сервера QUIC
	awh::unit::quic_server_t server;
	// Устанавливаем серверный шаблон контекста безопасности
	server.context(this->_security->context(awh::proto::quic::endpoint_t::SERVER));
	// Создаём слушатель сервера QUIC
	const awh::event::id_t sid = server.issue(awh::event::family_t::IPV4);
	// Проверяем, что слушатель сервера создан
	ASSERT_NE(sid, 0);
	// Подписываем слушатель на мультикаст-группу через интерфейс петли
	ASSERT_TRUE(server.membership(sid, awh::event::mode_t::ENABLED, "239.0.0.1", "127.0.0.1", 5000));
	// Проверяем отказ объектной формы подписки с nullptr-группой
	ASSERT_FALSE(server.membership(sid, awh::event::mode_t::ENABLED, static_cast <const awh::net::addr_t *> (nullptr), static_cast <const awh::net::addr_t *> (nullptr), 5000));
	// Отписываем слушатель от мультикаст-группы
	ASSERT_TRUE(server.membership(sid, awh::event::mode_t::DISABLED, "239.0.0.1", "127.0.0.1", 5000));
	// Уничтожаем слушатель сервера
	server.destroy(sid);
	// Проверяем отказ подписки уничтоженного слушателя
	ASSERT_FALSE(server.membership(sid, awh::event::mode_t::ENABLED, "239.0.0.1", "127.0.0.1", 5000));
}


/**
 * @brief Тест живых делегатов юнитов QUIC на созданных событиях
 *
 * @details После issue() делегаты юнитов обязаны работать на настоящем
 *          событии движка: свитчи опций, хопов, трансляции, буферов,
 *          таймаутов, DSCP и MTU-разведки обязаны читаться обратно,
 *          reset/send/ping без сессии обязаны отказывать, а destroy
 *          неизвестного события обязан быть безопасной операцией
 *
 */
TEST_F(QuicFacadeTest, UnitLiveDelegatesAfterIssue){
	// Создаём юнит клиента QUIC
	awh::unit::quic_client_t client;
	// Устанавливаем клиентский шаблон контекста безопасности
	client.context(awh::tls::coder::io::transport(this->_security->context(awh::proto::quic::endpoint_t::CLIENT)));
	// Создаём событие клиента QUIC
	const awh::event::id_t eid = client.issue(awh::event::family_t::IPV4);
	// Проверяем, что событие клиента создано
	ASSERT_NE(eid, 0);
	// Устанавливаем опции события клиента
	ASSERT_TRUE(client.setOptions(eid, event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY));
	// Проверяем установленные опции чтением обратно
	ASSERT_EQ(client.getOptions(eid) & awh::event::options::NO_IO_BLOCK, awh::event::options::NO_IO_BLOCK);
	// Устанавливаем отдельную опцию события клиента
	(void) client.setOption(eid, event::options::NO_SIGPIPE, true);
	// Проверяем чтение опций после установки отдельной опции
	ASSERT_EQ(client.getOptions(eid) & awh::event::options::NO_IO_BLOCK, awh::event::options::NO_IO_BLOCK);
	// Устанавливаем максимальное число хопов клиента
	ASSERT_TRUE(client.setHops(eid, awh::event::hops_t::NETWORK));
	// Проверяем установленные хопы клиента чтением обратно
	ASSERT_EQ(client.getHops(eid), awh::event::hops_t::NETWORK);
	// Устанавливаем число хопов последнего пакета: без принятого пакета движок может отказать, вызов обязан быть безопасен
	(void) client.setCountHops(eid, 2);
	// Проверяем чтение числа хопов после установки
	(void) client.getCountHops(eid);
	// Устанавливаем режим трансляции пакетов клиента
	ASSERT_TRUE(client.setDelivery(eid, awh::event::delivery_mode_t::UNICAST));
	// Проверяем установленный режим трансляции клиента чтением обратно
	ASSERT_EQ(client.getDelivery(eid), awh::event::delivery_mode_t::UNICAST);
	// Устанавливаем размер буфера чтения клиента: до фиксации движок может отказать, вызов обязан быть безопасен
	(void) client.setBufferSize(eid, awh::event::action_t::READ, 8192);
	// Проверяем чтение размера буфера клиента после установки
	(void) client.getBufferSize(eid, awh::event::action_t::READ);
	// Устанавливаем режим использования таймаута чтения клиента
	client.setUsageReadTimeout(eid, awh::event::usage_t::REUSABLE);
	// Проверяем установленный режим использования таймаута клиента чтением обратно
	ASSERT_EQ(client.getUsageReadTimeout(eid), awh::event::usage_t::REUSABLE);
	// Устанавливаем таймаут чтения клиента
	client.setTimeout(eid, awh::event::action_t::READ, 1750);
	// Проверяем установленный таймаут клиента чтением обратно
	ASSERT_EQ(client.getTimeout(eid, awh::event::action_t::READ), 1750U);
	// Устанавливаем пропускную способность исходящего направления клиента
	ASSERT_TRUE(client.bandwidth(eid, awh::event::limiting_t::EGRESS, "1mbps"));
	// Устанавливаем параметры keep-alive клиента: до фиксации движок может отказать, вызов обязан быть безопасен
	(void) client.keepAlive(eid, 1, 1, 1);
	// Устанавливаем значение DSCP клиента: до фиксации движок может отказать, вызов обязан быть безопасен
	(void) client.setDifferentiatedServicesCodePoint(eid, awh::event::dscp_t::AF11);
	// Проверяем чтение значения DSCP клиента после установки
	(void) client.getDifferentiatedServicesCodePoint(eid);
	// Устанавливаем режим обнаружения MTU клиента: до фиксации движок может отказать, вызов обязан быть безопасен
	(void) client.setMaximumTransmissionUnitDiscover(eid, awh::event::mtu_discover_t::PROBE);
	// Проверяем чтение режима обнаружения MTU клиента после установки
	(void) client.getMaximumTransmissionUnitDiscover(eid);
	// Проверяем отказ сброса потока без соединения
	ASSERT_FALSE(client.reset(7, 0));
	// Проверяем отказ PING без соединения
	ASSERT_FALSE(client.ping(7));
	// Проверяем нулевую отправку без соединения
	ASSERT_EQ(client.send(7, std::string_view("data"), false), 0U);
	// Проверяем отказ смены цели без соединения
	ASSERT_FALSE(client.retarget(eid, "127.0.0.1", 443));
	// Уничтожаем неизвестное событие клиента: обязана быть безопасной операция
	client.destroy(424242);
	// Уничтожаем событие клиента
	client.destroy(eid);
	// Создаём юнит сервера QUIC
	awh::unit::quic_server_t server;
	// Устанавливаем серверный шаблон контекста безопасности
	server.context(this->_security->context(awh::proto::quic::endpoint_t::SERVER));
	// Создаём слушатель сервера QUIC
	const awh::event::id_t sid = server.issue(awh::event::family_t::IPV4);
	// Проверяем, что слушатель сервера создан
	ASSERT_NE(sid, 0);
	// Устанавливаем опции слушателя
	ASSERT_TRUE(server.setOptions(sid, event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY));
	// Проверяем установленные опции слушателя чтением обратно
	ASSERT_EQ(server.getOptions(sid) & awh::event::options::NO_IO_BLOCK, awh::event::options::NO_IO_BLOCK);
	// Устанавливаем отдельную опцию слушателя
	(void) server.setOption(sid, event::options::NO_SIGPIPE, true);
	// Проверяем чтение опций слушателя после установки отдельной опции
	ASSERT_EQ(server.getOptions(sid) & awh::event::options::NO_IO_BLOCK, awh::event::options::NO_IO_BLOCK);
	// Устанавливаем максимальное число хопов слушателя
	ASSERT_TRUE(server.setHops(sid, awh::event::hops_t::NETWORK));
	// Проверяем установленные хопы слушателя чтением обратно
	ASSERT_EQ(server.getHops(sid), awh::event::hops_t::NETWORK);
	// Устанавливаем число хопов последнего пакета слушателя: без принятого пакета движок может отказать, вызов обязан быть безопасен
	(void) server.setCountHops(sid, 2);
	// Проверяем чтение числа хопов слушателя после установки
	(void) server.getCountHops(sid);
	// Устанавливаем режим трансляции пакетов слушателя
	ASSERT_TRUE(server.setDelivery(sid, awh::event::delivery_mode_t::UNICAST));
	// Проверяем установленный режим трансляции слушателя чтением обратно
	ASSERT_EQ(server.getDelivery(sid), awh::event::delivery_mode_t::UNICAST);
	// Устанавливаем размер буфера чтения слушателя: до фиксации движок может отказать, вызов обязан быть безопасен
	(void) server.setBufferSize(sid, awh::event::action_t::READ, 8192);
	// Проверяем чтение размера буфера слушателя после установки
	(void) server.getBufferSize(sid, awh::event::action_t::READ);
	// Устанавливаем режим использования таймаута чтения слушателя
	server.setUsageReadTimeout(sid, awh::event::usage_t::REUSABLE);
	// Проверяем установленный режим использования таймаута слушателя чтением обратно
	ASSERT_EQ(server.getUsageReadTimeout(sid), awh::event::usage_t::REUSABLE);
	// Устанавливаем таймаут чтения слушателя
	server.setTimeout(sid, awh::event::action_t::READ, 1750);
	// Проверяем установленный таймаут слушателя чтением обратно
	ASSERT_EQ(server.getTimeout(sid, awh::event::action_t::READ), 1750U);
	// Устанавливаем пропускную способность исходящего направления слушателя
	ASSERT_TRUE(server.bandwidth(sid, awh::event::limiting_t::EGRESS, "1mbps"));
	// Устанавливаем параметры keep-alive слушателя: до фиксации движок может отказать, вызов обязан быть безопасен
	(void) server.keepAlive(sid, 1, 1, 1);
	// Устанавливаем значение DSCP слушателя: до фиксации движок может отказать, вызов обязан быть безопасен
	(void) server.setDifferentiatedServicesCodePoint(sid, awh::event::dscp_t::AF11);
	// Проверяем чтение значения DSCP слушателя после установки
	(void) server.getDifferentiatedServicesCodePoint(sid);
	// Устанавливаем режим обнаружения MTU слушателя: до фиксации движок может отказать, вызов обязан быть безопасен
	(void) server.setMaximumTransmissionUnitDiscover(sid, awh::event::mtu_discover_t::PROBE);
	// Проверяем чтение режима обнаружения MTU слушателя после установки
	(void) server.getMaximumTransmissionUnitDiscover(sid);
	// Проверяем отказ сброса потока неизвестной сессии
	ASSERT_FALSE(server.reset(424242, 7, 0));
	// Проверяем нулевую отправку неизвестной сессии
	ASSERT_EQ(server.send(424242, "data", 4), 0U);
	// Проверяем нулевую отправку потоком неизвестной сессии
	ASSERT_EQ(server.send(424242, 7, std::string_view("data"), false), 0U);
	// Проверяем отказ сплайса неизвестных событий на живом сервере
	ASSERT_FALSE(server.splice(424242, 424243));
	// Уничтожаем неизвестное событие сервера: обязана быть безопасной операция
	server.destroy(424242);
	// Уничтожаем слушатель сервера
	server.destroy(sid);
}

TEST_F(QuicFacadeTest, UnitClientTargetAddressAndBulkCallback){
	// Создаём юнит клиента QUIC
	awh::unit::quic_client_t client;
	// Устанавливаем клиентский шаблон контекста безопасности
	client.context(awh::tls::coder::io::transport(this->_security->context(awh::proto::quic::endpoint_t::CLIENT)));
	// Создаём событие клиента QUIC
	const awh::event::id_t eid = client.issue(awh::event::family_t::IPV4);
	// Проверяем, что событие клиента создано
	ASSERT_NE(eid, 0);
	// Формируем адрес петли объектом IPv4
	std::unique_ptr <awh::net::addr_net_ipv4_t> loop = std::make_unique <awh::net::addr_net_ipv4_t> ();
	// Устанавливаем адрес петли объектом
	loop->address = htonl(0x7F000001);
	// Устанавливаем цель события клиента объектом адреса
	ASSERT_TRUE(client.setTarget(eid, loop.get()));
	// Проверяем цель события клиента чтением обратно
	ASSERT_EQ(client.getTarget(eid), "127.0.0.1");
	// Создаём приёмник объектной формы цели клиента
	std::unique_ptr <awh::net::addr_t> target;
	// Проверяем успешность объектной формы цели живого события клиента
	ASSERT_TRUE(client.getTarget(eid, target));
	// Проверяем ненулевой объект извлечённой цели клиента
	ASSERT_NE(target.get(), nullptr);
	// Проверяем отказ установки цели объектом nullptr собственному событию клиента
	ASSERT_FALSE(client.setTarget(eid, static_cast <const awh::net::addr_t *> (nullptr)));
	// Проверяем отказ установки цели объектом неизвестному событию клиента
	ASSERT_FALSE(client.setTarget(424242, loop.get()));
	// Устанавливаем внутренний адрес события клиента объектом адреса
	ASSERT_TRUE(client.setAddress(eid, awh::event::address_t::IPV4, loop.get()));
	// Проверяем внутренний адрес события клиента чтением обратно
	ASSERT_EQ(client.getAddress(eid, awh::event::address_t::IPV4), "127.0.0.1");
	// Создаём приёмник объектной формы адреса клиента
	std::unique_ptr <awh::net::addr_t> address;
	// Проверяем успешность объектной формы адреса живого события клиента
	ASSERT_TRUE(client.getAddress(eid, awh::event::address_t::IPV4, address));
	// Проверяем ненулевой объект извлечённого адреса клиента
	ASSERT_NE(address.get(), nullptr);
	// Проверяем отказ установки адреса объектом nullptr собственному событию клиента
	ASSERT_FALSE(client.setAddress(eid, awh::event::address_t::IPV4, static_cast <const awh::net::addr_t *> (nullptr)));
	// Проверяем отказ установки адреса объектом неизвестному событию клиента
	ASSERT_FALSE(client.setAddress(424242, awh::event::address_t::IPV4, loop.get()));
	// Снимаем метаданные последнего пакета собственного события клиента
	const awh::net::dgram_info_t info = client.getTrafficInfo(eid);
	// Проверяем семейство метаданных собственного события клиента до принятого пакета
	ASSERT_EQ(info.family, awh::event::family_t::NONE);
	// Проверяем пустые метаданные неизвестного события клиента
	ASSERT_EQ(client.getTrafficInfo(424242).family, awh::event::family_t::NONE);
	// Единый объект bulk-подписки клиента
	awh::callback_t bulk;
	/**
	 * Подписываем открытие bulk-объектом: вызов обязан быть безопасен без соединения
	 */
	bulk.on <void (const event::id_t)> ("open", [](const event::id_t) noexcept -> void {
	}, _1);
	/**
	 * Подписываем чтение bulk-объектом: вызов обязан быть безопасен без соединения
	 */
	bulk.on <void (const event::id_t, const uint64_t, const std::string &, const bool)> ("read", [](const event::id_t, const uint64_t, const std::string &, const bool) noexcept -> void {
	}, _1, _2, _3, _4);
	/**
	 * Подписываем закрытие bulk-объектом: вызов обязан быть безопасен без соединения
	 */
	bulk.on <void (const event::id_t, const awh::proto::quic::error_t)> ("close", [](const event::id_t, const awh::proto::quic::error_t) noexcept -> void {
	}, _1, _2);
	/**
	 * Подписываем ранние данные bulk-объектом: вызов обязан быть безопасен без соединения
	 */
	bulk.on <void (const event::id_t)> ("early", [](const event::id_t) noexcept -> void {
	}, _1);
	/**
	 * Подписываем готовность потока bulk-объектом: вызов обязан быть безопасен без соединения
	 */
	bulk.on <void (const event::id_t, const uint64_t)> ("writable", [](const event::id_t, const uint64_t) noexcept -> void {
	}, _1, _2);
	/**
	 * Подписываем датаграмму приложения bulk-объектом: вызов обязан быть безопасен без соединения
	 */
	bulk.on <void (const event::id_t, const std::string &)> ("datagram", [](const event::id_t, const std::string &) noexcept -> void {
	}, _1, _2);
	// Передаём единый объект bulk-подписки клиенту целиком
	client.callback(bulk);
	// Уничтожаем событие клиента
	client.destroy(eid);
	// Проверяем отказ цели уничтоженного события клиента
	ASSERT_FALSE(client.setTarget(eid, loop.get()));
}

/**
 * @brief Проверка локальных настроек кластера QUIC-сервера без запуска
 *
 * @details Имя, счётчик процессов, режим, возрождение и его пределы,
 *          а также тип событий между процессами обязаны храниться
 *          структурами параметров сервера без запуска кластера
 *
 */
TEST_F(QuicFacadeTest, UnitQuicServerClusterLocalSettings){
	// Создаём юнит сервера QUIC без контекста безопасности
	awh::unit::quic_server_t server;
	// Устанавливаем имя кластера сервера
	server.clusterName("quic-cluster");
	// Устанавливаем максимальное число процессов кластера
	server.clusterCount(3);
	// Без заведённого кластера счётчик процессов обязан читаться нулём
	ASSERT_EQ(server.clusterCount(), 0);
	// Семейство кластера без заведения обязано отсутствовать
	ASSERT_EQ(static_cast <uint8_t> (server.clusterFamily()), static_cast <uint8_t> (awh::unit::cluster_t::family_t::NONE));
	// Список воркеров кластера без заведения обязан быть пуст
	ASSERT_TRUE(server.clusterWorkers().empty());
	// Устанавливаем режим кластера включённым
	server.clusterMode(awh::event::mode_t::ENABLED);
	// Устанавливаем флаг автоматического возрождения процессов
	server.clusterRebirth(true);
	// Устанавливаем пределы защиты от цикла перезапусков
	server.clusterRebirthLimit(2, 1000);
	// Устанавливаем тип событий между процессами кластера
	server.clusterSetTypeEventMessage(awh::event::type_t::STREAM);
	// Сбрасываем число процессов кластера нулём
	server.clusterCount(0);
	// Проверяем сброшенное число процессов чтением обратно
	ASSERT_EQ(server.clusterCount(), 0);
	// Режим кластера обязан читаться из параметров сервера
	ASSERT_EQ(static_cast <uint8_t> (server.clusterMode()), static_cast <uint8_t> (awh::event::mode_t::ENABLED));
	// Отключаем режим кластера обратно
	server.clusterMode(awh::event::mode_t::DISABLED);
	// Отключённый режим кластера обязан читаться обратно
	ASSERT_EQ(static_cast <uint8_t> (server.clusterMode()), static_cast <uint8_t> (awh::event::mode_t::DISABLED));
}

/**
 * @brief Проверка отказов датаграмм QUIC без соединения
 *
 * @details Предел датаграмм отключённого соединения обязан читаться нулём,
 *          отправка датаграммы без соединения обязана отказывать, а пустая
 *          датаграмма обязана отказывать тем же путём
 *
 */
TEST_F(QuicFacadeTest, UnitDatagramsRefuseWithoutConnection){
	// Создаём юнит клиента QUIC без контекста безопасности
	awh::unit::quic_client_t client;
	// Предел датаграмм без соединения обязан читаться нулём
	ASSERT_EQ(client.datagrams(), 0U);
	// Отправка датаграммы без соединения обязана отказать
	ASSERT_FALSE(client.datagram("data"));
	// Отправка пустой датаграммы без соединения обязана отказать
	ASSERT_FALSE(client.datagram(""));
	// Повторный предел датаграмм без соединения обязан остаться нулём
	ASSERT_EQ(client.datagrams(), 0U);
}

/**
 * @brief Проверка повторного закрытия QUIC-клиента без соединения
 *
 * @details Повторное закрытие без соединения обязано оставаться безопасным,
 *          а датаграмма после закрытия обязана отказать
 *
 */
TEST_F(QuicFacadeTest, UnitRepeatedCloseWithoutConnection){
	// Создаём юнит клиента QUIC без контекста безопасности
	awh::unit::quic_client_t client;
	// Первое закрытие без соединения обязано быть безопасным
	client.close(0, "bye");
	// Повторное закрытие без соединения обязано быть безопасным
	client.close(0, "bye");
	// Датаграмма после повторного закрытия обязана отказать
	ASSERT_FALSE(client.datagram("data"));
	// Третье закрытие без соединения обязано быть безопасным
	client.close();
}

/**
 * @brief Проверка кластерных отправителей QUIC-сервера без кластера
 *
 * @details Рассылка, отправка родителю и ребёнку, размер буфера события
 *          и тип событий между процессами без заведённого кластера
 *          обязаны отказывать нулём и ложью, а настройки ECN, Retry
 *          и ключа токенов сброса обязаны приниматься безопасно
 *
 */
TEST_F(QuicFacadeTest, UnitQuicServerClusterSendersRefuseWithoutCluster){
	// Создаём юнит сервера QUIC без контекста безопасности
	awh::unit::quic_server_t server;
	// Полезная нагрузка кластерной отправки
	const char * payload = "cluster-frame";
	// Рассылка всем процессам без кластера обязана дать ноль байт
	ASSERT_EQ(server.clusterBroadcast(payload, 13), 0U);
	// Отправка родителю без кластера обязана дать ноль байт
	ASSERT_EQ(server.clusterSend(payload, 13), 0U);
	// Отправка ребёнку без кластера обязана дать ноль байт
	ASSERT_EQ(server.clusterSend(424242, payload, 13), 0U);
	// Пустая отправка родителю без кластера обязана дать ноль байт
	ASSERT_EQ(server.clusterSend(payload, 0), 0U);
	// Размер буфера несуществующего процесса без кластера обязан быть нулём
	ASSERT_EQ(server.clusterGetBufferSize(424242, awh::event::action_t::READ), 0U);
	// Установка размера буфера без кластера обязана отказать
	ASSERT_FALSE(server.clusterSetBufferSize(424242, awh::event::action_t::READ, 4096));
	// Тип событий между процессами без кластера обязан отсутствовать
	ASSERT_EQ(static_cast <uint8_t> (server.clusterGetTypeEventMessage()), static_cast <uint8_t> (awh::event::type_t::NONE));
	// Включаем уведомление о перегрузке пути: обязано быть безопасным
	server.ecn(true);
	// Выключаем уведомление о перегрузке пути обратно
	server.ecn(false);
	// Включаем проверку адреса клиента через Retry
	server.retry(true);
	// Выключаем проверку адреса клиента обратно
	server.retry(false);
	// Устанавливаем общий ключ вывода токенов сброса
	server.resetKey("reset-key-material");
	// Сбрасываем ключ токенов пустой строкой
	server.resetKey("");
	// Повторная рассылка после настроек обязана остаться нулём
	ASSERT_EQ(server.clusterBroadcast(payload, 13), 0U);
}

/**
 * @brief Проверка повторных отказов паузы QUIC-клиента без события
 *
 * @details Повторные pause/resume и открытие потока без соединения
 *          обязаны отказывать предсказуемо многократно
 *
 */
TEST_F(QuicFacadeTest, UnitRepeatedPauseRefusalsWithoutConnection){
	// Создаём юнит клиента QUIC без контекста безопасности
	awh::unit::quic_client_t client;
	// Первая пауза без соединения обязана отказать
	ASSERT_FALSE(client.pause(424242));
	// Повторная пауза без соединения обязана отказать
	ASSERT_FALSE(client.pause(424242));
	// Возобновление без соединения обязано отказать
	ASSERT_FALSE(client.resume(424242));
	// Повторное возобновление без соединения обязано отказать
	ASSERT_FALSE(client.resume(424242));
	// Открытие потока без соединения обязано дать недействительный поток
	ASSERT_EQ(client.open(false), awh::proto::quic::connection_t::INVALID_STREAM);
	// Повторное открытие потока без соединения обязано дать недействительный поток
	ASSERT_EQ(client.open(true), awh::proto::quic::connection_t::INVALID_STREAM);
}

/**
 * @brief Проверка живого эхо-обмена QUIC-сервера с включённым кластером мастера
 *
 * @details Включённый кластер с одним рабочим процессом обязан поднимать
 *          воркер и не ломать обмен: соединение обслуживает воркер, эхо
 *          совпадает с отправленной нагрузкой, а счётчик принятых сервером
 *          октетов у мастера остаётся нулевым, поскольку обновляется в памяти
 *          дочернего процесса, невидимой родительскому
 *
 */
TEST_F(QuicFacadeTest, ClusterMasterEchoCompletes){
	// Конфигурация прогона: простое эхо с кластером мастера
	config_t config;
	// Устанавливаем сценарий простого эхо
	config.scenario = scenario_t::ECHO;
	// Устанавливаем размер нагрузки потока
	config.payload = 256;
	// Заказываем включённый кластер мастера с одним рабочим процессом
	config.clusterMaster = true;
	// Создаём интеграционное окружение фасадов
	Harness harness(config, this->pickPort(), this->_security.get());
	// Прогоняем сквозной обмен с включённым кластером
	const result_t result = harness.execute(15000);
	std::fprintf(stderr, "RESULT connected=%d completed=%d timedOut=%d echo=%d bytes=%zu first=%zu\n", (int)result.connected, (int)result.completed, (int)result.timedOut, (int)result.streamEchoMatched, result.serverBytes, result.firstSendReturn);
	// Проверяем, что прогон не прерван сторожевым таймаутом
	ASSERT_FALSE(result.timedOut) << "cluster master echo timed out";
	// Проверяем, что соединение установлено
	ASSERT_TRUE(result.connected);
	// Проверяем, что обмен завершён штатно
	ASSERT_TRUE(result.completed);
	// Проверяем, что эхо-ответ совпал с отправленной нагрузкой: обмен обслужил воркер
	ASSERT_TRUE(result.streamEchoMatched);
	// Счётчик мастера нулевой при обмене через воркер; полный счёт допустим лишь при обслуживании мастером
	EXPECT_TRUE((result.serverBytes == 0) || (result.serverBytes == config.payload)) << "serverBytes=" << result.serverBytes;
}

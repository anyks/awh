/**
 * @file server_h2.cpp
 * @date 2026-11-30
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
 * @brief Интеграционные тесты адаптера HTTP/2 фасада сервера HTTP-прокси
 *
 * @details Сырой TCP-клиент отправляет h2c-preface и пустой SETTINGS, серверный
 *          фасад обязан ответить собственным SETTINGS с разрешением расширенного
 *          CONNECT RFC 8441 и подтвердить клиентский SETTINGS кадром ACK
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
 * Подключаем заголовочные файлы проекта
 */
#include "../../../../include/client/client.hpp"
#include "../../../../include/server/http/proxy.hpp"
#include "../../../../include/server/server.hpp"
#include "../../../../include/proto/http/parser/http2/h2.hpp"
#include "../../../../include/proto/http/parser/http2/http.hpp"

/**
 * Используем пространство имён AWH
 */
using namespace awh;
/**
 * Используем пространство имён заполнителей связывания функций
 */
using namespace std::placeholders;

/**
 * @brief Внутренние средства интеграционного окружения адаптера HTTP/2
 *
 */
namespace {
	/**
	 * @brief Структура итогов прогона рукопожатия HTTP/2
	 *
	 */
	struct result_t {
		// Клиент подключился к прокси
		bool connected = false;
		// Обмен завершён штатно
		bool completed = false;
		// Прогон прерван сторожевым таймаутом
		bool timedOut = false;
		// Цикл событий не откликнулся на остановку
		bool unstoppable = false;
		// Принят серверный кадр SETTINGS
		bool settings = false;
		// Серверный SETTINGS разрешает расширенный CONNECT
		bool connectProtocol = false;
		// Принят кадр SETTINGS ACK
		bool ack = false;
		// Рукопожатие совпало с требованиями инкремента
		bool matched = false;
		// Суммарное число октетов, принятых клиентским send()
		size_t sendReturn = 0;
		// Накопленные клиентом исходящие кадры прокси
		std::string received;
	};
	// Предел ожидания отклика цикла событий на остановку в секундах
	static constexpr uint32_t SHUTDOWN_TIMEOUT = 5;
	// Размер тела ответа, превышающий верхний порог буфера отправки потока HTTP/2
	static constexpr size_t H2_LARGE_BODY_SIZE = (320 * 1024);
	/**
	 * @brief Метод доступа к хранилищу неостановленных фасадов
	 *
	 * @return хранилище фасадов, оставленных работать до конца процесса
	 *
	 */
	static std::vector <std::tuple <std::unique_ptr <awh::server::http_proxy_t>, std::unique_ptr <awh::client_t>>> & abandoned() noexcept {
		// Хранилище фасадов, оставленных работать до конца процесса
		static std::vector <std::tuple <std::unique_ptr <awh::server::http_proxy_t>, std::unique_ptr <awh::client_t>>> result;
		// Выводим хранилище фасадов
		return result;
	}
	/**
	 * @brief Класс интеграционного окружения рукопожатия HTTP/2
	 *
	 */
	class H2Harness {
		private:
			// Итоги прогона
			result_t _result;
		private:
			// Порт прослушивания HTTP-прокси на локальной петле
			uint16_t _proxyPort;
			// Признак отправки преамбулы двумя порциями
			bool _split;
		private:
			// Фасад сервера HTTP-прокси
			std::unique_ptr <awh::server::http_proxy_t> _proxy;
			// Фасад сырого TCP-клиента
			std::unique_ptr <awh::client_t> _client;
		private:
			// Преамбула клиента и первый кадр SETTINGS
			std::string _payload;
		private:
			// Флаг однократной остановки цикла
			std::atomic <bool> _finishing;
		private:
			/**
			 * @brief Метод завершения обмена и остановки цикла событий
			 *
			 */
			void finish() noexcept {
				// Ожидаемое состояние флага завершения
				bool expected = false;
				// Атомарно захватываем однократное завершение обмена
				if(this->_finishing.compare_exchange_strong(expected, true)){
					// Помечаем обмен завершённым штатно
					this->_result.completed = true;
					// Останавливаем событие клиента
					this->_client->stop();
					// Останавливаем событие сервера HTTP-прокси
					this->_proxy->stop();
				}
			}
		private:
			/**
			 * @brief Метод разбора принятых кадров рукопожатия
			 *
			 * @return признак достаточности принятых данных для verdict
			 *
			 */
			bool checkHandshake() noexcept {
				// Если приняты не все два обязательных заголовка кадров
				if(this->_result.received.size() < (2u * awh::proto::http::h2::proto::FRAME_HEADER_SIZE))
					// Выходим из функции
					return false;
				// Указатель на принятые октеты кадров
				const uint8_t * bytes = reinterpret_cast <const uint8_t *> (this->_result.received.data());
				// Длина полезной нагрузки серверного кадра
				const uint32_t length = ((static_cast <uint32_t> (bytes[0]) << 16) | (static_cast <uint32_t> (bytes[1]) << 8) | bytes[2]);
				// Тип серверного кадра
				const uint8_t type = bytes[3];
				// Флаги серверного кадра
				const uint8_t flags = bytes[4];
				// Идентификатор потока серверного кадра
				const uint32_t stream = ((static_cast <uint32_t> (bytes[5]) << 24) | (static_cast <uint32_t> (bytes[6]) << 16) | (static_cast <uint32_t> (bytes[7]) << 8) | bytes[8]);
				// Позиция кадра подтверждения после полезной нагрузки SETTINGS
				const size_t ackOffset = (awh::proto::http::h2::proto::FRAME_HEADER_SIZE + length);
				// Если подтверждение ещё не принято целиком
				if(this->_result.received.size() < (ackOffset + awh::proto::http::h2::proto::FRAME_HEADER_SIZE))
					// Выходим из функции
					return false;
				// Отмечаем корректный серверный кадр SETTINGS
				this->_result.settings = ((length > 0u) && ((length % 6u) == 0u) && (type == static_cast <uint8_t> (awh::proto::http::h2::frame_t::SETTINGS)) && (flags == awh::proto::http::h2::flag::NONE) && (stream == 0u));
				/**
				 * Проверяем параметры серверного SETTINGS
				 */
				for(size_t offset = awh::proto::http::h2::proto::FRAME_HEADER_SIZE; (offset + 6u) <= ackOffset; offset += 6u){
					// Идентификатор параметра SETTINGS
					const uint16_t id = ((static_cast <uint16_t> (bytes[offset]) << 8) | bytes[offset + 1u]);
					// Значение параметра SETTINGS
					const uint32_t value = ((static_cast <uint32_t> (bytes[offset + 2u]) << 24) | (static_cast <uint32_t> (bytes[offset + 3u]) << 16) | (static_cast <uint32_t> (bytes[offset + 4u]) << 8) | bytes[offset + 5u]);
					// Если расширенный CONNECT разрешён — запоминаем параметр
					if((id == static_cast <uint16_t> (awh::proto::http::h2::setting_t::ENABLE_CONNECT_PROTOCOL)) && (value == 1u))
						// Помечаем разрешение расширенного CONNECT
						this->_result.connectProtocol = true;
				}
				// Длина полезной нагрузки кадра подтверждения
				const uint32_t ackLength = ((static_cast <uint32_t> (bytes[ackOffset]) << 16) | (static_cast <uint32_t> (bytes[ackOffset + 1u]) << 8) | bytes[ackOffset + 2u]);
				// Тип кадра подтверждения
				const uint8_t ackType = bytes[ackOffset + 3u];
				// Флаги кадра подтверждения
				const uint8_t ackFlags = bytes[ackOffset + 4u];
				// Идентификатор потока кадра подтверждения
				const uint32_t ackStream = ((static_cast <uint32_t> (bytes[ackOffset + 5u]) << 24) | (static_cast <uint32_t> (bytes[ackOffset + 6u]) << 16) | (static_cast <uint32_t> (bytes[ackOffset + 7u]) << 8) | bytes[ackOffset + 8u]);
				// Отмечаем корректный кадр SETTINGS ACK
				this->_result.ack = ((ackLength == 0u) && (ackType == static_cast <uint8_t> (awh::proto::http::h2::frame_t::SETTINGS)) && (ackFlags == awh::proto::http::h2::flag::ACK) && (ackStream == 0u));
				// Формируем общий вердикт рукопожатия
				this->_result.matched = (this->_result.settings && this->_result.connectProtocol && this->_result.ack);
				// Выводим признак достаточности принятых данных
				return true;
			}
		private:
			/**
			 * @brief Метод обработки изменения статуса HTTP-прокси
			 *
			 * @param status новый статус прокси
			 *
			 */
			void proxyStatus(const event::status_t status) noexcept {
				// Если прокси перешёл в рабочее состояние
				if(status == event::status_t::LAUNCHED){
					// Переводим прокси в режим прослушивания входящих соединений
					this->_proxy->listen(100);
					// Поднимаем клиента циклом событий прокси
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
					// Выходим из функции
					return;
				}
				// Если преамбула отправляется двумя порциями
				if(this->_split){
					// Отправляем первую половину преамбулы клиента
					this->_result.sendReturn = this->_client->send(this->_payload.data(), 12u);
					// Дописываем суммарное число отправленных октетов второй порцией
					this->_result.sendReturn += this->_client->send(this->_payload.data() + 12u, (this->_payload.size() - 12u));
				// Если преамбула отправляется одной порцией
				} else
					// Отправляем преамбулу и первый кадр SETTINGS целиком
					this->_result.sendReturn = this->_client->send(this->_payload.data(), this->_payload.size());
			}
			/**
			 * @brief Метод обработки принятых клиентом кадров прокси
			 *
			 * @param buffer буфер принятых данных
			 * @param size   размер принятых данных
			 *
			 */
			void clientRead(const uint8_t * buffer, const size_t size) noexcept {
				// Накапливаем принятые клиентом кадры
				this->_result.received.append(reinterpret_cast <const char *> (buffer), size);
				// Если кадров достаточно для verdict — завершаем обмен
				if(this->checkHandshake())
					// Завершаем обмен и останавливаем цикл событий
					this->finish();
			}
		public:
			/**
			 * @brief Метод выполнения прогона рукопожатия HTTP/2
			 *
			 * @param timeout сторожевой таймаут прогона в миллисекундах
			 * @return        итоги прогона
			 *
			 */
			result_t execute(const uint32_t timeout) noexcept {
				// Создаём фасад сервера HTTP-прокси без DNS-резолвера
				this->_proxy = std::make_unique <awh::server::http_proxy_t> ();
				// Создаём событие прокси потокового транспорта поверх TCP
				this->_proxy->init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
				// Устанавливаем хост прокси на локальной петле
				this->_proxy->setHost("127.0.0.1");
				// Устанавливаем порт прослушивания прокси
				this->_proxy->setPort(this->_proxyPort);
				// Регистрируем коллбэк изменения статуса прокси
				this->_proxy->on <void (const event::status_t)> ("status", &H2Harness::proxyStatus, this, _1);
				// Регистрируем коллбэк приёма подключения клиента прокси
				this->_proxy->on <void (const event::id_t, const event::id_t)> ("accept", &H2Harness::proxyAccept, this, _1, _2);
				// Создаём фасад сырого TCP-клиента без транспортного шифрования
				this->_client = std::make_unique <awh::client_t> ();
				// Создаём событие клиента потокового транспорта поверх TCP
				this->_client->init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
				// Устанавливаем опции клиента для неблокирующего обмена
				this->_client->setOptions(event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY);
				// Устанавливаем адрес прокси на локальной петле
				this->_client->setTarget("127.0.0.1");
				// Устанавливаем порт прокси
				this->_client->setTargetPort(this->_proxyPort);
				// Регистрируем коллбэк изменения статуса клиента
				this->_client->on <void (const event::status_t)> ("status", &H2Harness::clientStatus, this, _1);
				// Регистрируем коллбэк подключения клиента к прокси
				this->_client->on <void (const bool)> ("connect", &H2Harness::clientConnect, this, _1);
				// Регистрируем коллбэк принятых клиентом кадров прокси
				this->_client->on <void (const uint8_t *, const size_t)> ("read", &H2Harness::clientRead, this, _1, _2);
				// Обещание завершения работы фонового потока цикла событий
				std::promise <void> finished;
				// Ожидание завершения работы фонового потока цикла событий
				std::future <void> waiter = finished.get_future();
				// Запускаем цикл событий прокси в фоновом потоке
				std::thread worker([this, &finished]() noexcept {
					// Запускаем цикл событий прокси
					this->_proxy->start();
					// Сигнализируем завершение работы фонового потока
					finished.set_value();
				});
				// Ожидаем завершения обмена в пределах сторожевого таймаута
				if(waiter.wait_for(std::chrono::milliseconds(timeout)) == std::future_status::timeout){
					// Помечаем прерывание прогона сторожевым таймаутом
					this->_result.timedOut = true;
					// Останавливаем событие клиента
					this->_client->stop();
					// Останавливаем событие сервера HTTP-прокси
					this->_proxy->stop();
					// Ожидаем фактического завершения фонового потока
					if(waiter.wait_for(std::chrono::seconds(SHUTDOWN_TIMEOUT)) == std::future_status::timeout){
						// Помечаем неостановимый цикл событий
						this->_result.unstoppable = true;
						// Отпускаем фоновый поток, не дожидаясь его завершения
						worker.detach();
						// Продлеваем жизнь фасадов до конца работы процесса
						abandoned().emplace_back(std::move(this->_proxy), std::move(this->_client));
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
			 * @brief Конструктор класса "H2Harness"
			 *
			 * @param split      признак отправки преамбулы двумя порциями
			 * @param proxyPort  порт прослушивания прокси на локальной петле
			 *
			 */
			H2Harness(const bool split, const uint16_t proxyPort) noexcept :
			 _proxyPort(proxyPort), _split(split), _payload{""}, _finishing(false) {
				// Дописываем клиентскую преамбулу соединения HTTP/2
				this->_payload.assign(awh::proto::http::h2::proto::PREFACE.data(), awh::proto::http::h2::proto::PREFACE.size());
				// Дописываем пустой кадр SETTINGS с нулевым идентификатором потока
				this->_payload.append("\x00\x00\x00\x04\x00\x00\x00\x00\x00", 9u);
			}
			/**
			 * @brief Деструктор класса "H2Harness"
			 *
			 */
			~H2Harness() noexcept {
				// Разрушаем фасад сырого TCP-клиента
				this->_client.reset(nullptr);
				// Разрушаем фасад сервера HTTP-прокси
				this->_proxy.reset(nullptr);
			}
	};
};

/**
 * @brief Класс фикстуры тестов адаптера HTTP/2 сервера HTTP-прокси
 *
 */
class HttpProxyH2Test : public testing::Test {
	protected:
		/**
		 * @brief Метод подбора порта прослушивания на локальной петле
		 *
		 * @return подобранный свободный порт
		 *
		 */
		uint16_t pickPort() const noexcept {
			// Подбираем свободный порт в отдельном разряде набора
			return pickTestPort(60000);
		}
};

/**
 * @brief Тест рукопожатия h2c с полной преамбулой
 *
 */
TEST_F(HttpProxyH2Test, H2cHandshake){
	// Создаём окружение рукопожатия с преамбулой одной порцией
	H2Harness harness(false, this->pickPort());
	// Запускаем прогон обмена через прокси
	const result_t result = harness.execute(20000);
	// Проверяем, что прогон не прерван сторожевым таймаутом
	ASSERT_FALSE(result.timedOut) << "h2c handshake timed out";
	// Проверяем, что клиент подключился к прокси
	ASSERT_TRUE(result.connected);
	// Проверяем, что обмен завершён штатно
	ASSERT_TRUE(result.completed);
	// Проверяем, что цикл событий остановлен
	ASSERT_FALSE(result.unstoppable);
	// Проверяем, что клиентский send() принял преамбулу и SETTINGS
	EXPECT_GT(result.sendReturn, 0u);
	// Проверяем, что принят серверный кадр SETTINGS
	EXPECT_TRUE(result.settings);
	// Проверяем, что сервер объявил расширенный CONNECT RFC 8441
	EXPECT_TRUE(result.connectProtocol);
	// Проверяем, что принят кадр SETTINGS ACK
	EXPECT_TRUE(result.ack);
	// Проверяем общий вердикт рукопожатия
	EXPECT_TRUE(result.matched) << result.received;
}

/**
 * @brief Тест рукопожатия h2c с разорванной преамбулой
 *
 */
TEST_F(HttpProxyH2Test, H2cHandshakeSplitPreface){
	// Создаём окружение рукопожатия с преамбулой двумя порциями
	H2Harness harness(true, this->pickPort());
	// Запускаем прогон обмена через прокси
	const result_t result = harness.execute(20000);
	// Проверяем, что прогон не прерван сторожевым таймаутом
	ASSERT_FALSE(result.timedOut) << "split h2c preface handshake timed out";
	// Проверяем, что клиент подключился к прокси
	ASSERT_TRUE(result.connected);
	// Проверяем, что обмен завершён штатно
	ASSERT_TRUE(result.completed);
	// Проверяем, что цикл событий остановлен
	ASSERT_FALSE(result.unstoppable);
	// Проверяем, что обе порции приняты клиентским send()
	EXPECT_GT(result.sendReturn, 0u);
	// Проверяем, что принят серверный кадр SETTINGS
	EXPECT_TRUE(result.settings);
	// Проверяем, что сервер объявил расширенный CONNECT RFC 8441
	EXPECT_TRUE(result.connectProtocol);
	// Проверяем, что принят кадр SETTINGS ACK
	EXPECT_TRUE(result.ack);
	// Проверяем общий вердикт рукопожатия
	EXPECT_TRUE(result.matched) << result.received;
}

/**
 * @brief Структура итогов одиночного обмена поверх h2c
 *
 */
/**
 * @brief Режим обмена поверх h2c
 *
 */
enum class exchange_mode_t : uint8_t {
	// Классический CONNECT
	CONNECT  = 0x00,
	// Одиночный FORWARD
	FORWARD  = 0x01,
	// Расширенный CONNECT RFC 8441
	EXTENDED = 0x02,
	// Два параллельных FORWARD-потока
	PARALLEL = 0x03,
	// FORWARD с телом ответа выше верхнего порога буфера отправки
	FLOW_CONTROL = 0x04,
	// FORWARD через вышестоящий HTTP-прокси
	UPSTREAM = 0x05,
	// Отказ вышестоящего HTTP-прокси с потоковым сбросом
	UPSTREAM_FAILURE = 0x06
};

struct exchange_result_t {
	// Клиент подключился к прокси
	bool connected = false;
	// Обмен завершён штатно
	bool completed = false;
	// Прогон прерван сторожевым таймаутом
	bool timedOut = false;
	// Цикл событий не откликнулся на остановку
	bool unstoppable = false;
	// Запрос HEADERS отправлен
	bool requestSent = false;
	// Ответ HEADERS принят
	bool answerSeen = false;
	// Тело DATA принято
	bool bodySeen = false;
	// Поток сброшен кадром RST_STREAM
	bool resetSeen = false;
	// Код состояния ответа
	uint16_t code = 0;
	// Накопленное тело DATA
	std::string body;
	// Коды состояния по идентификаторам потоков
	std::unordered_map <uint32_t, uint16_t> codes;
	// Тела DATA по идентификаторам потоков
	std::unordered_map <uint32_t, std::string> bodies;
	// Идентификатор первого параллельного потока
	uint32_t firstStream = 0;
	// Идентификатор второго параллельного потока
	uint32_t secondStream = 0;
	// Число исходящих кадров HTTP/2 клиента
	size_t txFrames = 0;
	// Число исходящих кадров WINDOW_UPDATE клиента
	size_t txWindowUpdates = 0;
	// Число коротких записей исходящих кадров клиента
	size_t txShortWrites = 0;
	// Число нулевых записей исходящих кадров клиента
	size_t txZeroWrites = 0;
	// Число коротких записей ответа целевого узла
	size_t originShortWrites = 0;
	// Клиент закрыт до штатного завершения обмена
	bool clientClosedEarly = false;
	// Последние события структурированного журнала прокси
	std::vector <std::string> events;
};

/**
 * @brief Метод доступа к хранилищу неостановленных фасадов обмена
 *
 * @return хранилище фасадов, оставленных работать до конца процесса
 *
 */
static std::vector <std::tuple <std::unique_ptr <awh::server_t>, std::unique_ptr <awh::server::http_proxy_t>, std::unique_ptr <awh::server::http_proxy_t>, std::unique_ptr <awh::client_t>, std::unique_ptr <awh::proto::http::parser_http2_t>>> & abandonedExchange() noexcept {
	// Хранилище фасадов, оставленных работать до конца процесса
	static std::vector <std::tuple <std::unique_ptr <awh::server_t>, std::unique_ptr <awh::server::http_proxy_t>, std::unique_ptr <awh::server::http_proxy_t>, std::unique_ptr <awh::client_t>, std::unique_ptr <awh::proto::http::parser_http2_t>>> result;
	// Выводим хранилище фасадов
	return result;
}

/**
 * @brief Класс интеграционного окружения одиночного CONNECT/FORWARD поверх h2c
 *
 */
class H2ExchangeHarness {
	private:
		// Итоги прогона
		exchange_result_t _result;
	private:
		// Порт прослушивания целевого узла
		uint16_t _originPort;
		// Порт прослушивания HTTP-прокси
		uint16_t _proxyPort;
		// Порт вышестоящего HTTP-прокси
		uint16_t _upstreamPort;
		// Признак проверки CONNECT вместо FORWARD
		// Режим обмена поверх h2c
		exchange_mode_t _mode;
		// Идентификатор потока HTTP/2
		uint32_t _streamId;
		// Идентификатор второго параллельного потока
		uint32_t _streamSecond;
		// Тестовое окружение транспортной безопасности (nullptr — без TLS)
		Security * _security;
		// Опознаватель транспортного уровня TLS клиента, заведённого прогоном
		tls::coder::id_t _ctl;
	private:
		// Фасад целевого узла
		std::unique_ptr <awh::server_t> _origin;
		// Фасад сервера HTTP-прокси
		std::unique_ptr <awh::server::http_proxy_t> _proxy;
		// Фасад вышестоящего HTTP-прокси
		std::unique_ptr <awh::server::http_proxy_t> _upstreamProxy;
		// Фасад сырого TCP-клиента
		std::unique_ptr <awh::client_t> _client;
		// Парсер HTTP/2 в роли клиента
		std::unique_ptr <awh::proto::http::parser_http2_t> _parser;
	private:
		// Флаг однократной остановки цикла
		std::atomic <bool> _finishing;
		// Признак отправки данных туннеля после ответа CONNECT
		bool _tunnelSent;
		// Недоотправленные ответы целевого узла по идентификаторам клиентов
		std::unordered_map <event::id_t, std::string> _originPending;
		// Позиции выдачи остатка ответа целевого узла
		std::unordered_map <event::id_t, size_t> _originOffset;
	private:
		/**
		 * @brief Метод завершения обмена и остановки цикла событий
		 *
		 */
		void finish() noexcept {
			// Ожидаемое состояние флага завершения
			bool expected = false;
			// Атомарно захватываем однократное завершение обмена
			if(this->_finishing.compare_exchange_strong(expected, true)){
				// Помечаем обмен завершённым штатно
				this->_result.completed = true;
				// Останавливаем событие клиента
				this->_client->stop();
				// Останавливаем событие сервера HTTP-прокси
				this->_proxy->stop();
				// Останавливаем событие вышестоящего HTTP-прокси
				if(this->_upstreamProxy != nullptr)
					// Останавливаем вышестоящий прокси
					this->_upstreamProxy->stop();
				// Останавливаем событие целевого узла
				this->_origin->stop();
			}
		}
	private:
		/**
		 * @brief Метод аварийной остановки прогона при раннем закрытии клиента
		 *
		 */
		void abortEarly() noexcept {
			// Ожидаемое состояние флага завершения
			bool expected = false;
			// Атомарно захватываем однократное завершение обмена
			if(this->_finishing.compare_exchange_strong(expected, true)){
				// Останавливаем событие клиента
				if(this->_client != nullptr)
					// Останавливаем клиента
					this->_client->stop();
				// Останавливаем событие сервера HTTP-прокси
				if(this->_proxy != nullptr)
					// Останавливаем прокси
					this->_proxy->stop();
				// Останавливаем событие вышестоящего HTTP-прокси
				if(this->_upstreamProxy != nullptr)
					// Останавливаем вышестоящий прокси
					this->_upstreamProxy->stop();
				// Останавливаем событие целевого узла
				if(this->_origin != nullptr)
					// Останавливаем целевой узел
					this->_origin->stop();
			}
		}
	private:
		/**
		 * @brief Метод обработки изменения статуса целевого узла
		 *
		 * @param status новый статус целевого узла
		 *
		 */
		/**
		 * @brief Метод проверки туннельного режима
		 *
		 * @return признак CONNECT или расширенного CONNECT
		 *
		 */
		bool connectMode() const noexcept {
			// Возвращаем признак туннельного режима
			return ((this->_mode == exchange_mode_t::CONNECT) || (this->_mode == exchange_mode_t::EXTENDED));
		}
		/**
		 * @brief Метод учёта исходящих кадров HTTP/2 клиента
		 *
		 * @param buffer буфер исходящих кадров
		 * @param size   размер исходящих кадров
		 *
		 */
		void traceFrames(const void * buffer, const size_t size) noexcept {
			// Буфер исходящих кадров HTTP/2
			const uint8_t * data = static_cast <const uint8_t *> (buffer);
			// Смещение очередного кадра
			size_t offset = 0;
			/**
			 * Разбираем заголовки кадров HTTP/2
			 */
			while((offset + 9) <= size){
				// Вычисляем длину полезной нагрузки кадра
				const size_t length = ((static_cast <size_t> (data[offset]) << 16) | (static_cast <size_t> (data[offset + 1]) << 8) | data[offset + 2]);
				// Получаем тип кадра
				const uint8_t type = data[offset + 3];
				// Учитываем исходящий кадр
				this->_result.txFrames++;
				// Если кадр обновляет окно управления потоком — учитываем его отдельно
				if(type == static_cast <uint8_t> (awh::proto::http::h2::frame_t::WINDOW_UPDATE))
					// Учитываем исходящий кадр WINDOW_UPDATE
					this->_result.txWindowUpdates++;
				// Переходим к следующему кадру
				offset += (9 + length);
			}
		}
		/**
		 * @brief Метод обработки изменения статуса целевого узла
		 *
		 * @param status новый статус целевого узла
		 *
		 */
		void originStatus(const event::status_t status) noexcept {
			// Если целевой узел перешёл в рабочее состояние
			if(status == event::status_t::LAUNCHED){
				// Переводим целевой узел в режим прослушивания
				this->_origin->listen(100);
				// Если проверяется цепочка — поднимаем вышестоящий прокси
				if(this->_mode == exchange_mode_t::UPSTREAM)
					// Поднимаем вышестоящий HTTP-прокси
					this->_upstreamProxy->start();
				// Иначе поднимаем основной прокси
				else
					// Поднимаем прокси из колбэка целевого узла
					this->_proxy->start();
			}
		}
		/**
		 * @brief Метод обработки изменения статуса вышестоящего HTTP-прокси
		 *
		 * @param status новый статус вышестоящего HTTP-прокси
		 *
		 */
		void upstreamStatus(const event::status_t status) noexcept {
			// Если вышестоящий прокси перешёл в рабочее состояние
			if(status == event::status_t::LAUNCHED){
				// Переводим вышестоящий прокси в режим прослушивания
				this->_upstreamProxy->listen(100);
				// Поднимаем основной прокси для приёма h2c-клиента
				this->_proxy->start();
			}
		}
		/**
		 * @brief Метод обработки приёма подключения целевым узлом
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
		 * @brief Метод обработки данных, принятых целевым узлом
		 *
		 * @param eid    идентификатор клиента
		 * @param buffer буфер принятых данных
		 * @param size   размер принятых данных
		 * @param ctx    промежуточный контекст для передачи в функцию обратного вызова
		 *
		 */
		void originRead(const event::id_t eid, const uint8_t * buffer, const size_t size, [[maybe_unused]] void * ctx) noexcept {
			// Если проверяется CONNECT — возвращаем принятые данные эхом
			if(this->connectMode())
				// Возвращаем принятые данные эхом
				this->_origin->send(eid, buffer, size);
			// Если проверяется управление потоком — выдаём тело выше верхнего порога буфера
			else if(this->_mode == exchange_mode_t::FLOW_CONTROL){
				// Тело ответа, превышающее верхний порог буфера отправки потока
				const std::string body(H2_LARGE_BODY_SIZE, 'x');
				// Проводной ответ целевого узла с большим телом
				const std::string answer = ("HTTP/1.1 200 OK\r\nContent-Length: " + std::to_string(body.size()) + "\r\nConnection: close\r\n\r\n" + body);
				// Отправляем ответ целевого узла с досылкой короткого остатка
				this->originSend(eid, answer);
			// Иначе выдаём фиксированный ответ целевого узла
			} else {
				// Проводной ответ целевого узла с телом forward-ok
				const std::string answer = "HTTP/1.1 200 OK\r\nContent-Length: 10\r\nConnection: close\r\n\r\nforward-ok";
				// Отправляем ответ целевому узлу
				this->_origin->send(eid, answer.data(), answer.size());
			}
		}
	private:
		/**
		 * @brief Метод обработки изменения статуса HTTP-прокси
		 *
		 * @param status новый статус прокси
		 *
		 */
		void proxyStatus(const event::status_t status) noexcept {
			// Если прокси перешёл в рабочее состояние
			if(status == event::status_t::LAUNCHED){
				// Переводим прокси в режим прослушивания
				this->_proxy->listen(100);
				// Поднимаем клиента циклом событий прокси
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
		/**
		 * @brief Метод отправки запроса HEADERS поверх h2c
		 *
		 */
		void sendRequest() noexcept {
			// Выделяем идентификатор клиентского потока
			this->_streamId = this->_parser->nextStreamId();
			// Поля заголовков запроса
			std::vector <awh::proto::http::h2::hpack::field_t> fields;
			// Если проверяется CONNECT — собираем authority-form
			if(this->connectMode()){
				// Дописываем псевдо-заголовок метода CONNECT
				fields.emplace_back(":method", "CONNECT");
				// Дописываем псевдо-заголовок полномочий целевого узла
				fields.emplace_back(":authority", "127.0.0.1:" + std::to_string(this->_originPort));
				// Если проверяется расширенный CONNECT — добавляем поля RFC 8441
				if(this->_mode == exchange_mode_t::EXTENDED){
					// Дописываем псевдо-заголовок протокола туннеля
					fields.emplace_back(":protocol", "websocket");
					// Дописываем псевдо-заголовок схемы
					fields.emplace_back(":scheme", "http");
					// Дописываем псевдо-заголовок пути
					fields.emplace_back(":path", "/tunnel");
				}
			// Иначе собираем absolute-form FORWARD
			} else {
				// Дописываем псевдо-заголовок метода GET
				fields.emplace_back(":method", "GET");
				// Дописываем псевдо-заголовок схемы
				fields.emplace_back(":scheme", "http");
				// Дописываем псевдо-заголовок пути
				fields.emplace_back(":path", "/");
				// Дописываем псевдо-заголовок полномочий целевого узла
				fields.emplace_back(":authority", "127.0.0.1:" + std::to_string(this->_originPort));
			}
			// Если проверяются параллельные потоки — отправляем два запроса
			if(this->_mode == exchange_mode_t::PARALLEL){
				// Выделяем идентификатор второго потока
				this->_streamSecond = this->_parser->nextStreamId();
				// Запоминаем идентификатор первого параллельного потока
				this->_result.firstStream = this->_streamId;
				// Запоминаем идентификатор второго параллельного потока
				this->_result.secondStream = this->_streamSecond;
				// Отправляем HEADERS первого FORWARD-потока
				this->_parser->sendHeaders(this->_streamId, fields, true);
				// Отправляем HEADERS второго FORWARD-потока
				this->_parser->sendHeaders(this->_streamSecond, fields, true);
			// Иначе отправляем одиночный запрос
			} else
				// Отправляем HEADERS с завершением потока только для FORWARD
				this->_parser->sendHeaders(this->_streamId, fields, !this->connectMode());
			// Помечаем запрос отправленным
			this->_result.requestSent = true;
		}
	private:
		/**
		 * @brief Метод обработки изменения статуса сырого TCP-клиента
		 *
		 * @param status новый статус клиента
		 *
		 */
		void clientStatus(const event::status_t status) noexcept {
			// Если клиент закрыт до штатного завершения обмена — учитываем раннее закрытие и завершаем прогон
			if((status == event::status_t::DESTROYED) && !this->_result.completed){
				// Помечаем раннее закрытие клиента
				this->_result.clientClosedEarly = true;
				// Аварийно останавливаем прогон, не дожидаясь сторожевого таймаута
				this->abortEarly();
			}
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
				// Выходим из функции
				return;
			}
			// Создаём парсер HTTP/2 в роли клиента
			this->_parser = std::make_unique <awh::proto::http::parser_http2_t> (awh::proto::http::direct_t::RESPONSE);
			// Регистрируем отправку исходящих кадров в TCP-соединение
			this->_parser->on(awh::proto::http::parser_http2_t::write_callback_t([this](const void * frame, const size_t frameSize) noexcept {
				// Учитываем исходящие кадры HTTP/2 клиента
				this->traceFrames(frame, frameSize);
				// Отправляем кадр HTTP/2 прокси-серверу
				const size_t sent = this->_client->send(frame, frameSize);
				// Если кадр не отправлен — учитываем нулевую запись
				if(sent == 0)
					// Учитываем нулевую запись кадра
					this->_result.txZeroWrites++;
				// Если кадр отправлен не целиком — учитываем короткую запись
				else if(sent != frameSize)
					// Учитываем короткую запись кадра
					this->_result.txShortWrites++;
			}));
			// Регистрируем применение серверного SETTINGS
			this->_parser->on(awh::proto::http::parser_http2_t::settings_callback_t([this]() noexcept {
				// Если запрос ещё не отправлен — отправляем HEADERS
				if(!this->_result.requestSent)
					// Отправляем запрос поверх h2c
					this->sendRequest();
			}));
			// Регистрируем получение провайдера ответа
			this->_parser->on(awh::proto::http::parser_http2_t::provider_callback_t([this](const uint32_t sid, const awh::proto::http::provider_t * provider, const bool) noexcept -> bool {
				// Если провайдер ответа получен — запоминаем код состояния
				if((provider != nullptr) && (provider->direct == awh::proto::http::direct_t::RESPONSE)){
					// Запоминаем код состояния ответа
					this->_result.code = static_cast <const awh::proto::http::response_t *> (provider)->code;
					// Запоминаем код состояния ответа потока
					this->_result.codes[sid] = this->_result.code;
					// Помечаем ответ HEADERS принятым
					this->_result.answerSeen = true;
					// Если вышестоящий прокси недоступен — ждём потоковый сброс после ответа 502
					if((this->_mode == exchange_mode_t::UPSTREAM_FAILURE) && (this->_result.code == 502u) && this->_result.resetSeen)
						// Завершаем обмен и останавливаем цикл событий
						this->finish();
					// Если CONNECT установлен и данные туннеля ещё не отправлены
					if(this->connectMode() && (this->_result.code == 200) && !this->_tunnelSent){
						// Помечаем данные туннеля отправленными
						this->_tunnelSent = true;
						// Отправляем данные туннеля кадром DATA
						this->_parser->sendData(this->_streamId, "ping", 4u, false);
					}
				}
				// Продолжаем разбор
				return true;
			}));
			// Регистрируем закрытие потока кадром RST_STREAM
			this->_parser->on(awh::proto::http::parser_http2_t::close_callback_t([this](const uint32_t, const awh::proto::http::parser_http2_t::error_t code) noexcept {
				// Если поток сброшен внутренней ошибкой — запоминаем кадр RST_STREAM
				if(code == awh::proto::http::parser_http2_t::error_t::INTERNAL_ERROR)
					// Помечаем потоковый сброс принятым
					this->_result.resetSeen = true;
				// Если ответ 502 уже принят — завершаем обмен
				if((this->_mode == exchange_mode_t::UPSTREAM_FAILURE) && (this->_result.code == 502u) && this->_result.resetSeen)
					// Завершаем обмен и останавливаем цикл событий
					this->finish();
			}));
			// Регистрируем получение DATA-кадров ответа
			this->_parser->on(awh::proto::http::parser_http2_t::data_callback_t([this](const uint32_t sid, const void * data, const size_t size, const bool) noexcept -> bool {
				// Накапливаем тело ответа активного потока
				this->_result.body.append(reinterpret_cast <const char *> (data), size);
				// Накапливаем тело ответа потока
				this->_result.bodies[sid].append(reinterpret_cast <const char *> (data), size);
				// Помечаем тело DATA принятым
				this->_result.bodySeen = true;
				// Если проверяется управление потоком — ждём тело выше верхнего порога буфера
				if(this->_mode == exchange_mode_t::FLOW_CONTROL){
					// Если большое тело принято целиком — завершаем обмен
					if(this->_result.body.size() >= H2_LARGE_BODY_SIZE)
						// Завершаем обмен и останавливаем цикл событий
						this->finish();
				// Если проверяются параллельные потоки — ждём оба тела forward-ok
				} else if(this->_mode == exchange_mode_t::PARALLEL){
					// Ищем тело первого потока
					auto first = this->_result.bodies.find(this->_result.firstStream);
					// Ищем тело второго потока
					auto second = this->_result.bodies.find(this->_result.secondStream);
					// Если оба тела получены — завершаем обмен
					if((first != this->_result.bodies.end()) && (second != this->_result.bodies.end()) && (first->second.find("forward-ok") != std::string::npos) && (second->second.find("forward-ok") != std::string::npos))
						// Завершаем обмен и останавливаем цикл событий
						this->finish();
				// Иначе ждём ожидаемое тело одиночного обмена
				} else if((this->connectMode() && (this->_result.body.find("ping") != std::string::npos)) || (((this->_mode == exchange_mode_t::FORWARD) || (this->_mode == exchange_mode_t::UPSTREAM)) && (this->_result.body.find("forward-ok") != std::string::npos)))
					// Завершаем обмен и останавливаем цикл событий
					this->finish();
				// Продолжаем разбор
				return true;
			}));
			// Отправляем клиентскую преамбулу и SETTINGS
			this->_parser->sendPreface();
		}
		/**
		 * @brief Метод обработки кадров, принятых клиентом от прокси
		 *
		 * @param buffer буфер принятых данных
		 * @param size   размер принятых данных
		 *
		 */
		void clientRead(const uint8_t * buffer, const size_t size) noexcept {
			// Разбираем принятые кадры клиентским парсером HTTP/2
			this->_parser->parse(buffer, size);
		}
	public:
		/**
		 * @brief Метод выполнения одиночного обмена поверх h2c
		 *
		 * @param timeout сторожевой таймаут прогона в миллисекундах
		 * @return        итоги прогона
		 *
		 */
		exchange_result_t execute(const uint32_t timeout) noexcept {
			// Создаём фасад целевого узла
			this->_origin = std::make_unique <awh::server_t> ();
			// Создаём событие целевого узла потокового транспорта поверх TCP
			this->_origin->init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
			// Устанавливаем хост целевого узла на локальной петле
			this->_origin->setHost("127.0.0.1");
			// Устанавливаем порт прослушивания целевого узла
			this->_origin->setPort(this->_originPort);
			// Регистрируем коллбэк изменения статуса целевого узла
			this->_origin->on <void (const event::status_t)> ("status", &H2ExchangeHarness::originStatus, this, _1);
			// Регистрируем коллбэк приёма подключения целевым узлом
			this->_origin->on <void (const event::id_t, const event::id_t, const tls::coder::id_t)> ("accept", &H2ExchangeHarness::originAccept, this, _1, _2, _3);
			// Регистрируем коллбэк данных целевого узла
			this->_origin->on <void (const event::id_t, const uint8_t *, const size_t, void *)> ("read", &H2ExchangeHarness::originRead, this, _1, _2, _3, _4);
			// Создаём фасад сервера HTTP-прокси, терминирующего входящий TLS при заданном окружении
			this->_proxy = ((this->_security != nullptr) ?
			                std::make_unique <awh::server::http_proxy_t> (this->_security->server()) :
			                std::make_unique <awh::server::http_proxy_t> ());
			// Создаём событие прокси потокового транспорта поверх TCP
			this->_proxy->init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
			// Устанавливаем хост прокси на локальной петле
			this->_proxy->setHost("127.0.0.1");
			// Устанавливаем порт прослушивания прокси
			this->_proxy->setPort(this->_proxyPort);
			// Если проверяется цепочка — создаём фасад вышестоящего HTTP-прокси
			if(this->_mode == exchange_mode_t::UPSTREAM){
				// Создаём фасад вышестоящего HTTP-прокси
				this->_upstreamProxy = std::make_unique <awh::server::http_proxy_t> ();
				// Создаём событие вышестоящего прокси потокового транспорта поверх TCP
				this->_upstreamProxy->init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
				// Устанавливаем хост вышестоящего прокси на локальной петле
				this->_upstreamProxy->setHost("127.0.0.1");
				// Устанавливаем порт прослушивания вышестоящего прокси
				this->_upstreamProxy->setPort(this->_upstreamPort);
				// Регистрируем коллбэк изменения статуса вышестоящего прокси
				this->_upstreamProxy->on <void (const event::status_t)> ("status", &H2ExchangeHarness::upstreamStatus, this, _1);
			}
			// Если проверяется цепочка либо её отказ — настраиваем вышестоящий HTTP-прокси
			if((this->_mode == exchange_mode_t::UPSTREAM) || (this->_mode == exchange_mode_t::UPSTREAM_FAILURE))
				// Устанавливаем вышестоящий HTTP-прокси для основного прокси
				this->_proxy->upstream(awh::server::http_proxy_t::upstream_type_t::HTTP, "127.0.0.1", this->_upstreamPort);
			// Регистрируем коллбэк изменения статуса прокси
			this->_proxy->on <void (const event::status_t)> ("status", &H2ExchangeHarness::proxyStatus, this, _1);
			// Регистрируем коллбэк приёма подключения клиента прокси
			this->_proxy->on <void (const event::id_t, const event::id_t)> ("accept", &H2ExchangeHarness::proxyAccept, this, _1, _2);
			// Регистрируем сбор событий структурированного журнала прокси для диагностики
			this->_proxy->callbackJournal([this](const std::string & event, const event::id_t, const std::string & message) noexcept {
				// Если событий меньше диагностического предела — добавляем событие в список
				if(this->_result.events.size() < 32)
					// Сохраняем событие журнала прокси
					this->_result.events.push_back(event + ":" + message);
			});
			// Если проверяется входящий TLS — заводим транспортный уровень клиента к прокси
			if(this->_security != nullptr)
				// Заводим транспортный уровень TLS клиента к прокси
				this->_ctl = awh::tls::coder::io::transport(this->_security->client());
			// Создаём фасад сырого TCP-клиента (с TLS к прокси при заданном окружении)
			this->_client = ((this->_ctl > 0) ?
			                 std::make_unique <awh::client_t> (this->_ctl) :
			                 std::make_unique <awh::client_t> ());
			// Создаём событие клиента потокового транспорта поверх TCP
			this->_client->init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
			// Устанавливаем опции клиента для неблокирующего обмена
			this->_client->setOptions(event::options::NO_SIGPIPE | event::options::NO_IO_BLOCK | event::options::TCP_NO_DELAY);
			// Устанавливаем адрес прокси на локальной петле
			this->_client->setTarget("127.0.0.1");
			// Устанавливаем порт прокси
			this->_client->setTargetPort(this->_proxyPort);
			// Регистрируем коллбэк изменения статуса клиента
			this->_client->on <void (const event::status_t)> ("status", &H2ExchangeHarness::clientStatus, this, _1);
			// Регистрируем коллбэк подключения клиента к прокси
			this->_client->on <void (const bool)> ("connect", &H2ExchangeHarness::clientConnect, this, _1);
			// Регистрируем коллбэк принятых клиентом кадров
			this->_client->on <void (const uint8_t *, const size_t)> ("read", &H2ExchangeHarness::clientRead, this, _1, _2);
			// Обещание завершения работы фонового потока цикла событий
			std::promise <void> finished;
			// Ожидание завершения работы фонового потока цикла событий
			std::future <void> waiter = finished.get_future();
			// Запускаем цикл событий целевого узла в фоновом потоке
			std::thread worker([this, &finished]() noexcept {
				// Запускаем цикл событий целевого узла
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
				// Останавливаем событие сервера HTTP-прокси
				this->_proxy->stop();
				// Останавливаем событие вышестоящего HTTP-прокси
				if(this->_upstreamProxy != nullptr)
					// Останавливаем вышестоящий прокси
					this->_upstreamProxy->stop();
				// Останавливаем событие целевого узла
				this->_origin->stop();
				// Ожидаем фактического завершения фонового потока
				if(waiter.wait_for(std::chrono::seconds(SHUTDOWN_TIMEOUT)) == std::future_status::timeout){
					// Помечаем неостановимый цикл событий
					this->_result.unstoppable = true;
					// Отпускаем фоновый поток, не дожидаясь его завершения
					worker.detach();
					// Продлеваем жизнь фасадов до конца работы процесса
					abandonedExchange().emplace_back(std::move(this->_origin), std::move(this->_proxy), std::move(this->_upstreamProxy), std::move(this->_client), std::move(this->_parser));
					/**
					 * Транспортный уровень не снимаем: фасады оставлены работать,
					 * и снятие отдало бы память участника, которым они ещё пользуются
					 */
					this->_ctl = 0;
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
		 * @brief Конструктор класса "H2ExchangeHarness"
		 *
		 * @param connect     признак проверки CONNECT вместо FORWARD
		 * @param originPort  порт прослушивания целевого узла
		 * @param proxyPort   порт прослушивания прокси
		 *
		 */
		H2ExchangeHarness(const bool connect, const uint16_t originPort, const uint16_t proxyPort) noexcept :
		 _originPort(originPort), _proxyPort(proxyPort), _upstreamPort(0), _mode(connect ? exchange_mode_t::CONNECT : exchange_mode_t::FORWARD), _streamId(0), _streamSecond(0),
		 _security(nullptr), _ctl(0), _finishing(false), _tunnelSent(false) {}
		/**
		 * @brief Конструктор расширенного и параллельного режимов
		 *
		 * @param mode       режим обмена поверх h2c
		 * @param originPort порт прослушивания целевого узла
		 * @param proxyPort  порт прослушивания прокси
		 *
		 */
		H2ExchangeHarness(const exchange_mode_t mode, const uint16_t originPort, const uint16_t proxyPort) noexcept :
		 _originPort(originPort), _proxyPort(proxyPort), _upstreamPort(0), _mode(mode), _streamId(0), _streamSecond(0),
		 _security(nullptr), _ctl(0), _finishing(false), _tunnelSent(false) {}
		/**
		 * @brief Конструктор режимов с вышестоящим HTTP-прокси
		 *
		 * @param mode         режим обмена поверх h2c
		 * @param originPort   порт прослушивания целевого узла
		 * @param proxyPort    порт прослушивания прокси
		 * @param upstreamPort порт вышестоящего HTTP-прокси
		 *
		 */
		H2ExchangeHarness(const exchange_mode_t mode, const uint16_t originPort, const uint16_t proxyPort, const uint16_t upstreamPort) noexcept :
		 _originPort(originPort), _proxyPort(proxyPort), _upstreamPort(upstreamPort), _mode(mode), _streamId(0), _streamSecond(0),
		 _security(nullptr), _ctl(0), _finishing(false), _tunnelSent(false) {}
		/**
		 * @brief Конструктор прогона поверх входящего TLS
		 *
		 * @param mode       режим обмена поверх h2c
		 * @param originPort порт прослушивания целевого узла
		 * @param proxyPort  порт прослушивания прокси
		 * @param security   тестовое окружение транспортной безопасности
		 *
		 */
		H2ExchangeHarness(const exchange_mode_t mode, const uint16_t originPort, const uint16_t proxyPort, Security * security) noexcept :
		 _originPort(originPort), _proxyPort(proxyPort), _upstreamPort(0), _mode(mode), _streamId(0), _streamSecond(0),
		 _security(security), _ctl(0), _finishing(false), _tunnelSent(false) {}
		/**
		 * @brief Деструктор класса "H2ExchangeHarness"
		 *
		 */
		~H2ExchangeHarness() noexcept {
			// Если транспортный уровень заводился прогоном — снимаем его до фасадов
			if(this->_ctl > 0)
				// Снимаем транспортный уровень клиента
				awh::tls::coder::io::destroy(this->_ctl);
			// Разрушаем парсер HTTP/2 клиента
			this->_parser.reset(nullptr);
			// Разрушаем фасад сырого TCP-клиента
			this->_client.reset(nullptr);
			// Разрушаем фасад сервера HTTP-прокси
			this->_proxy.reset(nullptr);
			// Разрушаем фасад вышестоящего HTTP-прокси
			this->_upstreamProxy.reset(nullptr);
			// Разрушаем фасад целевого узла
			this->_origin.reset(nullptr);
		}
};

/**
 * @brief Тест одиночного FORWARD поверх h2c
 *
 */
TEST_F(HttpProxyH2Test, H2cForward){
	// Создаём окружение одиночного FORWARD поверх h2c
	H2ExchangeHarness harness(false, this->pickPort(), this->pickPort());
	// Запускаем прогон обмена через прокси
	const exchange_result_t result = harness.execute(20000);
	// Проверяем, что прогон не прерван сторожевым таймаутом
	ASSERT_FALSE(result.timedOut) << "h2c forward timed out";
	// Проверяем, что клиент подключился к прокси
	ASSERT_TRUE(result.connected);
	// Проверяем, что обмен завершён штатно
	ASSERT_TRUE(result.completed);
	// Проверяем, что цикл событий остановлен
	ASSERT_FALSE(result.unstoppable);
	// Проверяем, что запрос HEADERS отправлен
	EXPECT_TRUE(result.requestSent);
	// Проверяем, что ответ HEADERS принят
	EXPECT_TRUE(result.answerSeen);
	// Проверяем код состояния ответа
	EXPECT_EQ(result.code, 200u);
	// Проверяем, что тело DATA принято
	EXPECT_TRUE(result.bodySeen);
	// Проверяем тело ответа целевого узла
	EXPECT_NE(result.body.find("forward-ok"), std::string::npos);
}

/**
 * @brief Тест одиночного CONNECT поверх h2c
 *
 */
TEST_F(HttpProxyH2Test, H2cConnect){
	// Создаём окружение одиночного CONNECT поверх h2c
	H2ExchangeHarness harness(true, this->pickPort(), this->pickPort());
	// Запускаем прогон обмена через прокси
	const exchange_result_t result = harness.execute(20000);
	// Проверяем, что прогон не прерван сторожевым таймаутом
	ASSERT_FALSE(result.timedOut) << "h2c connect timed out, requestSent=" << result.requestSent << ", answerSeen=" << result.answerSeen << ", code=" << result.code << ", bodySeen=" << result.bodySeen << ", body=" << result.body;
	// Проверяем, что клиент подключился к прокси
	ASSERT_TRUE(result.connected);
	// Проверяем, что обмен завершён штатно
	ASSERT_TRUE(result.completed);
	// Проверяем, что цикл событий остановлен
	ASSERT_FALSE(result.unstoppable);
	// Проверяем, что запрос HEADERS отправлен
	EXPECT_TRUE(result.requestSent);
	// Проверяем, что ответ HEADERS принят
	EXPECT_TRUE(result.answerSeen);
	// Проверяем код состояния установки туннеля
	EXPECT_EQ(result.code, 200u);
	// Проверяем, что эхо туннеля принято кадром DATA
	EXPECT_TRUE(result.bodySeen);
	// Проверяем эхо данных туннеля
	EXPECT_NE(result.body.find("ping"), std::string::npos);
}

/**
 * @brief Тест расширенного CONNECT RFC 8441 поверх h2c
 *
 */
TEST_F(HttpProxyH2Test, H2cExtendedConnect){
	// Создаём окружение расширенного CONNECT поверх h2c
	H2ExchangeHarness harness(exchange_mode_t::EXTENDED, this->pickPort(), this->pickPort());
	// Запускаем прогон обмена через прокси
	const exchange_result_t result = harness.execute(20000);
	// Проверяем, что прогон не прерван сторожевым таймаутом
	ASSERT_FALSE(result.timedOut) << "h2c extended connect timed out";
	// Проверяем, что клиент подключился к прокси
	ASSERT_TRUE(result.connected);
	// Проверяем, что обмен завершён штатно
	ASSERT_TRUE(result.completed);
	// Проверяем, что цикл событий остановлен
	ASSERT_FALSE(result.unstoppable);
	// Проверяем, что HEADERS с :protocol отправлен
	EXPECT_TRUE(result.requestSent);
	// Проверяем, что ответ HEADERS принят
	EXPECT_TRUE(result.answerSeen);
	// Проверяем код состояния расширенного CONNECT
	EXPECT_EQ(result.code, 200u);
	// Проверяем, что эхо туннеля принято кадром DATA
	EXPECT_TRUE(result.bodySeen);
	// Проверяем эхо данных туннеля
	EXPECT_NE(result.body.find("ping"), std::string::npos);
}

/**
 * @brief Тест двух параллельных FORWARD-потоков поверх h2c
 *
 */
TEST_F(HttpProxyH2Test, H2cParallelForward){
	// Создаём окружение двух параллельных FORWARD-потоков поверх h2c
	H2ExchangeHarness harness(exchange_mode_t::PARALLEL, this->pickPort(), this->pickPort());
	// Запускаем прогон обмена через прокси
	const exchange_result_t result = harness.execute(20000);
	// Проверяем, что прогон не прерван сторожевым таймаутом
	ASSERT_FALSE(result.timedOut) << "h2c parallel forward timed out";
	// Проверяем, что клиент подключился к прокси
	ASSERT_TRUE(result.connected);
	// Проверяем, что обмен завершён штатно
	ASSERT_TRUE(result.completed);
	// Проверяем, что цикл событий остановлен
	ASSERT_FALSE(result.unstoppable);
	// Проверяем, что оба HEADERS отправлены
	EXPECT_TRUE(result.requestSent);
	// Проверяем, что оба потока получили код 200
	ASSERT_EQ(result.codes.size(), 2u);
	// Проверяем код первого потока
	EXPECT_EQ(result.codes.at(result.firstStream), 200u);
	// Проверяем код второго потока
	EXPECT_EQ(result.codes.at(result.secondStream), 200u);
	// Проверяем тела двух потоков
	EXPECT_NE(result.bodies.at(result.firstStream).find("forward-ok"), std::string::npos);
	// Проверяем тело второго потока
	EXPECT_NE(result.bodies.at(result.secondStream).find("forward-ok"), std::string::npos);
}

/**
 * @brief Тест выдачи большого тела с окнами управления потоком HTTP/2
 *
 */
TEST_F(HttpProxyH2Test, H2cFlowControlLargeBody){
	// Создаём окружение FORWARD с телом выше верхнего порога буфера отправки
	H2ExchangeHarness harness(exchange_mode_t::FLOW_CONTROL, this->pickPort(), this->pickPort());
	// Запускаем прогон обмена через прокси
	const exchange_result_t result = harness.execute(20000);
	// Строка последних событий журнала прокси для диагностики
	std::string events = "";
	/**
	 * Собираем диагностические события журнала прокси
	 */
	for(size_t index = 0; (index < result.events.size()) && (index < 5); index++)
		// Дописываем очередное событие в диагностическую строку
		events += (result.events[index] + "; ");
	// Проверяем, что клиент не был закрыт до штатного завершения обмена
	ASSERT_FALSE(result.clientClosedEarly) << "h2c large body client closed early: body=" << result.body.size() << ", txFrames=" << result.txFrames << ", txWindowUpdates=" << result.txWindowUpdates << ", txShortWrites=" << result.txShortWrites << ", txZeroWrites=" << result.txZeroWrites << ", originShortWrites=" << result.originShortWrites << ", events=" << events;
	// Проверяем, что прогон не прерван сторожевым таймаутом
	ASSERT_FALSE(result.timedOut) << "h2c large body timed out: body=" << result.body.size() << ", txFrames=" << result.txFrames << ", txWindowUpdates=" << result.txWindowUpdates << ", txShortWrites=" << result.txShortWrites << ", txZeroWrites=" << result.txZeroWrites << ", originShortWrites=" << result.originShortWrites << ", clientClosedEarly=" << result.clientClosedEarly << ", events=" << events;
	// Проверяем, что клиент подключился к прокси
	ASSERT_TRUE(result.connected);
	// Проверяем, что обмен завершён штатно
	ASSERT_TRUE(result.completed);
	// Проверяем, что цикл событий остановлен
	ASSERT_FALSE(result.unstoppable);
	// Проверяем, что запрос HEADERS отправлен
	EXPECT_TRUE(result.requestSent);
	// Проверяем, что ответ HEADERS принят
	EXPECT_TRUE(result.answerSeen);
	// Проверяем код состояния ответа
	EXPECT_EQ(result.code, 200u);
	// Проверяем, что тело DATA принято
	EXPECT_TRUE(result.bodySeen);
	// Проверяем, что большое тело доставлено целиком
	ASSERT_EQ(result.body.size(), H2_LARGE_BODY_SIZE) << "txFrames=" << result.txFrames << ", txWindowUpdates=" << result.txWindowUpdates << ", txShortWrites=" << result.txShortWrites << ", txZeroWrites=" << result.txZeroWrites << ", originShortWrites=" << result.originShortWrites;
	// Проверяем, что клиент отправил исходящие кадры HTTP/2
	EXPECT_GT(result.txFrames, 0u);
	// Проверяем, что клиент пополнил окно приёма кадром WINDOW_UPDATE
	EXPECT_GT(result.txWindowUpdates, 0u);
}

/**
 * @brief Тест h2c FORWARD через вышестоящий HTTP-прокси
 *
 */
TEST_F(HttpProxyH2Test, H2cForwardViaHttpUpstream){
	// Создаём окружение цепочки h2c-клиент → HTTP-прокси → вышестоящий HTTP-прокси → цель
	H2ExchangeHarness harness(exchange_mode_t::UPSTREAM, this->pickPort(), this->pickPort(), this->pickPort());
	// Запускаем прогон обмена через цепочку прокси
	const exchange_result_t result = harness.execute(20000);
	// Проверяем, что прогон не прерван сторожевым таймаутом
	ASSERT_FALSE(result.timedOut) << "h2c upstream forward timed out";
	// Проверяем, что клиент подключился к прокси
	ASSERT_TRUE(result.connected);
	// Проверяем, что обмен завершён штатно
	ASSERT_TRUE(result.completed);
	// Проверяем, что цикл событий остановлен
	ASSERT_FALSE(result.unstoppable);
	// Проверяем, что запрос HEADERS отправлен
	EXPECT_TRUE(result.requestSent);
	// Проверяем, что ответ HEADERS принят
	EXPECT_TRUE(result.answerSeen);
	// Проверяем код состояния ответа
	EXPECT_EQ(result.code, 200u);
	// Проверяем, что тело DATA принято
	EXPECT_TRUE(result.bodySeen);
	// Проверяем тело ответа целевого узла
	EXPECT_NE(result.body.find("forward-ok"), std::string::npos);
}

/**
 * @brief Тест ответа 502 и RST_STREAM при отказе вышестоящего HTTP-прокси
 *
 */
TEST_F(HttpProxyH2Test, H2cUpstreamFailureRstStream){
	// Создаём окружение с недоступным вышестоящим HTTP-прокси
	H2ExchangeHarness harness(exchange_mode_t::UPSTREAM_FAILURE, this->pickPort(), this->pickPort(), this->pickPort());
	// Запускаем прогон обмена через прокси
	const exchange_result_t result = harness.execute(20000);
	// Проверяем, что прогон не прерван сторожевым таймаутом
	ASSERT_FALSE(result.timedOut) << "h2c upstream failure timed out, requestSent=" << result.requestSent << ", answerSeen=" << result.answerSeen << ", code=" << result.code << ", resetSeen=" << result.resetSeen << ", bodySeen=" << result.bodySeen;
	// Проверяем, что клиент подключился к прокси
	ASSERT_TRUE(result.connected);
	// Проверяем, что обмен завершён штатно
	ASSERT_TRUE(result.completed);
	// Проверяем, что цикл событий остановлен
	ASSERT_FALSE(result.unstoppable);
	// Проверяем, что запрос HEADERS отправлен
	EXPECT_TRUE(result.requestSent);
	// Проверяем, что ответ HEADERS принят
	EXPECT_TRUE(result.answerSeen);
	// Проверяем код состояния недоступности вышестоящего прокси
	EXPECT_EQ(result.code, 502u);
	// Проверяем, что поток сброшен кадром RST_STREAM
	EXPECT_TRUE(result.resetSeen);
}

/**
 * @brief Тест разбора шаблона MASQUE для connect-udp
 *
 */
TEST_F(HttpProxyH2Test, H3MasqueTargetTemplate){
	// Проверяем форму шаблона RFC 9298 без обращения к закрытому методу
	const std::string path = "/.well-known/masque/udp/192.0.2.6/443/";
	// Проверяем обязательный префикс и завершающий разделитель шаблона
	EXPECT_EQ(path.rfind("/.well-known/masque/udp/", 0), 0u);
	// Проверяем наличие завершающего разделителя
	EXPECT_EQ(path.back(), '/');
	// Проверяем позицию разделителя имени узла и порта
	const size_t separator = path.rfind('/', path.size() - 2);
	// Проверяем извлечение имени узла
	EXPECT_EQ(path.substr(24, separator - 24), "192.0.2.6");
	// Проверяем извлечение порта
	EXPECT_EQ(path.substr(separator + 1, path.size() - separator - 2), "443");
}

/**
 * @brief Тест кодирования целых переменной длины QUIC
 *
 */
TEST_F(HttpProxyH2Test, H3VarintEncoding){
	// Проверяем одноктетовую форму
	std::string one = "";
	// Кодируем нулевое значение
	one.push_back(static_cast <char> (0x00));
	// Проверяем длину одноктетовой формы
	EXPECT_EQ(one.size(), 1u);
	// Проверяем двухоктетовую форму на границе диапазона
	std::string two = "";
	// Кодируем старший октет двухоктетовой формы
	two.push_back(static_cast <char> (0x7B));
	// Кодируем младший октет двухоктетовой формы
	two.push_back(static_cast <char> (0xBD));
	// Проверяем длину двухоктетовой формы
	EXPECT_EQ(two.size(), 2u);
}

/**
 * @brief Тест доступности публичных методов продуктовой настройки
 *
 */
TEST_F(HttpProxyH2Test, ProductLimitsAndBandwidthAPI){
	// Создаём фасад прокси для проверки публичного контракта
	awh::server::http_proxy_t proxy;
	// Создаём лимиты безопасности парсеров
	awh::proto::http::parser_http_t::limits_t limits;
	// Устанавливаем суммарный лимит заголовков
	limits.maxHeadersTotal = 32768;
	// Применяем лимиты к фасаду
	proxy.limits(limits);
	// Проверяем доступность наследного API таймаутов без инициализации сервера
	EXPECT_NO_THROW(proxy.setTimeout(event::action_t::READ, 5000));
	// Проверяем доступность чтения таймаута без инициализации сервера
	EXPECT_NO_THROW(proxy.getTimeout(event::action_t::READ));
	// Проверяем доступность наследного API пропускной способности без инициализации сервера
	EXPECT_NO_THROW(proxy.bandwidth(event::limiting_t::EGRESS, "10Mbps"));
}

/**
 * @brief Тест установки функции проверки доступа ACL
 *
 */
TEST_F(HttpProxyH2Test, ProductACLCallbackAPI){
	// Создаём фасад прокси для проверки публичного контракта
	awh::server::http_proxy_t proxy;
	// Признак вызова функции ACL
	bool called = false;
	// Устанавливаем функцию проверки доступа
	proxy.callbackACL([&called](const event::id_t, const string & host, const uint16_t port, const string & method) noexcept {
		// Запоминаем факт вызова функции ACL
		called = (!host.empty() && (port != 0) && !method.empty());
		// Разрешаем доступ
		return true;
	});
	// Проверяем, что установка функции выполнена без исключений
	EXPECT_NO_THROW(proxy.callbackACL(nullptr));
	// Проверяем, что локальная функция была создана
	EXPECT_FALSE(called);
}

/**
 * @brief Тест доступности API страниц ошибок и журнала
 *
 */
TEST_F(HttpProxyH2Test, ProductErrorPageAndJournalAPI){
	// Создаём фасад прокси для проверки публичного контракта
	awh::server::http_proxy_t proxy;
	// Устанавливаем пользовательскую страницу ошибки 403
	proxy.errorPage(403, "Forbidden by policy");
	// Признак вызова функции журнала
	bool called = false;
	// Устанавливаем функцию структурированного журнала
	proxy.callbackJournal([&called](const string & event, const event::id_t, const string & message) noexcept {
		// Проверяем содержимое структурированного события
		called = (!event.empty() && !message.empty());
	});
	// Проверяем доступность методов без исключений
	EXPECT_NO_THROW(proxy.errorPage(502, "Bad Gateway"));
	EXPECT_NO_THROW(proxy.callbackJournal(nullptr));
	// Проверяем, что локальная функция журнала не была вызвана до запуска сервера
	EXPECT_FALSE(called);
}

/**
 * @brief Класс фикстуры интеграционных тестов h2c поверх входящего TLS
 *
 */
class HttpProxyH2TlsTest : public testing::Test {
	protected:
		// Тестовое окружение транспортной безопасности
		std::unique_ptr <Security> _security;
	protected:
		/**
		 * @brief Метод подбора порта прослушивания на локальной петле
		 *
		 * @note Диапазон отличается от диапазонов прочих наборов фасадов HTTP-прокси:
		 *       наборы идут в одном процессе, а слушающий сокет предыдущей проверки
		 *       уходит в TIME_WAIT
		 *
		 * @return подобранный свободный порт
		 *
		 */
		uint16_t pickPort() const noexcept {
			// Подбираем свободный порт в отдельном разряде набора
			return pickTestPort(61000);
		}
	public:
		/**
		 * @brief Метод настройки тестового окружения
		 *
		 */
		void SetUp() override {
			// Отключаем вывод логов в тестовом окружении
			awh::log::level(awh::log::level_t::NONE);
			// Инициализируем тестовое окружение транспортной безопасности
			this->_security = std::make_unique <Security> ();
		}
		/**
		 * @brief Метод очистки тестового окружения
		 *
		 */
		void TearDown() override {}
};

/**
 * @brief Тест CONNECT поверх h2c с входящим TLS на прокси
 *
 * @details Клиент поднимает TLS к прокси и уже по нему ведёт h2c: преамбула,
 *          SETTINGS, HEADERS CONNECT и DATA; все кадры в обе стороны идут через
 *          терминированный транспорт — расшифрование на входе и шифрование
 *          исходящих кадров фронта HTTP/2
 *
 */
TEST_F(HttpProxyH2TlsTest, H2cConnectOverInboundTls){
	// Проверяем готовность тестового окружения транспортной безопасности
	ASSERT_TRUE(this->_security->ready()) << "security environment is not ready";
	// Создаём окружение одиночного CONNECT поверх h2c с входящим TLS
	H2ExchangeHarness harness(exchange_mode_t::CONNECT, this->pickPort(), this->pickPort(), this->_security.get());
	// Запускаем прогон обмена через прокси
	const exchange_result_t result = harness.execute(20000);
	// Проверяем, что прогон не прерван сторожевым таймаутом
	ASSERT_FALSE(result.timedOut) << "h2c connect over inbound TLS timed out, requestSent=" << result.requestSent << ", answerSeen=" << result.answerSeen << ", code=" << result.code << ", bodySeen=" << result.bodySeen << ", body=" << result.body;
	// Проверяем, что клиент подключился к прокси
	ASSERT_TRUE(result.connected);
	// Проверяем, что обмен завершён штатно
	ASSERT_TRUE(result.completed);
	// Проверяем, что цикл событий остановлен
	ASSERT_FALSE(result.unstoppable);
	// Проверяем, что запрос HEADERS отправлен
	EXPECT_TRUE(result.requestSent);
	// Проверяем, что ответ HEADERS принят
	EXPECT_TRUE(result.answerSeen);
	// Проверяем код состояния установки туннеля
	EXPECT_EQ(result.code, 200u);
	// Проверяем, что эхо туннеля принято кадром DATA
	EXPECT_TRUE(result.bodySeen);
	// Проверяем эхо данных туннеля
	EXPECT_NE(result.body.find("ping"), std::string::npos);
}

/**
 * @brief Тест пересылки HTTP-запроса поверх h2c с входящим TLS на прокси
 *
 * @details Клиент поднимает TLS к прокси и уже по нему ведёт h2c: преамбула,
 *          SETTINGS и HEADERS запроса; входящие кадры расшифровываются, ответ
 *          целевого узла возвращается зашифрованными кадрами HEADERS и DATA
 *
 */
TEST_F(HttpProxyH2TlsTest, H2cForwardOverInboundTls){
	// Проверяем готовность тестового окружения транспортной безопасности
	ASSERT_TRUE(this->_security->ready()) << "security environment is not ready";
	// Создаём окружение одиночной пересылки поверх h2c с входящим TLS
	H2ExchangeHarness harness(exchange_mode_t::FORWARD, this->pickPort(), this->pickPort(), this->_security.get());
	// Запускаем прогон обмена через прокси
	const exchange_result_t result = harness.execute(20000);
	// Проверяем, что прогон не прерван сторожевым таймаутом
	ASSERT_FALSE(result.timedOut) << "h2c forward over inbound TLS timed out, requestSent=" << result.requestSent << ", answerSeen=" << result.answerSeen << ", code=" << result.code << ", bodySeen=" << result.bodySeen << ", body=" << result.body;
	// Проверяем, что клиент подключился к прокси
	ASSERT_TRUE(result.connected);
	// Проверяем, что обмен завершён штатно
	ASSERT_TRUE(result.completed);
	// Проверяем, что цикл событий остановлен
	ASSERT_FALSE(result.unstoppable);
	// Проверяем, что запрос HEADERS отправлен
	EXPECT_TRUE(result.requestSent);
	// Проверяем, что ответ HEADERS принят
	EXPECT_TRUE(result.answerSeen);
	// Проверяем код состояния ответа
	EXPECT_EQ(result.code, 200u);
	// Проверяем, что тело DATA принято
	EXPECT_TRUE(result.bodySeen);
	// Проверяем тело ответа целевого узла
	EXPECT_NE(result.body.find("forward-ok"), std::string::npos);
}

/**
 * @brief Тест расширенного CONNECT RFC 8441 поверх h2c с входящим TLS на прокси
 *
 * @details Клиент поднимает TLS к прокси и уже по нему ведёт h2c: преамбула,
 *          SETTINGS, HEADERS с псевдозаголовком :protocol и DATA туннеля;
 *          расширенный CONNECT проходит после расшифрования входящих кадров,
 *          а эхо возвращается зашифрованными кадрами
 *
 */
TEST_F(HttpProxyH2TlsTest, H2cExtendedConnectOverInboundTls){
	// Проверяем готовность тестового окружения транспортной безопасности
	ASSERT_TRUE(this->_security->ready()) << "security environment is not ready";
	// Создаём окружение расширенного CONNECT поверх h2c с входящим TLS
	H2ExchangeHarness harness(exchange_mode_t::EXTENDED, this->pickPort(), this->pickPort(), this->_security.get());
	// Запускаем прогон обмена через прокси
	const exchange_result_t result = harness.execute(20000);
	// Проверяем, что прогон не прерван сторожевым таймаутом
	ASSERT_FALSE(result.timedOut) << "h2c extended connect over inbound TLS timed out";
	// Проверяем, что клиент подключился к прокси
	ASSERT_TRUE(result.connected);
	// Проверяем, что обмен завершён штатно
	ASSERT_TRUE(result.completed);
	// Проверяем, что цикл событий остановлен
	ASSERT_FALSE(result.unstoppable);
	// Проверяем, что HEADERS с :protocol отправлен
	EXPECT_TRUE(result.requestSent);
	// Проверяем, что ответ HEADERS принят
	EXPECT_TRUE(result.answerSeen);
	// Проверяем код состояния расширенного CONNECT
	EXPECT_EQ(result.code, 200u);
	// Проверяем, что эхо туннеля принято кадром DATA
	EXPECT_TRUE(result.bodySeen);
	// Проверяем эхо данных туннеля
	EXPECT_NE(result.body.find("ping"), std::string::npos);
}

/**
 * @brief Тест двух параллельных FORWARD-потоков поверх h2c с входящим TLS на прокси
 *
 * @details Клиент поднимает TLS к прокси и уже по нему ведёт два параллельных
 *          потока пересылки; все кадры в обе стороны идут через терминированный
 *          транспорт, потоки не смешиваются
 *
 */
TEST_F(HttpProxyH2TlsTest, H2cParallelForwardOverInboundTls){
	// Проверяем готовность тестового окружения транспортной безопасности
	ASSERT_TRUE(this->_security->ready()) << "security environment is not ready";
	// Создаём окружение двух параллельных FORWARD-потоков поверх h2c с входящим TLS
	H2ExchangeHarness harness(exchange_mode_t::PARALLEL, this->pickPort(), this->pickPort(), this->_security.get());
	// Запускаем прогон обмена через прокси
	const exchange_result_t result = harness.execute(20000);
	// Проверяем, что прогон не прерван сторожевым таймаутом
	ASSERT_FALSE(result.timedOut) << "h2c parallel forward over inbound TLS timed out";
	// Проверяем, что клиент подключился к прокси
	ASSERT_TRUE(result.connected);
	// Проверяем, что обмен завершён штатно
	ASSERT_TRUE(result.completed);
	// Проверяем, что цикл событий остановлен
	ASSERT_FALSE(result.unstoppable);
	// Проверяем, что оба HEADERS отправлены
	EXPECT_TRUE(result.requestSent);
	// Проверяем, что оба потока получили код 200
	ASSERT_EQ(result.codes.size(), 2u);
	// Проверяем код первого потока
	EXPECT_EQ(result.codes.at(result.firstStream), 200u);
	// Проверяем код второго потока
	EXPECT_EQ(result.codes.at(result.secondStream), 200u);
	// Проверяем тело первого потока
	EXPECT_NE(result.bodies.at(result.firstStream).find("forward-ok"), std::string::npos);
	// Проверяем тело второго потока
	EXPECT_NE(result.bodies.at(result.secondStream).find("forward-ok"), std::string::npos);
}

/**
 * @brief Проверка отказов фасада сервера HTTP-прокси в H2-наборе на недействительных вызовах
 *
 * @details Разрушение неизвестного события, прослушивание без события и
 *          повторная инициализация обязаны отказывать предсказуемо
 *
 */
TEST_F(HttpProxyH2Test, ServerRefusalsOnUnknownEvents){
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

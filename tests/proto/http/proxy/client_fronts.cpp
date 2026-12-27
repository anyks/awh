/**
 * @file client_fronts.cpp
 * @date 2026-12-04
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
 * @brief Модульный тест протокольных фронтов клиента HTTP-прокси — обрыв потока до завершения ответа
 *
 * @details Фронты HTTP/2 и HTTP/3 проверяются напрямую, без транспорта и без стенда:
 *          запрос открывается разбором проводного HTTP/1.1, а обрыв потока приходит либо
 *          вызовом метода обрыва, либо кадром RST_STREAM от прокси
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартные заголовочные файлы
 */
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

/**
 * Подключаем заголовочные файлы тестового фреймворка и окружения тестов
 */
#include "../../../main.hpp"

/**
 * Подключаем внутренний заголовочный файл фронтов клиента HTTP-прокси
 */
#include "../../../../src/client/http/proxy/internal/front.hpp"

/**
 * Используем пространство имён AWH
 */
using namespace awh;

/**
 * @brief Внутренние средства модульного теста фронтов клиента
 *
 */
namespace {
	// Тип кадра SETTINGS
	static constexpr uint8_t FRAME_SETTINGS = 0x04;
	// Тип кадра RST_STREAM
	static constexpr uint8_t FRAME_RST_STREAM = 0x03;
	// Код ошибки сброса потока CANCEL
	static constexpr uint32_t RESET_CODE_CANCEL = 0x08;
	// Проводной запрос HTTP/1.1 к прокси в абсолютной форме
	static const std::string REQUEST_WIRE = "GET http://example.com/ HTTP/1.1\r\nHost: example.com\r\n\r\n";
	/**
	 * @brief Проба фронта HTTP/2 — раскрывает защищённое состояние базового фронта
	 *
	 */
	class h2_probe_t : public awh::client::http2_proxy_t {
		public:
			/**
			 * @brief Конструктор пробы
			 *
			 * @param owner фасад клиента HTTP-прокси
			 *
			 */
			explicit h2_probe_t(awh::client::http_proxy_t & owner) noexcept : Http2(owner) {}
			/**
			 * @brief Метод обрыва потока до завершения ответа
			 *
			 * @param sid идентификатор потока
			 *
			 */
			void abortStream(const uint64_t sid) noexcept {
				// Обрываем поток до завершения ответа
				this->abort(sid);
			}
			/**
			 * @brief Метод чтения признака обрыва потока
			 *
			 * @return признак зафиксированного обрыва потока
			 *
			 */
			bool aborted() const noexcept {
				// Возвращаем признак зафиксированного обрыва потока
				return this->_aborted;
			}
			/**
			 * @brief Метод чтения идентификатора активного потока
			 *
			 * @return идентификатор активного потока
			 *
			 */
			uint64_t active() const noexcept {
				// Возвращаем идентификатор активного потока
				return this->_sid;
			}
			/**
			 * @brief Метод проверки отложенного разрушения состояния потока
			 *
			 * @return признак отложенного разрушения состояния потока
			 *
			 */
			bool deferred() const noexcept {
				// Возвращаем признак отложенного разрушения состояния потока
				return !this->_retired.empty();
			}
			/**
			 * @brief Метод чтения числа сохранённых состояний потоков
			 *
			 * @return число сохранённых состояний потоков
			 *
			 */
			size_t states() const noexcept {
				// Возвращаем число сохранённых состояний потоков
				return this->_streams.size();
			}
			/**
			 * @brief Метод обслуживания отложенных состояний потока
			 *
			 */
			void settle() noexcept {
				// Обслуживаем отложенные состояния потока
				this->service();
			}
	};
	/**
	 * @brief Проба фронта HTTP/3 — раскрывает защищённое состояние базового фронта
	 *
	 */
	class h3_probe_t : public awh::client::http3_proxy_t {
		public:
			/**
			 * @brief Конструктор пробы
			 *
			 * @param owner фасад клиента HTTP-прокси
			 *
			 */
			explicit h3_probe_t(awh::client::http_proxy_t & owner) noexcept : Http3(owner) {}
			/**
			 * @brief Метод обрыва потока до завершения ответа
			 *
			 * @param sid идентификатор потока
			 *
			 */
			void abortStream(const uint64_t sid) noexcept {
				// Обрываем поток до завершения ответа
				this->abort(sid);
			}
			/**
			 * @brief Метод чтения признака обрыва потока
			 *
			 * @return признак зафиксированного обрыва потока
			 *
			 */
			bool aborted() const noexcept {
				// Возвращаем признак зафиксированного обрыва потока
				return this->_aborted;
			}
			/**
			 * @brief Метод чтения идентификатора активного потока
			 *
			 * @return идентификатор активного потока
			 *
			 */
			uint64_t active() const noexcept {
				// Возвращаем идентификатор активного потока
				return this->_sid;
			}
			/**
			 * @brief Метод проверки отложенного разрушения состояния потока
			 *
			 * @return признак отложенного разрушения состояния потока
			 *
			 */
			bool deferred() const noexcept {
				// Возвращаем признак отложенного разрушения состояния потока
				return !this->_retired.empty();
			}
			/**
			 * @brief Метод чтения числа сохранённых состояний потоков
			 *
			 * @return число сохранённых состояний потоков
			 *
			 */
			size_t states() const noexcept {
				// Возвращаем число сохранённых состояний потоков
				return this->_streams.size();
			}
			/**
			 * @brief Метод обслуживания отложенных состояний потока
			 *
			 */
			void settle() noexcept {
				// Обслуживаем отложенные состояния потока
				this->service();
			}
	};
	/**
	 * @brief Функция сборки контейнера заголовков запроса из проводного HTTP/1.1
	 *
	 * @param wire проводной запрос HTTP/1.1
	 * @param body тело разобранного запроса
	 * @return     контейнер заголовков запроса
	 *
	 */
	static awh::proto::http::headers_t __awh_make_headers__(const std::string & wire, std::string & body) noexcept {
		// Очищаем тело разобранного запроса
		body.clear();
		// Поля заголовков разобранного запроса
		std::vector <std::pair <std::string, std::string>> fields;
		// Провайдер разобранного запроса
		std::unique_ptr <awh::proto::http::provider_t> provider;
		// Парсер проводного запроса HTTP/1.1
		awh::proto::http::parser_http_t request(awh::proto::http::direct_t::REQUEST);
		// Устанавливаем протокол соединения с прокси
		request.proto(awh::proto::http::proto_t::PROXY1);
		// Подписываем готовность провайдера запроса
		request.on(awh::proto::http::parser_http_t::provider_callback_t([&provider](const uint32_t, const awh::proto::http::provider_t * item, const bool) noexcept -> bool {
			// Сохраняем копию провайдера запроса
			provider = item->clone();
			// Продолжаем разбор
			return true;
		}));
		// Подписываем получение полей заголовков запроса
		request.on(awh::proto::http::parser_http_t::header_callback_t([&fields](const uint32_t, const std::string_view name, const std::string_view value, const awh::proto::http::parser_t::part_t part) noexcept -> bool {
			// Если поле относится к заголовкам запроса
			if(part == awh::proto::http::parser_t::part_t::HEADERS)
				// Сохраняем очередное поле заголовка
				fields.emplace_back(std::string(name), std::string(value));
			// Продолжаем разбор
			return true;
		}));
		// Подписываем получение тела запроса
		request.on(awh::proto::http::parser_http_t::data_callback_t([&body](const uint32_t, const void * data, const size_t size, const bool) noexcept -> bool {
			// Дописываем порцию тела запроса
			body.append(reinterpret_cast <const char *> (data), size);
			// Продолжаем разбор
			return true;
		}));
		// Разбираем проводной запрос
		request.parse(wire.data(), wire.size());
		// Контейнер заголовков потокового запроса
		awh::proto::http::headers_t headers(std::move(provider));
		/**
		 * Переносим поля заголовков в контейнер
		 */
		for(const auto & field : fields)
			// Дописываем поле заголовка
			headers.emplace(field.first, field.second);
		// Возвращаем контейнер заголовков запроса
		return headers;
	}
	/**
	 * @brief Функция сборки кадра HTTP/2
	 *
	 * @param type    тип кадра
	 * @param sid     идентификатор потока
	 * @param payload полезная нагрузка кадра
	 * @return        собранный кадр HTTP/2
	 *
	 */
	static std::string __awh_make_frame__(const uint8_t type, const uint32_t sid, const std::string & payload) noexcept {
		// Заголовок кадра из девяти байт
		std::string frame(9, '\0');
		// Записываем старший байт длины полезной нагрузки
		frame[0] = static_cast <char> ((payload.size() >> 16) & 0xFF);
		// Записываем средний байт длины полезной нагрузки
		frame[1] = static_cast <char> ((payload.size() >> 8) & 0xFF);
		// Записываем младший байт длины полезной нагрузки
		frame[2] = static_cast <char> (payload.size() & 0xFF);
		// Записываем тип кадра
		frame[3] = static_cast <char> (type);
		// Флаги кадра не устанавливаются
		frame[4] = '\0';
		// Записываем старший байт идентификатора потока без зарезервированного бита
		frame[5] = static_cast <char> ((sid >> 24) & 0x7F);
		// Записываем второй байт идентификатора потока
		frame[6] = static_cast <char> ((sid >> 16) & 0xFF);
		// Записываем третий байт идентификатора потока
		frame[7] = static_cast <char> ((sid >> 8) & 0xFF);
		// Записываем младший байт идентификатора потока
		frame[8] = static_cast <char> (sid & 0xFF);
		// Дописываем полезную нагрузку кадра
		frame.append(payload);
		// Возвращаем собранный кадр
		return frame;
	}
	/**
	 * @brief Функция сборки полезной нагрузки кадра RST_STREAM
	 *
	 * @param code код ошибки сброса потока
	 * @return     полезная нагрузка кадра RST_STREAM
	 *
	 */
	static std::string __awh_make_reset_payload__(const uint32_t code) noexcept {
		// Полезная нагрузка сброса потока из четырёх байт
		std::string payload(4, '\0');
		// Записываем старший байт кода ошибки
		payload[0] = static_cast <char> ((code >> 24) & 0xFF);
		// Записываем второй байт кода ошибки
		payload[1] = static_cast <char> ((code >> 16) & 0xFF);
		// Записываем третий байт кода ошибки
		payload[2] = static_cast <char> ((code >> 8) & 0xFF);
		// Записываем младший байт кода ошибки
		payload[3] = static_cast <char> (code & 0xFF);
		// Возвращаем полезную нагрузку сброса потока
		return payload;
	}
}

/**
 * @brief Класс фикстуры модульного теста фронтов клиента HTTP-прокси
 *
 */
class ClientFrontsFixture : public testing::Test {
	protected:
		// Резолвер доменных имён фасада клиента
		awh::unit::dns_t _dns{awh::event::family_t::IPV4};
		// Фасад клиента HTTP-прокси
		std::unique_ptr <awh::client::http_proxy_t> _module;
	protected:
		/**
		 * @brief Метод настройки тестового окружения
		 *
		 */
		void SetUp() override {
			// Создаём фасад клиента HTTP-прокси на резолвере доменных имён
			this->_module = std::make_unique <awh::client::http_proxy_t> (&this->_dns);
		}
		/**
		 * @brief Метод очистки тестового окружения
		 *
		 */
		void TearDown() override {
			// Разрушаем фасад клиента HTTP-прокси
			this->_module.reset(nullptr);
		}
};

/**
 * @brief Тест обрыва неизвестного потока — состояние фронта не меняется
 *
 */
TEST_F(ClientFrontsFixture, AbortUnknownStreamKeepsState){
	// Создаём пробу фронта HTTP/2 поверх фасада клиента
	h2_probe_t front(*this->_module);
	// Запускаем парсер фронта
	ASSERT_TRUE(front.start());
	// Обрываем поток, состояния которого у фронта нет
	front.abortStream(777);
	// Признак обрыва не должен появиться
	EXPECT_FALSE(front.aborted());
	// Активный поток не должен появиться
	EXPECT_FALSE(front.pending());
}

/**
 * @brief Тест обрыва активного потока — поток выводится из работы и разрушается
 *
 */
TEST_F(ClientFrontsFixture, AbortLiveStreamRetiresIt){
	// Создаём пробу фронта HTTP/2 поверх фасада клиента
	h2_probe_t front(*this->_module);
	// Запускаем парсер фронта
	ASSERT_TRUE(front.start());
	// Тело разобранного запроса
	std::string body = "";
	// Контейнер заголовков запроса
	const awh::proto::http::headers_t headers = __awh_make_headers__(REQUEST_WIRE, body);
	// Открываем поток запроса
	ASSERT_TRUE(front.request(headers, body));
	// Идентификатор активного потока
	const uint64_t sid = front.active();
	// Активный поток должен быть открыт
	ASSERT_TRUE(front.pending());
	// Обрываем активный поток до завершения ответа
	front.abortStream(sid);
	// Признак обрыва должен появиться
	EXPECT_TRUE(front.aborted());
	// Активный поток должен быть сброшен
	EXPECT_FALSE(front.pending());
	// Разрушение состояния потока должно быть отложено до выхода из парсера
	EXPECT_TRUE(front.deferred());
	// Обслуживаем отложенные состояния потока
	front.settle();
	// Отложенных состояний потока остаться не должно
	EXPECT_FALSE(front.deferred());
	// Состояние оборванного потока должно быть разрушено
	EXPECT_EQ(front.states(), 0u);
}

/**
 * @brief Тест обрыва потока кадром RST_STREAM от прокси — поток сбрасывается откликом закрытия
 *
 */
TEST_F(ClientFrontsFixture, Http2ResetStreamAbortsStream){
	// Создаём пробу фронта HTTP/2 поверх фасада клиента
	h2_probe_t front(*this->_module);
	// Запускаем парсер фронта
	ASSERT_TRUE(front.start());
	// Тело разобранного запроса
	std::string body = "";
	// Контейнер заголовков запроса
	const awh::proto::http::headers_t headers = __awh_make_headers__(REQUEST_WIRE, body);
	// Открываем поток запроса
	ASSERT_TRUE(front.request(headers, body));
	// Идентификатор активного потока
	const uint64_t sid = front.active();
	// Кадры ответа прокси: параметры SETTINGS и сброс открытого потока
	std::string wire = __awh_make_frame__(FRAME_SETTINGS, 0, "");
	// Дописываем кадр сброса открытого потока
	wire += __awh_make_frame__(FRAME_RST_STREAM, static_cast <uint32_t> (sid), __awh_make_reset_payload__(RESET_CODE_CANCEL));
	// Разбираем кадры ответа прокси
	front.parse(wire.data(), wire.size());
	// Активный поток должен быть сброшен обрывом
	EXPECT_FALSE(front.pending());
	// Состояние оборванного потока должно быть разрушено
	EXPECT_EQ(front.states(), 0u);
}

/**
 * @brief Тест обрыва активного потока фронта HTTP/3 — поток выводится из работы и разрушается
 *
 */
TEST_F(ClientFrontsFixture, Http3AbortLiveStreamRetiresIt){
	// Создаём пробу фронта HTTP/3 поверх фасада клиента
	h3_probe_t front(*this->_module);
	// Запускаем парсер фронта
	ASSERT_TRUE(front.start());
	// Тело разобранного запроса
	std::string body = "";
	// Контейнер заголовков запроса
	const awh::proto::http::headers_t headers = __awh_make_headers__(REQUEST_WIRE, body);
	// Открываем поток запроса
	ASSERT_TRUE(front.request(headers, body));
	// Идентификатор активного потока
	const uint64_t sid = front.active();
	// Активный поток должен быть открыт
	ASSERT_TRUE(front.pending());
	// Обрываем активный поток до завершения ответа
	front.abortStream(sid);
	// Признак обрыва должен появиться
	EXPECT_TRUE(front.aborted());
	// Активный поток должен быть сброшен
	EXPECT_FALSE(front.pending());
	// Разрушение состояния потока должно быть отложено до выхода из парсера
	EXPECT_TRUE(front.deferred());
	// Обслуживаем отложенные состояния потока
	front.settle();
	// Отложенных состояний потока остаться не должно
	EXPECT_FALSE(front.deferred());
	// Состояние оборванного потока должно быть разрушено
	EXPECT_EQ(front.states(), 0u);
}

/**
 * @brief Тест локальных отказов фасадного клиента HTTP-прокси до запуска
 *
 * @details Клиент без события и без цели обязан отказывать предсказуемо:
 *          подключение, пауза, возобновление, отключение, приём и
 *          отправка возвращают неудачу и нуль, попытка повторного
 *          подключения без события ничего не ломает
 *
 */
TEST_F(ClientFrontsFixture, ClientRefusalsBeforeStart){
	// Создаём фасад клиента HTTP-прокси без события
	awh::client::http_proxy_t client(&this->_dns);
	// Проверяем отказ подключения без события
	ASSERT_FALSE(client.connect());
	// Проверяем отказ паузы без события
	ASSERT_FALSE(client.pause());
	// Проверяем отказ возобновления без события
	ASSERT_FALSE(client.resume());
	// Проверяем отказ отключения без события
	ASSERT_FALSE(client.disconnect());
	// Проверяем отказ приёма без события
	ASSERT_FALSE(client.recv());
	// Проверяем нулевую отправку без события
	ASSERT_EQ(client.send("GET / HTTP/1.1\r\n\r\n", 18), 0U);
	// Проверяем нулевую потоковую отправку без события
	ASSERT_EQ(client.send(7, "data", 4), 0U);
	// Устанавливаем авторизацию до запуска: обязана быть безопасной
	client.setUser("user", "pass");
	// Устанавливаем токен доступа до запуска
	client.setToken("token-value");
	// Устанавливаем схему авторизации до запуска
	client.scheme(awh::proto::http::auth_t::type_t::BASIC);
	// Проверяем повторный отказ подключения без события
	ASSERT_FALSE(client.connect());
	// Проверяем повторную нулевую отправку без события
	ASSERT_EQ(client.send("data", 4), 0U);
}

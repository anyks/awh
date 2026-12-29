/**
 * @file handshake.cpp
 * @date 2026-07-22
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
 * @brief Тесты защищённого рукопожатия — проверка полного цикла согласования TLS и DTLS между клиентом и сервером,
 *        верификации сертификатов и выбора протокола ALPN
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартные заголовочные файлы
 */
#include <string>
#include <vector>

/**
 * Подключаем заголовочный файл тестов кодера
 */
#include "tls.hpp"

/**
 * Подписываемся на пространство имён проекта
 */
using namespace awh;

/**
 * @brief Внутренние вспомогательные средства тестов рукопожатия
 *
 */
namespace {
	/**
	 * @brief Структура эндпоинта тестового обмена
	 *
	 * @details Кодер отдаёт исходящий шифртекст функцией обратного вызова чтения
	 *          с событием шифрования, а входящий принимает методом расшифровки.
	 *          Эндпоинт накапливает исходящий шифртекст и выданный приложению
	 *          открытый текст, что позволяет прогнать рукопожатие без сокетов
	 *
	 */
	typedef struct Endpoint {
		// Идентификатор шаблона контекста безопасности
		tls::coder::id_t context;
		// Идентификатор транспортного уровня передачи
		tls::coder::id_t transport;
		// Накопленный исходящий шифртекст
		std::string outgoing;
		// Накопленный принятый открытый текст
		std::string incoming;
		// Флаг выполненного рукопожатия
		bool handshaked;
		// Флаг отказа рукопожатия
		bool failed;
		// Количество переданных пиру октетов шифртекста
		size_t sent;
		/**
		 * @brief Конструктор структуры "Endpoint"
		 *
		 */
		explicit Endpoint() noexcept :
		 context(0), transport(0), handshaked(false), failed(false), sent(0) {}
	} endpoint_t;

	/**
	 * @brief Функция подключения функций обратного вызова эндпоинта
	 *
	 * @param endpoint эндпоинт тестового обмена
	 *
	 */
	static void subscribe(endpoint_t & endpoint) noexcept {
		// Устанавливаем функцию обратного вызова чтения
		tls::coder::io::on(endpoint.transport, [&endpoint](const tls::coder::id_t, const tls::coder::event_t event, const uint8_t * buffer, const size_t size) noexcept -> void {
			/**
			 * Определяем тип события кодера
			 */
			switch(static_cast <uint8_t> (event)){
				// Если событие является шифрованием - данные готовы к отправке пиру
				case static_cast <uint8_t> (tls::coder::event_t::ENCRYPTION):
					// Накапливаем исходящий шифртекст
					endpoint.outgoing.append(reinterpret_cast <const char *> (buffer), size);
				break;
				// Если событие является расшифровкой - данные предназначены приложению
				case static_cast <uint8_t> (tls::coder::event_t::DECRYPTION):
					// Накапливаем принятый открытый текст
					endpoint.incoming.append(reinterpret_cast <const char *> (buffer), size);
				break;
			}
		});
		// Устанавливаем функцию обратного вызова изменения состояния
		tls::coder::io::on(endpoint.transport, [&endpoint](const tls::coder::id_t, const tls::coder::state_t state) noexcept -> void {
			/**
			 * Определяем состояние кодера
			 */
			switch(static_cast <uint8_t> (state)){
				// Если рукопожатие выполнено
				case static_cast <uint8_t> (tls::coder::state_t::HANDSHAKED):
					// Устанавливаем флаг выполненного рукопожатия
					endpoint.handshaked = true;
				break;
				// Если рукопожатие завершилось отказом
				case static_cast <uint8_t> (tls::coder::state_t::HANDSHAKE_FAILED):
				// Если работа завершилась ошибкой
				case static_cast <uint8_t> (tls::coder::state_t::FAILED):
					// Устанавливаем флаг отказа рукопожатия
					endpoint.failed = true;
				break;
			}
		});
	}
	/**
	 * @brief Функция передачи накопленного шифртекста между эндпоинтами
	 *
	 * @param from  эндпоинт-отправитель
	 * @param to    эндпоинт-получатель
	 * @return      количество переданных октетов
	 *
	 */
	static size_t transfer(endpoint_t & from, endpoint_t & to) noexcept {
		// Если исходящих данных нет
		if(from.outgoing.empty())
			// Выводим нулевое количество переданных октетов
			return 0;
		// Забираем накопленный исходящий шифртекст
		const std::string buffer = from.outgoing;
		// Очищаем буфер исходящего шифртекста
		from.outgoing.clear();
		// Учитываем переданные пиру октеты
		from.sent += buffer.size();
		// Передаём шифртекст получателю на расшифровку
		tls::coder::io::decrypt(to.transport, buffer.data(), buffer.size());
		// Выводим количество переданных октетов
		return buffer.size();
	}
	/**
	 * @brief Функция выполнения рукопожатия между эндпоинтами
	 *
	 * @param client эндпоинт клиента
	 * @param server эндпоинт сервера
	 * @return       результат выполнения рукопожатия
	 *
	 */
	static bool establish(endpoint_t & client, endpoint_t & server) noexcept {
		/**
		 * Инициируем рукопожатие на обоих эндпоинтах однократно: далее оно
		 * продвигается подачей принятого шифртекста на расшифровку, как это
		 * устроено в рабочих примерах модуля
		 */
		tls::coder::io::handshake(client.transport);
		// Инициируем рукопожатие сервера
		tls::coder::io::handshake(server.transport);
		/**
		 * Выполняем обмен до завершения рукопожатия на обоих эндпоинтах
		 */
		for(size_t i = 0; i < 32; i++){
			// Передаём исходящий шифртекст клиента серверу
			const size_t sent = ::transfer(client, server);
			// Передаём исходящий шифртекст сервера клиенту
			const size_t received = ::transfer(server, client);
			// Если рукопожатие выполнено на обоих эндпоинтах
			if(client.handshaked && server.handshaked)
				// Выводим положительный результат
				return true;
			// Если рукопожатие завершилось отказом
			if(client.failed || server.failed)
				// Выводим отрицательный результат
				return false;
			// Если обмен данными прекратился
			if((sent == 0) && (received == 0))
				// Выводим отрицательный результат - обмен не сошёлся
				return false;
		}
		// Выводим отрицательный результат - обмен не сошёлся
		return false;
	}
	/**
	 * @brief Функция настройки пары эндпоинтов одностороннего TLS
	 *
	 * @param client      эндпоинт клиента
	 * @param server      эндпоинт сервера
	 * @param certificate сертификат сервера
	 * @param privateKey  приватный ключ сервера
	 *
	 */
	static void contexts(endpoint_t & client, endpoint_t & server, const std::string & certificate, const std::string & privateKey) noexcept {
		// Создаём шаблоны контекста безопасности
		client.context = tls::coder::io::context(event::node_t::CLIENT, event::protocol_t::TCP);
		server.context = tls::coder::io::context(event::node_t::SERVER, event::protocol_t::TCP);
		// Устанавливаем сертификат и приватный ключ сервера
		tls::coder::certificate::set(server.context, certificate);
		tls::coder::certificate::privateKey(server.context, privateKey);
		// Устанавливаем доверенный центр сертификации клиента
		tls::coder::certificate::ca(client.context, certificate);
		// Устанавливаем доменное имя удалённого узла на клиенте
		tls::coder::sni::set(client.context, "localhost");
		// Снимаем требование клиентского сертификата на сервере
		tls::coder::sni::validate(server.context, false);
	}
	/**
	 * @brief Функция запуска транспортных уровней пары эндпоинтов
	 *
	 * @param client эндпоинт клиента
	 * @param server эндпоинт сервера
	 *
	 */
	static void transports(endpoint_t & client, endpoint_t & server) noexcept {
		// Создаём транспортные уровни
		client.transport = tls::coder::io::transport(client.context);
		server.transport = tls::coder::io::transport(server.context);
		// Подключаем функции обратного вызова эндпоинтов
		::subscribe(client);
		::subscribe(server);
	}
	/**
	 * @brief Функция прогона рукопожатия MULTICERT с заданным именем узла клиента
	 *
	 * @param cts  шаблон контекста безопасности сервера в режиме мультисертификатов
	 * @param name имя узла, предъявляемое клиентом; пустое имя не шлёт расширения server_name
	 * @return     признак успешного завершения рукопожатия
	 *
	 */
	static bool __awh_multicert__(const tls::coder::id_t cts, const std::string & name) noexcept {
		// Эндпоинт клиента
		::endpoint_t client;
		// Эндпоинт сервера
		::endpoint_t server;
		// Создаём шаблон контекста безопасности клиента
		client.context = tls::coder::io::context(event::node_t::CLIENT, event::protocol_t::TCP);
		// Если имя узла задано
		if(!name.empty())
			// Устанавливаем доменное имя удалённого узла клиенту
			tls::coder::sni::set(client.context, name);
		// Отключаем проверку сертификата клиента: шаблоны несут самоподписанные сертификаты
		tls::coder::sni::validate(client.context, false);
		// Связь сервера заводится из общего шаблона мультисертификатов
		server.context = cts;
		// Создаём транспортный уровень клиента
		client.transport = tls::coder::io::transport(client.context);
		// Создаём транспортный уровень сервера
		server.transport = tls::coder::io::transport(server.context);
		// Подключаем функции обратного вызова клиента
		::subscribe(client);
		// Подключаем функции обратного вызова сервера
		::subscribe(server);
		// Рукопожатие обменом шифртекста
		const bool result = ::establish(client, server);
		// Разрушаем транспортный уровень клиента: обмен завершён
		tls::coder::io::destroy(client.transport);
		// Разрушаем транспортный уровень сервера: обмен завершён
		tls::coder::io::destroy(server.transport);
		// Разрушаем шаблон контекста безопасности клиента
		tls::coder::io::destroy(client.context);
		// Выводим признак успешного рукопожатия
		return result;
	}
};

/**
 * @brief Тест полного рукопожатия между клиентом и сервером
 *
 * @details Прогон без сокетов: шифртекст переносится между эндпоинтами вручную.
 *          Тест задействует весь тракт кодера - создание контекстов, настройку
 *          сертификата, функции обратного вызова уровня контекста и передачу
 *          прикладных данных после рукопожатия
 *
 */
TEST_F(TlsFixture, HandshakeLoopbackTest){
	// Проверяем что сертификат тестового узла сгенерирован
	ASSERT_FALSE(this->_certificate.empty());
	// Эндпоинт клиента
	::endpoint_t client;
	// Эндпоинт сервера
	::endpoint_t server;
	// Создаём шаблон контекста безопасности клиента
	client.context = tls::coder::io::context(event::node_t::CLIENT, event::protocol_t::TCP);
	// Создаём шаблон контекста безопасности сервера
	server.context = tls::coder::io::context(event::node_t::SERVER, event::protocol_t::TCP);
	// Проверяем что шаблоны контекста созданы
	ASSERT_NE(client.context, 0u);
	ASSERT_NE(server.context, 0u);
	// Устанавливаем сертификат сервера
	tls::coder::certificate::set(server.context, this->_certificate);
	// Устанавливаем приватный ключ сервера
	tls::coder::certificate::privateKey(server.context, this->_privateKey);
	// Устанавливаем доверенный центр сертификации клиента
	tls::coder::certificate::ca(client.context, this->_certificate);
	// Устанавливаем доменное имя удалённого узла на клиенте
	tls::coder::sni::set(client.context, "localhost");
	/**
	 * Снимаем проверку сертификата на сервере: шаблон контекста создаётся
	 * с включённой проверкой, а на серверном узле это означает требование
	 * клиентского сертификата, то есть взаимную аутентификацию. Тесты
	 * проверяют односторонний TLS, поэтому требование снимается явно
	 */
	tls::coder::sni::validate(server.context, false);
	// Создаём транспортный уровень клиента
	client.transport = tls::coder::io::transport(client.context);
	// Создаём транспортный уровень сервера
	server.transport = tls::coder::io::transport(server.context);
	// Проверяем что транспортные уровни созданы
	ASSERT_NE(client.transport, 0u);
	ASSERT_NE(server.transport, 0u);
	// Подключаем функции обратного вызова клиента
	::subscribe(client);
	// Подключаем функции обратного вызова сервера
	::subscribe(server);
	// Выполняем рукопожатие между эндпоинтами
	ASSERT_TRUE(::establish(client, server));
	// Проверяем что рукопожатие выполнено на обоих эндпоинтах
	ASSERT_TRUE(client.handshaked);
	ASSERT_TRUE(server.handshaked);
	// Проверяем что согласованный шифр доступен
	ASSERT_FALSE(tls::coder::ciphers::info(client.transport).empty());
	// Передаваемое прикладное сообщение
	const std::string message = "прикладные данные поверх установленного соединения";
	// Шифруем прикладное сообщение на клиенте
	ASSERT_TRUE(tls::coder::io::encrypt(client.transport, message.data(), message.size()));
	// Передаём шифртекст серверу
	ASSERT_GT(::transfer(client, server), 0u);
	// Проверяем что сервер принял сообщение без искажений
	ASSERT_EQ(server.incoming, message);
	// Выполняем удаление созданных объектов
	ASSERT_TRUE(tls::coder::io::destroy(client.transport));
	ASSERT_TRUE(tls::coder::io::destroy(server.transport));
	ASSERT_TRUE(tls::coder::io::destroy(client.context));
	ASSERT_TRUE(tls::coder::io::destroy(server.context));
}

/**
 * @brief Тест согласования протокола приложения при рукопожатии
 *
 * @details Задействует функцию обратного вызова выбора протокола на сервере -
 *          одну из устанавливаемых на шаблон контекста безопасности. Списки
 *          сторон несут различные числовые идентификаторы одного и того же
 *          имени: выбор согласованного имени проверяется по alpn(id) каждой
 *          стороны и по строке имени в info(id), а не по совпадению номеров
 *
 */
TEST_F(TlsFixture, HandshakeAlpnTest){
	// Эндпоинт клиента
	::endpoint_t client;
	// Эндпоинт сервера
	::endpoint_t server;
	// Создаём шаблоны контекста безопасности
	client.context = tls::coder::io::context(event::node_t::CLIENT, event::protocol_t::TCP);
	server.context = tls::coder::io::context(event::node_t::SERVER, event::protocol_t::TCP);
	// Проверяем что шаблоны контекста созданы
	ASSERT_NE(client.context, 0u);
	ASSERT_NE(server.context, 0u);
	// Устанавливаем сертификат и приватный ключ сервера
	tls::coder::certificate::set(server.context, this->_certificate);
	tls::coder::certificate::privateKey(server.context, this->_privateKey);
	// Устанавливаем доверенный центр сертификации клиента
	tls::coder::certificate::ca(client.context, this->_certificate);
	// Устанавливаем доменное имя удалённого узла на клиенте
	tls::coder::sni::set(client.context, "localhost");
	// Устанавливаем список протоколов приложения клиента
	tls::coder::alpn::set(client.context, {tls::coder::alpn_t{7, "h2"}, tls::coder::alpn_t{9, "http/1.1"}});
	// Устанавливаем список протоколов приложения сервера
	tls::coder::alpn::set(server.context, {tls::coder::alpn_t{0, "h2"}, tls::coder::alpn_t{1, "http/1.1"}});
	/**
	 * Снимаем проверку сертификата на сервере: шаблон контекста создаётся
	 * с включённой проверкой, а на серверном узле это означает требование
	 * клиентского сертификата, то есть взаимную аутентификацию. Тесты
	 * проверяют односторонний TLS, поэтому требование снимается явно
	 */
	tls::coder::sni::validate(server.context, false);
	// Создаём транспортные уровни
	client.transport = tls::coder::io::transport(client.context);
	server.transport = tls::coder::io::transport(server.context);
	// Проверяем что транспортные уровни созданы
	ASSERT_NE(client.transport, 0u);
	ASSERT_NE(server.transport, 0u);
	// Подключаем функции обратного вызова эндпоинтов
	::subscribe(client);
	::subscribe(server);
	// Выполняем рукопожатие между эндпоинтами
	ASSERT_TRUE(::establish(client, server));
	// Проверяем что рукопожатие выполнено на обоих эндпоинтах
	ASSERT_TRUE(client.handshaked);
	ASSERT_TRUE(server.handshaked);
	// Проверяем что клиент получил свой числовой идентификатор согласованного протокола
	ASSERT_EQ(tls::coder::alpn::get(client.transport), 7);
	// Проверяем что сервер получил свой числовой идентификатор согласованного протокола
	ASSERT_EQ(tls::coder::alpn::get(server.transport), 0);
	// Проверяем что сведения клиента несут имя согласованного протокола
	ASSERT_NE(tls::coder::io::info(client.transport).find("Protocol ALPN: h2\n"), std::string::npos);
	// Проверяем что сведения сервера несут имя согласованного протокола
	ASSERT_NE(tls::coder::io::info(server.transport).find("Protocol ALPN: h2\n"), std::string::npos);
	// Разрушаем транспортные уровни и шаблоны контекста: обмен завершён
	ASSERT_TRUE(tls::coder::io::destroy(client.transport));
	ASSERT_TRUE(tls::coder::io::destroy(server.transport));
	ASSERT_TRUE(tls::coder::io::destroy(client.context));
	ASSERT_TRUE(tls::coder::io::destroy(server.context));
}

/**
 * @brief Тест согласования http/1.1 при различных идентификаторах сторон
 *
 * @details Клиент предлагает h2 и http/1.1, сервер поддерживает лишь http/1.1
 *          под своим номером: согласованное имя должно дать каждой стороне её
 *          собственный числовой идентификатор, а info(id) - имя протокола,
 *          по которому потребитель выбирает фронт без захардкоженных номеров
 *
 */
TEST_F(TlsFixture, HandshakeAlpnHttp1Test){
	// Эндпоинт клиента
	::endpoint_t client;
	// Эндпоинт сервера
	::endpoint_t server;
	// Создаём шаблон контекста безопасности клиента
	client.context = tls::coder::io::context(event::node_t::CLIENT, event::protocol_t::TCP);
	// Создаём шаблон контекста безопасности сервера
	server.context = tls::coder::io::context(event::node_t::SERVER, event::protocol_t::TCP);
	// Проверяем что шаблоны контекста созданы
	ASSERT_NE(client.context, 0u);
	ASSERT_NE(server.context, 0u);
	// Устанавливаем сертификат сервера
	tls::coder::certificate::set(server.context, this->_certificate);
	// Устанавливаем приватный ключ сервера
	tls::coder::certificate::privateKey(server.context, this->_privateKey);
	// Устанавливаем доверенный центр сертификации клиента
	tls::coder::certificate::ca(client.context, this->_certificate);
	// Устанавливаем доменное имя удалённого узла на клиенте
	tls::coder::sni::set(client.context, "localhost");
	// Устанавливаем список протоколов приложения клиента
	tls::coder::alpn::set(client.context, {tls::coder::alpn_t{7, "h2"}, tls::coder::alpn_t{9, "http/1.1"}});
	// Устанавливаем список протоколов приложения сервера
	tls::coder::alpn::set(server.context, {tls::coder::alpn_t{1, "http/1.1"}});
	/**
	 * Снимаем проверку сертификата на сервере: шаблон контекста создаётся
	 * с включённой проверкой, а на серверном узле это означает требование
	 * клиентского сертификата, то есть взаимную аутентификацию. Тесты
	 * проверяют односторонний TLS, поэтому требование снимается явно
	 */
	tls::coder::sni::validate(server.context, false);
	// Создаём транспортный уровень клиента
	client.transport = tls::coder::io::transport(client.context);
	// Создаём транспортный уровень сервера
	server.transport = tls::coder::io::transport(server.context);
	// Проверяем что транспортные уровни созданы
	ASSERT_NE(client.transport, 0u);
	ASSERT_NE(server.transport, 0u);
	// Подключаем функции обратного вызова эндпоинтов
	::subscribe(client);
	::subscribe(server);
	// Проверяем что рукопожатие обменом шифртекста завершается успешно
	ASSERT_TRUE(::establish(client, server));
	// Проверяем что рукопожатие выполнено на обоих эндпоинтах
	ASSERT_TRUE(client.handshaked);
	ASSERT_TRUE(server.handshaked);
	// Проверяем что клиент получил свой числовой идентификатор http/1.1
	ASSERT_EQ(tls::coder::alpn::get(client.transport), 9);
	// Проверяем что сервер получил свой числовой идентификатор http/1.1
	ASSERT_EQ(tls::coder::alpn::get(server.transport), 1);
	// Проверяем что сведения клиента несут имя согласованного протокола
	ASSERT_NE(tls::coder::io::info(client.transport).find("Protocol ALPN: http/1.1\n"), std::string::npos);
	// Проверяем что сведения сервера несут имя согласованного протокола
	ASSERT_NE(tls::coder::io::info(server.transport).find("Protocol ALPN: http/1.1\n"), std::string::npos);
	// Разрушаем транспортные уровни и шаблоны контекста: обмен завершён
	ASSERT_TRUE(tls::coder::io::destroy(client.transport));
	ASSERT_TRUE(tls::coder::io::destroy(server.transport));
	ASSERT_TRUE(tls::coder::io::destroy(client.context));
	ASSERT_TRUE(tls::coder::io::destroy(server.context));
}

/**
 * @brief Тест сведений о соединении без согласования протокола приложения
 *
 * @details Ни одна сторона не задаёт список ALPN: alpn(id) остаётся нулём,
 *          а info(id) несёт строку протокола с пустым именем. Потребитель,
 *          выбирающий фронт по имени, обязан отличать пустое имя от h2 и
 *          http/1.1, а не принимать отсутствие согласования за HTTP/2
 *
 */
TEST_F(TlsFixture, HandshakeAlpnAbsentTest){
	// Эндпоинт клиента
	::endpoint_t client;
	// Эндпоинт сервера
	::endpoint_t server;
	// Создаём шаблон контекста безопасности клиента
	client.context = tls::coder::io::context(event::node_t::CLIENT, event::protocol_t::TCP);
	// Создаём шаблон контекста безопасности сервера
	server.context = tls::coder::io::context(event::node_t::SERVER, event::protocol_t::TCP);
	// Проверяем что шаблоны контекста созданы
	ASSERT_NE(client.context, 0u);
	ASSERT_NE(server.context, 0u);
	// Устанавливаем сертификат сервера
	tls::coder::certificate::set(server.context, this->_certificate);
	// Устанавливаем приватный ключ сервера
	tls::coder::certificate::privateKey(server.context, this->_privateKey);
	// Устанавливаем доверенный центр сертификации клиента
	tls::coder::certificate::ca(client.context, this->_certificate);
	// Устанавливаем доменное имя удалённого узла на клиенте
	tls::coder::sni::set(client.context, "localhost");
	/**
	 * Снимаем проверку сертификата на сервере: шаблон контекста создаётся
	 * с включённой проверкой, а на серверном узле это означает требование
	 * клиентского сертификата, то есть взаимную аутентификацию. Тесты
	 * проверяют односторонний TLS, поэтому требование снимается явно
	 */
	tls::coder::sni::validate(server.context, false);
	// Создаём транспортный уровень клиента
	client.transport = tls::coder::io::transport(client.context);
	// Создаём транспортный уровень сервера
	server.transport = tls::coder::io::transport(server.context);
	// Проверяем что транспортные уровни созданы
	ASSERT_NE(client.transport, 0u);
	ASSERT_NE(server.transport, 0u);
	// Подключаем функции обратного вызова эндпоинтов
	::subscribe(client);
	::subscribe(server);
	// Проверяем что рукопожатие обменом шифртекста завершается успешно
	ASSERT_TRUE(::establish(client, server));
	// Проверяем что рукопожатие выполнено на обоих эндпоинтах
	ASSERT_TRUE(client.handshaked);
	ASSERT_TRUE(server.handshaked);
	// Проверяем что идентификатор протокола клиента остался нулевым
	ASSERT_EQ(tls::coder::alpn::get(client.transport), 0);
	// Проверяем что идентификатор протокола сервера остался нулевым
	ASSERT_EQ(tls::coder::alpn::get(server.transport), 0);
	// Сведения о соединении клиента
	const std::string clientInfo = tls::coder::io::info(client.transport);
	// Сведения о соединении сервера
	const std::string serverInfo = tls::coder::io::info(server.transport);
	// Проверяем что строка протокола клиента присутствует с пустым именем
	ASSERT_NE(clientInfo.find("Protocol ALPN: \n"), std::string::npos);
	// Проверяем что строка протокола сервера присутствует с пустым именем
	ASSERT_NE(serverInfo.find("Protocol ALPN: \n"), std::string::npos);
	// Проверяем что пустое имя не выдаётся за h2
	ASSERT_EQ(clientInfo.find("Protocol ALPN: h2"), std::string::npos);
	// Проверяем что пустое имя не выдаётся за http/1.1
	ASSERT_EQ(clientInfo.find("Protocol ALPN: http/1.1"), std::string::npos);
	// Разрушаем транспортные уровни и шаблоны контекста: обмен завершён
	ASSERT_TRUE(tls::coder::io::destroy(client.transport));
	ASSERT_TRUE(tls::coder::io::destroy(server.transport));
	ASSERT_TRUE(tls::coder::io::destroy(client.context));
	ASSERT_TRUE(tls::coder::io::destroy(server.context));
}

/**
 * @brief Тест выбора сертификата сервера по имени узла в режиме мультисертификатов
 *
 * @details Базовый и именованные шаблоны несут режим MULTICERT; именованные
 *          заведены в карте сплайса под своими именами. Предъявленное имя
 *          выбирает именованный шаблон: его годная подлинность проходит, а
 *          негодная (цепочка без ключа) обрывает рукопожатие — этим выбор по
 *          имени и доказан. Без имени либо с чужим именем связь остаётся на
 *          общей подлинности базового шаблона и рукопожатие проходит
 *
 */
TEST_F(TlsFixture, HandshakeMulticertTest){
	// Создаём базовый шаблон контекста безопасности сервера
	const tls::coder::id_t base = tls::coder::io::context(event::node_t::SERVER, event::protocol_t::TCP);
	// Устанавливаем режим работы с несколькими сертификатами TLS
	tls::coder::mode::set(base, tls::coder::mode_t::MULTICERT);
	// Устанавливаем сертификат базового шаблона
	tls::coder::certificate::set(base, this->_certificate);
	// Устанавливаем приватный ключ базового шаблона
	tls::coder::certificate::privateKey(base, this->_privateKey);
	// Отключаем проверку имени сервера в сертификате
	tls::coder::sni::validate(base, false);
	// Создаём шаблон с точным именем anyks.com
	const tls::coder::id_t named = tls::coder::io::context(event::node_t::SERVER, event::protocol_t::TCP);
	// Устанавливаем режим работы с несколькими сертификатами TLS
	tls::coder::mode::set(named, tls::coder::mode_t::MULTICERT);
	// Заводим шаблон в карте сплайса под именем anyks.com
	tls::coder::sni::set(named, "anyks.com");
	// Устанавливаем сертификат именованного шаблона
	tls::coder::certificate::set(named, this->_certificate);
	// Устанавливаем приватный ключ именованного шаблона
	tls::coder::certificate::privateKey(named, this->_privateKey);
	// Отключаем проверку имени сервера в сертификате
	tls::coder::sni::validate(named, false);
	// Создаём шаблон с точным именем broken.test
	const tls::coder::id_t broken = tls::coder::io::context(event::node_t::SERVER, event::protocol_t::TCP);
	// Устанавливаем режим работы с несколькими сертификатами TLS
	tls::coder::mode::set(broken, tls::coder::mode_t::MULTICERT);
	// Заводим шаблон в карте сплайса под именем broken.test
	tls::coder::sni::set(broken, "broken.test");
	// Устанавливаем сертификат без приватного ключа: подлинность шаблона негодна
	tls::coder::certificate::set(broken, this->_certificate);
	// Отключаем проверку имени сервера в сертификате
	tls::coder::sni::validate(broken, false);
	// Именованный шаблон с годной подлинностью выбирается по имени и проходит
	ASSERT_TRUE(::__awh_multicert__(base, "anyks.com"));
	// Без имени узла связь остаётся на общей подлинности базового шаблона
	ASSERT_TRUE(::__awh_multicert__(base, ""));
	// Чужое имя в карте сплайса не заведено: связь остаётся на общей подлинности
	ASSERT_TRUE(::__awh_multicert__(base, "unknown.test"));
	// Негодная подлинность выбранного шаблона обрывает рукопожатие: выбор по имени сработал
	ASSERT_FALSE(::__awh_multicert__(base, "broken.test"));
	// Разрушаем именованный шаблон: обмен завершён
	ASSERT_TRUE(tls::coder::io::destroy(named));
	// Разрушаем шаблон с негодной подлинностью: обмен завершён
	ASSERT_TRUE(tls::coder::io::destroy(broken));
	// Разрушаем базовый шаблон: обмен завершён
	ASSERT_TRUE(tls::coder::io::destroy(base));
}

/**
 * @brief Тест отказа рукопожатия при недоверенном сертификате
 *
 * @details Клиент без указанного доверенного центра сертификации не должен
 *          принимать самоподписанный сертификат сервера
 *
 */
TEST_F(TlsFixture, HandshakeUntrustedCertificateTest){
	// Эндпоинт клиента
	::endpoint_t client;
	// Эндпоинт сервера
	::endpoint_t server;
	// Создаём шаблоны контекста безопасности
	client.context = tls::coder::io::context(event::node_t::CLIENT, event::protocol_t::TCP);
	server.context = tls::coder::io::context(event::node_t::SERVER, event::protocol_t::TCP);
	// Проверяем что шаблоны контекста созданы
	ASSERT_NE(client.context, 0u);
	ASSERT_NE(server.context, 0u);
	// Устанавливаем сертификат и приватный ключ сервера
	tls::coder::certificate::set(server.context, this->_certificate);
	tls::coder::certificate::privateKey(server.context, this->_privateKey);
	// Устанавливаем доменное имя удалённого узла на клиенте
	tls::coder::sni::set(client.context, "localhost");
	/**
	 * Снимаем проверку сертификата на сервере: шаблон контекста создаётся
	 * с включённой проверкой, а на серверном узле это означает требование
	 * клиентского сертификата, то есть взаимную аутентификацию. Тест проверяет
	 * односторонний TLS, поэтому требование снимается явно
	 */
	tls::coder::sni::validate(server.context, false);
	/**
	 * Доверенный центр сертификации клиенту намеренно не задаётся: сертификат
	 * сервера самоподписанный и в системном хранилище отсутствует
	 */
	client.transport = tls::coder::io::transport(client.context);
	// Создаём транспортный уровень сервера
	server.transport = tls::coder::io::transport(server.context);
	// Проверяем что транспортные уровни созданы
	ASSERT_NE(client.transport, 0u);
	ASSERT_NE(server.transport, 0u);
	// Подключаем функции обратного вызова эндпоинтов
	::subscribe(client);
	::subscribe(server);
	// Проверяем что рукопожатие не выполнено
	ASSERT_FALSE(::establish(client, server));
	// Проверяем что рукопожатие клиента не завершилось успехом
	ASSERT_FALSE(client.handshaked);
	/**
	 * Транспортные уровни после неудачного рукопожатия удалению не подлежат:
	 * кодер помечает их на удаление самостоятельно, поэтому повторный вызов
	 * отвергается. Удаляются только шаблоны контекста
	 */
	ASSERT_TRUE(tls::coder::io::destroy(client.context));
	ASSERT_TRUE(tls::coder::io::destroy(server.context));
}

/**
 * @brief Тест рукопожатия со сжатым сертификатом (RFC 8879)
 *
 * @details Прогоняется каждым из трёх методов. Сжатие обязано действительно
 *          случиться: поток сервера со сжатым сертификатом короче, чем без него,
 *          иначе проверка прошла бы и при молча отключённом сжатии
 *
 */
TEST_F(TlsFixture, HandshakeCompressedCertificateTest){
	// Проверяем что сертификат тестового узла сгенерирован
	ASSERT_FALSE(this->_certificate.empty());
	// Количество октетов сервера без сжатия сертификата
	size_t plain = 0;
	{
		// Эндпоинты обмена
		::endpoint_t client, server;
		// Настраиваем контексты
		::contexts(client, server, this->_certificate, this->_privateKey);
		// Запускаем транспортные уровни
		::transports(client, server);
		// Выполняем рукопожатие без сжатия
		ASSERT_TRUE(::establish(client, server));
		// Запоминаем объём потока сервера
		plain = server.sent;
		// Выполняем удаление созданных объектов
		ASSERT_TRUE(tls::coder::io::destroy(client.transport));
		ASSERT_TRUE(tls::coder::io::destroy(server.transport));
		ASSERT_TRUE(tls::coder::io::destroy(client.context));
		ASSERT_TRUE(tls::coder::io::destroy(server.context));
	}
	/**
	 * Перебираем методы сжатия сертификата
	 */
	for(const auto method : {compressor::method_t::ZLIB, compressor::method_t::BROTLI, compressor::method_t::ZSTD}){
		// Эндпоинты обмена
		::endpoint_t client, server;
		// Настраиваем контексты
		::contexts(client, server, this->_certificate, this->_privateKey);
		// Разрешаем сжатие сертификата обеим сторонам
		tls::coder::compressors::set(client.context, {method});
		tls::coder::compressors::set(server.context, {method});
		// Запускаем транспортные уровни
		::transports(client, server);
		// Выполняем рукопожатие со сжатым сертификатом
		ASSERT_TRUE(::establish(client, server)) << "метод " << static_cast <uint32_t> (method);
		// Проверяем что сертификат действительно ушёл сжатым
		ASSERT_LT(server.sent, plain) << "метод " << static_cast <uint32_t> (method) << ": сжатие не случилось";
		// Выполняем удаление созданных объектов
		ASSERT_TRUE(tls::coder::io::destroy(client.transport));
		ASSERT_TRUE(tls::coder::io::destroy(server.transport));
		ASSERT_TRUE(tls::coder::io::destroy(client.context));
		ASSERT_TRUE(tls::coder::io::destroy(server.context));
	}
}

TEST_F(TlsFixture, CertificateInfoRendersSubjectIssuerTest){
	// Эндпоинт клиента
	::endpoint_t client;
	// Эндпоинт сервера
	::endpoint_t server;
	// Создаём шаблон контекста безопасности клиента
	client.context = tls::coder::io::context(event::node_t::CLIENT, event::protocol_t::TCP);
	// Создаём шаблон контекста безопасности сервера
	server.context = tls::coder::io::context(event::node_t::SERVER, event::protocol_t::TCP);
	// Проверяем что шаблоны контекста созданы
	ASSERT_NE(client.context, 0u);
	ASSERT_NE(server.context, 0u);
	// Устанавливаем сертификат сервера
	tls::coder::certificate::set(server.context, this->_certificate);
	// Устанавливаем приватный ключ сервера
	tls::coder::certificate::privateKey(server.context, this->_privateKey);
	// Устанавливаем доверенный центр сертификации клиента
	tls::coder::certificate::ca(client.context, this->_certificate);
	// Устанавливаем доменное имя удалённого узла на клиенте
	tls::coder::sni::set(client.context, "localhost");
	// Снимаем проверку сертификата на сервере: взаимная аутентификация тестом не нужна
	tls::coder::sni::validate(server.context, false);
	// Создаём транспортный уровень клиента
	client.transport = tls::coder::io::transport(client.context);
	// Создаём транспортный уровень сервера
	server.transport = tls::coder::io::transport(server.context);
	// Проверяем что транспортные уровни созданы
	ASSERT_NE(client.transport, 0u);
	ASSERT_NE(server.transport, 0u);
	// Подключаем функции обратного вызова клиента
	::subscribe(client);
	// Подключаем функции обратного вызова сервера
	::subscribe(server);
	// Проводим рукопожатие между эндпоинтами
	ASSERT_TRUE(::establish(client, server));
	// Проверяем что рукопожатие выполнено на обоих эндпоинтах
	ASSERT_TRUE(client.handshaked);
	ASSERT_TRUE(server.handshaked);
	// Информация о сертификате собеседника клиента
	const std::string peerInfo = tls::coder::certificate::info(client.transport);
	// Информация обязана нести владельца сертификата
	ASSERT_NE(peerInfo.find("Subject: "), std::string::npos) << peerInfo;
	// Информация обязана нести издателя сертификата
	ASSERT_NE(peerInfo.find("Issuer: "), std::string::npos) << peerInfo;
	// Информация о сертификате шаблона обязана быть пустой
	ASSERT_TRUE(tls::coder::certificate::info(client.context).empty());
	// Информация о неизвестном идентификаторе обязана быть пустой
	ASSERT_TRUE(tls::coder::certificate::info(424242).empty());
	// Удаляем созданные объекты
	ASSERT_TRUE(tls::coder::io::destroy(client.transport));
	ASSERT_TRUE(tls::coder::io::destroy(server.transport));
	ASSERT_TRUE(tls::coder::io::destroy(client.context));
	ASSERT_TRUE(tls::coder::io::destroy(server.context));
}

/**
 * @brief Тест рукопожатия с включёнными OCSP и SCT на клиенте
 *
 * @details SCT и OCSP на клиентском шаблоне обязаны применяться при создании
 *          транспортного уровня и не ломать одностороннее рукопожатие:
 *          обе стороны обязаны завершить согласование, а шифр после него
 *          обязан читаться непустым
 *
 */
TEST_F(TlsFixture, HandshakeWithSctAndOcspEnabledTest){
	// Проверяем что сертификат тестового узла сгенерирован
	ASSERT_FALSE(this->_certificate.empty());
	// Эндпоинт клиента
	::endpoint_t client;
	// Эндпоинт сервера
	::endpoint_t server;
	// Создаём шаблон контекста безопасности клиента
	client.context = tls::coder::io::context(event::node_t::CLIENT, event::protocol_t::TCP);
	// Создаём шаблон контекста безопасности сервера
	server.context = tls::coder::io::context(event::node_t::SERVER, event::protocol_t::TCP);
	// Проверяем что шаблоны контекста созданы
	ASSERT_NE(client.context, 0u);
	ASSERT_NE(server.context, 0u);
	// Устанавливаем сертификат сервера
	tls::coder::certificate::set(server.context, this->_certificate);
	// Устанавливаем приватный ключ сервера
	tls::coder::certificate::privateKey(server.context, this->_privateKey);
	// Устанавливаем доверенный центр сертификации клиента
	tls::coder::certificate::ca(client.context, this->_certificate);
	// Устанавливаем доменное имя удалённого узла на клиенте
	tls::coder::sni::set(client.context, "localhost");
	// Включаем запрос меток времени сертификата на клиенте
	tls::coder::sct::enable(client.context);
	// Включаем проверку состояния сертификата на клиенте
	tls::coder::ocsp::enable(client.context);
	/**
	 * Снимаем проверку сертификата на сервере: шаблон создаётся с включённой
	 * проверкой, а односторонний TLS клиентского сертификата не требует
	 */
	tls::coder::sni::validate(server.context, false);
	// Создаём транспортный уровень клиента
	client.transport = tls::coder::io::transport(client.context);
	// Создаём транспортный уровень сервера
	server.transport = tls::coder::io::transport(server.context);
	// Проверяем что транспортные уровни созданы
	ASSERT_NE(client.transport, 0u);
	ASSERT_NE(server.transport, 0u);
	// Подключаем функции обратного вызова клиента
	::subscribe(client);
	// Подключаем функции обратного вызова сервера
	::subscribe(server);
	// Рукопожатие между эндпоинтами обязано завершиться обменом шифртекста
	ASSERT_TRUE(::establish(client, server));
	// Проверяем что рукопожатие выполнено на обоих эндпоинтах
	ASSERT_TRUE(client.handshaked);
	ASSERT_TRUE(server.handshaked);
	// Проверяем что согласованный шифр доступен после SCT/OCSP-настроек
	ASSERT_FALSE(tls::coder::ciphers::info(client.transport).empty());
	// Удаление созданных объектов завершает проверку
	ASSERT_TRUE(tls::coder::io::destroy(client.transport));
	ASSERT_TRUE(tls::coder::io::destroy(server.transport));
	ASSERT_TRUE(tls::coder::io::destroy(client.context));
	ASSERT_TRUE(tls::coder::io::destroy(server.context));
}

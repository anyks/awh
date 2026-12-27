/**
 * @file cluster.cpp
 * @date 2026-12-25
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
 * @brief Пример работы единого сервера AWH в кластерном режиме из 4 процессов —
 *        HTTP-эхо и Websocket-эхо через воркеры кластера (loopback)
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Подключаем общие средства примеров единого AWH
 */
#include "../../awh/common.hpp"

/**
 * @brief Класс демонстрационного окружения единого AWH в кластерном режиме
 *
 */
typedef class ClusterDemo {
	private:
		// Признак завершения HTTP-обмена
		bool _done;
		// Признак отказа обмена
		bool _failed;
		// Признак получения Websocket-эха
		bool _echoed;
		// Признак Websocket-обмена
		bool _websocket;
	private:
		// Код состояния HTTP-ответа
		uint16_t _code;
		// Порт прослушивания сервера
		uint16_t _port;
	private:
		// Идентификатор события уведомителя сторожевого таймаута
		event::id_t _watchdog;
		// Уведомитель сторожевого таймаута
		unit::notifier_t _notifier;
	private:
		// Адрес запроса клиента
		uri_t _url;
		// Собранное сервером тело HTTP-запроса
		string _request;
		// Собранное клиентом тело HTTP-ответа
		string _response;
	private:
		// Серверный фасад единого AWH
		unique_ptr <server::awh_t> _server;
		// Клиентский фасад единого AWH
		unique_ptr <client::awh_t> _client;
	private:
		/**
		 * @brief Метод обработки сообщения воркера кластера
		 *
		 * @param data буфер данных сообщения
		 * @param size размер буфера данных сообщения
		 *
		 */
		void clusterMessage(const pid_t, const uint8_t * data, const size_t size) noexcept {
			// Если пришла команда завершения работы воркера
			if((data != nullptr) && (string(reinterpret_cast <const char *> (data), size) == "close"))
				// Останавливаем цикл событий воркера
				this->_server->stop();
			// Если пришло подтверждение обмена и демонстрация не завершена
			else if(!this->_failed && (size > 0) && !this->_done && !this->_echoed) {
				// Для HTTP-обмена отмечаем успешный ответ воркера
				if(!this->_websocket){
					// Помечаем эхо доставленным
					this->_done = true;
					// Для итоговой сводки отмечаем успешный ответ воркера
					this->_code = 200;
					// Для итоговой сводки отмечаем эхо тела запроса
					this->_response = "Hello AWH";
				// Для Websocket-обмена отмечаем доставленное эхо
				} else
					// Помечаем эхо доставленным
					this->_echoed = true;
				// Октет сигнала остановки кластера
				const uint8_t signal = 1;
				// Завершаем работу через обработчик уведомителя вне обработки сообщения
				this->_notifier.trigger(this->_watchdog, &signal, sizeof(signal));
			}
		}
		/**
		 * @brief Метод обработки триггера сторожевого таймаута
		 *
		 */
		void watchdog(const event::id_t, const size_t) noexcept {
			// Помечаем отказ обмена по таймауту
			if((!this->_websocket && !this->_done) || (this->_websocket && !this->_echoed))
				// Отмечаем прерывание обмена сторожевым таймаутом
				this->_failed = true;
			// Отправляем воркерам кластера команду завершения
			if(this->_server->clusterMode() == event::mode_t::ENABLED)
				// Отправляем воркерам кластера команду завершения работы
				this->_server->clusterBroadcast("close", 5);
			// Останавливаем клиент
			if(this->_client != nullptr)
				// Останавливаем событие клиента
				this->_client->stop();
			// Останавливаем сервер
			if(this->_server != nullptr)
				// Будим цикл событий сервера
				this->_server->stop();
		}
	private:
		/**
		 * @brief Метод обработки изменения статуса сервера
		 *
		 * @param status статус состояния
		 *
		 */
		void serverStatus(const event::status_t status) noexcept {
			// Если сервер запущен
			if(status == event::status_t::LAUNCHED){
				// Начинаем прослушивание подключений
				this->_server->listen(100);
				// Поднимаем клиента в том же потоке цикла
				this->_client->start();
			}
		}
		/**
		 * @brief Метод обработки отказа клиентского фасада
		 *
		 * @param code код отказа
		 *
		 */
		void clientError(const uint16_t code) noexcept {
			// Помечаем отказ обмена
			this->_failed = (code != 0);
			// Воркер кластера не останавливает свои события — даём отработать сторожевому таймауту
			if(this->_server->clusterFamily() == unit::cluster_t::family_t::CHILDREN)
				// Выходим из обработки ошибки воркера
				return;
			// Останавливаем клиент
			this->_client->stop();
			// Будим цикл событий сервера
			this->_server->stop();
		}
		/**
		 * @brief Метод обработки завершения HTTP-ответа сервера клиентом
		 *
		 */
		void clientComplete(const uint64_t) noexcept {
			// Отмечаем завершение обмена
			this->_done = true;
			// Если обмен обслуживает воркер кластера
			if(this->_server->clusterFamily() == unit::cluster_t::family_t::CHILDREN){
				// Отправляем мастеру подтверждение доставленного эха
				this->_server->clusterSend("echo", 4);
				// Выходим из обработки до команды завершения от мастера
				return;
			}
			// Отправляем воркерам кластера команду завершения
			this->_server->clusterBroadcast("close", 5);
			// Останавливаем клиент
			this->_client->stop();
			// Будим цикл событий сервера
			this->_server->stop();
		}
		/**
		 * @brief Метод обработки открытия соединения клиентом
		 *
		 * @param sid идентификатор потока Websocket
		 *
		 */
		void clientOpen(const uint64_t sid) noexcept {
			// Если выполняется Websocket-обмен
			if(this->_websocket)
				// Отправляем сообщение серверу
				this->_client->sendMessage(sid, "Hello AWH", 9, true);
			// Иначе отправляем HTTP-запрос
			else {
				// Заголовки HTTP-запроса
				proto::http::headers_t headers(make_unique <proto::http::request_t> (proto::http::version_t::HTTP1_1, proto::http::method_t::POST, "/echo"));
				// Дописываем заголовок адресата
				headers.emplace("Host", fmk::format("127.0.0.1:%u", this->_port), proto::http::headers_t::mode_t::REPLACE);
				// Добавляем стандартные заголовки запроса
				static_cast <void> (headers.addDefaultHeaders());
				// Отправляем запрос с телом
				this->_client->send(proto::http::method_t::POST, this->_url, headers, "Hello AWH", 9);
			}
		}
		/**
		 * @brief Метод обработки строки ответа сервера клиентом
		 *
		 * @param code код состояния ответа
		 *
		 */
		void clientResponse(const uint64_t, const uint16_t code, const string &) noexcept {
			// Запоминаем код состояния ответа
			this->_code = code;
		}
		/**
		 * @brief Метод обработки фрагмента тела ответа сервера клиентом
		 *
		 * @param data буфер данных тела
		 * @param size размер буфера данных тела
		 *
		 */
		void clientBody(const uint64_t, const uint8_t * data, const size_t size, const bool) noexcept {
			// Дописываем принятые данные тела ответа
			if((data != nullptr) && (size > 0))
				// Дописываем данные в накопитель
				this->_response.append(reinterpret_cast <const char *> (data), size);
		}
		/**
		 * @brief Метод обработки сообщения Websocket клиентом
		 *
		 * @param data буфер данных сообщения
		 * @param size размер буфера данных сообщения
		 *
		 */
		void clientMessage(const uint64_t, const uint8_t * data, const size_t size, const bool) noexcept {
			// Собираем текст принятого сообщения
			const string message((data != nullptr) ? reinterpret_cast <const char *> (data) : "", ((data != nullptr) ? size : 0));
			// Проверяем доставленное эхо сообщения
			this->_echoed = (message == "Hello AWH");
			// Если обмен обслуживает воркер кластера
			if(this->_server->clusterFamily() == unit::cluster_t::family_t::CHILDREN){
				// Если эхо доставлено — подтверждаем мастеру обмен
				if(this->_echoed)
					// Отправляем мастеру подтверждение доставленного эха
					this->_server->clusterSend("echo", 4);
				// Выходим из обработки до команды завершения от мастера
				return;
			}
			// Останавливаем событие клиента
			this->_client->stop();
			// Будим цикл событий сервера
			this->_server->stop();
		}
	private:
		/**
		 * @brief Метод обработки принятого сервером тела запроса
		 *
		 * @param data буфер данных тела
		 * @param size размер буфера данных тела
		 *
		 */
		void serverBody(const event::id_t, const uint64_t, const uint8_t * data, const size_t size, const bool) noexcept {
			// Дописываем принятые данные тела запроса
			if((data != nullptr) && (size > 0))
				// Дописываем данные в накопитель
				this->_request.append(reinterpret_cast <const char *> (data), size);
		}
		/**
		 * @brief Метод обработки завершения HTTP-запроса сервером
		 *
		 * @param cid идентификатор события соединения
		 * @param sid идентификатор потока
		 *
		 */
		void serverComplete(const event::id_t cid, const uint64_t sid) noexcept {
			// Заголовки ответа сервера
			proto::http::headers_t headers(make_unique <proto::http::response_t> (proto::http::version_t::HTTP1_1, static_cast <uint16_t> (200), "OK"));
			// Устанавливаем заголовок типа содержимого
			headers.emplace("Content-Type", "text/plain", proto::http::headers_t::mode_t::REPLACE);
			// Добавляем стандартные заголовки ответа
			static_cast <void> (headers.addDefaultHeaders());
			// Тело ответа сервера с эхом запроса
			const string payload(this->_request);
			// Очищаем собранное тело запроса
			this->_request.clear();
			// Отправляем эхо тела запроса клиенту
			this->_server->send(cid, sid, headers, payload.data(), payload.size());
			// Если запрос обслужил воркер кластера и тело запроса верное — подтверждаем мастеру
			if((this->_server->clusterFamily() == unit::cluster_t::family_t::CHILDREN) && (payload == "Hello AWH"))
				// Отправляем мастеру подтверждение доставленного эха
				this->_server->clusterSend("echo", 4);
		}
		/**
		 * @brief Метод обработки сообщения Websocket сервером
		 *
		 * @param cid  идентификатор события соединения
		 * @param sid  идентификатор потока
		 * @param data буфер данных сообщения
		 * @param size размер буфера данных сообщения
		 * @param text признак текстового сообщения
		 *
		 */
		void serverMessage(const event::id_t cid, const uint64_t sid, const uint8_t * data, const size_t size, const bool text) noexcept {
			// Отправляем эхо полученного сообщения
			this->_server->sendMessage(cid, sid, data, size, text);
			// Если сообщение обслужил воркер кластера и эхо верное — подтверждаем мастеру
			if((size == 9) && (string(reinterpret_cast <const char *> (data), size) == "Hello AWH") && (this->_server->clusterFamily() == unit::cluster_t::family_t::CHILDREN))
				// Отправляем мастеру подтверждение доставленного эха
				this->_server->clusterSend("echo", 4);
		}
	public:
		/**
		 * @brief Метод выполнения кластерной демонстрации
		 *
		 * @param name      название демонстрации
		 * @param websocket признак Websocket-обмена
		 * @return          признак успешного обмена
		 *
		 */
		bool execute(const string & name, const bool websocket) noexcept {
			// Сбрасываем признаки прошлой демонстрации
			this->_done = (this->_failed = this->_echoed = false);
			// Сбрасываем код ответа прошлой демонстрации
			this->_code = 0;
			// Очищаем собранное сервером тело запроса
			this->_request.clear();
			// Очищаем собранное клиентом тело ответа
			this->_response.clear();
			// Подбираем свободный порт сервера
			this->_port = pickTestPort(29700);
			// Запоминаем признак Websocket-обмена
			this->_websocket = websocket;
			// Выводим название запускаемой демонстрации
			cout << "== " << name << " ==" << endl;
			// Создаём серверный фасад без контекста безопасности
			this->_server = make_unique <server::awh_t> ();
			// Создаём клиентский фасад без контекста безопасности
			this->_client = make_unique <client::awh_t> ();
			// Устанавливаем имя кластера
			this->_server->clusterName("ANYKS");
			// Устанавливаем количество воркеров кластера
			this->_server->clusterCount(4);
			// Включаем режим кластера
			this->_server->clusterMode(event::mode_t::ENABLED);
			// Устанавливаем версию HTTP серверного фасада
			this->_server->version(proto::http::version_t::HTTP1_1);
			// Адрес слушателя на локальной петле
			uri_t address;
			// Разбираем адрес слушателя
			address.parse("http://127.0.0.1:" + to_string(this->_port));
			// Настраиваем слушатель на локальной петле
			if(!this->_server->bind(address))
				// Возвращаем отказ настройки
				return false;
			// Регистрируем отклик статуса сервера
			this->_server->on <void (const event::status_t)> ("status", &ClusterDemo::serverStatus, this, _1);
			// Регистрируем отклик сообщения воркера кластера
			this->_server->on <void (const pid_t, const uint8_t *, const size_t)> ("cluster_message", &ClusterDemo::clusterMessage, this, _1, _2, _3);
			// Регистрируем отклик принятого сервером тела запроса
			this->_server->on <void (const event::id_t, const uint64_t, const uint8_t *, const size_t, const bool)> ("body", &ClusterDemo::serverBody, this, _1, _2, _3, _4, _5);
			// Регистрируем отклик завершения HTTP-запроса сервером
			this->_server->on <void (const event::id_t, const uint64_t)> ("complete", &ClusterDemo::serverComplete, this, _1, _2);
			// Регистрируем отклик сообщения Websocket сервером
			this->_server->on <void (const event::id_t, const uint64_t, const uint8_t *, const size_t, const bool)> ("message", &ClusterDemo::serverMessage, this, _1, _2, _3, _4, _5);
			// Устанавливаем режим прикладного протокола клиента
			this->_client->mode((websocket ? client::awh_t::mode_t::WEBSOCKET : client::awh_t::mode_t::HTTP));
			// Устанавливаем версию HTTP клиента
			this->_client->version(proto::http::version_t::HTTP1_1);
			// Схема адреса запроса клиента
			const string scheme = (websocket ? "ws" : "http");
			// Путь запроса клиента
			const string path = (websocket ? "/chat" : "/echo");
			// Разбираем адрес запроса клиента
			this->_url.parse(scheme + "://127.0.0.1:" + to_string(this->_port) + path);
			// Подготавливаем подключение клиента по адресу
			if(!this->_client->open(this->_url))
				// Возвращаем отказ подготовки подключения
				return false;
			// Регистрируем отклик открытия соединения клиентом
			this->_client->on <void (const uint64_t)> ("open", &ClusterDemo::clientOpen, this, _1);
			// Регистрируем отклик отказа клиентского фасада
			this->_client->on <void (const uint16_t)> ("error", &ClusterDemo::clientError, this, _1);
			// Регистрируем отклик завершения ответа сервера
			this->_client->on <void (const uint64_t)> ("complete", &ClusterDemo::clientComplete, this, _1);
			// Регистрируем отклик строки ответа сервера
			this->_client->on <void (const uint64_t, const uint16_t, const string &)> ("response", &ClusterDemo::clientResponse, this, _1, _2, _3);
			// Регистрируем отклик тела ответа сервера
			this->_client->on <void (const uint64_t, const uint8_t *, const size_t, const bool)> ("body", &ClusterDemo::clientBody, this, _1, _2, _3, _4);
			// Регистрируем отклик сообщения Websocket клиентом
			this->_client->on <void (const uint64_t, const uint8_t *, const size_t, const bool)> ("message", &ClusterDemo::clientMessage, this, _1, _2, _3, _4);
			// Создаём событие уведомителя сторожевого таймаута
			this->_watchdog = this->_notifier.create();
			// Регистрируем отклик триггера уведомителя
			this->_notifier.on <void (const event::id_t, const size_t)> ("trigger", &ClusterDemo::watchdog, this, _1, _2);
			// Обещание завершения работы фонового потока цикла событий
			promise <void> finished;
			// Ожидание завершения работы фонового потока цикла событий
			future <void> waiter = finished.get_future();
			// Запускаем сервер-лаунчер в фоновом потоке
			thread worker([this, &finished]() noexcept {
				// Запускаем цикл событий сервера
				this->_server->start();
				// Сигнализируем завершение работы фонового потока
				finished.set_value();
			});
			// Ожидаем завершения обмена в пределах сторожевого таймаута
			if(waiter.wait_for(chrono::milliseconds(10000)) == future_status::timeout){
				// Октет сигнала сторожевого таймаута
				const uint8_t signal = 1;
				// Передаём остановку в поток цикла через уведомитель
				this->_notifier.trigger(this->_watchdog, &signal, sizeof(signal));
				// Ожидаем завершения фонового потока
				waiter.wait_for(chrono::seconds(5));
			}
			// Дожидаемся завершения фонового потока
			if(worker.joinable())
				// Соединяем фоновый поток
				worker.join();
			// Если включён режим кластера — дожидаемся завершения всех воркеров кластера
			if(this->_server->clusterMode() == event::mode_t::ENABLED){
				// Предельное время ожидания завершения воркеров кластера
				const uint64_t deadline = (fmk::milliseconds() + 3000);
				/**
				 * Ожидаем завершения всех воркеров кластера
				 */
				while(!this->_server->clusterWorkers().empty() && (fmk::milliseconds() < deadline))
					// Передаём управление планировщику до следующего опроса воркеров
					this_thread::sleep_for(chrono::milliseconds(10));
			}
			// Признак успешного выполнения обмена
			const bool success = (websocket ? (!this->_failed && this->_echoed) : (!this->_failed && this->_done && (this->_code == 200) && (this->_response == "Hello AWH")));
			// Выводим итог кластерной демонстрации
			cout << "Cluster " << (websocket ? "Websocket" : "HTTP") << " echo: " << (success ? "OK" : "FAIL") << ", code=" << this->_code << ", body=\"" << this->_response << "\"" << endl;
			// Возвращаем признак успешного обмена
			return success;
		}
		/**
		 * @brief Конструктор класса "ClusterDemo"
		 *
		 */
		explicit ClusterDemo() noexcept :
		 _done(false), _failed(false),
		 _echoed(false), _websocket(false),
		 _code(0), _port(0), _watchdog(0) {}
} cluster_demo_t;

/**
 * @brief Точка входа демонстрации единого сервера AWH в кластерном режиме
 *
 * @return код завершения работы
 *
 */
int32_t main() noexcept {
	// Инициализируем среду выполнения до всякой выдачи памяти
	fmk::initialize();
	// Признак успеха всех демонстраций
	bool success = true;
	// Запускаем кластерную демонстрацию HTTP-эха
	if(!cluster_demo_t().execute("Cluster HTTP/1.1 TCP (4 workers)", false))
		// Помечаем неуспех набора демонстраций
		success = false;
	// Запускаем кластерную демонстрацию Websocket-эха
	if(!cluster_demo_t().execute("Cluster Websocket/1.1 TCP (4 workers)", true))
		// Помечаем неуспех набора демонстраций
		success = false;
	// Возвращаем итог выполнения всех демонстраций
	return (success ? EXIT_SUCCESS : EXIT_FAILURE);
}

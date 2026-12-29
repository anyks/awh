/**
 * @file client.cpp
 * @date 2025-10-25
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
 * @brief Пример клиента виртуального туннеля — демонстрация создания интерфейса TUN,
 *        настройки его адресов и передачи IP-пакетов на удалённый сервер
 *
 * @copyright Copyright © 2025
 *
 */

/**
 * Стандартные модули
 */
#include <atomic>
#include <csignal>
#include <iostream>
#include <cinttypes>

/**
 * Подключаем заголовочные файлы проекта
 */
#include "../../../include/sys/log.hpp"
#include "../../../include/sys/fmk.hpp"
#include "../../../include/net/engine.hpp"
#include "../../../include/net/addr.hpp"
#include "../../../include/net/eth/eth.hpp"
#include "../../../include/net/eth/gateway.hpp"

/**
 * Используем пространство имён AWH
 */
using namespace awh;

/**
 * Используем пространство имён placeholders
 */
using namespace placeholders;

/**
 * Признак остановки работы
 *
 * @note Снимается сигналом. Без штатного выхода разбор объектов не выполняется
 *       вовсе: устройство туннеля у NetBSD и OpenBSD закрытием дескриптора НЕ
 *       сносится и остаётся в системе вместе с адресами, перехватывая маршрут
 *       у следующего запуска
 *
 */
static atomic_bool __awh_stop__{false};
/**
 * @brief Признак заказанного пересоздания устройства туннеля
 *
 * @details Пересоздание заказывается сигналом SIGHUP и исполняется в цикле опроса:
 *          из обработчика сигнала звать движок нельзя, а проверить признак - можно
 *
 */
static atomic_bool __awh_rebuild__{false};

/**
 * @brief Параметры запуска клиента туннеля
 *
 * @details Значения по умолчанию оставлены теми же, какими они были записаны в
 *          коде: запуск без единого довода ведёт себя ровно как прежде
 *
 */
typedef struct Params {
	// Признак поднятия устройства туннеля
	bool up;
	// Признак установки маршрута через туннель
	bool route;
	// Порт переноса
	uint16_t port;
	// Префикс сети маршрута
	uint8_t prefix;
	// Адрес своей стороны туннеля
	string tun;
	// Сеть маршрута через туннель
	string net;
	// Адрес другой стороны туннеля
	string peer;
	// Локальный адрес переноса
	string bind;
	// Адрес сервера переноса
	string host;
	// Название готового устройства туннеля
	string iface;
	/**
	 * @brief Название драйвера, каким заводится устройство туннеля
	 *
	 * @note Драйверов у MS Windows два, и переносят они разное: Wintun несёт пакеты
	 *       сетевого уровня, tap-windows6 - кадры канального уровня. У прочих систем
	 *       выбора нет, и довод там не значит ничего
	 *
	 */
	string driver;
	/**
	 * @brief Конструктор структуры "Params"
	 *
	 */
	explicit Params() noexcept :
	 up(true), route(false),
	 port(2222), prefix(24),
	 tun{"10.0.0.2"}, net{"10.0.0.0"},
	 peer{"10.0.0.1"}, bind{"0.0.0.0"},
	 host{"127.0.0.1"}, iface{""}, driver{"auto"} {}
} params_t;

/**
 * @brief Функция обработки сигнала остановки
 *
 * @param signal номер полученного сигнала
 *
 */
static void onSignal([[maybe_unused]] int32_t signal) noexcept {
	/**
	 * Для операционной системы MS Windows
	 */
	#if defined(_WIN32) || defined(_WIN64)
		// Отмечаем работу подлежащей остановке
		__awh_stop__.store(true);
	/**
	 * Для всех остальных операционных систем
	 */
	#else
		/**
		 * Определяем полученный сигнал
		 */
		switch(signal){
			/**
			 * Если заказано пересоздание устройства туннеля
			 */
			case SIGHUP:
				// Отмечаем устройство подлежащим пересозданию
				__awh_rebuild__.store(true);
			break;
			// Если заказана остановка работы
			default:
				// Отмечаем работу подлежащей остановке
				__awh_stop__.store(true);
		}
	#endif
}
/**
 * @brief Функция печати способа запуска
 *
 * @param name название исполняемого файла
 *
 */
static void usage(const char * name) noexcept {
	cout << "AWH tunnel client" << endl << endl;
	cout << "Usage: " << name << " [options]" << endl << endl;
	cout << "  --host <addr>     transport server address (default 127.0.0.1)" << endl;
	cout << "  --port <port>     transport port (default 2222)" << endl;
	cout << "  --bind <addr>     local transport address (default 0.0.0.0)" << endl;
	cout << "  --tun <addr>      local tunnel address (default 10.0.0.2)" << endl;
	cout << "  --peer <addr>     tunnel peer address (default 10.0.0.1)" << endl;
	cout << "  --net <addr>      route network through the tunnel (default 10.0.0.0)" << endl;
	cout << "  --prefix <len>    route network prefix length (default 24)" << endl;
	cout << "  Address family is derived from the address form: with a colon - IPv6" << endl;
	cout << "  --route           add a route through the tunnel" << endl;
	cout << "  --no-up           do not bring the tunnel device up" << endl;
	cout << "  --iface <name>    existing tunnel device (required on Solaris and illumos:" << endl;
	cout << "                    connections are created administratively there, for example dladm)" << endl;
	cout << "  --driver <type>   tunnel device driver on MS Windows:" << endl;
	cout << "                    auto (default), wintun or tap" << endl;
	cout << "  --help            print this text" << endl << endl;
	cout << "Root privileges are required: creating a tunnel device requires them." << endl;
}
/**
 * @brief Функция разбора доводов запуска
 *
 * @param argc   длина массива параметров
 * @param argv   массив параметров
 * @param params параметры запуска
 * @return       результат разбора
 *
 */
static bool parse(int32_t argc, char * argv[], params_t & params) noexcept {
	/**
	 * Перебираем все переданные доводы
	 */
	for(int32_t i = 1; i < argc; i++){
		// Получаем название довода
		const string arg(argv[i]);
		// Если запрошен способ запуска
		if(arg.compare("--help") == 0){
			// Печатаем способ запуска
			usage(argv[0]);
			// Выводим отказ: работать дальше незачем
			return false;
		// Если довод не требует значения
		} else if(arg.compare("--route") == 0)
			// Включаем установку маршрута
			params.route = true;
		// Если запрошено не поднимать устройство
		else if(arg.compare("--no-up") == 0)
			// Отключаем поднятие устройства
			params.up = false;
		// Иначе довод требует значения
		else {
			// Если значение довода не передано
			if((i + 1) >= argc){
				// Сообщаем о доводе без значения
				cout << "Argument \"" << arg << "\" requires a value" << endl;
				// Выводим отказ
				return false;
			}
			// Получаем значение довода
			const string value(argv[++i]);
			// Если передан параметр установки хоста
			if(arg.compare("--host") == 0)
				// Устанавливаем хост
				params.host = value;
			// Если передан параметр установки порта
			else if(arg.compare("--port") == 0)
				// Устанавливаем порт
				params.port = static_cast <uint16_t> (::stoi(value));
			// Если передан параметр установки семейства адресов несущей связи
			else if(arg.compare("--bind") == 0)
				// Устанавливаем семейство адресов несущей связи
				params.bind = value;
			// Если передан параметр установки тоннеля
			else if(arg.compare("--tun") == 0)
				// Устанавливаем параметр установки тоннеля
				params.tun = value;
			// Если передан параметр адреса сервера назначения
			else if(arg.compare("--peer") == 0)
				// Устанавливаем параметр адреса сервера назначения
				params.peer = value;
			// Если передан параметр адреса сети маршрута
			else if(arg.compare("--net") == 0)
				// Устанавливаем параметр адреса сети маршрута
				params.net = value;
			// Если передан параметр названия устройства туннеля
			else if(arg.compare("--iface") == 0)
				// Устанавливаем параметр названия устройства туннеля
				params.iface = value;
			// Если передан параметр драйвера тоннеля
			else if(arg.compare("--driver") == 0)
				// Устанавливаем параметр драйвера тоннеля
				params.driver = value;
			// Если передан параметр префикса сети
			else if(arg.compare("--prefix") == 0)
				// Устанавливаем параметр префикса сети
				params.prefix = static_cast <uint8_t> (::stoi(value));
			// Если довод неизвестен
			else {
				// Сообщаем о неизвестном доводе
				cout << "Argument \"" << arg << "\" unknown" << endl;
				// Печатаем способ запуска
				usage(argv[0]);
				// Выводим отказ
				return false;
			}
		}
	}
	// Выводим успешный результат
	return true;
}

/**
 * @brief Главная функция приложения
 *
 * @param argc длина массива параметров
 * @param argv массив параметров
 * @return     код выхода из приложения
 *
 */
int32_t main(int32_t argc, char * argv[]){
	/**
	 * @brief Выполняем заведение модуля ядра первым делом
	 *
	 * @note Заведение захватывает выдачу памяти процесса и обязано идти
	 *       ДО всякой выдачи и ДО порождения потоков
	 *
	 */
	fmk::initialize();
	// Параметры запуска
	params_t params;
	// Выполняем разбор доводов запуска
	if(!parse(argc, argv, params))
		// Выводим отказ
		return 1;
	// Устанавливаем обработчики сигналов остановки
	::signal(SIGINT, onSignal);
	::signal(SIGTERM, onSignal);
	/**
	 * @brief Устанавливаем обработчик заказа пересоздания устройства
	 *
	 * @note Пересоздание отдано сигналу нарочно: иначе этот путь движка проверить
	 *       нечем - при обычном запуске устройство заводится ровно один раз
	 *
	 */
	#if !(defined(_WIN32) || defined(_WIN64))
		::signal(SIGHUP, onSignal);
	#endif
	// Устанавливаем уровень логирования
	// log::level(log::level_t::NONE);
	// Объект работы с сетевыми адресами
	net_addr_t addr;
	/**
	 * @brief Семейство адресов узлов выводим из вида заданных адресов
	 *
	 * @note Отдельного довода запуска тут не нужно: адрес IPv6 отличим от адреса
	 *       IPv4 двоеточием, и семейство узла следует из него однозначно
	 *
	 */
	const bool tun6 = (params.tun.find(':') != string::npos);
	// Семейство адресов несущей связи
	const bool net6 = (params.bind.find(':') != string::npos);
	// Семейство адресов узла туннеля
	const event::family_t tunFamily = (tun6 ? event::family_t::IPV6 : event::family_t::IPV4);
	// Семейство адресов узла несущей связи
	const event::family_t netFamily = (net6 ? event::family_t::IPV6 : event::family_t::IPV4);
	// Вид адреса узла туннеля
	const event::address_t tunAddress = (tun6 ? event::address_t::IPV6 : event::address_t::IPV4);
	// Вид адреса узла несущей связи
	const event::address_t netAddress = (net6 ? event::address_t::IPV6 : event::address_t::IPV4);
	// Добавляем новое событие туннеля
	event::id_t tid = engine::io::event(event::node_t::TUNNEL, tunFamily);
	// Добавляем новое событие посредника
	event::id_t mid = engine::io::event(event::node_t::MEDIATOR, tunFamily);
	// Добавляем новое событие клиента UDP
	event::id_t eid = engine::io::event(event::node_t::CLIENT, netFamily, event::type_t::DATAGRAM, event::protocol_t::UDP);
	// Устанавливаем порт события
	engine::target::port::set(eid, params.port);
	/**
	 * @brief Задаём драйвер, каким заводится устройство туннеля
	 *
	 * @details Драйверов у MS Windows два, и переносят они разное: Wintun несёт пакеты
	 *          сетевого уровня кольцом в общей с драйвером памяти, а tap-windows6 -
	 *          кадры канального уровня через дескриптор файла. По умолчанию выбор
	 *          отдан модулю: `AUTO` берёт Wintun, если тот доступен, иначе
	 *          tap-windows6.
	 *
	 * @note Задавать драйвер надлежит ДО заведения устройства: выбор делается один
	 *       раз, при создании. У прочих систем драйвер один, и довод там не значит
	 *       ничего - оттого весь этот кусок собирается только у MS Windows
	 *
	 */
	#if defined(_WIN32) || defined(_WIN64)
		// Если драйвер тоннеля установлен
		if(!params.driver.empty() && (params.driver.compare("auto") != 0)){
			// Если заказан драйвер Wintun
			if(params.driver.compare("wintun") == 0){
				// Задаём драйвер устройств туннеля
				engine::driver::set(eth::iface::driver_t::WINTUN);
				// Записываем в лог сообщение о выбранном драйвере
				cout << " Tunnel device driver: Wintun" << endl;
			// Если заказан драйвер tap-windows6
			} else if(params.driver.compare("tap") == 0) {
				// Задаём драйвер устройств туннеля
				engine::driver::set(eth::iface::driver_t::TAP);
				// Записываем в лог сообщение о выбранном драйвере
				cout << " Tunnel device driver: tap-windows6" << endl;
			// Если заказан драйвер, какого не существует
			} else cout << " Tunnel device driver \"" << params.driver << "\" not recognized, leaving the choice to the driver!" << endl;
		// Записываем в лог сообщение о том, что выбор оставлен модулю
		} else cout << " The tunnel device driver selects the module" << endl;
	#endif
	/**
	 * @brief Задаём готовое устройство туннеля, если оно названо
	 *
	 * @note Linux и BSD заводят устройство сами и имя выдают. У Solaris и illumos
	 *       связи канального уровня заводятся административно, движку остаётся
	 *       открыть готовую по имени - и без имени он отказывает прямо. Имя
	 *       задаётся узлу, а к делу его приводит пересоздание устройства
	 *
	 */
	if(!params.iface.empty()){
		// Задаём название устройства туннеля
		if(engine::iface::set(tid, params.iface)){
			// Пересоздаём устройство туннеля по названному имени
			if(engine::io::rebuild(tid))
				// Записываем в лог сообщение об успешном заведении устройства
				cout << " Tunnel device \"" << params.iface << "\" created!" << endl;
			// Записываем ошибку в лог заведения устройства
			else cout << " Failed to create tunnel device \"" << params.iface << "\"!" << endl;
		// Записываем ошибку в лог установки названия устройства
		} else cout << " Failed to set tunnel device name!" << endl;
	}
	// Инициализируем асинхронный движок ввода-вывода
	if(engine::io::initialize()){
		// Устананавливаем опции события туннеля
		if(engine::options::set(tid, event::options::NO_IO_BLOCK | event::options::CLOSE_ON_EXEC))
			// Записываем в лог сообщение об успешной установке опций события
			cout << " Tunnel event options set successfully!" << endl;
		// Записываем ошибку в лог установки опций события
		else cout << " Failed to set tunnel event options!" << endl;
		// Устананавливаем опции события клиента
		if(engine::options::set(eid, event::options::NO_SIGILL | event::options::NO_SIGPIPE | event::options::REUSE_ADDR | event::options::NO_IO_BLOCK | event::options::CLOSE_ON_EXEC | event::options::TCP_NO_DELAY | event::options::AUTO_RECONNECT))
			// Записываем в лог сообщение об успешной установке опций события
			cout << " Client event options set successfully!" << endl;
		// Записываем ошибку в лог установки опций события
		else cout << " Failed to set client event options!" << endl;
		// Устанавливаем IP-адрес события
		if(engine::address::set(eid, netAddress, params.bind) && engine::address::set(tid, tunAddress, params.tun)){
			// Устанавливаем адрес сервера назначения
			if(engine::target::set(eid, params.host) && engine::target::set(mid, params.peer) && engine::target::set(tid, params.peer) && engine::io::splice(mid, eid)){
				// Устанавливаем функцию обратного вызова на событие клиента
				engine::io::on(eid, [](const event::id_t eid, const event::status_t status) noexcept -> void {
					/**
					 * Обрабатываем статус события
					 */
					switch(static_cast <uint8_t> (status)){
						// Если статус принятия
						case static_cast <uint8_t> (event::status_t::ACCEPTED):
							// Записываем в лог сообщение о принятии события
							log::print("Client event accepted: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если статус уничтожения
						case static_cast <uint8_t> (event::status_t::DESTROYED):
							// Записываем в лог сообщение об уничтожении события
							log::print("Client event is being destroyed: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если статус инициализации
						case static_cast <uint8_t> (event::status_t::INITIAL):
							// Записываем в лог сообщение об инициализации события
							log::print("Client event initialized: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если статус запуска события
						case static_cast <uint8_t> (event::status_t::LAUNCHED):
							// Записываем в лог сообщение о запуске события
							log::print("Client event started: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если статус паузы события
						case static_cast <uint8_t> (event::status_t::PAUSED):
							// Записываем в лог сообщение о паузе события
							log::print("Client event paused: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если статус возобновления события
						case static_cast <uint8_t> (event::status_t::RESUMED):
							// Записываем в лог сообщение о возобновлении события
							log::print("Client event resumed: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если статус успешного выполнения события
						case static_cast <uint8_t> (event::status_t::SUCCESS):
							// Записываем в лог сообщение о успешном выполнении события
							log::print("Client event completed successfully: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если статус неудачного выполнения события
						case static_cast <uint8_t> (event::status_t::FAILURE):
							// Записываем в лог сообщение о неудачном выполнении события
							log::print("Client event failed: ID=%u", log::flag_t::CRITICAL, eid);
						break;
						// Если статус выполнения события в ожидании
						case static_cast <uint8_t> (event::status_t::PENDING):
							// Записываем в лог сообщение о выполнении события в ожидании
							log::print("Client event pending: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если статус подключения события
						case static_cast <uint8_t> (event::status_t::CONNECTED):
							// Записываем в лог сообщение о подключении события
							log::print("Client event connected: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если статус отмены события
						case static_cast <uint8_t> (event::status_t::CANCELLED):
							// Записываем в лог сообщение об отмене события
							log::print("Client event canceled: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если статус переподключения события
						case static_cast <uint8_t> (event::status_t::RECONNECTED):
							// Записываем в лог сообщение о переподключении события
							log::print("Client event reconnected: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если статус прослушивания события
						case static_cast <uint8_t> (event::status_t::LISTENING):
							// Записываем в лог сообщение о прослушивании события
							log::print("Client event listening: ID=%u", log::flag_t::INFO, eid);
						break;
					}
				});
				// Устанавливаем функцию обратного вызова на событие туннеля
				engine::io::on(tid, [](const event::id_t eid, const event::status_t status) noexcept -> void {
					/**
					 * Обрабатываем статус события
					 */
					switch(static_cast <uint8_t> (status)){
						// Если статус принятия
						case static_cast <uint8_t> (event::status_t::ACCEPTED):
							// Записываем в лог сообщение о принятии события
							log::print("Tunnel event accepted: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если статус уничтожения
						case static_cast <uint8_t> (event::status_t::DESTROYED):
							// Записываем в лог сообщение об уничтожении события
							log::print("Tunnel event is being destroyed: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если статус инициализации
						case static_cast <uint8_t> (event::status_t::INITIAL):
							// Записываем в лог сообщение об инициализации события
							log::print("Tunnel event initialized: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если статус запуска события
						case static_cast <uint8_t> (event::status_t::LAUNCHED):
							// Записываем в лог сообщение о запуске события
							log::print("Tunnel event started: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если статус паузы события
						case static_cast <uint8_t> (event::status_t::PAUSED):
							// Записываем в лог сообщение о паузе события
							log::print("Tunnel event paused: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если статус возобновления события
						case static_cast <uint8_t> (event::status_t::RESUMED):
							// Записываем в лог сообщение о возобновлении события
							log::print("Tunnel event resumed: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если статус успешного выполнения события
						case static_cast <uint8_t> (event::status_t::SUCCESS):
							// Записываем в лог сообщение о успешном выполнении события
							log::print("Tunnel event completed successfully: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если статус неудачного выполнения события
						case static_cast <uint8_t> (event::status_t::FAILURE):
							// Записываем в лог сообщение о неудачном выполнении события
							log::print("Tunnel event failed: ID=%u", log::flag_t::CRITICAL, eid);
						break;
						// Если статус выполнения события в ожидании
						case static_cast <uint8_t> (event::status_t::PENDING):
							// Записываем в лог сообщение о выполнении события в ожидании
							log::print("Tunnel event pending: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если статус подключения события
						case static_cast <uint8_t> (event::status_t::CONNECTED):
							// Записываем в лог сообщение о подключении события
							log::print("Tunnel event connected: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если статус отмены события
						case static_cast <uint8_t> (event::status_t::CANCELLED):
							// Записываем в лог сообщение об отмене события
							log::print("Tunnel event canceled: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если статус переподключения события
						case static_cast <uint8_t> (event::status_t::RECONNECTED):
							// Записываем в лог сообщение о переподключении события
							log::print("Tunnel event reconnected: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если статус прослушивания события
						case static_cast <uint8_t> (event::status_t::LISTENING):
							// Записываем в лог сообщение о прослушивании события
							log::print("Tunnel event listening: ID=%u", log::flag_t::INFO, eid);
						break;
					}
				});
				// Устанавливаем функцию обратного вызова на событие посредника
				engine::io::on(mid, [](const event::id_t eid, const event::status_t status) noexcept -> void {
					/**
					 * Обрабатываем статус события
					 */
					switch(static_cast <uint8_t> (status)){
						// Если статус принятия
						case static_cast <uint8_t> (event::status_t::ACCEPTED):
							// Записываем в лог сообщение о принятии события
							log::print("Mediator event accepted: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если статус уничтожения
						case static_cast <uint8_t> (event::status_t::DESTROYED):
							// Записываем в лог сообщение об уничтожении события
							log::print("Mediator event is being destroyed: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если статус инициализации
						case static_cast <uint8_t> (event::status_t::INITIAL):
							// Записываем в лог сообщение об инициализации события
							log::print("Mediator event initialized: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если статус запуска события
						case static_cast <uint8_t> (event::status_t::LAUNCHED):
							// Записываем в лог сообщение о запуске события
							log::print("Mediator event started: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если статус паузы события
						case static_cast <uint8_t> (event::status_t::PAUSED):
							// Записываем в лог сообщение о паузе события
							log::print("Mediator event paused: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если статус возобновления события
						case static_cast <uint8_t> (event::status_t::RESUMED):
							// Записываем в лог сообщение о возобновлении события
							log::print("Mediator event resumed: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если статус успешного выполнения события
						case static_cast <uint8_t> (event::status_t::SUCCESS):
							// Записываем в лог сообщение о успешном выполнении события
							log::print("Mediator event completed successfully: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если статус неудачного выполнения события
						case static_cast <uint8_t> (event::status_t::FAILURE):
							// Записываем в лог сообщение о неудачном выполнении события
							log::print("Mediator event failed: ID=%u", log::flag_t::CRITICAL, eid);
						break;
						// Если статус выполнения события в ожидании
						case static_cast <uint8_t> (event::status_t::PENDING):
							// Записываем в лог сообщение о выполнении события в ожидании
							log::print("Mediator event pending: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если статус подключения события
						case static_cast <uint8_t> (event::status_t::CONNECTED):
							// Записываем в лог сообщение о подключении события
							log::print("Mediator event connected: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если статус отмены события
						case static_cast <uint8_t> (event::status_t::CANCELLED):
							// Записываем в лог сообщение об отмене события
							log::print("Mediator event canceled: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если статус переподключения события
						case static_cast <uint8_t> (event::status_t::RECONNECTED):
							// Записываем в лог сообщение о переподключении события
							log::print("Mediator event reconnected: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если статус прослушивания события
						case static_cast <uint8_t> (event::status_t::LISTENING):
							// Записываем в лог сообщение о прослушивании события
							log::print("Mediator event listening: ID=%u", log::flag_t::INFO, eid);
						break;
					}
				});
				// Устанавливаем функцию обратного вызова на запись в событие
				engine::io::on(eid, static_cast <engine::callback::write_t> ([](const event::id_t eid, const size_t size) noexcept -> void {
					// Записываем в лог сообщение о записи данных
					log::print("Written: ID=%u, %zu bytes", log::flag_t::INFO, eid, size);
				}));
				// Устанавливаем функцию обратного вызова на чтение из события из клиента
				engine::io::on(eid, [tid](const event::id_t eid, const uint8_t * data, const size_t size) noexcept -> void {
					// Текст входящего сообщения
					const string message(reinterpret_cast <const char *> (data), size);
					// Записываем в лог сообщение о чтении данных
					log::print("Read from client: ID=%u, %zu bytes", log::flag_t::INFO, eid, size);
					// Отправляем данные обратно клиенту
					if(engine::io::send(tid, reinterpret_cast <const char *> (data), size))
						// Если данные успешно отправлены
						log::print("Sent to tunnel: ID=%u, %zu bytes", log::flag_t::INFO, tid, size);
					// Если данные не отправлены
					else log::print("Failed to send to tunnel: ID=%u", log::flag_t::CRITICAL, tid);
				});
				// Устанавливаем функцию обратного вызова на чтение из события посредника
				engine::io::on(mid, [](const event::id_t eid, const uint8_t * data, const size_t size) noexcept -> void {
					// Текст входящего сообщения
					const string message(reinterpret_cast <const char *> (data), size);
					// Записываем в лог сообщение о чтении данных
					log::print("Read from mediator: ID=%u, %zu bytes", log::flag_t::INFO, eid, size);
					// Отправляем данные обратно клиенту
					if(engine::io::send(eid, reinterpret_cast <const char *> (data), size))
						// Если данные успешно отправлены
						log::print("Sent to client: ID=%u, %zu bytes", log::flag_t::INFO, eid, size);
					// Если данные не отправлены
					else log::print("Failed to send to client: ID=%u", log::flag_t::CRITICAL, eid);
				});
				// Устанавливаем функцию обратного вызова на ошибку события клиента
				engine::io::on(eid, [](const event::id_t eid, const event::error_t error, const string & description) noexcept -> void {
					/**
					 * Обрабатываем статус события
					 */
					switch(static_cast <uint8_t> (error)){
						// Если ошибка неизвестного события
						case static_cast <uint8_t> (event::error_t::UNKNOWN):
							// Записываем ошибку в лог неизвестного события
							log::print("Unknown client event error: ID=%u, Description=%s", log::flag_t::CRITICAL, eid, description.c_str());
						break;
						// Если ошибка недопустимой операции
						case static_cast <uint8_t> (event::error_t::INVALID):
							// Записываем ошибку в лог недопустимой операции
							log::print("Invalid client event operation: ID=%u, Description=%s", log::flag_t::CRITICAL, eid, description.c_str());
						break;
						// Если ошибка доступа запрещёния
						case static_cast <uint8_t> (event::error_t::ACCESS_DENIED):
							// Записываем ошибку в лог доступа запрещёния
							log::print("Client event access denied: ID=%u, Description=%s", log::flag_t::CRITICAL, eid, description.c_str());
						break;
						// Если ошибка уже существующего объекта
						case static_cast <uint8_t> (event::error_t::ALREADY_EXISTS):
							// Записываем ошибку в лог уже существующего объекта
							log::print("Client event object already exists: ID=%u, Description=%s", log::flag_t::CRITICAL, eid, description.c_str());
						break;
						// Если ошибка доступа к сокету
						case static_cast <uint8_t> (event::error_t::INVALID_SOCKET):
							// Записываем ошибку в лог доступа к сокету
							log::print("Client event socket access error: ID=%u, Description=%s", log::flag_t::CRITICAL, eid, description.c_str());
						break;
						// Если ошибка некорректного адреса
						case static_cast <uint8_t> (event::error_t::INVALID_ADDRESS):
							// Записываем ошибку в лог некорректного адреса
							log::print("Invalid client event address: ID=%u, Description=%s", log::flag_t::CRITICAL, eid, description.c_str());
						break;
						// Если ошибка ошибки подключения
						case static_cast <uint8_t> (event::error_t::CONNECTION_FAIL):
							// Записываем ошибку в лог подключения
							log::print("Client event connection error: ID=%u, Description=%s", log::flag_t::CRITICAL, eid, description.c_str());
						break;
						// Если ошибка недостаточно ресурсов
						case static_cast <uint8_t> (event::error_t::INSUFFICIENT_RES):
							// Записываем ошибку в лог недостаточно ресурсов
							log::print("Insufficient resources for client event: ID=%u, Description=%s", log::flag_t::CRITICAL, eid, description.c_str());
						break;
						// Если ошибка события
						case static_cast <uint8_t> (event::error_t::EVENT_FAIL):
							// Записываем ошибку в лог события
							log::print("Client event error: ID=%u, Description=%s", log::flag_t::CRITICAL, eid, description.c_str());
						break;
						// Если объект не найден
						case static_cast <uint8_t> (event::error_t::NOT_FOUND):
							// Записываем ошибку в лог события
							log::print("Client event object not found: ID=%u, Description=%s", log::flag_t::CRITICAL, eid, description.c_str());
						break;
					}
				});
				// Устанавливаем функцию обратного вызова на ошибку события туннеля
				engine::io::on(tid, [](const event::id_t eid, const event::error_t error, const string & description) noexcept -> void {
					/**
					 * Обрабатываем статус события
					 */
					switch(static_cast <uint8_t> (error)){
						// Если ошибка неизвестного события
						case static_cast <uint8_t> (event::error_t::UNKNOWN):
							// Записываем ошибку в лог неизвестного события
							log::print("Unknown tunnel event error: ID=%u, Description=%s", log::flag_t::CRITICAL, eid, description.c_str());
						break;
						// Если ошибка недопустимой операции
						case static_cast <uint8_t> (event::error_t::INVALID):
							// Записываем ошибку в лог недопустимой операции
							log::print("Invalid tunnel event operation: ID=%u, Description=%s", log::flag_t::CRITICAL, eid, description.c_str());
						break;
						// Если ошибка доступа запрещёния
						case static_cast <uint8_t> (event::error_t::ACCESS_DENIED):
							// Записываем ошибку в лог доступа запрещёния
							log::print("Tunnel event access denied: ID=%u, Description=%s", log::flag_t::CRITICAL, eid, description.c_str());
						break;
						// Если ошибка уже существующего объекта
						case static_cast <uint8_t> (event::error_t::ALREADY_EXISTS):
							// Записываем ошибку в лог уже существующего объекта
							log::print("Tunnel event object already exists: ID=%u, Description=%s", log::flag_t::CRITICAL, eid, description.c_str());
						break;
						// Если ошибка доступа к сокету
						case static_cast <uint8_t> (event::error_t::INVALID_SOCKET):
							// Записываем ошибку в лог доступа к сокету
							log::print("Tunnel event socket access error: ID=%u, Description=%s", log::flag_t::CRITICAL, eid, description.c_str());
						break;
						// Если ошибка некорректного адреса
						case static_cast <uint8_t> (event::error_t::INVALID_ADDRESS):
							// Записываем ошибку в лог некорректного адреса
							log::print("Invalid tunnel event address: ID=%u, Description=%s", log::flag_t::CRITICAL, eid, description.c_str());
						break;
						// Если ошибка ошибки подключения
						case static_cast <uint8_t> (event::error_t::CONNECTION_FAIL):
							// Записываем ошибку в лог подключения
							log::print("Tunnel event connection error: ID=%u, Description=%s", log::flag_t::CRITICAL, eid, description.c_str());
						break;
						// Если ошибка недостаточно ресурсов
						case static_cast <uint8_t> (event::error_t::INSUFFICIENT_RES):
							// Записываем ошибку в лог недостаточно ресурсов
							log::print("Insufficient resources for tunnel event: ID=%u, Description=%s", log::flag_t::CRITICAL, eid, description.c_str());
						break;
						// Если ошибка события
						case static_cast <uint8_t> (event::error_t::EVENT_FAIL):
							// Записываем ошибку в лог события
							log::print("Tunnel event error: ID=%u, Description=%s", log::flag_t::CRITICAL, eid, description.c_str());
						break;
						// Если объект не найден
						case static_cast <uint8_t> (event::error_t::NOT_FOUND):
							// Записываем ошибку в лог события
							log::print("Tunnel event object not found: ID=%u, Description=%s", log::flag_t::CRITICAL, eid, description.c_str());
						break;
					}
				});
				// Устанавливаем функцию обратного вызова на получение информации пакетов в туннеле
				engine::io::on(tid, [&addr](const event::id_t tid, const event::id_t mid, const event::action_t action, const net::tun_info_t & info) noexcept -> void {
					// Количество хопов до процесса
					string hops = "";
					// Семейство адресов процесса
					string family = "";
					// Адрес источника процесса
					string source = "";
					// Протокол процесса
					string protocol = "";
					// Адрес назначения процесса
					string destination = "";
					/**
					 * Определяем семейстов адресов сокета
					 */
					switch(static_cast <uint8_t> (info.family)){
						// Для семейства IPv4
						case static_cast <uint8_t> (event::family_t::IPV4):
							// Устанавливаем семейство адресов процесса
							family = "IPv4";
						break;
						// Для семейства IPv6
						case static_cast <uint8_t> (event::family_t::IPV6):
							// Устанавливаем семейство адресов процесса
							family = "IPv6";
						break;
					}
					/**
					 * Определяем количество хопов до процесса
					 */
					switch(static_cast <uint8_t> (info.hops)){
						case static_cast <uint8_t> (event::hops_t::LOOPBACK):
							// Устанавливаем количество хопов до процесса
							hops = "LOOPBACK";
						break;
						case static_cast <uint8_t> (event::hops_t::NETWORK):
							// Устанавливаем количество хопов до процесса
							hops = "NETWORK";
						break;
						case static_cast <uint8_t> (event::hops_t::COMPANY):
							// Устанавливаем количество хопов до процесса
							hops = "COMPANY";
						break;
						case static_cast <uint8_t> (event::hops_t::REGION):
							// Устанавливаем количество хопов до процесса
							hops = "REGION";
						break;
						case static_cast <uint8_t> (event::hops_t::CONTINENT):
							// Устанавливаем количество хопов до процесса
							hops = "CONTINENT";
						break;
						case static_cast <uint8_t> (event::hops_t::WORLD):
							// Устанавливаем количество хопов до процесса
							hops = "WORLD";
						break;
					}
					/**
					 * Определяем протокол сокета
					 */
					switch(static_cast <uint8_t> (info.protocol)){
						// Если протокол сокета является TCP-протоколом
						case static_cast <uint8_t> (event::protocol_t::TCP):
							// Устанавливаем протокол сокета
							protocol = "TCP";
						break;
						// Если протокол сокета является UDP-протоколом
						case static_cast <uint8_t> (event::protocol_t::UDP):
							// Устанавливаем протокол сокета
							protocol = "UDP";
						break;
						// Если протокол сокета является ICMP-протоколом
						case static_cast <uint8_t> (event::protocol_t::ICMP):
							// Устанавливаем протокол сокета
							protocol = "ICMP";
						break;
						// Если протокол сокета является IGMP-протоколом
						case static_cast <uint8_t> (event::protocol_t::IGMP):
							// Устанавливаем протокол сокета
							protocol = "IGMP";
						break;
						// Если протокол сокета является SCTP-протоколом
						case static_cast <uint8_t> (event::protocol_t::SCTP):
							// Устанавливаем протокол сокета
							protocol = "SCTP";
						break;
						// Если протокол сокета не определён
						default : protocol = "NONE";
					}
					// Получаем объект для хранения информации о сетевом адресе назначения
					net::attr_net_t * targetAddress = awh_cast <net::attr_net_t *> (info.target.get());
					// Получаем объект для хранения информации о сетевом адресе источника
					net::attr_net_t * sourceAddress = awh_cast <net::attr_net_t *> (info.source.get());
					// Если порты процесса определены
					if((targetAddress->port > 0) && (sourceAddress->port > 0)){
						// Устанавливаем адрес источника процесса
						addr.source(sourceAddress->ip.get());
						// Формируем адрес источника процесса с портом
						source = fmk::format("%s:%u", static_cast <string> (addr).c_str(), sourceAddress->port);
						// Устанавливаем адрес назначения процесса
						addr.source(targetAddress->ip.get());
						// Формируем адрес назначения процесса с портом
						destination = fmk::format("%s:%u", static_cast <string> (addr).c_str(), targetAddress->port);
					// Если только порт назначения процесса определён
					} else if(targetAddress->port > 0) {
						// Устанавливаем адрес назначения процесса
						addr.source(targetAddress->ip.get());
						// Формируем адрес назначения процесса с портом
						destination = fmk::format("%s:%u", static_cast <string> (addr).c_str(), targetAddress->port);
					// Если только порт источника процесса определён
					} else if(sourceAddress->port > 0) {
						// Устанавливаем адрес источника процесса
						addr.source(sourceAddress->ip.get());
						// Формируем адрес источника процесса с портом
						source = fmk::format("%s:%u", static_cast <string> (addr).c_str(), sourceAddress->port);
					}
					// Если адрес источника процесса определён
					if(!source.empty()){
						// Если адрес источника процесса не определён а адрес назначения процесса определён
						if(!destination.empty()){
							// Записываем в лог информацию о процессе
							log::print("Package: (TID=%u, MID=%u), SOURCE=%s, DEST=%s, FAMILY=%s, PROTOCOL=%s, TTL=%s, ACTION=%s",
								log::flag_t::INFO,
								tid, mid,
								source.c_str(),
								destination.c_str(),
								family.c_str(),
								protocol.c_str(),
								hops.c_str(),
								(action == event::action_t::READ ? "READ" : "WRITE")
							);
						// Если адрес назначения процесса не определён
						} else {
							// Записываем в лог информацию о процессе
							log::print("Package: (TID=%u, MID=%u), SOURCE=%s, FAMILY=%s, PROTOCOL=%s, TTL=%s, ACTION=%s",
								log::flag_t::INFO,
								tid, mid,
								source.c_str(),
								family.c_str(),
								protocol.c_str(),
								hops.c_str(),
								(action == event::action_t::READ ? "READ" : "WRITE")
							);
						}
					// Если адрес источника процесса не определён а адрес назначения процесса определён
					} else if(!destination.empty()) {
						// Записываем в лог информацию о процессе
						log::print("Package: (TID=%u, MID=%u), DEST=%s, FAMILY=%s, PROTOCOL=%s, TTL=%s, ACTION=%s",
							log::flag_t::INFO,
							tid, mid,
							destination.c_str(),
							family.c_str(),
							protocol.c_str(),
							hops.c_str(),
							(action == event::action_t::READ ? "READ" : "WRITE")
						);
					}
				});
				// Устанавливаем функцию обратного вызова на ошибку события посредника
				engine::io::on(mid, [](const event::id_t eid, const event::error_t error, const string & description) noexcept -> void {
					/**
					 * Обрабатываем статус события
					 */
					switch(static_cast <uint8_t> (error)){
						// Если ошибка неизвестного события
						case static_cast <uint8_t> (event::error_t::UNKNOWN):
							// Записываем ошибку в лог неизвестного события
							log::print("Unknown mediator event error: ID=%u, Description=%s", log::flag_t::CRITICAL, eid, description.c_str());
						break;
						// Если ошибка недопустимой операции
						case static_cast <uint8_t> (event::error_t::INVALID):
							// Записываем ошибку в лог недопустимой операции
							log::print("Invalid mediator event operation: ID=%u, Description=%s", log::flag_t::CRITICAL, eid, description.c_str());
						break;
						// Если ошибка доступа запрещёния
						case static_cast <uint8_t> (event::error_t::ACCESS_DENIED):
							// Записываем ошибку в лог доступа запрещёния
							log::print("Mediator event access denied: ID=%u, Description=%s", log::flag_t::CRITICAL, eid, description.c_str());
						break;
						// Если ошибка уже существующего объекта
						case static_cast <uint8_t> (event::error_t::ALREADY_EXISTS):
							// Записываем ошибку в лог уже существующего объекта
							log::print("Mediator event object already exists: ID=%u, Description=%s", log::flag_t::CRITICAL, eid, description.c_str());
						break;
						// Если ошибка доступа к сокету
						case static_cast <uint8_t> (event::error_t::INVALID_SOCKET):
							// Записываем ошибку в лог доступа к сокету
							log::print("Mediator event socket access error: ID=%u, Description=%s", log::flag_t::CRITICAL, eid, description.c_str());
						break;
						// Если ошибка некорректного адреса
						case static_cast <uint8_t> (event::error_t::INVALID_ADDRESS):
							// Записываем ошибку в лог некорректного адреса
							log::print("Invalid mediator event address: ID=%u, Description=%s", log::flag_t::CRITICAL, eid, description.c_str());
						break;
						// Если ошибка ошибки подключения
						case static_cast <uint8_t> (event::error_t::CONNECTION_FAIL):
							// Записываем ошибку в лог подключения
							log::print("Mediator event connection error: ID=%u, Description=%s", log::flag_t::CRITICAL, eid, description.c_str());
						break;
						// Если ошибка недостаточно ресурсов
						case static_cast <uint8_t> (event::error_t::INSUFFICIENT_RES):
							// Записываем ошибку в лог недостаточно ресурсов
							log::print("Insufficient resources for mediator event: ID=%u, Description=%s", log::flag_t::CRITICAL, eid, description.c_str());
						break;
						// Если ошибка события
						case static_cast <uint8_t> (event::error_t::EVENT_FAIL):
							// Записываем ошибку в лог события
							log::print("Mediator event error: ID=%u, Description=%s", log::flag_t::CRITICAL, eid, description.c_str());
						break;
						// Если объект не найден
						case static_cast <uint8_t> (event::error_t::NOT_FOUND):
							// Записываем ошибку в лог события
							log::print("Mediator event object not found: ID=%u, Description=%s", log::flag_t::CRITICAL, eid, description.c_str());
						break;
					}
				});
				// Устанавливаем функцию обратного вызова на общее событие клиента
				engine::io::on(eid, [](const event::id_t eid, const event::action_t action) noexcept -> void {
					/**
					 * Обрабатываем действие события
					 */
					switch(static_cast <uint8_t> (action)){
						// Если действие является чтением
						case static_cast <uint8_t> (event::action_t::READ):
							// Записываем в лог сообщение о чтении события
							log::print("Client event on read: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если действие является записью
						case static_cast <uint8_t> (event::action_t::WRITE):
							// Записываем в лог сообщение о записи события
							log::print("Client event on write: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если действие является подключением
						case static_cast <uint8_t> (event::action_t::CONNECT):
							// Записываем в лог сообщение о подключении события
							log::print("Client event on connect: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если действие является отключением
						case static_cast <uint8_t> (event::action_t::DISCONNECT):
							// Записываем в лог сообщение об отключении события
							log::print("Client event on disconnect: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если действие является переподключением
						case static_cast <uint8_t> (event::action_t::RECONNECT):
							// Записываем в лог сообщение о переподключении события
							log::print("Client event on reconnect: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если действие является закрытием
						case static_cast <uint8_t> (event::action_t::CLOSE):
							// Записываем в лог сообщение о закрытии события
							log::print("Client event on connection close: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если действие является изменением
						case static_cast <uint8_t> (event::action_t::CHANGE):
							// Записываем в лог сообщение об изменении события
							log::print("Client event on modify: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если действие является удалением
						case static_cast <uint8_t> (event::action_t::DELETE):
							// Записываем в лог сообщение об удалении события
							log::print("Client event on delete: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если действие является переименованием
						case static_cast <uint8_t> (event::action_t::RENAME):
							// Записываем в лог сообщение о переименовании события
							log::print("Client event on rename: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если действие является изменением атрибутов
						case static_cast <uint8_t> (event::action_t::ATTRIB):
							// Записываем в лог сообщение об изменении атрибутов события
							log::print("Client event on attribute change: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если действие является отзывом доступа
						case static_cast <uint8_t> (event::action_t::REVOKE):
							// Записываем в лог сообщение об отзыве доступа события
							log::print("Client event on access revoke: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если действие является изменением счётчика жёстких ссылок
						case static_cast <uint8_t> (event::action_t::HDLINK):
							// Записываем в лог сообщение о изменении счётчика жёстких ссылок события
							log::print("Client event on hard link count change: ID=%u", log::flag_t::INFO, eid);
						break;
					}
				});
				// Устанавливаем функцию обратного вызова на общее событие посредника
				engine::io::on(mid, [](const event::id_t eid, const event::action_t action) noexcept -> void {
					/**
					 * Обрабатываем действие события
					 */
					switch(static_cast <uint8_t> (action)){
						// Если действие является чтением
						case static_cast <uint8_t> (event::action_t::READ):
							// Записываем в лог сообщение о чтении события
							log::print("Mediator event on read: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если действие является записью
						case static_cast <uint8_t> (event::action_t::WRITE):
							// Записываем в лог сообщение о записи события
							log::print("Mediator event on write: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если действие является подключением
						case static_cast <uint8_t> (event::action_t::CONNECT):
							// Записываем в лог сообщение о подключении события
							log::print("Mediator event on connect: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если действие является отключением
						case static_cast <uint8_t> (event::action_t::DISCONNECT):
							// Записываем в лог сообщение об отключении события
							log::print("Mediator event on disconnect: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если действие является переподключением
						case static_cast <uint8_t> (event::action_t::RECONNECT):
							// Записываем в лог сообщение о переподключении события
							log::print("Mediator event on reconnect: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если действие является закрытием
						case static_cast <uint8_t> (event::action_t::CLOSE):
							// Записываем в лог сообщение о закрытии события
							log::print("Mediator event on connection close: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если действие является изменением
						case static_cast <uint8_t> (event::action_t::CHANGE):
							// Записываем в лог сообщение об изменении события
							log::print("Mediator event on modify: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если действие является удалением
						case static_cast <uint8_t> (event::action_t::DELETE):
							// Записываем в лог сообщение об удалении события
							log::print("Mediator event on delete: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если действие является переименованием
						case static_cast <uint8_t> (event::action_t::RENAME):
							// Записываем в лог сообщение о переименовании события
							log::print("Mediator event on rename: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если действие является изменением атрибутов
						case static_cast <uint8_t> (event::action_t::ATTRIB):
							// Записываем в лог сообщение об изменении атрибутов события
							log::print("Mediator event on attribute change: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если действие является отзывом доступа
						case static_cast <uint8_t> (event::action_t::REVOKE):
							// Записываем в лог сообщение об отзыве доступа события
							log::print("Mediator event on access revoke: ID=%u", log::flag_t::INFO, eid);
						break;
						// Если действие является изменением счётчика жёстких ссылок
						case static_cast <uint8_t> (event::action_t::HDLINK):
							// Записываем в лог сообщение о изменении счётчика жёстких ссылок события
							log::print("Mediator event on hard link count change: ID=%u", log::flag_t::INFO, eid);
						break;
					}
				});
				// Выполняем фиксацию настроек события сервера
				if(engine::io::commit(eid) && engine::io::commit(tid) && engine::io::commit(mid)){
					/**
					 * @brief Выполняем подключение переноса к серверу
					 *
					 * @note Без этого дейтаграммный сокет переноса остаётся без встречной
					 *       стороны: очередь принимает данные и отчитывается об отправке,
					 *       а наружу не уходит ничего
					 *
					 */
					if(!engine::io::connect(eid))
						// Записываем ошибку в лог подключения переноса
						cout << " Failed to connect transport to server!" << endl;
					// Выполняем запуск события
					if(engine::io::launch(eid) && engine::io::launch(tid)){
						// Получаем название устройства туннеля
						const string iface = engine::iface::get(tid);
						// Записываем в лог название заведённого устройства
						cout << " Tunnel device: " << iface << endl;
						/**
						 * @brief Поднимаем устройство туннеля
						 *
						 * @note Движок устройство заводит и адреса ему назначает, но признака
						 *       UP не ставит: без него устройство остаётся опущенным, маршрута
						 *       через него нет и пакету идти некуда
						 *
						 */
						if(params.up && !iface.empty()){
							// Поднимаем устройство туннеля
							if(eth::iface::flag(iface, event::eth_flag_t::UP, event::mode_t::ENABLED))
								// Записываем в лог сообщение об успешном поднятии устройства
								cout << " Tunnel device is up!" << endl;
							// Записываем ошибку в лог поднятия устройства
							else cout << " Failed to bring tunnel device up!" << endl;
						}
						// Если запрошена установка маршрута через туннель
						if(params.route && !iface.empty()){
							// Маршрут через туннель
							eth::gateway::route_t route;
							// Устанавливаем устройство маршрута
							route.ifname = iface;
							/**
							 * @brief Приставку сети берём заказанную, а для IPv6 при умолчании - шестьдесят четыре
							 *
							 * @note Умолчание довода писано под IPv4: сеть IPv6 приставкой в двадцать четыре
							 *       не описывают вовсе, и маршрут вышел бы заведомо не тот
							 *
							 */
							route.prefix = (((params.prefix == 24) && (params.net.find(':') != string::npos)) ? 64 : params.prefix);
							// Выполняем разбор адреса сети маршрута
							addr = params.net;
							/**
							 * @brief Вид маршрута следует виду заданной сети
							 *
							 * @note Сеть IPv6 отличима двоеточием, и гадать о виде маршрута
							 *       по иным доводам запуска тут незачем
							 *
							 */
							if(params.net.find(':') != string::npos){
								// Создаём шлюз маршрута
								route.gateway = make_unique <net::addr_net_ipv6_t> ();
								// Создаём адрес назначения маршрута
								route.destination = make_unique <net::addr_net_ipv6_t> ();
								// Устанавливаем адрес сети маршрута
								awh_cast <net::addr_net_ipv6_t *> (route.destination.get())->address = addr.v6(net_addr_t::endian_t::LITTLE);
							// Если сеть маршрута задана адресом IPv4
							} else {
								// Создаём шлюз маршрута
								route.gateway = make_unique <net::addr_net_ipv4_t> ();
								// Создаём адрес назначения маршрута
								route.destination = make_unique <net::addr_net_ipv4_t> ();
								// Устанавливаем адрес сети маршрута
								awh_cast <net::addr_net_ipv4_t *> (route.destination.get())->address = addr.v4(net_addr_t::endian_t::LITTLE);
							}
							// Устанавливаем маршрут через туннель
							if(eth::gateway::add(route))
								// Записываем в лог сообщение об успешной установке маршрута
								cout << " Route through the tunnel set!" << endl;
							// Записываем ошибку в лог установки маршрута
							else cout << " Failed to set route through the tunnel!" << endl;
						}
						// Записываем в лог сообщение об успешном запуске события
						cout << " Client and tunnel events started successfully!" << endl;
						/**
						 * @brief Крутим опрос до сигнала остановки
						 *
						 * @note Выход обязан быть штатным: только он доводит дело до разбора
						 *       объектов, а с ним - и до сноса устройства туннеля
						 *
						 */
						while(!__awh_stop__.load() && engine::io::poll(250)){
							// Если пересоздание устройства не заказано
							if(!__awh_rebuild__.exchange(false))
								// Переходим к следующему обороту опроса
								continue;
							// Записываем в лог сообщение о заказанном пересоздании
							cout << " Tunnel device recreation requested..." << endl;
							/**
							 * @brief Пересоздаём устройство туннеля
							 *
							 * @note Ни фиксации настроек, ни запуска тут звать НЕ нужно:
							 *       пересоздание переигрывает обе стадии само, а повторный
							 *       запуск поверх уже запущенного отвечает отказом
							 *
							 */
							if(!engine::io::rebuild(tid))
								// Записываем ошибку в лог пересоздания устройства
								cout << " Failed to recreate tunnel device!" << endl;
							// Если устройство пересоздано
							else {
								// Получаем название заведённого устройства
								const string iface = engine::iface::get(tid);
								// Записываем в лог название заведённого устройства
								cout << " Tunnel device recreated: " << iface << endl;
								// Если устройство требуется поднять
								if(params.up && !iface.empty()){
									// Поднимаем устройство туннеля
									if(eth::iface::flag(iface, event::eth_flag_t::UP, event::mode_t::ENABLED))
										// Записываем в лог сообщение об успешном поднятии устройства
										cout << " Tunnel device is up!" << endl;
									// Записываем ошибку в лог поднятия устройства
									else cout << " Failed to bring tunnel device up!" << endl;
								}
							}
						}
						// Записываем в лог сообщение об остановке
						cout << " Shutdown signal received, processing events..." << endl;
						// Выполняем разбор всех событий
						engine::io::deinitialize();
						// Записываем в лог сообщение о завершении работы
						cout << " Completed!" << endl;
					// Записываем ошибку в лог запуска события
					} else cout << " Failed to start event!" << endl;
				}
			// Если адрес назначения не установлен
			} else cout << " Failed to set server address!" << endl;
		// Если адрес не установлен
		} else cout << " Failed to set client address!" << endl;
	}
	// Возвращаем результат
	return 0;
}

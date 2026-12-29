/**
 * @file multihome.cpp
 * @date 2026-08-17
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
 * @brief Пример многодомности SCTP - одна связь с узлом, у которого несколько адресов
 *
 * @details Ради многодомности и заведён список идентификаторов у `connect()`: адреса всех
 *          перечисленных событий укладываются в одну заявку `sctp_connectx`, и получается
 *          ОДНА связь, а не несколько. Отчёт приходит единственный - по первому событию
 *          списка; остальные события служат лишь носителями адресов.
 *
 *          Проверяется ровно то, что прежде было сломано: адрес IPv6 занимает 28 октетов,
 *          и при укладке в массив с постоянным шагом 16 он усекался, а разбор уходил на
 *          середину следующего адреса. Два адреса IPv6 в списке - самый короткий случай,
 *          на котором это видно.
 *
 *          Запуск двумя процессами:
 *          @code{.sh}
 *          net-sctp-multihome server ::1 - 2500 &
 *          net-sctp-multihome client ::1 2001:db8:1::1 2500
 *          @endcode
 *          Вторым доводом клиента даётся второй адрес того же узла, либо `-`, если
 *          многодомность не нужна. Итог сводится тремя числами: отчётов о подключении
 *          обязан быть РОВНО ОДИН, связь состояться, слово дойти до сервера.
 *
 *          Пятым доводом задаётся протокол (`sctp` умолчанием, либо `tcp`, либо `udp`) -
 *          им проверяется вторая половина договора `connect()`: у прочих протоколов
 *          многодомности нет, список обходится по очереди, и два события дают ДВА
 *          подключения, два отчёта `connect_t` и два приёма на сервере.
 *
 *          У датаграмм подключения нет вовсе, но движок его изображает, закрепляя
 *          получателя, и по договору они идут наравне с потоком: те же два отчёта.
 *          Разнится лишь подъём сервера - очередь подключений датаграммам не
 *          открывается, а отправителей движок раздаёт такими же отдельными событиями.
 *
 * @note Разделяющий опыт, доказывающий, что второй адрес дошёл до ядра целым: первым
 *       адресом даётся заведомо недостижимый (`2001:db8::1`), вторым - живой. Связь
 *       обязана состояться по второму. FreeBSD так и поступает.
 *
 * @warning У Solaris и illumos заявка INIT уходит ТОЛЬКО по первому адресу списка,
 *          поэтому разделяющий опыт там негоден: мёртвый первый адрес валит попытку сам
 *          по себе, а прочие адреса связи вступают в дело лишь после её установления
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартные модули
 */
#include <atomic>
#include <cstring>
#include <iostream>

/**
 * Подключаем заголовочные файлы проекта
 */
#include "../../../include/net/engine.hpp"
#include "../../../include/sys/fmk.hpp"

/**
 * Используем пространство имён AWH
 */
using namespace awh;

/**
 * Используем стандартное пространство имён
 */
using namespace std;

// Отчёт о ходе проверки
static atomic <int32_t> __connects__{0};
static atomic <bool> __connected__{false};
static atomic <bool> __received__{false};
static atomic <bool> __failed__{false};

// Слово, которое переносится по установленной связи
static const string __word__ = "MULTIHOME";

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
	 * Выполняем заведение модуля ядра первым делом
	 *
	 * @note Заведение захватывает выдачу памяти процесса и обязано идти
	 *       ДО всякой выдачи и ДО порождения потоков
	 */
	fmk::initialize();
	// Если адреса и порт не переданы
	if(argc < 5){
		// Выводим напоминание о порядке вызова
		cout << "Usage: " << argv[0] << " server|client <addr1> <addr2> <port>" << endl;
		// Выходим с ошибкой
		return 1;
	}
	// Получаем разновидность запуска
	const string mode = argv[1];
	// Получаем первый адрес узла
	const string addr1 = argv[2];
	// Получаем второй адрес узла
	const string addr2 = argv[3];
	// Получаем порт узла
	const uint16_t port = static_cast <uint16_t> (::strtoul(argv[4], nullptr, 10));
	// Получаем протокол, которым идёт проверка
	const string name = ((argc > 5) ? argv[5] : "sctp");
	/**
	 * Получаем разновидность неоднородности списка
	 *
	 * @note Ею проверяется уговор о неоднородном списке: подключаются только узлы клиента,
	 *       а у SCTP образцом берётся первый узел, и всякий не подошедший к нему по
	 *       протоколу или семейству адресов отбрасывается предупреждением
	 */
	const string mix = ((argc > 6) ? argv[6] : "");
	// Протокол интернета события
	const event::protocol_t protocol = (
		(name == "tcp") ? event::protocol_t::TCP :
		((name == "udp") ? event::protocol_t::UDP : event::protocol_t::SCTP)
	);
	/**
	 * Разновидность сокета события
	 *
	 * @note У датаграмм подключения нет вовсе - движок его лишь изображает, закрепляя
	 *       получателя, - и сервер не слушает и не принимает, а читает сам за себя
	 */
	const event::type_t type = ((protocol == event::protocol_t::UDP) ? event::type_t::DATAGRAM : event::type_t::STREAM);
	// Признак датаграммного обмена
	const bool dgram = (type == event::type_t::DATAGRAM);
	// Семейство адресов выбирается по виду первого адреса
	const bool v6 = (addr1.find(':') != string::npos);
	// Семейство адресов события
	const event::family_t family = (v6 ? event::family_t::IPV6 : event::family_t::IPV4);
	// Разновидность адреса события
	const event::address_t kind = (v6 ? event::address_t::IPV6 : event::address_t::IPV4);
	// Адрес, на котором событие принимает и отправляет
	const string any = (v6 ? "::" : "0.0.0.0");
	// Выполняем инициализацию движка
	if(!engine::io::initialize()){
		// Выводим сообщение об ошибке
		cout << "FAIL: engine not initialized" << endl;
		// Выходим с ошибкой
		return 1;
	}
	/**
	 * Сервер: слушает оба адреса узла, принимая подключения на любой из них
	 */
	if(mode == "server"){
	// Добавляем новое событие сервера SCTP
	const event::id_t server = engine::io::event(
		event::node_t::SERVER, family,
		type, protocol
	);
	// Устанавливаем настройки события сервера
	engine::options::set(server,
		event::options::NO_SIGILL | event::options::NO_SIGPIPE |
		event::options::NO_IO_BLOCK | event::options::CLOSE_ON_EXEC |
		event::options::REUSE_ADDR
	);
	// Устанавливаем адрес события сервера
	if(!engine::address::set(server, kind, any)){
		// Выводим сообщение об ошибке
		cout << "FAIL: server address not set" << endl;
		// Выходим с ошибкой
		return 1;
	}
	// Устанавливаем порт, на котором сервер принимает подключения
	engine::source::port::set(server, port);
	/**
	 * @brief Функция приёма слова сервером
	 *
	 * @param buffer буфер принятых данных
	 * @param size   размер принятых данных
	 *
	 */
	auto receive = [](const event::id_t, const uint8_t * buffer, const size_t size) noexcept -> void {
		// Получаем принятое слово
		const string word(reinterpret_cast <const char *> (buffer), size);
		// Выводим принятое слово
		cout << "SERVER: word received \"" << word << "\"" << endl;
		// Запоминаем совпадение принятого слова с отправленным
		__received__.store(word == __word__);
	};
	/**
	 * Выполняем подписку на приём подключений
	 *
	 * @note Отправителей датаграмм движок раздаёт такими же отдельными событиями, как и
	 *       принятые подключения потока, - разнится лишь то, что очередь подключений
	 *       датаграммам не открывается
	 */
	engine::io::on(server, static_cast <engine::callback::accept_t> ([&receive](const event::id_t, const event::id_t bid) noexcept -> void {
		// Выводим сведения о принятом подключении
		cout << "SERVER: connection accepted " << bid << endl;
		// Выполняем подписку на приём данных принятого подключения
		engine::io::on(bid, static_cast <engine::callback::read_t> (receive));
	}));
	// Выполняем фиксацию настроек события сервера
	if(!engine::io::commit(server) || (!dgram && !engine::io::listen(server, 16)) || !engine::io::launch(server)){
		// Выводим сообщение об ошибке
		cout << "FAIL: server did not start" << endl;
		// Выходим с ошибкой
		return 1;
	}
	// Выводим сообщение о готовности сервера
	cout << "SERVER: ready" << endl;
	/**
	 * Крутим цикл до получения слова, но не дольше тридцати секунд
	 */
	for(uint32_t i = 0; (i < 30000) && engine::io::poll(100); i += 100);
	// Выводим итог работы сервера
	cout << "SERVER SUMMARY: word=" << (__received__.load() ? "MATCHED" : "NO") << endl;
	// Выполняем очистку движка
	engine::io::clear();
	// Выводим результат работы сервера
	return (__received__.load() ? 0 : 1);
	}
	/**
	 * Клиент: два события, каждое своим адресом ОДНОГО И ТОГО ЖЕ узла
	 */
	// Список идентификаторов событий для подключения
	vector <event::id_t> ids;
	/**
	 * Проходим по обоим адресам узла
	 */
	for(const string & addr : (addr2 == "-" ? vector <string> {addr1} : vector <string> {addr1, addr2})){
		// Признак того, что событие в списке не первое
		const bool next = !ids.empty();
		/**
		 * Добавляем новое событие клиента
		 *
		 * @note Разновидность неоднородности задаётся шестым доводом и касается лишь
		 *       НЕ первого события списка: первое всегда берётся образцом
		 */
		const event::id_t client = engine::io::event(
			((next && (mix == "node")) ? event::node_t::SERVER : event::node_t::CLIENT),
			((next && (mix == "family")) ? (v6 ? event::family_t::IPV4 : event::family_t::IPV6) : family),
			type,
			((next && (mix == "protocol")) ? event::protocol_t::TCP : protocol)
		);
		// Устанавливаем настройки события клиента
		engine::options::set(client,
			event::options::NO_SIGILL | event::options::NO_SIGPIPE |
			event::options::NO_IO_BLOCK | event::options::CLOSE_ON_EXEC
		);
		// Устанавливаем адрес сетевого интерфейса события клиента
		engine::address::set(client, kind, any);
		// Устанавливаем порт удалённого узла
		engine::target::port::set(client, port);
		/**
		 * Устанавливаем адрес удалённого узла
		 *
		 * @note У неоднородного события отказ здесь помехой не считается: оно и заведено
		 *       ради того, чтобы движок его отбросил, а не ради подключения
		 */
		if(!engine::target::set(client, addr) && !(next && !mix.empty())){
			// Выводим сообщение об ошибке
			cout << "FAIL: node address \"" << addr << "\" not set" << endl;
			// Выходим с ошибкой
			return 1;
		}
		// Выполняем подписку на подключение к удалённому узлу
		engine::io::on(client, static_cast <engine::callback::connect_t> ([](const event::id_t id, const bool ok) noexcept -> void {
			// Считаем каждый пришедший отчёт о подключении
			__connects__.fetch_add(1);
			// Выводим сведения об отчёте о подключении
			cout << "CLIENT: event connection report " << id << " = " << (ok ? "SUCCESS" : "FAIL") << endl;
			// Если подключение выполнено
			if(ok){
				// Запоминаем состоявшуюся связь
				__connected__.store(true);
				// Отправляем слово по установленной связи
				engine::io::send(id, __word__.data(), __word__.size());
			// Если подключение не выполнено
			} else __failed__.store(true);
		}));
		// Добавляем событие в список для подключения
		ids.push_back(client);
	}
	/**
	 * Проходим по всем идентификаторам событий клиента
	 */
	for(const event::id_t id : ids){
		// Выполняем фиксацию настроек события клиента
		if(!engine::io::commit(id) && mix.empty()){
			// Выводим сообщение об ошибке
			cout << "FAIL: client settings not committed" << endl;
			// Выходим с ошибкой
			return 1;
		}
	}
	// Выполняем подключение к узлу СРАЗУ ПО ДВУМ ЕГО АДРЕСАМ
	if(!engine::io::connect(ids)){
		// Выводим сообщение об ошибке
		cout << "FAIL: connection not started" << endl;
		// Выходим с ошибкой
		return 1;
	}
	/**
	 * Запускаем события клиента
	 *
	 * @note У SCTP связь одна и запускается лишь событие, по которому она пошла;
	 *       у прочих протоколов каждое событие ведёт своё подключение и запускается само
	 */
	for(size_t i = 1; (protocol != event::protocol_t::SCTP) && (i < ids.size()); i++)
		// Выполняем запуск очередного события клиента
		engine::io::launch(ids.at(i));
	// Выполняем запуск первого события клиента
	if(!engine::io::launch(ids.front())){
		// Выводим сообщение об ошибке
		cout << "FAIL: client not started" << endl;
		// Выходим с ошибкой
		return 1;
	}
	/**
	 * Крутим цикл до получения слова, но не дольше десяти секунд
	 */
	for(uint32_t i = 0; (i < 10000) && engine::io::poll(100); i += 100){
		// Если слово принято или подключение не состоялось
		if((__connects__.load() >= static_cast <int32_t> (ids.size())) || __failed__.load())
			// Выходим из цикла
			break;
	}
	// Держим связь открытой, чтобы её состав можно было осмотреть снаружи
	for(uint32_t i = 0; (i < 20000) && engine::io::poll(100); i += 100);
	// Выводим итог проверки
	cout << "SUMMARY: reports=" << __connects__.load()
	     << " connection=" << (__connected__.load() ? "PRESENT" : "NO")
	     << endl;
	// Выполняем очистку движка
	engine::io::clear();
	// Выводим результат проверки: одна связь, один отчёт, слово дошло
	return ((__connects__.load() == 1) && __connected__.load() ? 0 : 1);
}

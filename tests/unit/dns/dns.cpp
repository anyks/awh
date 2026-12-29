/**
 * @file dns.cpp
 * @date 2026-08-03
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
 * @brief Реализация тестовой фикстуры DNS-резолвера —
 *        подставной сервер имён и настройка резолвера на него
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Подключаем заголовочный файлы проекта
 */
#include "dns.hpp"

/**
 * Стандартные заголовочные файлы
 */
#include <chrono>
#include <cstring>
/**
 * Для операционной системы MS Windows
 *
 * @note Заголовки эти принадлежат POSIX и у MS Windows отсутствуют: отвечающие им
 *       объявления приходят там из winsock2.h, подключаемого через единую точку
 *       sys/macro/win32.hpp, а недостающее восполняет tests/posix.hpp
 *
 */
#if defined(_WIN32) || defined(_WIN64)
	#include "../../../include/sys/macro/win32.hpp"
/**
 * Для операционных систем Linux, FreeBSD, NetBSD, OpenBSD, macOS и Solaris
 */
#else
	#include <unistd.h>
	#include <sys/time.h>
	#include <sys/types.h>
	#include <sys/socket.h>
	#include <netinet/in.h>
	#include <arpa/inet.h>
#endif

/**
 * Подключаем восполнение средств POSIX, отсутствующих у MS Windows
 */
#include "../../posix.hpp"
#include "../../../include/sys/fmk.hpp"


/**
 * @brief Адрес, которым подставной сервер отвечает на всякий вопрос
 *
 * @details Сеть эта отведена договором RFC 5737 под примеры в описаниях и в
 *          движении не встречается: спутать её с настоящим ответом нельзя
 *
 */
static constexpr uint8_t STUB_ADDRESS[4] = {192, 0, 2, 77};
// Эталонный IPv6-адрес AAAA-ответа стаба: документальный префикс 2001:db8::77
static constexpr uint8_t STUB_ADDRESS_V6[16] = {0x20, 0x01, 0x0D, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x4D};
// Эталонный текст TXT-ответа стаба
static constexpr char STUB_TEXT[] = "stub-txt-body";
// Эталонные числовые поля SOA-ответа стаба: serial, refresh, retry, expire, minimum
static constexpr uint32_t STUB_SOA_FIELDS[5] = {20261228, 7200, 3600, 1209600, 300};

/**
 * @brief Размер заголовка сообщения DNS в октетах
 *
 */
static constexpr size_t DNS_HEADER_SIZE = 12;


/**
 * @brief Конструктор класса "DNSStubServer"
 *
 */
DNSStubServer::DNSStubServer() noexcept :
 _fd(-1), _port(0), _delay(0), _silent(false), _foreign(0), _rcode(0), _qtype(1), _broken(2), _running(false), _received(0) {}

/**
 * @brief Деструктор класса "DNSStubServer"
 *
 */
DNSStubServer::~DNSStubServer() noexcept {
	// Выполняем остановку сервера
	this->stop();
}

/**
 * @brief Метод получения порта, на котором сервер принимает вопросы
 *
 * @return порт сервера
 *
 */
void DNSStubServer::setBroken(const uint8_t broken) noexcept {
	// Запоминаем вид порчи ответа
	this->_broken = broken;
}

uint16_t DNSStubServer::port() const noexcept {
	// Выводим порт сервера
	return this->_port;
}

/**
 * @brief Метод получения числа принятых сервером вопросов
 *
 * @return число принятых вопросов
 *
 */
uint32_t DNSStubServer::received() const noexcept {
	// Выводим число принятых вопросов
	return this->_received.load();
}

/**
 * @brief Метод запуска сервера
 *
 * @param delay   задержка ответа на вопрос в миллисекундах
 * @param silent  признак того, что отвечать на вопросы не следует вовсе
 * @param foreign число ответов, выдаваемых с подменённым номером вопроса
 * @param qtype   вид записи, выдаваемой в ответе
 * @param rcode   код итога ответа сервера имён
 * @return        результат запуска сервера
 *
 */
bool DNSStubServer::start(const uint32_t delay, const bool silent, const uint32_t foreign, const uint8_t rcode, const uint16_t qtype) noexcept {
	// Запоминаем задержку ответа на вопрос
	this->_delay = delay;
	// Запоминаем признак того, что отвечать не следует
	this->_silent = silent;
	// Запоминаем число ответов, выдаваемых с подменённым номером вопроса
	this->_foreign = foreign;
	// Запоминаем код итога ответа сервера имён
	this->_rcode = rcode;
	// Запоминаем вид записи, выдаваемой в ответе
	this->_qtype = qtype;
	// Выполняем создание дейтаграммного сокета
	this->_fd = ::socket(AF_INET, SOCK_DGRAM, 0);
	// Если сокет создать не удалось
	if(this->_fd < 0)
		// Выводим отрицательный результат запуска сервера
		return false;
	// Адрес, на котором сервер принимает вопросы
	struct sockaddr_in addr{};
	// Устанавливаем семейство адреса
	addr.sin_family = AF_INET;
	// Устанавливаем адрес устройства петли
	addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	/**
	 * Порт выбирается системой
	 *
	 * @note Занимать порт постоянный нельзя: проверки идут вперемешку с прочими
	 *       наборами, и постоянный порт обернулся бы отказом привязки на машине,
	 *       где он уже занят
	 */
	addr.sin_port = 0;
	// Выполняем привязку сокета к адресу
	if(::bind(this->_fd, reinterpret_cast <struct sockaddr *> (&addr), sizeof(addr)) < 0){
		// Выполняем закрытие сокета
		::closesocket(this->_fd);
		// Сбрасываем дескриптор сокета
		this->_fd = -1;
		// Выводим отрицательный результат запуска сервера
		return false;
	}
	// Размер адреса, на котором сервер принимает вопросы
	socklen_t length = sizeof(addr);
	// Выполняем получение выбранного системой порта
	if(::getsockname(this->_fd, reinterpret_cast <struct sockaddr *> (&addr), &length) < 0){
		// Выполняем закрытие сокета
		::closesocket(this->_fd);
		// Сбрасываем дескриптор сокета
		this->_fd = -1;
		// Выводим отрицательный результат запуска сервера
		return false;
	}
	// Запоминаем выбранный системой порт
	this->_port = ntohs(addr.sin_port);
	/**
	 * Выставляем срок ожидания приёма
	 *
	 * @details Без срока ожидания нить сервера простаивает в приёме безвыходно, и снять
	 *          её оттуда можно лишь надеясь, что закрытие дескриптора разбудит вызов в
	 *          ядре. Надежда эта зависит от системы: macOS и NetBSD вызов будят, а
	 *          OpenBSD закрытием чужую нить из приёма не снимает вовсе, и ожидание её
	 *          завершения стояло там навсегда
	 *
	 * @note Со сроком ожидания приём сам возвращается в круг, где сверяется признак
	 *       работы, и остановка опирается не на поведение системы, а на свой же
	 *       признак - одинаково на всякой из них
	 *
	 */
	// Выполняем установку срока ожидания приёма
	::setReceiveTimeout(this->_fd, 50);
	/**
	 * Отключаем отчёт о недоступности получателя
	 *
	 * @warning У MS Windows дейтаграммное гнездо, получившее отказ ICMP на СВОЙ прежний
	 *          ответ, отдаёт следующему приёму отказ `WSAECONNRESET`, и круг приёма
	 *          отбрасывает его наравне с истёкшим сроком - вопрос, стоявший в очереди,
	 *          при этом пропадает, а проверка недосчитывается его. Ровно этой бедой у
	 *          поддельных маршрутизаторов `portmap` терялась дейтаграмма, оттого вызов
	 *          там и появился; у подставных серверов имён его недоставало
	 *
	 * @note На системах POSIX вызов пуст и ничего не делает
	 */
	::disableConnectionReset(this->_fd);
	// Выставляем признак работы нити сервера
	this->_running.store(true);
	// Выполняем запуск нити приёма вопросов
	this->_thread = std::thread(&DNSStubServer::run, this);
	// Выводим положительный результат запуска сервера
	return true;
}

/**
 * @brief Метод остановки сервера
 *
 */
void DNSStubServer::stop() noexcept {
	// Если сервер уже остановлен, выходим
	if(!this->_running.load() && !this->_thread.joinable())
		// Выходим из функции
		return;
	// Снимаем признак работы нити сервера
	this->_running.store(false);
	/**
	 * Сокет закрывается уже после завершения нити
	 *
	 * @note Закрыть его раньше значило бы оставить нити приём по сброшенному
	 *       дескриптору, а то и по чужому, если система успеет выдать тот же
	 *       номер новому сокету. Снимает нить с приёма выставленный ему срок
	 *       ожидания, а не закрытие, потому спешить с ним нужды нет
	 *
	 */
	if(this->_thread.joinable())
		// Выполняем ожидание завершения нити сервера
		this->_thread.join();
	// Если сокет заведён, выполняем его закрытие
	if(this->_fd >= 0){
		// Выполняем закрытие сокета
		::closesocket(this->_fd);
		// Сбрасываем дескриптор сокета
		this->_fd = -1;
	}
}

/**
 * @brief Метод приёма вопросов и выдачи ответов
 *
 */
void DNSStubServer::run() noexcept {
	// Принимаемое сообщение
	uint8_t buffer[1500];
	// Адрес, с которого пришёл вопрос
	struct sockaddr_in from{};
	/**
	 * Выполняем приём вопросов, пока сервер работает
	 */
	while(this->_running.load()){
		// Размер адреса, с которого пришёл вопрос
		socklen_t length = sizeof(from);
		// Выполняем приём вопроса
		const ssize_t size = ::recvfrom(this->_fd, reinterpret_cast <char *> (buffer), sizeof(buffer), 0, reinterpret_cast <struct sockaddr *> (&from), &length);
		// Если приём не удался, продолжаем работу
		if(size < static_cast <ssize_t> (DNS_HEADER_SIZE))
			// Переходим к следующему кругу приёма
			continue;
		// Выполняем подсчёт принятых вопросов
		this->_received.fetch_add(1);
		// Если отвечать на вопросы не следует вовсе
		if(this->_silent)
			// Переходим к следующему кругу приёма
			continue;
		// Если ответ следует задержать
		if(this->_delay > 0)
			// Выполняем ожидание перед выдачей ответа
			std::this_thread::sleep_for(std::chrono::milliseconds(this->_delay));
		/**
		 * Если за время ожидания сервер остановлен, ответ не отправляем
		 */
		if(!this->_running.load())
			// Завершаем работу нити сервера
			break;
		// Собираемый ответ
		std::vector <uint8_t> answer(buffer, buffer + size);
		/**
		 * Если ответ следует выдать с подменённым номером вопроса
		 *
		 * @note Номер портится прибавлением единицы к младшему октету: договору такой
		 *       ответ чужой, и отбросить его он обязан, ожидание при этом продолжив
		 */
		if(this->_foreign > 0){
			// Уменьшаем число оставшихся ответов с подменённым номером
			this->_foreign--;
			// Выполняем подмену младшего октета номера вопроса
			answer[1] = static_cast <uint8_t> (answer[1] + 1);
		}
		/**
		 * Выставляем признаки ответа
		 *
		 * @note Первый октет признаков несёт признак ответа и рекурсию, второй -
		 *       разрешённую рекурсию и код итога из запуска сервера
		 */
		answer[2] = 0x81;
		answer[3] = static_cast <uint8_t> ((this->_rcode & 0x0F));
		// Выставляем число записей в ответе
		answer[6] = 0x00;
		answer[7] = static_cast <uint8_t> ((this->_rcode != 0) ? 0x00 : 0x01);
		/**
		 * Порча счётчика ответов при виде порчи 3: ответ объявляется с двумя записями при одной фактической
		 */
		if(this->_broken == 3){
			// Подменяем счётчик ответов завышенным значением
			answer[7] = 0x02;
		}
		/**
		 * Дописываем запись ответа сжатой ссылкой на имя вопроса
		 *
		 * @note Имя в ответе не повторяется, а указывается смещением к вопросу:
		 *       два старших разряда первого октета несут признак ссылки, прочие
		 *       четырнадцать - смещение, а вопрос лежит сразу за заголовком
		 */
		/**
		 * Если требуется недопустимая длина метки имени ответа
		 */
		if(this->_broken == 4)
			// Подменяем имя ответа недопустимой длиной метки вместо ссылки
			answer.push_back(100);
		/**
		 * Если требуется обрезанная ссылка имени ответа
		 */
		if(this->_broken == 5){
			// Дописываем первый октет обрезанной ссылки имени ответа
			answer.push_back(0xC0);
			// Завершаем пакет, не дописывая второй октет ссылки
			::sendto(this->_fd, reinterpret_cast <const char *> (answer.data()), answer.size(), 0, reinterpret_cast <struct sockaddr *> (&from), length);
			// Переходим к следующему вопросу
			continue;
		}
		answer.push_back(0xC0);
		// Смещение ссылки на имя вопроса либо испорченное смещение за конец пакета
		answer.push_back(static_cast <uint8_t> ((this->_broken == 3) ? 250 : DNS_HEADER_SIZE));
		// Дописываем вид записи ответа
		answer.push_back(static_cast <uint8_t> ((this->_qtype >> 8) & 0xFF));
		answer.push_back(static_cast <uint8_t> (this->_qtype & 0xFF));
		// Дописываем разряд записи ответа
		answer.push_back(0x00);
		answer.push_back(0x01);
		// Дописываем срок жизни записи ответа
		answer.push_back(0x00);
		answer.push_back(0x00);
		answer.push_back(0x00);
		answer.push_back(0x3C);
		// Собираемые данные записи ответа по её виду
		std::vector <uint8_t> rdata;
		/**
		 * @brief Функция дописывания имени в развёрнутой записи
		 *
		 */
		const auto appendName = [&rdata](const char * name) noexcept -> void {
			/**
			 * Перебираем метки имени до завершающего нуля
			 */
			for(const char * p = name; *p != '\0';){
				// Начало очередной метки имени
				const char * label = p;
				/**
				 * Ищем конец очередной метки
				 */
				while((*p != '.') && (*p != '\0'))
					// Сдвигаемся к следующему символу метки
					p++;
				// Длина очередной метки имени
				const size_t length = static_cast <size_t> (p - label);
				// Дописываем длину метки
				rdata.push_back(static_cast <uint8_t> (length));
				/**
				 * Дописываем символы метки в данные записи
				 */
				for(size_t i = 0; i < length; i++)
					// Дописываем символ метки
					rdata.push_back(static_cast <uint8_t> (label[i]));
				// Если метка не последняя - пропускаем разделитель
				if(*p == '.')
					// Сдвигаемся за разделитель меток
					p++;
			}
			// Дописываем завершающий нуль развёрнутого имени
			rdata.push_back(0x00);
		};
		/**
		 * Определяем вид записи и собираем её данные
		 */
		switch(static_cast <uint8_t> (this->_qtype)){
			// A-запись: четыре октета адреса как прежде
			case 1: {
				/**
				 * Дописываем сам адрес записи ответа
				 */
				for(const uint8_t octet : STUB_ADDRESS)
					// Дописываем октет адреса
					rdata.push_back(octet);
			} break;
			// AAAA-запись: шестнадцать октетов адреса
			case 28: {
				/**
				 * Дописываем октеты адреса через эталонную текстовую форму
				 */
				for(const uint8_t octet : STUB_ADDRESS_V6)
					// Дописываем октет адреса
					rdata.push_back(octet);
			} break;
			// NS-запись: развёрнутое имя сервера имён
			case 2:
				// Дописываем имя сервера имён в данные записи
				appendName("ns1.stub.test");
			break;
			// CNAME-запись: развёрнутое каноническое имя
			case 5: {
				// Дописываем имя канонического адресата в данные записи
				appendName("alias.stub.test");
				/**
				 * Если требуется испорченная длина метки данных записи
				 */
				if(this->_broken == 1)
					// Подменяем длину первой метки недопустимым значением
					rdata[0] = 100;
				/**
				 * Если требуется длина метки больше оставшихся данных пакета
				 */
				if(this->_broken == 6)
					// Подменяем длину первой метки значением за остаток пакета
					rdata[0] = 127;
			} break;
			// MX-запись: приоритет и развёрнутое имя почтового сервера
			case 15: {
				// Дописываем приоритет почтового сервера
				rdata.push_back(0x00);
				// Дописываем приоритет почтового сервера
				rdata.push_back(0x0A);
				// Дописываем имя почтового сервера в данные записи
				appendName("mail.stub.test");
			} break;
			// TXT-запись: длина и текст текстовой строки
			case 16: {
				// Дописываем длину текстовой строки
				rdata.push_back(static_cast <uint8_t> (sizeof(STUB_TEXT) - 1));
				/**
				 * Дописываем саму текстовую строку
				 */
				for(size_t i = 0; i < (sizeof(STUB_TEXT) - 1); i++)
					// Дописываем символ текстовой строки
					rdata.push_back(static_cast <uint8_t> (STUB_TEXT[i]));
			} break;
			// SOA-запись: два имени и пять числовых полей по четыре октета
			case 6: {
				// Дописываем имя главного сервера зоны в данные записи
				appendName("ns1.stub.test");
				// Дописываем имя ответственного лица зоны в данные записи
				appendName("hostmaster.stub.test");
				/**
				 * Дописываем пять числовых полей SOA-записи
				 */
				for(const uint32_t value : STUB_SOA_FIELDS){
					// Дописываем старший октет числового поля
					rdata.push_back(static_cast <uint8_t> ((value >> 24) & 0xFF));
					// Дописываем второй октет числового поля
					rdata.push_back(static_cast <uint8_t> ((value >> 16) & 0xFF));
					// Дописываем третий октет числового поля
					rdata.push_back(static_cast <uint8_t> ((value >> 8) & 0xFF));
					// Дописываем младший октет числового поля
					rdata.push_back(static_cast <uint8_t> (value & 0xFF));
				}
			} break;
			// PTR-запись: развёрнутое имя из обратной зоны
			case 12:
				// Дописываем имя обратной записи в данные записи
				appendName("host77.stub.test");
			break;
			// Прочий вид записи: адрес как в A-записи прежнего образца
			default: {
				/**
				 * Дописываем сам адрес записи ответа
				 */
				for(const uint8_t octet : STUB_ADDRESS)
					// Дописываем октет адреса
					rdata.push_back(octet);
			} break;
		}
		// Дописываем размер данных записи ответа
		answer.push_back(static_cast <uint8_t> (((rdata.size() >> 8) & 0xFF)));
		// Дописываем размер данных записи ответа
		answer.push_back(static_cast <uint8_t> ((rdata.size() & 0xFF)));
		/**
		 * Дописываем собранные данные записи ответа
		 */
		for(const uint8_t octet : rdata)
			// Дописываем октет данных записи ответа
			answer.push_back(octet);
		// Выполняем отправку ответа
		::sendto(this->_fd, reinterpret_cast <const char *> (answer.data()), answer.size(), 0, reinterpret_cast <struct sockaddr *> (&from), length);
	}
}

/**
 * @brief Метод настройки тестового окружения
 *
 */
void DNSUnitFixture::SetUp(){
}

/**
 * @brief Метод очистки тестового окружения
 *
 */
void DNSUnitFixture::TearDown() {}

/**
 * @brief Метод настройки резолвера на подставной сервер имён
 *
 * @param dns    объект DNS-резолвера
 * @param server подставной сервер имён
 * @param delay  срок ожидания ответа сервера в миллисекундах
 * @param count  число попыток обращения к серверу имён
 *
 */
void DNSUnitFixture::setup(awh::unit::dns_t & dns, const DNSStubServer & server, const uint32_t delay, const uint8_t count) const noexcept {
	/**
	 * Устанавливаем порт подставного сервера имён
	 *
	 * @warning Порядок здесь важен: резолвер заводит события обмена уже в
	 *          конструкторе, а `setTargetPort` лишь запоминает порт, событий не
	 *          пересоздавая. Переносит порт на события `setServers`, пересоздающий
	 *          их, - оттого порт и задаётся первым. Задай его следом, и вопросы
	 *          ушли бы на порт пятьдесят третий
	 */
	dns.setTargetPort(server.port());
	// Устанавливаем срок ожидания ответа сервера имён
	dns.setTimeout(delay);
	// Устанавливаем адрес подставного сервера имён
	dns.setServers(awh::event::family_t::IPV4, {"127.0.0.1"});
	// Устанавливаем число попыток обращения к серверу имён
	dns.setAttempts(count);
}


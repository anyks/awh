/**
 * @file ntp.cpp
 * @date 2026-12-28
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
 * @brief Реализация тестовой фикстуры NTP-клиента —
 *        подставной сервер времени с собственной нитью приёма
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Подключаем заголовочный файл фикстуры NTP
 */
#include "ntp.hpp"

/**
 * Стандартные заголовочные файлы
 */
#include <chrono>
#include <cstring>
/**
 * Для операционной системы MS Windows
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

/**
 * @brief Размер сообщения NTP в октетах
 *
 */
static constexpr size_t NTP_PACKET_SIZE = 48;

/**
 * @brief Смещение исходной метки времени в сообщении NTP
 *
 */
static constexpr size_t NTP_ORIGINATE_OFFSET = 24;

/**
 * @brief Смещение метки отправки в сообщении NTP
 *
 */
static constexpr size_t NTP_TRANSMIT_OFFSET = 40;

/**
 * @brief Конструктор класса "NTPStubServer"
 *
 */
NTPStubServer::NTPStubServer() noexcept :
 _fd(-1), _port(0), _foreign(false), _spoil(0), _running(false), _received(0) {}

/**
 * @brief Деструктор класса "NTPStubServer"
 *
 */
NTPStubServer::~NTPStubServer() noexcept {
	// Выполняем остановку сервера
	this->stop();
}

/**
 * @brief Метод получения порта, на котором сервер принимает вопросы
 *
 * @return порт сервера
 *
 */
uint16_t NTPStubServer::port() const noexcept {
	// Выводим порт сервера
	return this->_port;
}

/**
 * @brief Метод получения числа принятых сервером вопросов
 *
 * @return число принятых вопросов
 *
 */
uint32_t NTPStubServer::received() const noexcept {
	// Выводим число принятых вопросов
	return this->_received.load();
}

/**
 * @brief Метод запуска сервера
 *
 * @param foreign признак того, что метку вопроса в ответ переписывать не следует
 * @return        результат запуска сервера
 *
 */
bool NTPStubServer::start(const bool foreign) noexcept {
	// Запоминаем признак того, что метку переписывать не следует
	this->_foreign = foreign;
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
	// Порт выбирается системой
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
	 * @note Довод тот же, что и у сервера DNS выше: снятие нити с приёма закрытием
	 *       дескриптора у OpenBSD не работает, потому остановка опирается на срок
	 *       ожидания и собственный признак работы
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
	this->_thread = std::thread(&NTPStubServer::run, this);
	// Выводим положительный результат запуска сервера
	return true;
}

/**
 * @brief Метод запуска сервера с порчей ответа
 *
 * @param spoil режим порчи ответа
 * @return        результат запуска сервера
 *
 */
bool NTPStubServer::startSpoiled(const uint8_t spoil) noexcept {
	// Запоминаем режим порчи ответа
	this->_spoil = spoil;
	// Запускаем сервер с переписыванием метки вопроса как положено
	return this->start(false);
}

/**
 * @brief Метод остановки сервера
 *
 */
void NTPStubServer::stop() noexcept {
	// Если сервер уже остановлен, выходим
	if(!this->_running.load() && !this->_thread.joinable())
		// Выходим из функции
		return;
	// Снимаем признак работы нити сервера
	this->_running.store(false);
	/**
	 * Сокет закрывается уже после завершения нити
	 *
	 * @note Довод тот же, что и у сервера DNS выше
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
void NTPStubServer::run() noexcept {
	// Принимаемое сообщение
	uint8_t buffer[128];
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
		// Если принято меньше целого сообщения, продолжаем работу
		if(size < static_cast <ssize_t> (NTP_PACKET_SIZE))
			// Переходим к следующему кругу приёма
			continue;
		// Выполняем подсчёт принятых вопросов
		this->_received.fetch_add(1);
		// Собираемый ответ
		uint8_t answer[NTP_PACKET_SIZE] = {0};
		/**
		 * Выставляем признаки ответа
		 *
		 * @note Старшие разряды несут версию протокола, младшие - режим, и режим
		 *       серверного ответа договором задан четвёртым
		 */
		answer[0] = 0x24;
		// Выставляем уровень страты часов сервера
		answer[1] = 0x02;
		// Портим ответ заданным режимом порчи
		if(this->_spoil == 1)
			// Страта нуль объявляет Kiss-o'-Death
			answer[1] = 0x00;
		// Если режим порчи задаёт версию ниже запрошенной, понижаем её в ответе
		else if(this->_spoil == 2)
			// Версия ответа ставится первой против четвёртой в вопросе
			answer[0] = 0x14;
		/**
		 * Переписываем в ответ метку отправки из вопроса
		 *
		 * @note Метка эта и есть примета своего ответа: клиент сличает её с той, что
		 *       ставил в вопрос. Не перепиши её сервер, и ответ клиенту чужой
		 */
		if(!this->_foreign){
			/**
			 * Выполняем перенос метки отправки вопроса в исходную метку ответа
			 */
			for(size_t i = 0; i < 8; i++)
				// Переносим очередной октет метки
				answer[NTP_ORIGINATE_OFFSET + i] = buffer[NTP_TRANSMIT_OFFSET + i];
		}
		/**
		 * Выставляем метку отправки ответа
		 *
		 * @note Отсчёт времени договором ведётся от тысяча девятисотого года, и
		 *       клиент отвергает метки, лежащие раньше эпохи Unix. Берётся заведомо
		 *       большее значение: проверяется не само время, а обхождение с ответом
		 */
		answer[NTP_TRANSMIT_OFFSET + 0] = 0xE8;
		answer[NTP_TRANSMIT_OFFSET + 1] = 0x00;
		answer[NTP_TRANSMIT_OFFSET + 2] = 0x00;
		answer[NTP_TRANSMIT_OFFSET + 3] = 0x00;
		// Если режим порчи задаёт метку раньше эпохи Unix, сносим её к началу века
		if(this->_spoil == 3)
			// Секунды метки ставятся малыми против порога эпохи Unix
			answer[NTP_TRANSMIT_OFFSET + 0] = 0x00;
		/**
		 * Если требуется обрезанный ответ
		 */
		if(this->_spoil == 4){
			// Отправляем только первые десять октетов собранного ответа
			::sendto(this->_fd, reinterpret_cast <const char *> (answer), 10, 0, reinterpret_cast <struct sockaddr *> (&from), length);
			// Переходим к следующему вопросу
			continue;
		}
		// Выполняем отправку ответа
		::sendto(this->_fd, reinterpret_cast <const char *> (answer), sizeof(answer), 0, reinterpret_cast <struct sockaddr *> (&from), length);
	}
}

/**
 * @brief Метод настройки тестового окружения
 *
 */
void NTPUnitFixture::SetUp() {
}

/**
 * @brief Метод очистки тестового окружения
 *
 */
void NTPUnitFixture::TearDown() {}

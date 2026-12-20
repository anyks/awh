/**
 * @file: blockprobe.cpp
 * @brief Щуп: встаёт ли цикл опроса на подключении узла, заведённого по умолчанию
 *
 * @details Договор `connect()` обещает немедленный возврат и предусматривает срок
 *          установления через `setTimeout()` с действием `CONNECT`. Щуп проверяет,
 *          ДОСТИЖИМ ли этот срок: применяет его движок, получив управление, а
 *          блокирующий `::connect` управления не возвращает
 *
 * @note Щуп доказывает ОБЫЧНОЕ положение, а не редкую гонку: опция зовётся
 *       `NO_IO_BLOCK`, то есть узел без опций блокирующий, и совпадения условий
 *       тут никакого не требуется
 *
 * @copyright Copyright © 2026
 *
 */

#include <cstdio>
#include <cstdlib>
#include <csignal>
#include <cstdint>
#include <unistd.h>
#include <sys/time.h>

#include "../../include/net/engine.hpp"
#include "../../include/sys/log.hpp"
#include "../../include/sys/fmk.hpp"

/**
 * @brief Обработчик сторожевого срока
 *
 * @param signal номер полученного сигнала
 *
 */
static void watchdog(int signal) noexcept {
	// Отмечаем полученный сигнал использованным
	static_cast <void> (signal);
	// Сообщаем о находке напрямую: печать через stdio в обработчике недопустима
	static const char message[] = "НАХОДКА: опрос не вернул управление - цикл встал\n";
	// Выполняем запись сообщения в поток ошибок
	static_cast <void> (::write(STDERR_FILENO, message, sizeof(message) - 1));
	// Выходим с кодом ошибки
	::_exit(EXIT_FAILURE);
}
/**
 * @brief Функция взведения сторожевого срока
 *
 * @param ms срок в миллисекундах, нуль снимает сторож
 *
 */
static void guard(const uint32_t ms) noexcept {
	// Объект настройки таймера
	struct itimerval timer;
	// Обнуляем повтор: сторож одноразовый
	timer.it_interval.tv_sec = 0;
	timer.it_interval.tv_usec = 0;
	// Устанавливаем целые секунды срока
	timer.it_value.tv_sec = static_cast <time_t> (ms / 1000);
	// Устанавливаем остаток срока в микросекундах
	timer.it_value.tv_usec = static_cast <suseconds_t> ((ms % 1000) * 1000);
	// Выполняем взведение таймера
	static_cast <void> (::setitimer(ITIMER_REAL, &timer, nullptr));
}
/**
 * @brief Функция запуска приложения
 *
 * @param argc длина массива параметров
 * @param argv массив параметров
 * @return     код выхода из приложения
 *
 */
int main(int argc, char * argv[]) noexcept {
	/**
	 * Выполняем заведение модуля ядра первым делом
	 *
	 * @note Заведение захватывает выдачу памяти процесса и обязано идти
	 *       ДО всякой выдачи и ДО порождения потоков
	 */
	awh::fmk::initialize();
	/**
	 * Вид опыта: 0 - настройки по умолчанию, 1 - блокировка снята, 2 - блокировка
	 * назначена явно
	 */
	const int32_t mode = ((argc > 1) ? ::atoi(argv[1]) : 0);
	/**
	 * Журнал НЕ глушим
	 *
	 * @note Заглушенный журнал прячет и причину отказа, и отладочные сообщения самого
	 *       движка: за сессию 30.08.2026 это трижды оставляло опыт без объяснения
	 */
	awh::log::level(awh::log::level_t::ALL);
	// Объект сетевого движка
	// Выполняем заведение сетевого движка
	if(!awh::engine::io::initialize()){
		// Сообщаем, что движок завести не удалось
		::fprintf(stderr, "Сетевой движок завести не удалось\n");
		// Выходим с кодом ошибки
		return EXIT_FAILURE;
	}
	/**
	 * Замер учёта: дейтаграммный сервер, которому данных не придёт
	 *
	 * @note Вопрос один - держится ли ячейка учёта, занятая под поданный приём, если
	 *       завершения по нему не будет никогда
	 */
	if(mode == 3){
		// Заводим узел дейтаграммного сервера
		const awh::event::id_t srv = awh::engine::io::event(
			awh::event::node_t::SERVER, awh::event::family_t::IPV4,
			awh::event::type_t::DATAGRAM, awh::event::protocol_t::UDP
		);
		// Назначаем серверу адрес привязки
		static_cast <void> (awh::engine::address::set(srv, awh::event::address_t::IPV4, "127.0.0.1"));
		// Назначаем серверу порт привязки
		static_cast <void> (awh::engine::source::port::set(srv, static_cast <uint16_t> (20000 + (::getpid() % 30000))));
		// Сообщаем об итоге фиксации
		::fprintf(stderr, "Дейтаграммный сервер: фиксация %s\n", (awh::engine::io::commit(srv) ? "принята" : "ОТВЕРГНУТА"));
		// Выполняем запуск сервера
		static_cast <void> (awh::engine::io::launch(srv));
		// Выполняем обороты опроса, не подавая серверу ни одной датаграммы
		for(uint8_t i = 0; i < 6; i++)
			// Выполняем оборот опроса
			static_cast <void> (awh::engine::io::poll(100));
		// Уничтожаем узел сервера
		::fprintf(stderr, "Сносим узел сервера\n");
		static_cast <void> (awh::engine::io::destroy(srv));
		// Выполняем обороты опроса после сноса узла
		for(uint8_t i = 0; i < 4; i++)
			// Выполняем оборот опроса
			static_cast <void> (awh::engine::io::poll(100));
		// Уничтожаем все узлы движка
		static_cast <void> (awh::engine::io::deinitialize());
		// Выходим с успешным кодом
		return EXIT_SUCCESS;
	}
	// Заводим клиентский узел потоковой передачи
	const awh::event::id_t id = awh::engine::io::event(
		awh::event::node_t::CLIENT,
		awh::event::family_t::IPV4,
		awh::event::type_t::STREAM,
		awh::event::protocol_t::TCP
	);
	// Если узел завести не удалось
	if(id == 0){
		// Сообщаем, что узел завести не удалось
		::fprintf(stderr, "Узел завести не удалось\n");
		// Выходим с кодом ошибки
		return EXIT_FAILURE;
	}
	// Если блокировку у узла требуется снять
	if(mode == 1)
		// Снимаем блокировку ввода-вывода у узла
		static_cast <void> (awh::engine::options::set(id, awh::event::options::NO_IO_BLOCK, true));
	// Если блокировку у узла требуется назначить явно
	else if(mode == 2)
		// Назначаем узлу блокирующий ввод-вывод
		static_cast <void> (awh::engine::options::set(id, awh::event::options::NO_IO_BLOCK, false));
	/**
	 * Адрес заведомо недостижимый: он назначен документом RFC 5737 под примеры и
	 * в сети не маршрутизируется, оттого подключение к нему не завершится никогда
	 */
	static_cast <void> (awh::engine::target::set(id, "192.0.2.1"));
	// Назначаем порт удалённой стороны
	static_cast <void> (awh::engine::target::port::set(id, 80));
	// Итог фиксации настроек узла
	/**
	 * Подписываемся на отклик об ошибке события
	 *
	 * @note Без подписки договор проверяется наполовину: видно, что разбор дошёл до
	 *       вызова отклика, но не видно, что отклик доходит ДО ПОТРЕБИТЕЛЯ
	 */
	awh::engine::io::on(id, [](const awh::event::id_t id, const awh::event::error_t code, const std::string & text) noexcept -> void {
		// Сообщаем о полученном отклике потребителя
		::fprintf(stderr, "ПОТРЕБИТЕЛЬ ПОЛУЧИЛ ОТКЛИК: узел %u, код %u, причина: %s\n",
		 id, static_cast <uint32_t> (code), text.c_str());
	});
	const bool committed = awh::engine::io::commit(id);
	// Сообщаем об итоге фиксации
	::fprintf(stderr, "Фиксация: %s\n", (committed ? "принята" : "ОТВЕРГНУТА"));
	// Сообщаем о начале опыта
	::fprintf(stderr, "Узел заведён (%s), подключаемся\n", ((mode == 1) ? "блокировка снята" : ((mode == 2) ? "блокировка назначена явно" : "настройки по умолчанию")));
	// Сбрасываем поток ошибок: буфер теряет вывод при выходе из обработчика
	::fflush(stderr);
	// Взводим сторожевой срок на подключение и опрос
	::guard(5000);
	// Итог подключения узла
	const bool connected = awh::engine::io::connect(id);
	// Снимаем сторожевой срок на время печати
	::guard(0);
	// Сообщаем об итоге подключения
	::fprintf(stderr, "Подключение: %s\n", (connected ? "начато" : "ОТКАЗ"));
	// Сбрасываем поток ошибок
	::fflush(stderr);
	// Взводим сторожевой срок заново на обороты опроса
	::guard(5000);
	// Выполняем обороты опроса
	for(uint8_t i = 0; i < 8; i++)
		// Выполняем оборот опроса
		static_cast <void> (awh::engine::io::poll(100));
	// Снимаем сторожевой срок
	::guard(0);
	// Сообщаем, что управление вернулось
	::fprintf(stderr, "Управление вернулось: цикл не встал\n");
	// Уничтожаем все узлы движка
	static_cast <void> (awh::engine::io::deinitialize());
	// Выходим с успешным кодом
	return EXIT_SUCCESS;
}

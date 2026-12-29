/**
 * @file status.cpp
 * @date 2026-08-06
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
 * @brief Тесты разбора состояния завершения процесса кластера —
 *        проверка того, что переносимые вопросы к состоянию дают одинаковые ответы
 *        на разном представлении состояния у разных операционных систем
 *
 * @details Состояние завершения приходит в обработчик события "exit" в том виде, в
 *          каком его отдаёт система: у POSIX это упакованное состояние ожидания от
 *          waitpid, у MS Windows - значение GetExitCodeProcess. К общему виду они
 *          намеренно не приводятся, поскольку каждое несёт и признак того, как процесс
 *          кончился, и то, с чем именно. Общими сделаны не значения, а вопросы к ним -
 *          вот их тесты и закрепляют
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Подключаем заголовочный файлы проекта
 */
#include "../../main.hpp"
#include "../../../include/unit/cluster.hpp"

/**
 * Для операционных систем, отличных от MS Windows
 */
#if !defined(_WIN32) && !defined(_WIN64)
	/**
	 * Системные заголовочные файлы
	 */
	#include <csignal>
	#include <sys/wait.h>
#endif

/**
 * Используем пространство имён AWH
 */
using namespace awh;

/**
 * @brief Функция построения состояния обычного завершения процесса
 *
 * @param code код возврата процесса
 * @return     состояние завершения в виде, отдаваемом системой
 *
 */
static int32_t exitedStatus(const int32_t code) noexcept {
	/**
	 * Для операционной системы MS Windows
	 */
	#if defined(_WIN32) || defined(_WIN64)
		// Код завершения отдаётся системой как есть
		return code;
	/**
	 * Для всех остальных операционных систем
	 */
	#else
		// Код возврата занимает старший октет упакованного состояния
		return (code << 8);
	#endif
}

/**
 * @brief Функция построения состояния снятия процесса сигналом
 *
 * @param signal номер сигнала, снявшего процесс
 * @return       состояние завершения в виде, отдаваемом системой
 *
 * @note Соответствия сигналам у MS Windows нет: падения приходят туда значениями
 *       NTSTATUS. Подбор их и ведётся здесь по смыслу сигнала, а не по номеру
 *
 */
static int32_t signaledStatus(const int32_t signal) noexcept {
	/**
	 * Для операционной системы MS Windows
	 */
	#if defined(_WIN32) || defined(_WIN64)
		/**
		 * Подбираем ближайшее по смыслу значение NTSTATUS
		 */
		switch(signal){
			// Обращению по недопустимому адресу отвечает STATUS_ACCESS_VIOLATION
			case 11: return static_cast <int32_t> (0xC0000005u);
			// Прерыванию с клавиатуры отвечает STATUS_CONTROL_C_EXIT
			case 2:  return static_cast <int32_t> (0xC000013Au);
		}
		// Для прочих случаев берём общий признак неудачи
		return static_cast <int32_t> (0xC0000001u);
	/**
	 * Для всех остальных операционных систем
	 */
	#else
		// Номер сигнала занимает младшие разряды упакованного состояния
		return signal;
	#endif
}

/**
 * @brief Тест разбора обычного завершения процесса
 *
 */
TEST(ClusterStatusFixture, ExitedStatusTest){
	// Строим состояние обычного завершения с кодом возврата 42
	const int32_t status = ::exitedStatus(42);
	// Процесс завершился сам
	ASSERT_TRUE(unit::cluster_t::exited(status));
	// Код возврата извлекается неискажённым
	ASSERT_EQ(42, unit::cluster_t::exitcode(status));
	// Сигналом процесс снят не был
	ASSERT_FALSE(unit::cluster_t::signaled(status));
	// Номера сигнала у обычного завершения нет
	ASSERT_EQ(0, unit::cluster_t::termsig(status));
	// Завершение ненормальным не является
	ASSERT_FALSE(unit::cluster_t::crashed(status));
	// Ручной остановкой завершение не является
	ASSERT_FALSE(unit::cluster_t::manual(status));
}

/**
 * @brief Тест разбора нулевого кода возврата
 *
 */
TEST(ClusterStatusFixture, ExitedZeroStatusTest){
	// Строим состояние обычного завершения с нулевым кодом возврата
	const int32_t status = ::exitedStatus(0);
	// Процесс завершился сам
	ASSERT_TRUE(unit::cluster_t::exited(status));
	// Код возврата извлекается неискажённым
	ASSERT_EQ(0, unit::cluster_t::exitcode(status));
	// Завершение ненормальным не является
	ASSERT_FALSE(unit::cluster_t::crashed(status));
}

/**
 * @brief Тест разбора падения процесса
 *
 */
TEST(ClusterStatusFixture, CrashedStatusTest){
	// Строим состояние падения с обращением по недопустимому адресу
	const int32_t status = ::signaledStatus(11);
	// Завершение признаётся ненормальным на всех системах
	ASSERT_TRUE(unit::cluster_t::crashed(status));
	// Сам процесс не завершался
	ASSERT_FALSE(unit::cluster_t::exited(status));
	// Кодом возврата у падения считается признак неудачи
	ASSERT_EQ(EXIT_FAILURE, unit::cluster_t::exitcode(status));
	// Ручной остановкой падение не является
	ASSERT_FALSE(unit::cluster_t::manual(status));
	/**
	 * Для операционных систем, отличных от MS Windows
	 */
	#if !defined(_WIN32) && !defined(_WIN64)
		// Процесс снят сигналом
		ASSERT_TRUE(unit::cluster_t::signaled(status));
		// Номер снявшего сигнала извлекается неискажённым
		ASSERT_EQ(SIGSEGV, unit::cluster_t::termsig(status));
	/**
	 * Если операционной системой является MS Windows
	 */
	#else
		// Сигналов у MS Windows нет вовсе
		ASSERT_FALSE(unit::cluster_t::signaled(status));
		// Номера сигнала у MS Windows нет вовсе
		ASSERT_EQ(0, unit::cluster_t::termsig(status));
	#endif
}

/**
 * @brief Тест разбора ручной остановки процесса
 *
 */
TEST(ClusterStatusFixture, ManualStatusTest){
	// Строим состояние прерывания с клавиатуры
	const int32_t status = ::signaledStatus(2);
	// Остановка признаётся ручной на всех системах
	ASSERT_TRUE(unit::cluster_t::manual(status));
	/**
	 * Падением ручная остановка не считается: процесс сняли намеренно, и отличать
	 * такое от падения обязаны обе системы, хотя помечено оно у MS Windows тем же
	 * признаком важности, что и падение
	 */
	ASSERT_FALSE(unit::cluster_t::crashed(status));
	// Сам процесс не завершался
	ASSERT_FALSE(unit::cluster_t::exited(status));
}

/**
 * @brief Тест разбора остановки воркера мастером
 *
 * @details Состояние это кластер выставляет сам, когда мастер останавливает воркера
 *          закрытием своего конца канала. Ни падением, ни ручной остановкой, ни
 *          обычным завершением оно не является - и одинаково не является на всех
 *          системах, хотя значение у каждой своё
 *
 */
TEST(ClusterStatusFixture, StoppedByMasterStatusTest){
	/**
	 * Для операционной системы MS Windows
	 */
	#if defined(_WIN32) || defined(_WIN64)
		// Состояние остановки воркера мастером у MS Windows
		const int32_t status = static_cast <int32_t> (0xE0000001u);
	/**
	 * Для всех остальных операционных систем
	 */
	#else
		// Состояние остановки воркера мастером у POSIX
		const int32_t status = SIGSTOP;
	#endif
	// Падением остановка не является
	ASSERT_FALSE(unit::cluster_t::crashed(status));
	// Ручной остановкой она тоже не является
	ASSERT_FALSE(unit::cluster_t::manual(status));
	// Сам процесс не завершался
	ASSERT_FALSE(unit::cluster_t::exited(status));
	// Кодом возврата считается признак неудачи
	ASSERT_EQ(EXIT_FAILURE, unit::cluster_t::exitcode(status));
}

/**
 * @brief Тест локальных делегатов кластера без запущенного кластера
 *
 * @details Кластер без воркеров и без служебного канала обязан отказывать
 *          предсказуемо: отправка, вещание, пересылка и передача дают нуль,
 *          связь и приказ завершения отклоняются, а локальные настройки
 *          (имя, число процессов, тип сообщения, возрождение и его пределы)
 *          обязаны храниться и читаться обратно без запуска кластера
 *
 */
TEST(ClusterStatusFixture, LocalDelegatesRefuseWithoutWorkers){
	// Создаём юнит кластера мастера без запущенного кластера
	awh::unit::cluster_t cluster;
	// Проверяем признак мастера у сконструированного кластера
	ASSERT_TRUE(cluster.master());
	// Проверяем признак не-работника у мастера на POSIX
	ASSERT_FALSE(cluster.worker());
	// Проверяем нулевой канал неизвестного процесса
	ASSERT_EQ(cluster.channel(424242), 0);
	// Проверяем пустоту списка воркеров без запуска
	ASSERT_TRUE(cluster.workers().empty());
	// Проверяем пустоту списка известных узлов без запуска
	ASSERT_TRUE(cluster.nodes().empty());
	// Проверяем нулевую отправку родителю от мастера
	ASSERT_EQ(cluster.send("data", 4), 0U);
	// Проверяем нулевую отправку неизвестному дочернему процессу
	ASSERT_EQ(cluster.send(static_cast <pid_t> (424242), "data", 4), 0U);
	// Проверяем нулевое вещание без воркеров
	ASSERT_EQ(cluster.broadcast("data", 4), 0U);
	// Проверяем отказ прямой связи от мастера
	ASSERT_FALSE(cluster.link(424242));
	// Проверяем отказ разрыва связи от мастера
	ASSERT_FALSE(cluster.unlink(424242));
	// Проверяем отказ приказа завершения неизвестному узлу
	ASSERT_FALSE(cluster.shutdown(424242));
	// Проверяем нулевую пересылку через мастера от мастера
	ASSERT_EQ(cluster.relay(424242, "data", 4), 0U);
	// Проверяем нулевую передачу по прямой связи без связи
	ASSERT_EQ(cluster.transmit(424242, "data", 4), 0U);
	// Проверяем нулевой размер буфера неизвестного процесса
	ASSERT_EQ(cluster.getBufferSize(424242, awh::event::action_t::READ), 0U);
	// Проверяем отказ установки размера буфера неизвестному процессу
	ASSERT_FALSE(cluster.setBufferSize(424242, awh::event::action_t::READ, 4096));
	// Устанавливаем имя кластера
	cluster.name("unit-cluster");
	// Устанавливаем максимальное число процессов
	cluster.count(3);
	// Проверяем установленное число процессов чтением обратно
	ASSERT_EQ(cluster.count(), 3);
	// Устанавливаем тип протокола сообщений между воркерами
	cluster.setTypeEventMessage(awh::event::type_t::STREAM);
	// Проверяем установленный тип чтением обратно
	ASSERT_EQ(cluster.getTypeEventMessage(), awh::event::type_t::STREAM);
	// Устанавливаем флаг автоматического возрождения
	cluster.rebirth(true);
	// Устанавливаем пределы защиты от цикла перезапусков
	cluster.rebirthLimit(2, 1000);
	// Проверяем положительный предельный размер пересылки
	ASSERT_GT(cluster.maximumRelay(), static_cast <size_t> (0));
	// Очищаем кластер без воркеров: обязана быть безопасной операция
	cluster.clear(awh::unit::cluster_t::shutdown_t::FORCEFUL);
	// Проверяем пустоту списка воркеров после очистки
	ASSERT_TRUE(cluster.workers().empty());
}

/**
 * @brief Тест пустых и граничных делегатов кластера без запущенного кластера
 *
 * @details Отправки с нулевыми и пустыми буферами, вещание в пустой буфер и
 *          пересылка себе обязаны отказывать нулём, очистка обоими режимами
 *          обязана оставаться безопасной, а настройки имени и числа процессов
 *          обязаны читаться обратно после установки
 *
 */
TEST(ClusterStatusFixture, LocalDelegatesBoundariesWithoutWorkers){
	// Создаём юнит кластера мастера без запущенного кластера
	awh::unit::cluster_t cluster;
	// Проверяем нулевую отправку родителю с пустым буфером
	ASSERT_EQ(cluster.send("", 0), 0U);
	// Проверяем нулевую отправку с нулевым буфером и ненулевым размером
	ASSERT_EQ(cluster.send(nullptr, 4), 0U);
	// Проверяем нулевое вещание с пустым буфером
	ASSERT_EQ(cluster.broadcast("", 0), 0U);
	// Проверяем нулевую пересылку самому себе от мастера
	ASSERT_EQ(cluster.relay(static_cast <pid_t> (0), "data", 4), 0U);
	// Проверяем нулевую передачу по прямой связи с пустым буфером
	ASSERT_EQ(cluster.transmit(424242, "", 0), 0U);
	// Проверяем отказ связи с нулевым процессом
	ASSERT_FALSE(cluster.link(0));
	// Проверяем отказ разрыва связи с нулевым процессом
	ASSERT_FALSE(cluster.unlink(0));
	// Проверяем нулевой канал нулевого процесса
	ASSERT_EQ(cluster.channel(0), 0);
	// Проверяем нулевой размер буфера нулевого процесса
	ASSERT_EQ(cluster.getBufferSize(0, awh::event::action_t::WRITE), 0U);
	// Проверяем отказ установки размера буфера нулевому процессу
	ASSERT_FALSE(cluster.setBufferSize(0, awh::event::action_t::WRITE, 4096));
	// Устанавливаем имя кластера граничной проверки
	cluster.name("boundary-cluster");
	// Устанавливаем нулевое максимальное число процессов
	cluster.count(0);
	// Проверяем установленное нулевое число процессов чтением обратно
	ASSERT_EQ(cluster.count(), 0);
	// Очищаем кластер мягким режимом без воркеров
	cluster.clear(awh::unit::cluster_t::shutdown_t::GRACEFUL);
	// Проверяем пустоту списка известных узлов после мягкой очистки
	ASSERT_TRUE(cluster.nodes().empty());
}

/**
 * @brief Тест размещения и снятия процессов кластера без запущенного кластера
 *
 * @details Мастер без работы цикла событий обязан принимать emplace и erase
 *          как безопасные no-op: список воркеров обязан остаться пустым
 *
 */
TEST(ClusterStatusFixture, EmplaceEraseWithoutWorkers){
	// Создаём юнит кластера мастера без запущенного кластера
	awh::unit::cluster_t cluster;
	// Размещение дочернего процесса без работы цикла обязано быть безопасным
	cluster.emplace();
	// Проверяем пустоту списка воркеров после размещения без цикла
	ASSERT_TRUE(cluster.workers().empty());
	// Снятие неизвестного процесса мягким режимом обязано быть безопасным
	cluster.erase(424242, awh::unit::cluster_t::shutdown_t::GRACEFUL);
	// Проверяем пустоту списка воркеров после снятия неизвестного
	ASSERT_TRUE(cluster.workers().empty());
	// Снятие неизвестного процесса жёстким режимом обязано быть безопасным
	cluster.erase(424242, awh::unit::cluster_t::shutdown_t::FORCEFUL);
	// Проверяем пустоту списка известных узлов после снятий
	ASSERT_TRUE(cluster.nodes().empty());
	// Повторное размещение без цикла обязано остаться безопасным
	cluster.emplace();
	// Проверяем пустоту списка воркеров после повторного размещения
	ASSERT_TRUE(cluster.workers().empty());
}

/**
 * @brief Тест пустого имени кластера без запущенного кластера
 *
 * @details Установка и сброс пустого имени обязаны оставаться безопасными,
 *          а делегаты по неизвестным процессам обязаны отказывать как прежде
 *
 */
TEST(ClusterStatusFixture, EmptyClusterNameAndUnknownWorker){
	// Создаём юнит кластера мастера без запущенного кластера
	awh::unit::cluster_t cluster;
	// Устанавливаем пустое имя кластера: обязано быть безопасным
	cluster.name("");
	// Устанавливаем настоящее имя кластера следом
	cluster.name("named-cluster");
	// Снова устанавливаем пустое имя кластера: обязано быть безопасным
	cluster.name("");
	// Проверяем нулевой канал неизвестного процесса после пустых имён
	ASSERT_EQ(cluster.channel(424242), 0);
	// Проверяем отказ связи неизвестного процесса после пустых имён
	ASSERT_FALSE(cluster.link(424242));
	// Проверяем пустоту списка воркеров после пустых имён
	ASSERT_TRUE(cluster.workers().empty());
}

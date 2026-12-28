/**
 * @file static.cpp
 * @date 2025-12-13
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
 * @brief Статические тесты модуля работы с операционной системой — проверка определения
 *        семейства и архитектуры, а также корректности разрешения имён пользователей и групп
 *
 * @copyright Copyright © 2025
 *
 */

/**
 * Подключаем заголовочный файлы проекта
 */
#include "os.hpp"

/**
 * @brief Проверка определения названия операционной системы
 *
 */
TEST_F(OSFixture, OSTest){
	/**
	 * Определяем семейство операционной системы
	 */
	switch(static_cast <uint8_t> (awh::os::family())){
		// Если операционная система принадлежит к семейству Unix
		case static_cast <uint8_t> (awh::os::family_t::UNIX):
			// Записываем в лог информацию о текущей операционной системе
			std::cout << "OS: Unix" << std::endl;
		break;
		// Если операционная система принадлежит к семейству Linux
		case static_cast <uint8_t> (awh::os::family_t::LINUX):
			// Записываем в лог информацию о текущей операционной системе
			std::cout << "OS: Linux" << std::endl;
		break;
		// Если операционная система принадлежит к семейству Windows x32
		case static_cast <uint8_t> (awh::os::family_t::WIND32):
			// Записываем в лог информацию о текущей операционной системе
			std::cout << "OS: Windows x32" << std::endl;
		break;
		// Если операционная система принадлежит к семейству Windows x64
		case static_cast <uint8_t> (awh::os::family_t::WIND64):
			// Записываем в лог информацию о текущей операционной системе
			std::cout << "OS: Windows x64" << std::endl;
		break;
		// Если операционная система принадлежит к семейству macOS
		case static_cast <uint8_t> (awh::os::family_t::MACOSX):
			// Записываем в лог информацию о текущей операционной системе
			std::cout << "OS: macOS" << std::endl;
		break;
		// Если операционная система принадлежит к семейству NetBSD
		case static_cast <uint8_t> (awh::os::family_t::NETBSD):
			// Записываем в лог информацию о текущей операционной системе
			std::cout << "OS: NetBSD" << std::endl;
		break;
		// Если операционная система принадлежит к семейству OpenBSD
		case static_cast <uint8_t> (awh::os::family_t::OPENBSD):
			// Записываем в лог информацию о текущей операционной системе
			std::cout << "OS: OpenBSD" << std::endl;
		break;
		// Если операционная система принадлежит к семейству FreeBSD
		case static_cast <uint8_t> (awh::os::family_t::FREEBSD):
			// Записываем в лог информацию о текущей операционной системе
			std::cout << "OS: FreeBSD" << std::endl;
		break;
		// Если операционная система принадлежит к семейству Solaris
		case static_cast <uint8_t> (awh::os::family_t::SOLARIS):
			// Записываем в лог информацию о текущей операционной системе
			std::cout << "OS: Solaris" << std::endl;
		break;
		// Если операционная система принадлежит к семейству Illumos
		case static_cast <uint8_t> (awh::os::family_t::ILLUMOS):
			// Записываем в лог информацию о текущей операционной системе
			std::cout << "OS: Illumos" << std::endl;
		break;
	}
}

/**
 * @brief Проверка определения архитектуры процессора
 *
 */
TEST_F(OSFixture, ArchitectureOSTest){
	/**
	 * Определяем архитектуру процессора
	 */
	switch(static_cast <uint8_t> (awh::os::architecture())){
		// Если архитектура процессора принадлежит к i386
		case static_cast <uint8_t> (awh::os::cpu_t::X86):
			// Записываем в лог информацию о текущем прцоессоре
			std::cout << "CPU: x86" << std::endl;
		break;
		// Если архитектура процессора принадлежит к ARM32
		case static_cast <uint8_t> (awh::os::cpu_t::ARM):
			// Записываем в лог информацию о текущем прцоессоре
			std::cout << "CPU: ARM" << std::endl;
		break;
		// Если архитектура процессора принадлежит к PowerPC
		case static_cast <uint8_t> (awh::os::cpu_t::PPC):
			// Записываем в лог информацию о текущем прцоессоре
			std::cout << "CPU: PowerPC" << std::endl;
		break;
		// Если архитектура процессора принадлежит к MIPS
		case static_cast <uint8_t> (awh::os::cpu_t::MIPS):
			// Записываем в лог информацию о текущем прцоессоре
			std::cout << "CPU: MIPS" << std::endl;
		break;
		// Если архитектура процессора принадлежит к ARM64
		case static_cast <uint8_t> (awh::os::cpu_t::ARM64):
			// Записываем в лог информацию о текущем прцоессоре
			std::cout << "CPU: ARM64" << std::endl;
		break;
		// Если архитектура процессора принадлежит к x86_64
		case static_cast <uint8_t> (awh::os::cpu_t::AMD64):
			// Записываем в лог информацию о текущем прцоессоре
			std::cout << "CPU: x86_64" << std::endl;
		break;
		// Если архитектура процессора принадлежит к Эльбрус
		case static_cast <uint8_t> (awh::os::cpu_t::E2K):
			// Записываем в лог информацию о текущем прцоессоре
			std::cout << "CPU: E2K" << std::endl;
		break;
		// Если архитектура процессора не определена
		case static_cast <uint8_t> (awh::os::cpu_t::UNKNOWN):
			// Записываем в лог информацию о текущем прцоессоре
			std::cout << "CPU: Unknown" << std::endl;
		break;
	}
}

/**
 * Для операционных систем семейства Unix
 */
#if !defined(_WIN32) && !defined(_WIN64)
	/**
	 * Системные заголовочные файлы
	 */
	#include <grp.h>
	#include <pwd.h>

	/**
	 * @brief Нуль - законный идентификатор, отказ - (uid_t) -1
	 *
	 * @details Прежде отказ разрешения имени тоже был нулём, и отличить его от root
	 *          (и от группы с идентификатором 0: wheel в BSD и macOS, root в Linux) было
	 *          нельзя: chown к root молча не выполнялся, а к несуществующему пользователю
	 *          отказывал без сообщения о причине
	 *
	 */
	TEST_F(OSFixture, IdentifierNotFoundTest){
		// Название группы с идентификатором 0
		const struct group * zero = ::getgrgid(0);
		// Группа с идентификатором 0 обязана быть
		ASSERT_TRUE(zero != nullptr);
		// Идентификатор root - нуль
		ASSERT_EQ(awh::os::uid("root"), static_cast <uid_t> (0));
		// Идентификатор группы 0 - нуль
		ASSERT_EQ(awh::os::group(zero->gr_name), static_cast <gid_t> (0));
		// Несуществующий пользователь - отказ
		ASSERT_EQ(awh::os::uid("no-such-user-zz"), static_cast <uid_t> (-1));
		// Группа несуществующего пользователя - отказ
		ASSERT_EQ(awh::os::gid("no-such-user-zz"), static_cast <gid_t> (-1));
		// Несуществующая группа - отказ
		ASSERT_EQ(awh::os::group("no-such-group-zz"), static_cast <gid_t> (-1));
		// Идентификатор текущего пользователя обязан совпасть с POSIX
		ASSERT_EQ(awh::os::user(), static_cast <uid_t> (::geteuid()));
		// Основная группа текущего пользователя обязана совпасть с POSIX
		ASSERT_EQ(awh::os::group(), static_cast <gid_t> (::getegid()));
		// Имя пользователя по идентификатору обязано совпасть с POSIX
		ASSERT_EQ(awh::os::user(static_cast <uid_t> (::geteuid())), std::string(::getpwuid(::geteuid())->pw_name));
		// Имя группы по идентификатору обязано совпасть с POSIX
		ASSERT_EQ(awh::os::group(static_cast <gid_t> (::getegid())), std::string(::getgrgid(::getegid())->gr_name));
		// Идентификатор пользователя по имени обязан дать круг обратно
		ASSERT_EQ(awh::os::uid(awh::os::user(static_cast <uid_t> (::geteuid()))), static_cast <uid_t> (::geteuid()));
		// Идентификатор группы по её имени обязан дать круг обратно
		ASSERT_EQ(awh::os::group(awh::os::group(static_cast <gid_t> (::getegid()))), static_cast <gid_t> (::getegid()));
		// Основная группа пользователя по его имени обязана совпасть с POSIX
		ASSERT_EQ(awh::os::gid(awh::os::user(static_cast <uid_t> (::geteuid()))), static_cast <gid_t> (::getpwuid(::geteuid())->pw_gid));
		// Системный список групп текущего пользователя: на части машин он пуст,
		// и библиотека обязана повторять систему, а не собственное предположение
		std::vector <gid_t> systemGroups;
		{
			// Количество групп пользователя по системе
			int32_t count = 0;
			// Первый вызов: определяем количество групп по системе
			::getgrouplist(::getpwuid(::geteuid())->pw_name, ::getpwuid(::geteuid())->pw_gid, nullptr, &count);
			// Если количество групп получено
			if(count > 0){
				// Выделяем список под системное количество
				systemGroups.resize(static_cast <size_t> (count));
				/**
				 * Если операционная система macOS (прототип getgrouplist принимает int32_t)
				 */
				#if defined(__APPLE__) || defined(__MACH__)
					// Второй вызов: заполняем список по системе
					::getgrouplist(::getpwuid(::geteuid())->pw_name, ::getpwuid(::geteuid())->pw_gid, reinterpret_cast <int32_t *> (systemGroups.data()), &count);
				/**
				 * Если операционная система не macOS (прототип getgrouplist принимает gid_t)
				 */
				#else
					// Второй вызов: заполняем список по системе
					::getgrouplist(::getpwuid(::geteuid())->pw_name, ::getpwuid(::geteuid())->pw_gid, systemGroups.data(), &count);
				#endif
			}
		}
		// Список групп библиотеки обязан совпасть с системным списком
		ASSERT_EQ(awh::os::groups(), systemGroups);
		// Список групп по имени текущего пользователя обязан совпасть со списком без имени
		ASSERT_EQ(awh::os::groups(awh::os::user(static_cast <uid_t> (::geteuid()))), awh::os::groups());
		// Имя несуществующего идентификатора пользователя обязано быть пустым
		ASSERT_TRUE(awh::os::user(static_cast <uid_t> (42424242)).empty());
		// Имя несуществующего идентификатора группы обязано быть пустым
		ASSERT_TRUE(awh::os::group(static_cast <gid_t> (42424242)).empty());
	}
#endif

/**
 * @brief Проверка сведений о памяти текущего процесса
 *
 * @details Текущее и максимальное потребление обязаны быть ненулевыми,
 *          максимальное - не меньше текущего; резервирование и
 *          блокировка возврата памяти обязаны быть обратимыми
 *
 */
TEST_F(OSFixture, MemoryConsumptionTest){
	// Текущий расход памяти процесса обязан быть ненулевым
	ASSERT_GT(awh::os::rss(awh::os::rss_t::CURRENT), static_cast <size_t> (0));
	// Максимальный расход памяти обязан быть не меньше текущего
	ASSERT_GE(awh::os::rss(awh::os::rss_t::MAXIMUM), awh::os::rss(awh::os::rss_t::CURRENT));
	// Резервирование небольшого объёма памяти обязано пройти
	ASSERT_TRUE(awh::os::warmup(1024 * 1024));
	// После резервирования текущий расход обязан остаться ненулевым
	ASSERT_GT(awh::os::rss(awh::os::rss_t::CURRENT), static_cast <size_t> (0));
	// Очистка свободной памяти обязана выполняться без аварии
	awh::os::releaseFreeMemory();
	// Вывод статистики памяти обязан выполняться без аварии
	awh::os::printStatsMemory();
	/**
	 * Для операционной системы не являющейся MS Windows
	 */
	#if !defined(_WIN32) && !defined(_WIN64)
		// Блокировка возврата памяти обязана приниматься
		ASSERT_TRUE(awh::os::disableReturnMemory(true));
		// Снятие блокировки возврата памяти обязано приниматься
		ASSERT_TRUE(awh::os::disableReturnMemory(false));
	#endif
}

/**
 * @brief Проверка признака суперпользователя
 *
 * @details Признак обязан совпасть с прямым признаком эффективного
 *          идентификатора нуля на Unix и быть ложным для обычного
 *          пользователя
 *
 */
TEST_F(OSFixture, AdminFlagTest){
	/**
	 * Для операционной системы не являющейся MS Windows
	 */
	#if !defined(_WIN32) && !defined(_WIN64)
		// Признак администратора обязан совпасть с эффективностью нуля
		ASSERT_EQ(awh::os::isAdmin(), (::geteuid() == 0));
		// Обычный тестовый пользователь администратором быть не обязан
		if(::geteuid() != 0)
			// Признак обычного пользователя обязан быть ложным
			ASSERT_FALSE(awh::os::isAdmin());
	/**
	 * Для операционной системы MS Windows
	 */
	#else
		// На Windows признак доступен, но без привилегий он ложный
		ASSERT_FALSE(awh::os::isAdmin());
	#endif
}

TEST_F(OSFixture, ExecCapturesOutputTest){
	/**
	 * Для операционной системы не являющейся MS Windows
	 */
	#if !defined(_WIN32) && !defined(_WIN64)
		// Одна строка вывода обязана вернуться как есть
		ASSERT_EQ(awh::os::exec("printf 'exec-probe-line'"), "exec-probe-line");
		// Многострочный вывод обязан вернуться целиком
		ASSERT_EQ(awh::os::exec("printf 'one\\ntwo\\n'"), "one\ntwo\n");
		// Одна строка при отключённом многострочном режиме обязана вернуться первой
		ASSERT_EQ(awh::os::exec("printf 'one\\ntwo\\n'", false), "one\n");
		// Пустая команда обязана вернуть пустой результат без аварии
		ASSERT_TRUE(awh::os::exec("").empty());
		// Неуспешная команда без вывода обязана вернуть пустой результат
		ASSERT_TRUE(awh::os::exec("exit 3").empty());
	/**
	 * Для операционной системы MS Windows
	 */
	#else
		// Команда Windows обязана выполняться тем же контрактом
		ASSERT_EQ(awh::os::exec("cmd /c echo exec-probe-line"), "exec-probe-line\r\n");
	#endif
}

TEST_F(OSFixture, ChownAndGroupsOwnIdentityTest){
	/**
	 * Для операционной системы не являющейся MS Windows
	 */
	#if !defined(_WIN32) && !defined(_WIN64)
		// Смена владельца на себя обязана пройти
		ASSERT_TRUE(awh::os::chown(static_cast <uid_t> (::geteuid())));
		// Смена владельца и группы на себя обязана пройти
		ASSERT_TRUE(awh::os::chown(static_cast <uid_t> (::geteuid()), static_cast <gid_t> (::getegid())));
		// Смена владельца по несуществующему имени обязана отказать
		ASSERT_FALSE(awh::os::chown("no-such-user-zz", "wheel"));
		// Смена владельца по пустому имени обязана отказать
		ASSERT_FALSE(awh::os::chown("", ""));
		// Список групп собственного пользователя обязан повторить системный список
		const std::vector <gid_t> own = awh::os::groups();
		// Системное число групп текущего пользователя
		int32_t systemCount = 0;
		// Первый вызов системы: определяем количество групп по системе
		::getgrouplist(::getpwuid(::geteuid())->pw_name, ::getpwuid(::geteuid())->pw_gid, nullptr, &systemCount);
		// Проверяем совпадение количества групп библиотеки с системным
		ASSERT_EQ(own.size(), static_cast <size_t> (systemCount > 0 ? systemCount : 0));
		// Список групп несуществующего пользователя обязан быть пуст
		ASSERT_TRUE(awh::os::groups("no-such-user-zz").empty());
	/**
	 * Для операционной системы MS Windows
	 */
	#else
		// Windows ветка на этой платформе не исполняется
		GTEST_SKIP() << "POSIX identity calls are unavailable on Windows";
	#endif
}

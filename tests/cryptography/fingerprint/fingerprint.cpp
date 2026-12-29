/**
 * @file fingerprint.cpp
 * @date 2026-12-16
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
 * @brief Тесты отпечатков приветствия клиента: печать, отпечатки, переносимый снимок
 *        профиля и склада, добавление и изъятие профилей, отказы пустых и порченых данных
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартные заголовочные файлы
 */
#include <vector>
#include <string>
#include <cstdint>

/**
 * Подключаем заголовочные файлы проекта
 */
#include "../../main.hpp"
#include "../../../include/cryptography/fingerprint.hpp"
#include "../../../src/cryptography/internal/fingerprint.hpp"

/**
 * Подписываемся на стандартное пространство имён
 */
using namespace std;
/**
 * Подписываемся на пространство имён проекта
 */
using namespace awh;

/**
 * @brief Внутренние вспомогательные средства проверок отпечатков
 *
 */
namespace {
	/**
	 * @brief Функция составления профиля отпечатка приветствия для проверок
	 *
	 * @param profile накопитель, в который помещается профиль отпечатка приветствия клиента A-NTS
	 * @return        признак того, что профиль составлен
	 *
	 */
	static bool __awh_sample__(nts::fingerprint::profile_t & profile) noexcept {
		// Издание слоя записей
		profile.record = 0x0303;
		// Издание приветствия клиента
		profile.version = 0x0303;
		// Наборы шифрования в порядке провода
		profile.suites = {
			nts::protect::suite_t::AES_128_GCM_SHA256,
			nts::protect::suite_t::ECDHE_RSA_AES_128_GCM_SHA256
		};
		// Способы сжатия в порядке провода
		profile.methods = {0x00};
		// Расширение поддерживаемых изданий протокола
		nts::fingerprint::extension_t versions;
		// Вид расширения поддерживаемых изданий
		versions.type = static_cast <uint16_t> (nts::extension::type_t::VERSIONS);
		// Издания протокола в порядке провода
		versions.versions = {0x0304, 0x0303};
		// Составляем сырое тело расширения изданий
		if(nts::extension::versions(versions.versions, versions.data) != nts::extension::error_t::NONE)
			// Выводим отказ составления профиля
			return false;
		// Дописываем расширение изданий
		profile.extensions.push_back(::move(versions));
		// Расширение групп обмена ключами
		nts::fingerprint::extension_t groups;
		// Вид расширения групп обмена ключами
		groups.type = static_cast <uint16_t> (nts::extension::type_t::GROUPS);
		// Группы обмена ключами в порядке провода
		groups.groups = {nts::extension::group_t::X25519};
		// Составляем сырое тело расширения групп
		if(nts::extension::groups(groups.groups, groups.data) != nts::extension::error_t::NONE)
			// Выводим отказ составления профиля
			return false;
		// Дописываем расширение групп
		profile.extensions.push_back(::move(groups));
		// Расширение схем подписи
		nts::fingerprint::extension_t schemes;
		// Вид расширения схем подписи
		schemes.type = static_cast <uint16_t> (nts::extension::type_t::SCHEMES);
		// Схемы подписи в порядке провода
		schemes.schemes = {
			nts::extension::scheme_t::ECDSA_SECP256R1_SHA256,
			nts::extension::scheme_t::RSA_PSS_RSAE_SHA256
		};
		// Составляем сырое тело расширения схем
		if(nts::extension::schemes(schemes.schemes, schemes.data) != nts::extension::error_t::NONE)
			// Выводим отказ составления профиля
			return false;
		// Дописываем расширение схем
		profile.extensions.push_back(::move(schemes));
		/**
		 * Заполняем случайное значение приветствия
		 */
		for(size_t i = 0; i < sizeof(profile.random); i++)
			// Байт случайного значения
			profile.random[i] = static_cast <uint8_t> (i + 1);
		// Выводим положительный результат составления профиля
		return true;
	}
	/**
	 * @brief Функция заведения заимствованного профиля отпечатка для проверок
	 *
	 * @param source заимствуемый профиль отпечатка A-NTS
	 * @return       профиль отпечатка приветствия клиента
	 *
	 */
	static awh::fingerprint::profile_t __awh_borrowed__(nts::fingerprint::profile_t & source) noexcept {
		// Профиль отпечатка приветствия клиента
		awh::fingerprint::profile_t result;
		// Заимствуем профиль A-NTS для проверки
		awh::fingerprint::Access::borrow(result, &source);
		// Выводим профиль
		return result;
	}
};
/**
 * @brief Тест отказа операций над пустым профилем отпечатка
 *
 */
TEST(FingerprintTest, EmptyProfileIsRefused){
	// Пустой профиль отпечатка приветствия клиента
	awh::fingerprint::profile_t profile;
	// Печать профиля отпечатка
	string text = "printed";
	// Печать пустого профиля обязана ответить отказом
	EXPECT_FALSE(awh::fingerprint::print(profile, text));
	// Текст печати не обязан меняться
	EXPECT_EQ(text, "printed");
	// Снимок пустого профиля
	vector <uint8_t> data;
	// Снимок пустого профиля обязана ответить отказом
	EXPECT_FALSE(awh::fingerprint::snapshot(profile, data));
	// Снимок пустого профиля обязан остаться пустым
	EXPECT_TRUE(data.empty());
	// Отпечатки пустого профиля
	awh::fingerprint::imprint_t prints;
	// Вычисление отпечатков пустого профиля обязано ответить отказом
	EXPECT_FALSE(awh::fingerprint::imprint(profile, prints));
	// Склад отпечатков
	awh::fingerprint::Store store;
	// Добавление пустого профиля в склад обязано ответить нулём
	EXPECT_EQ(store.add(profile), static_cast <uint8_t> (0));
	// Склад после отказа обязан остаться пустым
	EXPECT_EQ(store.count(), static_cast <size_t> (0));
}
/**
 * @brief Тест печати профиля отпечатка
 *
 */
TEST(FingerprintTest, PrintMatchesLibrary){
	// Профиль отпечатка приветствия клиента
	nts::fingerprint::profile_t source;
	// Профиль отпечатка приветствия клиента обязан составиться
	ASSERT_TRUE(::__awh_sample__(source));
	// Заимствованный профиль отпечатка приветствия клиента
	const awh::fingerprint::profile_t profile = ::__awh_borrowed__(source);
	// Печать профиля AWH
	string text = "";
	// Печать обязана удаться
	ASSERT_TRUE(awh::fingerprint::print(profile, text));
	// Печать профиля A-NTS
	string origin = "";
	// Печать A-NTS обязана удаться
	ASSERT_EQ(nts::fingerprint::print(source, origin), nts::fingerprint::error_t::NONE);
	// Печать AWH обязана совпасть с печатью A-NTS
	EXPECT_EQ(text, origin);
	// Печать непустого профиля обязана быть непустой
	EXPECT_FALSE(text.empty());
}
/**
 * @brief Тест отпечатков профиля приветствия клиента
 *
 */
TEST(FingerprintTest, ImprintMatchesLibrary){
	// Профиль отпечатка приветствия клиента
	nts::fingerprint::profile_t source;
	// Профиль отпечатка приветствия клиента обязан составиться
	ASSERT_TRUE(::__awh_sample__(source));
	// Заимствованный профиль отпечатка приветствия клиента
	const awh::fingerprint::profile_t profile = ::__awh_borrowed__(source);
	// Отпечатки профиля AWH
	awh::fingerprint::imprint_t prints;
	// Вычисление отпечатков обязано удаться
	ASSERT_TRUE(awh::fingerprint::imprint(profile, prints));
	// Отпечатки профиля A-NTS
	nts::fingerprint::imprint_t origin;
	// Вычисление отпечатков A-NTS обязано удаться
	ASSERT_EQ(nts::fingerprint::imprint(source, origin), nts::fingerprint::error_t::NONE);
	// Строка JA3 обязана совпасть с отпечатком A-NTS
	EXPECT_EQ(prints.ja3, origin.ja3);
	// Хеш JA3 обязан совпасть с отпечатком A-NTS
	EXPECT_EQ(prints.ja3hash, origin.ja3hash);
	// Отпечаток JA4 обязан совпасть с отпечатком A-NTS
	EXPECT_EQ(prints.ja4, origin.ja4);
	// Отпечаток JA4_r обязан совпасть с отпечатком A-NTS
	EXPECT_EQ(prints.ja4r, origin.ja4r);
	// Отпечаток JA4_o обязан совпасть с отпечатком A-NTS
	EXPECT_EQ(prints.ja4o, origin.ja4o);
	// Строка PeetPrint обязана совпасть с отпечатком A-NTS
	EXPECT_EQ(prints.peetprint, origin.peetprint);
	// Хеш PeetPrint обязан совпасть с отпечатком A-NTS
	EXPECT_EQ(prints.peethash, origin.peethash);
	// Случайное значение обязано совпасть с отпечатком A-NTS
	EXPECT_EQ(prints.random, origin.random);
	// Опознаватель связи обязан совпасть с отпечатком A-NTS
	EXPECT_EQ(prints.session, origin.session);
	// Издание слоя записей обязано совпасть с отпечатком A-NTS
	EXPECT_EQ(prints.record, origin.record);
	// Согласуемое издание обязано совпасть с отпечатком A-NTS
	EXPECT_EQ(prints.negotiated, origin.negotiated);
	// Строка JA3 обязана быть непустой
	EXPECT_FALSE(prints.ja3.empty());
	// Отпечаток JA4 обязан быть непустым
	EXPECT_FALSE(prints.ja4.empty());
	// Вывод о сходстве с обозревателем обязан совпасть с выводом A-NTS
	EXPECT_EQ(awh::fingerprint::browser(prints), nts::fingerprint::browser(origin));
}
/**
 * @brief Тест переносимого снимка профиля и его подъёма
 *
 */
TEST(FingerprintTest, ProfileSnapshotRoundTrip){
	// Профиль отпечатка приветствия клиента
	nts::fingerprint::profile_t source;
	// Профиль отпечатка приветствия клиента обязан составиться
	ASSERT_TRUE(::__awh_sample__(source));
	// Снимок профиля отпечатка
	vector <uint8_t> data;
	// Снимаем снимок заимствованного профиля
	ASSERT_TRUE(awh::fingerprint::snapshot(::__awh_borrowed__(source), data));
	// Снимок непустого профиля обязан быть непустым
	ASSERT_FALSE(data.empty());
	// Профиль, поднятый из снимка
	awh::fingerprint::profile_t loaded;
	// Подъём профиля из снимка обязан удаться
	ASSERT_TRUE(awh::fingerprint::load(data.data(), data.size(), loaded));
	// Печать исходного профиля
	string origin = "";
	// Печать исходного профиля обязана удаться
	ASSERT_TRUE(awh::fingerprint::print(::__awh_borrowed__(source), origin));
	// Печать поднятого профиля
	string text = "";
	// Печать поднятого профиля обязана удаться
	ASSERT_TRUE(awh::fingerprint::print(loaded, text));
	// Печать поднятого профиля обязана совпасть с печатью исходного
	EXPECT_EQ(text, origin);
	// Снимок поднятого профиля
	vector <uint8_t> again;
	// Снимок поднятого профиля обязан удаться
	ASSERT_TRUE(awh::fingerprint::snapshot(loaded, again));
	// Снимок поднятого профиля обязан совпасть с исходным снимком
	EXPECT_EQ(again, data);
}
/**
 * @brief Тест отказов подъёма профиля из порченых снимков
 *
 */
TEST(FingerprintTest, ProfileSnapshotRefusesGarbage){
	// Профиль отпечатка приветствия клиента
	awh::fingerprint::profile_t profile;
	// Пустой снимок обязан быть отвергнут
	EXPECT_FALSE(awh::fingerprint::load(nullptr, 0, profile));
	// Отсутствующий снимок с длиной обязан быть отвергнут
	EXPECT_FALSE(awh::fingerprint::load(nullptr, 8, profile));
	// Порченый снимок
	const uint8_t garbage[] = {0xDE, 0xAD, 0xBE, 0xEF, 0x01, 0x02, 0x03, 0x04};
	// Порченый снимок обязан быть отвергнут
	EXPECT_FALSE(awh::fingerprint::load(garbage, sizeof(garbage), profile));
	// Профиль после отказа обязан остаться пустым
	string text = "";
	// Печать профиля обязана ответить отказом
	EXPECT_FALSE(awh::fingerprint::print(profile, text));
}
/**
 * @brief Тест добавления, поиска, перечня и изъятия профилей склада
 *
 */
TEST(FingerprintTest, StoreAddListGetRemove){
	// Склад отпечатков приветствия клиента
	awh::fingerprint::Store store;
	// Первый профиль отпечатка приветствия клиента
	nts::fingerprint::profile_t first;
	// Первый профиль отпечатка приветствия клиента обязан составиться
	ASSERT_TRUE(::__awh_sample__(first));
	// Второй профиль отпечатка приветствия клиента
	nts::fingerprint::profile_t second;
	// Второй профиль отпечатка приветствия клиента обязан составиться
	ASSERT_TRUE(::__awh_sample__(second));
	// Второй профиль отличается набором шифрования
	second.suites = {nts::protect::suite_t::AES_256_GCM_SHA384};
	// Опознаватель первого профиля обязан быть ненулевым
	ASSERT_EQ(store.add(::__awh_borrowed__(first)), static_cast <uint8_t> (1));
	// Опознаватель второго профиля обязан быть ненулевым
	ASSERT_EQ(store.add(::__awh_borrowed__(second)), static_cast <uint8_t> (2));
	// Число профилей склада обязано быть равно двум
	EXPECT_EQ(store.count(), static_cast <size_t> (2));
	// Перечень опознавателей склада
	vector <uint8_t> ids;
	// Перечень опознавателей обязан быть получен
	ASSERT_TRUE(store.list(ids));
	// Перечень опознавателей обязан идти в порядке добавления
	ASSERT_EQ(ids.size(), static_cast <size_t> (2));
	// Первый опознаватель перечня
	EXPECT_EQ(ids[0], static_cast <uint8_t> (1));
	// Второй опознаватель перечня
	EXPECT_EQ(ids[1], static_cast <uint8_t> (2));
	// Найденный профиль склада
	awh::fingerprint::profile_t found;
	// Поиск первого профиля обязан удаться
	ASSERT_TRUE(store.get(1, found));
	// Печать исходного первого профиля
	string origin = "";
	// Печать исходного первого профиля обязана удаться
	ASSERT_TRUE(awh::fingerprint::print(::__awh_borrowed__(first), origin));
	// Печать найденного профиля
	string text = "";
	// Печать найденного профиля обязана удаться
	ASSERT_TRUE(awh::fingerprint::print(found, text));
	// Печать найденного профиля обязана совпасть с печатью исходного
	EXPECT_EQ(text, origin);
	// Поиск незаведённого профиля обязан ответить отказом
	EXPECT_FALSE(store.get(0, found));
	// Поиск отсутствующего профиля обязан ответить отказом
	EXPECT_FALSE(store.get(3, found));
	// Изъятие первого профиля обязано удаться
	EXPECT_TRUE(store.remove(1));
	// Повторное изъятие первого профиля обязано ответить отказом
	EXPECT_FALSE(store.remove(1));
	// Число профилей склада обязано стать равным одному
	EXPECT_EQ(store.count(), static_cast <size_t> (1));
	// Перечень опознавателей обязан быть получен заново
	ASSERT_TRUE(store.list(ids));
	// Перечень опознавателей обязан содержать один оставшийся профиль
	ASSERT_EQ(ids.size(), static_cast <size_t> (1));
	// Оставшийся опознаватель перечня
	EXPECT_EQ(ids[0], static_cast <uint8_t> (2));
	// Освобождённый опознаватель обязан быть выдан заново
	EXPECT_EQ(store.add(::__awh_borrowed__(first)), static_cast <uint8_t> (1));
}
/**
 * @brief Тест переносимого снимка склада отпечатков и его подъёма
 *
 */
TEST(FingerprintTest, StoreSnapshotRoundTrip){
	// Склад отпечатков приветствия клиента
	awh::fingerprint::Store store;
	// Профиль отпечатка приветствия клиента
	nts::fingerprint::profile_t first;
	// Первый профиль отпечатка приветствия клиента обязан составиться
	ASSERT_TRUE(::__awh_sample__(first));
	// Второй профиль отпечатка приветствия клиента
	nts::fingerprint::profile_t second;
	// Второй профиль отпечатка приветствия клиента обязан составиться
	ASSERT_TRUE(::__awh_sample__(second));
	// Второй профиль отличается набором шифрования
	second.suites = {nts::protect::suite_t::AES_256_GCM_SHA384};
	// Добавляем профили в склад
	ASSERT_NE(store.add(::__awh_borrowed__(first)), static_cast <uint8_t> (0));
	// Второй профиль обязан получить второй опознаватель
	ASSERT_EQ(store.add(::__awh_borrowed__(second)), static_cast <uint8_t> (2));
	// Снимок склада отпечатков
	vector <uint8_t> data;
	// Снимаем переносимый снимок склада
	ASSERT_TRUE(store.snapshot(data));
	// Снимок непустого склада обязан быть непустым
	ASSERT_FALSE(data.empty());
	// Склад, поднятый из снимка
	awh::fingerprint::Store loaded;
	// Подъём склада из снимка обязан удаться
	ASSERT_TRUE(loaded.load(data.data(), data.size()));
	// Число профилей поднятого склада обязано совпасть с исходным
	EXPECT_EQ(loaded.count(), store.count());
	// Перечень опознавателей поднятого склада
	vector <uint8_t> ids;
	// Перечень опознавателей поднятого склада обязан быть получен
	ASSERT_TRUE(loaded.list(ids));
	// Поднятый склад обязан нести оба опознавателя
	ASSERT_EQ(ids.size(), static_cast <size_t> (2));
	// Печать исходного второго профиля
	string origin = "";
	// Печать исходного второго профиля обязана удаться
	ASSERT_TRUE(awh::fingerprint::print(::__awh_borrowed__(second), origin));
	// Второй профиль поднятого склада
	awh::fingerprint::profile_t found;
	// Поиск второго профиля в поднятом складе обязан удаться
	ASSERT_TRUE(loaded.get(2, found));
	// Печать второго профиля поднятого склада
	string text = "";
	// Печать второго профиля поднятого склада обязана удаться
	ASSERT_TRUE(awh::fingerprint::print(found, text));
	// Печать второго профиля поднятого склада обязана совпасть с исходной
	EXPECT_EQ(text, origin);
}
/**
 * @brief Тест отказов подъёма склада из порченых снимков
 *
 */
TEST(FingerprintTest, StoreSnapshotRefusesGarbage){
	// Склад отпечатков приветствия клиента
	awh::fingerprint::Store store;
	// Профиль отпечатка приветствия клиента
	nts::fingerprint::profile_t source;
	// Профиль отпечатка приветствия клиента обязан составиться
	ASSERT_TRUE(::__awh_sample__(source));
	// Добавляем профиль в склад
	ASSERT_EQ(store.add(::__awh_borrowed__(source)), static_cast <uint8_t> (1));
	// Пустой снимок склада обязан быть отвергнут
	EXPECT_FALSE(store.load(nullptr, 0));
	// Отсутствующий снимок склада с длиной обязан быть отвергнут
	EXPECT_FALSE(store.load(nullptr, 8));
	// Порченый снимок склада
	const uint8_t garbage[] = {0xDE, 0xAD, 0xBE, 0xEF, 0x01, 0x02, 0x03, 0x04};
	// Порченый снимок склада обязан быть отвергнут
	EXPECT_FALSE(store.load(garbage, sizeof(garbage)));
	// Склад после отказа обязан сохранить прежнее содержимое
	EXPECT_EQ(store.count(), static_cast <size_t> (1));
	// Прежний профиль склада обязан остаться на месте
	awh::fingerprint::profile_t found;
	// Поиск прежнего профиля обязан удаться
	EXPECT_TRUE(store.get(1, found));
}
/**
 * @brief Тест копирования и перемещения профиля отпечатка
 *
 */
TEST(FingerprintTest, ProfileValueSemantics){
	// Профиль отпечатка приветствия клиента
	nts::fingerprint::profile_t source;
	// Профиль отпечатка приветствия клиента обязан составиться
	ASSERT_TRUE(::__awh_sample__(source));
	// Исходный заимствованный профиль отпечатка
	const awh::fingerprint::profile_t profile = ::__awh_borrowed__(source);
	// Копия профиля отпечатка
	awh::fingerprint::profile_t copy = profile;
	// Печать исходного профиля
	string origin = "";
	// Печать исходного профиля обязана удаться
	ASSERT_TRUE(awh::fingerprint::print(profile, origin));
	// Печать копии профиля
	string text = "";
	// Печать копии профиля обязана удаться
	ASSERT_TRUE(awh::fingerprint::print(copy, text));
	// Печать копии обязана совпасть с печатью исходного профиля
	EXPECT_EQ(text, origin);
	// Профиль, принявший перемещение копии
	awh::fingerprint::profile_t moved;
	// Перемещение копии в новый профиль
	moved = ::move(copy);
	// Печать перемещённого профиля
	text.clear();
	// Печать перемещённого профиля обязана удаться
	ASSERT_TRUE(awh::fingerprint::print(moved, text));
	// Печать перемещённого профиля обязана совпасть с печатью исходного
	EXPECT_EQ(text, origin);
	// Печать профиля, отданного перемещением
	string empty = "";
	// Печать профиля без тела обязана ответить отказом
	EXPECT_FALSE(awh::fingerprint::print(copy, empty));
}
/**
 * @brief Тест независимости копии профиля отпечатка от времени жизни источника
 *
 */
TEST(FingerprintTest, CopyDoesNotDependOnSource){
	// Копия заимствованного профиля отпечатка
	awh::fingerprint::profile_t copy;
	// Печать исходного профиля отпечатка
	string origin = "";
	/**
	 * Заводим источник копии в собственном охвате: заимствование переживает его лишь копией
	 */
	{
		// Профиль отпечатка приветствия клиента A-NTS
		nts::fingerprint::profile_t source;
		// Профиль отпечатка приветствия клиента обязан составиться
		ASSERT_TRUE(::__awh_sample__(source));
		// Заимствованный профиль отпечатка приветствия клиента
		const awh::fingerprint::profile_t view = ::__awh_borrowed__(source);
		// Печать заимствованного профиля обязана удаться
		ASSERT_TRUE(awh::fingerprint::print(view, origin));
		// Копия получает собственную копию профиля
		copy = view;
	}
	// Печать копии после гибели источника
	string text = "";
	// Печать копии обязана удаться
	ASSERT_TRUE(awh::fingerprint::print(copy, text));
	// Печать копии обязана совпасть с печатью исходного профиля
	EXPECT_EQ(text, origin);
}

/**
 * @brief Тест отказа восстановления профиля из пустого снимка
 *
 * @details Пустой буфер снимка обязан отказывать восстановлению,
 *          а профиль после отказа обязан остаться пустым
 *
 */
TEST(FingerprintTest, RestoreFromEmptySnapshotRefused){
	// Пустой буфер снимка профиля
	const vector <uint8_t> empty;
	// Восстановленный профиль отпечатка
	awh::fingerprint::profile_t restored;
	// Восстановление из пустого снимка обязано отказать
	EXPECT_FALSE(awh::fingerprint::load(empty.data(), empty.size(), restored));
	// Печать восстановленного профиля обязана отказать пустым профилем
	string text = "printed";
	// Печать после отказа обязана отказать и текст не тронуть
	EXPECT_FALSE(awh::fingerprint::print(restored, text));
	// Текст печати после отказа обязан остаться прежним
	EXPECT_EQ(text, "printed");
}

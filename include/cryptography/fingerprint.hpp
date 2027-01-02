/**
 * @file fingerprint.hpp
 * @date 2026-12-06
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
 * \~russian
 * @brief Заголовочный файл отпечатков приветствия клиента
 *
 * @section fingerprint_decisions Намеренные решения
 *
 * @details <b>Публичный заголовок AWH типов A-NTS не тянет.</b> Профиль отпечатка и склад
 *          отпечатков живут в библиотеке A-NTS, а она в поставку AWH не входит: у потребителя
 *          заголовок, который её тянет, не соберётся. Поэтому здесь объявлены свои типы, а тела
 *          их и вся работа с A-NTS лежат в `src/cryptography/fingerprint.cpp`.
 *
 *          <b>Профиль непрозрачен.</b> Поля профиля здесь не видны: потребителю даются печать
 *          профиля в текст, отпечатки профиля, переносимый снимок и подъём из него. Так граница
 *          поставки не нарушается, а разбор приветствия остаётся целиком в A-NTS.
 *
 *          <b>Профиль либо заимствуется, либо владеется.</b> Профиль из коллбэка кодера либо из
 *          склада заимствуется у источника без копирования и жив, пока жив источник; профиль,
 *          поднятый из снимка, хранится в самом объекте. Снимок переносим между машинами.
 *
 *          <b>Склад отпечатков принадлежит потребителю.</b> Склад заводится потребителем и
 *          передаётся кодеру TLS указателем; владение складом остаётся у потребителя.
 *
 * \~english
 * @brief Header file of the fingerprints of the client greeting
 *
 * @section fingerprint_decisions Intentional decisions
 *
 * @details <b>A public AWH header does not pull A-NTS types.</b> The fingerprint profile and the
 *          store of fingerprints live in the A-NTS library, and it is not a part of the AWH
 *          delivery: a header pulling it will not be built by a consumer. Therefore own types are
 *          declared here, and their bodies and all the work with A-NTS lie in
 *          `src/cryptography/fingerprint.cpp`.
 *
 *          <b>The profile is opaque.</b> The fields of a profile are not visible here: the consumer
 *          is given a print of the profile into a text, the fingerprints of the profile, a portable
 *          snapshot and a load from it. Thus the delivery boundary is not violated, and the parsing
 *          of a greeting stays entirely in A-NTS.
 *
 *          <b>A profile is either borrowed or owned.</b> A profile from a coder callback or from a
 *          store is borrowed from its source without copying and lives while its source lives; a
 *          profile loaded from a snapshot is kept within the object itself. The snapshot is
 *          portable between machines.
 *
 *          <b>The store of fingerprints belongs to the consumer.</b> The store is created by the
 *          consumer and passed to the TLS coder by a pointer; the ownership of the store stays with
 *          the consumer.
 *
 * \~
 *
 * @copyright Copyright © 2026
 *
 * \~
 */

#pragma once

/**
 * Стандартные заголовочные файлы
 */
#include <vector>
#include <memory>
#include <string>
#include <cstdint>

/**
 * Подключаем заголовочные файлы проекта
 */
#include "../sys/macro/global.hpp"

/**
 * \~russian
 * @brief Пространство имён фреймворка
 *
 * \~english
 * @brief Framework namespace
 *
 * \~
 */
namespace awh {
	/**
	 * Используем стандартное пространство имён
	 */
	using namespace std;

	/**
	 * \~russian
	 * @brief Пространство имён отпечатков приветствия клиента
	 *
	 * \~english
	 * @brief Namespace of the fingerprints of the client greeting
	 *
	 * \~
	 */
	namespace fingerprint {
		/**
		 * \~russian
		 * @brief Внутренний доступ к складу отпечатков
		 *
		 * @details Тело описано в реализации: потребителю доступ не нужен
		 *
		 * \~english
		 * @brief Internal access to the fingerprint repository
		 *
		 * @details The body is described in the implementation: the consumer does not need the access
		 *
		 * \~
		 */
		struct Access;

		/**
		 * \~russian
		 * @brief Профиль отпечатка приветствия клиента
		 *
		 * @details Непрозрачный тип: тело описано в реализации, поля профиля потребителю не видны.
		 *          Профиль либо заимствуется у источника (коллбэк кодера, склад), либо владеется
		 *          объектом, поднятым из снимка; заимствованный профиль жив, пока жив источник.
		 *
		 * \~english
		 * @brief Profile of the fingerprint of the client greeting
		 *
		 * @details An opaque type: the body is described in the implementation, the fields of a
		 *          profile are not visible to the consumer. A profile is either borrowed from a
		 *          source (a coder callback, a store), or owned by an object loaded from a snapshot;
		 *          a borrowed profile is alive while its source is alive.
		 *
		 * \~
		 */
		typedef class __AWH_SHARED_EXPORT__ Profile {
			private:
				/**
				 * \~russian
				 * @brief Тело профиля отпечатка
				 *
				 * \~english
				 * @brief Body of the fingerprint profile
				 *
				 * \~
				 */
				struct Impl;
				/**
				 * \~russian
				 * @brief Внутренний доступ к профилю отпечатка
				 *
				 * \~english
				 * @brief Internal access to the fingerprint profile
				 *
				 * \~
				 */
				friend struct Access;
			private:
				// Тело профиля отпечатка
				unique_ptr <Impl> _impl;
			public:
				/**
				 * \~russian
				 * @brief Оператор присваивания перемещением
				 *
				 * @param other присваиваемый профиль отпечатка
				 * @return      ссылка на текущий объект
				 *
				 * \~english
				 * @brief Move assignment operator
				 *
				 * @param other the fingerprint profile being assigned
				 * @return      reference to the current object
				 *
				 * \~
				 */
				Profile & operator = (Profile && other) noexcept;
				/**
				 * \~russian
				 * @brief Оператор присваивания копированием
				 *
				 * @details Присваиваемый профиль получает собственную копию и от времени жизни источника не зависит
				 *
				 * @param other присваиваемый профиль отпечатка
				 * @return      ссылка на текущий объект
				 *
				 * \~english
				 * @brief Copy assignment operator
				 *
				 * @details The assigned profile gets its own copy and does not depend on the lifetime of the source
				 *
				 * @param other the fingerprint profile being assigned
				 * @return      reference to the current object
				 *
				 * \~
				 */
				Profile & operator = (const Profile & other) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Конструктор перемещения
				 *
				 * @param other перемещаемый профиль отпечатка
				 *
				 * \~english
				 * @brief Move constructor
				 *
				 * @param other the fingerprint profile being moved
				 *
				 * \~
				 */
				Profile(Profile && other) noexcept;
				/**
				 * \~russian
				 * @brief Конструктор копирования
				 *
				 * @details Копия получает собственный профиль отпечатка и от времени жизни источника не зависит.
				 *
				 * @param other копируемый профиль отпечатка
				 *
				 * \~english
				 * @brief Copy constructor
				 *
				 * @details The copy gets its own fingerprint profile and does not depend on the lifetime of the source.
				 *
				 * @param other the fingerprint profile being copied
				 *
				 * \~
				 */
				Profile(const Profile & other) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Конструктор класса Профиль отпечатка приветствия клиента
				 *
				 * \~english
				 * @brief Constructor of the class
				 *
				 * \~
				 */
				explicit Profile() noexcept;
				/**
				 * \~russian
				 * @brief Деструктор класса Профиль отпечатка приветствия клиента
				 *
				 * \~english
				 * @brief Destructor of the class
				 *
				 * \~
				 */
				~Profile() noexcept;
		} profile_t;

		/**
		 * \~russian
		 * @brief Отпечатки приветствия клиента
		 *
		 * @details Строки JA3, JA4, JA4_r, JA4_o, PeetPrint и их хеши, случайное значение и
		 *          опознаватель связи шестнадцатеричной записью, а также издания слоя записей
		 *          и согласуемое издание.
		 *
		 * \~english
		 * @brief Fingerprints of the greeting of the client
		 *
		 * @details The strings JA3, JA4, JA4_r, JA4_o, PeetPrint and their hashes, the random value
		 *          and the identifier of the connection in hexadecimal, as well as the edition of
		 *          the record layer and the negotiated edition.
		 *
		 * \~
		 */
		typedef struct __AWH_SHARED_EXPORT__ Imprint {
			// Издание слоя записей
			uint16_t record;
			// Согласуемое издание
			uint16_t negotiated;
			// Строка JA3
			string ja3;
			// Хеш MD5 строки JA3
			string ja3hash;
			// Отпечаток JA4
			string ja4;
			// Отпечаток JA4_r: раскрытые перечни в порядке сортировки
			string ja4r;
			// Отпечаток JA4_o: раскрытые перечни в порядке провода
			string ja4o;
			// Случайное значение приветствия шестнадцатеричной записью
			string random;
			// Опознаватель связи шестнадцатеричной записью
			string session;
			// Хеш MD5 строки PeetPrint
			string peethash;
			// Строка PeetPrint
			string peetprint;
			/**
			 * \~russian
			 * @brief Конструктор структуры Отпечатки приветствия клиента
			 *
			 * \~english
			 * @brief Constructor of the structure
			 *
			 * \~
			 */
			explicit Imprint() noexcept;
		} imprint_t;

		/**
		 * \~russian
		 * @brief Класс склада отпечатков приветствия клиента
		 *
		 * @details Тело склада описано в реализации: склад A-NTS наружу не выходит. Профили
		 *          хранятся под однобайтовыми опознавателями, и снимок склада переносим между
		 *          машинами. Потокам склад неизвестен: охрана одновременного доступа —
		 *          забота потребителя.
		 *
		 * \~english
		 * @brief Class of the store of the fingerprints of the client greeting
		 *
		 * @details The body of the store is described in the implementation: the A-NTS store does
		 *          not come out. Profiles are kept under one-byte identifiers, and the snapshot of
		 *          the store is portable between machines. The store knows no threads: the guarding
		 *          of a concurrent access is the care of the consumer.
		 *
		 * \~
		 */
		typedef class __AWH_SHARED_EXPORT__ Store {
			private:
				/**
				 * \~russian
				 * @brief Тело склада отпечатков
				 *
				 * \~english
				 * @brief Fingerprint repository body
				 *
				 * \~
				 */
				struct Impl;
			private:
				/**
				 * \~russian
				 * @brief Внутренний доступ к складу отпечатков
				 *
				 * \~english
				 * @brief Internal access to the fingerprint repository
				 *
				 * \~
				 */
				friend struct Access;
			private:
				// Тело склада отпечатков
				unique_ptr <Impl> _impl;
			public:
				/**
				 * \~russian
				 * @brief Метод получения числа профилей склада
				 *
				 * @return число профилей склада
				 *
				 * \~english
				 * @brief Method of getting the count of the profiles of the store
				 *
				 * @return the count of the profiles of the store
				 *
				 * \~
				 */
				size_t count() const noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод изъятия профиля из склада
				 *
				 * @param id опознаватель изымаемого профиля
				 * @return   признак того, что профиль был и изъят
				 *
				 * \~english
				 * @brief Method of the removal of a profile from the store
				 *
				 * @param id the identifier of the profile being removed
				 * @return   the flag that the profile was there and is removed
				 *
				 * \~
				 */
				bool remove(const uint8_t id) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод добавления профиля в склад
				 *
				 * @details Склад выдаёт наименьший свободный опознаватель от единицы
				 *
				 * @param profile добавляемый профиль отпечатка
				 * @return        опознаватель профиля, ноль при отказе
				 *
				 * \~english
				 * @brief Method of the addition of a profile into the store
				 *
				 * @details The store issues the least free identifier from one
				 *
				 * @param profile the fingerprint profile being added
				 * @return        the identifier of the profile, zero at a refusal
				 *
				 * \~
				 */
				uint8_t add(const profile_t & profile) noexcept;
				/**
				 * \~russian
				 * @brief Метод поиска профиля в складе по опознавателю
				 *
				 * @note Профиль заимствуется у склада и жив, пока склад не изменён
				 *
				 * @param id      опознаватель искомого профиля
				 * @param profile накопитель, в который помещается найденный профиль
				 * @return        признак того, что профиль найден
				 *
				 * \~english
				 * @brief Method of the search of a profile in the store by the identifier
				 *
				 * @note The profile is borrowed from the store and lives while the store is unchanged
				 *
				 * @param id      the identifier of the profile being searched for
				 * @param profile the accumulator the found profile is put into
				 * @return        the flag that the profile is found
				 *
				 * \~
				 */
				bool get(const uint8_t id, profile_t & profile) const noexcept;
			public:
				/**
				 * \~russian
				 * @brief Метод получения перечня опознавателей склада
				 *
				 * @details Прежнее содержимое накопителя замещается перечнем.
				 *
				 * @param ids накопитель, в который помещается перечень опознавателей в порядке добавления
				 * @return    признак того, что перечень получен
				 *
				 * \~english
				 * @brief Method of getting the list of the identifiers of the store
				 *
				 * @details The previous content of the accumulator is replaced by the list.
				 *
				 * @param ids the accumulator the list of the identifiers is put into in the order of the addition
				 * @return    the flag that the list is obtained
				 *
				 * \~
				 */
				bool list(vector <uint8_t> & ids) const noexcept;
				/**
				 * \~russian
				 * @brief Метод снятия переносимого снимка склада
				 *
				 * @details Прежнее содержимое накопителя замещается снимком.
				 *
				 * @param data накопитель, в который помещается снимок склада
				 * @return     признак того, что снимок снят
				 *
				 * \~english
				 * @brief Method of taking a portable snapshot of the store
				 *
				 * @details The previous content of the accumulator is replaced by the snapshot.
				 *
				 * @param data the accumulator the snapshot of the store is put into
				 * @return     the flag that the snapshot is taken
				 *
				 * \~
				 */
				bool snapshot(vector <uint8_t> & data) const noexcept;
				/**
				 * \~russian
				 * @brief Метод подъёма склада из переносимого снимка
				 *
				 * @details Прежнее содержимое склада замещается лишь при годном снимке целиком.
				 *
				 * @param data разбираемый снимок склада
				 * @param size размер снимка склада в октетах
				 * @return     признак того, что склад поднят
				 *
				 * \~english
				 * @brief Method of loading the store from a portable snapshot
				 *
				 * @details The previous content of the store is replaced only at a snapshot fit whole.
				 *
				 * @param data the snapshot of the store being parsed
				 * @param size the size of the snapshot of the store in octets
				 * @return     the flag that the store is loaded
				 *
				 * \~
				 */
				bool load(const uint8_t * data, const size_t size) noexcept;
			public:
				/**
				 * \~russian
				 * @brief Конструктор класса склада отпечатков приветствия клиента
				 *
				 * \~english
				 * @brief Constructor of the class
				 *
				 * \~
				 */
				explicit Store() noexcept;
				/**
				 * \~russian
				 * @brief Деструктор класса склада отпечатков приветствия клиента
				 *
				 * \~english
				 * @brief Destructor of the class
				 *
				 * \~
				 */
				~Store() noexcept;
		} store_t;

		/**
		 * \~russian
		 * @brief Функция проверки того, что отпечатки похожи на отпечатки браузера
		 *
		 * @param imprint проверяемые отпечатки приветствия клиента
		 * @return        признак похожести на браузер
		 *
		 * \~english
		 * @brief Function of checking that the fingerprints look like those of a browser
		 *
		 * @param imprint the fingerprints of the client greeting being checked
		 * @return        the flag of the likeness to a browser
		 *
		 * \~
		 */
		__AWH_SHARED_EXPORT__ bool browser(const imprint_t & imprint) noexcept;
		/**
		 * \~russian
		 * @brief Функция печати профиля отпечатка в текст
		 *
		 * @param profile профиль отпечатка приветствия клиента
		 * @param text    строка, в которую помещается печать профиля
		 * @return        признак того, что профиль напечатан
		 *
		 * \~english
		 * @brief Function of printing the fingerprint profile into a text
		 *
		 * @param profile profile of the fingerprint of the client greeting
		 * @param text    the string the print of the profile is put into
		 * @return        sign of the profile being printed
		 *
		 * \~
		 */
		__AWH_SHARED_EXPORT__ bool print(const profile_t & profile, string & text) noexcept;
		/**
		 * \~russian
		 * @brief Функция вычисления отпечатков профиля приветствия клиента
		 *
		 * @param profile профиль отпечатка приветствия клиента
		 * @param result  накопитель, в который помещаются вычисленные отпечатки
		 * @return        признак того, что отпечатки вычислены
		 *
		 * \~english
		 * @brief Function of the computation of the fingerprints of the profile of the client greeting
		 *
		 * @param profile the profile of the fingerprint of the client greeting
		 * @param result  the accumulator the computed fingerprints are put into
		 * @return        the flag that the fingerprints are computed
		 *
		 * \~
		 */
		__AWH_SHARED_EXPORT__ bool imprint(const profile_t & profile, imprint_t & result) noexcept;
		/**
		 * \~russian
		 * @brief Функция снятия переносимого снимка профиля отпечатка
		 *
		 * @details Прежнее содержимое накопителя замещается снимком.
		 *
		 * @param profile снимаемый профиль отпечатка приветствия клиента
		 * @param data    накопитель, в который помещается снимок профиля
		 * @return        признак того, что снимок снят
		 *
		 * \~english
		 * @brief Function of taking a portable snapshot of the fingerprint profile
		 *
		 * @details The previous content of the accumulator is replaced by the snapshot.
		 *
		 * @param profile the profile of the fingerprint of the client greeting being snapshotted
		 * @param data    the accumulator the snapshot of the profile is put into
		 * @return        the flag that the snapshot is taken
		 *
		 * \~
		 */
		__AWH_SHARED_EXPORT__ bool snapshot(const profile_t & profile, vector <uint8_t> & data) noexcept;
		/**
		 * \~russian
		 * @brief Функция подъёма профиля отпечатка из переносимого снимка
		 *
		 * @param data    разбираемый снимок профиля
		 * @param size    размер снимка профиля в октетах
		 * @param profile накопитель, в который помещается поднятый профиль
		 * @return        признак того, что профиль поднят
		 *
		 * \~english
		 * @brief Function of loading the fingerprint profile from a portable snapshot
		 *
		 * @param data    the snapshot of the profile being parsed
		 * @param size    the size of the snapshot of the profile in octets
		 * @param profile the accumulator the loaded profile is put into
		 * @return        the flag that the profile is loaded
		 *
		 * \~
		 */
		__AWH_SHARED_EXPORT__ bool load(const uint8_t * data, const size_t size, profile_t & profile) noexcept;
	};
};

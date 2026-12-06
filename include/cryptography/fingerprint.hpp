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
 *          <b>Профиль непрозрачен.</b> Поля профиля здесь не видны: потребителю даётся печать
 *          профиля в текст. Так граница поставки не нарушается, а разбор приветствия остаётся
 *          целиком в A-NTS.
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
 *          is given a print of the profile into a text. Thus the delivery boundary is not violated,
 *          and the parsing of a greeting stays entirely in A-NTS.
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
#include <memory>
#include <string>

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
		 * @brief Профиль отпечатка приветствия клиента
		 *
		 * @details Непрозрачный тип: тело описано в реализации, поля профиля потребителю не видны
		 *
		 * \~english
		 * @brief Profile of the fingerprint of the client greeting
		 *
		 * @details An opaque type: the body is described in the implementation, the fields of a
		 *          profile are not visible to the consumer
		 *
		 * \~
		 */
		using profile_t = struct Profile;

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
		 * @brief Класс склада отпечатков приветствия клиента
		 *
		 * @details Тело склада описано в реализации: склад A-NTS наружу не выходит
		 *
		 * \~english
		 * @brief Class of the store of the fingerprints of the client greeting
		 *
		 * @details The body of the store is described in the implementation: the A-NTS store does
		 *          not come out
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
				 * @brief Конструктор
				 *
				 * \~english
				 * @brief Constructor
				 *
				 * \~
				 */
				explicit Store() noexcept;
				/**
				 * \~russian
				 * @brief Деструктор
				 *
				 * \~english
				 * @brief Destructor
				 *
				 * \~
				 */
				~Store() noexcept;
		} store_t;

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
	};
};

/**
 * @file tpm.cpp
 * @date 2026-12-09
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
 * @brief Якорь срока жизни на аппаратном модуле TPM 2.0: подпись, проверка и текущее время модуля
 *        за интерфейсом `awh::honey::anchor_t`
 *
 * @details Тело якоря — класс `nts::tpm::Anchor` библиотеки A-NTS. Обмен с модулем несёт потребитель:
 *          якорь отдаёт ему команду TPM в проводной кодировке и ждёт ответ
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартные заголовочные файлы
 */
#include <vector>
#include <cstdint>
#include <cstddef>
#include <functional>

/**
 * Подключаем заголовочный файл A-NTS
 */
#include <nts/tpm/tpm.hpp>

/**
 * Подключаем заголовочный файл модуля
 */
#include "../../../include/cryptography/honey.hpp"

/**
 * Используем стандартное пространство имён
 */
using namespace std;

/**
 * @brief Основное пространство имён
 *
 */
namespace awh {
	/**
	 * @brief Пространство имён модуля honey-контейнера
	 *
	 */
	namespace honey {
		/**
		 * @brief Класс тела якоря модуля TPM
		 *
		 */
		typedef class Tpm::Impl {
			public:
				/**
				 * Транспорт обмена с модулем TPM: объявлен раньше якоря, чтобы якорь разрушался первым и
				 * сбрасывал ключи через ещё живой транспорт
				 */
				tpm_t::transport_t transport;
			public:
				// Якорь модуля TPM
				nts::tpm::anchor_t anchor;
			public:
				/**
				 * @brief Функция обмена с модулем TPM
				 *
				 * @param command  команда TPM в проводной кодировке
				 * @param response ответ TPM в проводной кодировке
				 * @param context  тело якоря
				 * @return         признак того, что обмен состоялся
				 *
				 */
				static bool exchange(const nts::view_t & command, vector <uint8_t> & response, void * context) noexcept {
					// Тело якоря
					Impl * self = static_cast <Impl *> (context);
					// Команда модулю TPM
					const vector <uint8_t> data(command.data, (command.data + command.size));
					// Выводим результат обмена
					return (self->transport(data, response) && !response.empty());
				}
			public:
				/**
				 * @brief Конструктор класса тела якоря сервиса времени
				 *
				 * @param transport транспорт обмена с модулем TPM
				 *
				 */
				explicit Impl(const Tpm::transport_t & transport) noexcept :
				 transport(transport), anchor(Impl::exchange, this) {}
		} impl_t;

		/**
		 * @brief Метод получения текущего времени якоря
		 *
		 * @param time текущее время якоря в секундах
		 * @return     признак того, что время получено
		 *
		 */
		bool Tpm::now(uint64_t & time) noexcept {
			// Выводим результат получения времени
			return this->_impl->anchor.now(time);
		}
		/**
		 * @brief Метод получения сертификата проверки ключа модуля
		 *
		 * @return сертификат проверки ключа модуля в кодировке DER
		 *
		 */
		const vector <uint8_t> & Tpm::certificate() const noexcept {
			// Выводим сертификат проверки ключа модуля
			return this->_impl->anchor.certificate();
		}
		/**
		 * @brief Метод подписи сообщения доказательства
		 *
		 * @param message   сообщение доказательства
		 * @param size      размер сообщения в октетах
		 * @param signature подпись сообщения
		 * @return          признак того, что сообщение подписано
		 *
		 */
		bool Tpm::sign(const void * message, const size_t size, vector <uint8_t> & signature) noexcept {
			// Выводим результат подписи сообщения
			return this->_impl->anchor.sign(message, size, signature);
		}
		/**
		 * @brief Метод проверки подписи сообщения доказательства
		 *
		 * @param message   сообщение доказательства
		 * @param size      размер сообщения в октетах
		 * @param signature подпись сообщения
		 * @return          признак того, что подпись верна
		 *
		 */
		bool Tpm::check(const void * message, const size_t size, const vector <uint8_t> & signature) noexcept {
			// Выводим результат проверки подписи
			return this->_impl->anchor.check(message, size, signature);
		}
		/**
		 * @brief Конструктор класса Якорь срока жизни на аппаратном модуле TPM 2.0
		 *
		 * @param transport функция обмена с модулем TPM
		 *
		 */
		Tpm::Tpm(const transport_t & transport) noexcept : _impl(make_unique <impl_t> (transport)) {}
		/**
		 * @brief Деструктор класса Якорь срока жизни на аппаратном модуле TPM 2.0
		 *
		 */
		Tpm::~Tpm() noexcept = default;
	};
};

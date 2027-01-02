/**
 * @file tsa.cpp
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
 * @brief Якорь срока жизни на сервисе меток времени RFC 3161: подпись, проверка и текущее время
 *        сервиса за интерфейсом `awh::honey::anchor_t`
 *
 * @details Тело якоря — класс `nts::tsp::Anchor` библиотеки A-NTS. Обмен с сервисом времени несёт
 *          потребитель: якорь отдаёт ему DER-запрос и ждёт DER-ответ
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
 * Подключаем заголовочные файлы A-NTS
 */
#include <nts/tsp/tsp.hpp>
#include <nts/trust/trust.hpp>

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
		 * @brief Класс тела якоря сервиса времени
		 *
		 */
		typedef class Tsa::Impl {
			public:
				// Транспорт обмена с сервисом времени
				tsa_t::transport_t transport;
			public:
				// Склад доверенных сертификатов
				nts::trust::store_t store;
				// Якорь сервиса времени
				nts::tsp::anchor_t anchor;
			public:
				/**
				 * @brief Функция обмена с сервисом времени
				 *
				 * @param request  DER-запрос сервису времени
				 * @param response DER-ответ сервиса времени
				 * @param context  тело якоря
				 * @return         признак того, что обмен состоялся
				 *
				 */
				static bool exchange(const nts::view_t & request, vector <uint8_t> & response, void * context) noexcept {
					// Тело якоря
					Impl * self = static_cast <Impl *> (context);
					// Запрос сервису времени
					const vector <uint8_t> data(request.data, (request.data + request.size));
					// Выводим результат обмена
					return (self->transport(data, response) && !response.empty());
				}
				/**
				 * @brief Функция сбора склада доверия
				 *
				 * @details Якорь сервиса времени держит склад доверия у себя копией, поэтому склад собирается
				 *          до заведения якоря
				 *
				 * @param trusted сертификаты цепочки сервиса в кодировке DER
				 * @return        склад доверенных сертификатов
				 *
				 */
				static nts::trust::store_t storeOf(const vector <vector <uint8_t>> & trusted) noexcept {
					// Склад доверенных сертификатов
					nts::trust::store_t store;
					/**
					* Перебираем сертификаты цепочки сервиса
					*/
					for(const vector <uint8_t> & certificate : trusted)
						// Кладём сертификат на склад доверия
						store.add(nts::view_t(certificate.data(), certificate.size()));
					// Выводим склад доверенных сертификатов
					return store;
				}
			public:
				/**
				 * @brief Конструктор класса тела якоря сервиса времени
				 *
				 * @param transport транспорт обмена с сервисом времени
				 * @param trusted   сертификаты цепочки сервиса в кодировке DER
				 *
				 */
				explicit Impl(const Tsa::transport_t & transport, const vector <vector <uint8_t>> & trusted) noexcept :
				 transport(transport), store(Impl::storeOf(trusted)),
				 anchor(Impl::exchange, this, this->store) {}
		} impl_t;

		/**
		 * @brief Метод получения текущего времени якоря
		 *
		 * @param time текущее время якоря в секундах
		 * @return     признак того, что время получено
		 *
		 */
		bool Tsa::now(uint64_t & time) noexcept {
			// Выводим результат получения времени
			return this->_impl->anchor.now(time);
		}
		/**
		 * @brief Метод получения сертификата подписавшего сервиса
		 *
		 * @return сертификат подписавшего сервиса в кодировке DER
		 *
		 */
		const vector <uint8_t> & Tsa::certificate() const noexcept {
			// Выводим сертификат подписавшего сервиса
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
		bool Tsa::sign(const void * message, const size_t size, vector <uint8_t> & signature) noexcept {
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
		bool Tsa::check(const void * message, const size_t size, const vector <uint8_t> & signature) noexcept {
			// Выводим результат проверки подписи
			return this->_impl->anchor.check(message, size, signature);
		}
		/**
		 * @brief Конструктор класса Якорь срока жизни на сервисе меток времени RFC 3161
		 *
		 * @param transport функция обмена с сервисом времени
		 * @param trusted   сертификаты цепочки сервиса в кодировке DER
		 *
		 */
		Tsa::Tsa(const transport_t & transport, const vector <vector <uint8_t>> & trusted) noexcept : _impl(make_unique <impl_t> (transport, trusted)) {}
		/**
		 * @brief Деструктор класса Якорь срока жизни на сервисе меток времени RFC 3161
		 *
		 */
		Tsa::~Tsa() noexcept = default;
	};
};

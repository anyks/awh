/**
 * @file token.cpp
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
 * @brief Якорь срока жизни на аппаратном токене PKCS#11: подпись ключом токена, проверка по
 *        сертификату ключа и время от отдельного якоря
 *
 * @details Тело якоря — класс `nts::pkcs11::Token` библиотеки A-NTS. Токен подписывает хэш сообщения
 *          доказательства, проверка идёт по сертификату ключа токена, а текущее время даёт якорь
 *          сервиса меток времени либо модуля TPM.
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
#include <cstddef>

/**
 * Подключаем заголовочные файлы A-NTS
 */
#include <nts/sign/rsa.hpp>
#include <nts/sign/ecdsa.hpp>
#include <nts/keys/keys.hpp>
#include <nts/x509/x509.hpp>
#include <nts/digest/hash.hpp>
#include <nts/pkcs11/pkcs11.hpp>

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
		 * @brief Класс тела якоря токена
		 *
		 */
		typedef class Token::Impl {
			public:
				// Признак готовности токена
				bool ready;
			public:
				// Якорь, который даёт текущее время
				anchor_t & clock;
			public:
				// Схема подписи ключом токена
				token_t::scheme_t scheme;
			public:
				// Токен PKCS#11
				nts::pkcs11::token_t token;
				// Разобранный сертификат ключа токена
				nts::x509::certificate_t cert;
			public:
				// Сертификат ключа токена в кодировке DER
				vector <uint8_t> der;
			public:
				/**
				 * @brief Функция получения хэша сообщения доказательства
				 *
				 * @param message сообщение доказательства
				 * @param size    размер сообщения в октетах
				 * @param digest  хэш сообщения
				 * @return        признак того, что хэш посчитан
				 *
				 */
				static bool digestOf(const void * message, const size_t size, vector <uint8_t> & digest) noexcept {
					// Хэш сообщения
					uint8_t hash[32];
					// Если хэш не посчитан
					if(!nts::digest::hash(nts::digest::hash_t::SHA256, nts::view_t(static_cast <const uint8_t *> (message), size), hash, sizeof(hash)))
						// Хэша нет
						return false;
					// Записываем хэш сообщения
					digest.assign(hash, (hash + sizeof(hash)));
					// Хэш посчитан
					return true;
				}
			public:
				/**
				 * @brief Конструктор класса тела якоря сервиса времени
				 *
				 * @param module путь к динамическому модулю PKCS#11
				 * @param uri    адрес токена и ключа в записи RFC 7512
				 * @param pin    PIN пользователя либо пустая строка
				 * @param scheme схема подписи ключом токена
				 * @param clock  якорь, который даёт текущее время
				 *
				 */
				explicit Impl(const string & module, const string & uri, const string & pin, const Token::scheme_t scheme, anchor_t & clock) noexcept : ready(false), clock(clock), scheme(scheme) {
					// Если токен открыт и сертификат его ключа разобран
					if(this->token.open(module, uri, (pin.empty() ? nullptr : pin.c_str())) && this->token.certificate(this->der) && !this->der.empty() && (this->cert.parse(nts::view_t(this->der.data(), this->der.size())) == nts::x509::error_t::NONE))
						// Токен готов
						this->ready = true;
				}
		} impl_t;

		/**
		 * @brief Метод проверки готовности токена
		 *
		 * @return признак того, что токен открыт и сертификат его ключа разобран
		 *
		 */
		bool Token::ready() const noexcept {
			// Выводим признак готовности токена
			return this->_impl->ready;
		}
		/**
		 * @brief Метод получения текущего времени якоря
		 *
		 * @param time текущее время якоря в секундах
		 * @return     признак того, что время получено
		 *
		 */
		bool Token::now(uint64_t & time) noexcept {
			// Выводим время якоря времени
			return this->_impl->clock.now(time);
		}
		/**
		 * @brief Метод получения сертификата ключа токена
		 *
		 * @return сертификат ключа токена в кодировке DER
		 *
		 */
		const vector <uint8_t> & Token::certificate() const noexcept {
			// Выводим сертификат ключа токена
			return this->_impl->der;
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
		bool Token::sign(const void * message, const size_t size, vector <uint8_t> & signature) noexcept {
			// Хэш сообщения доказательства
			vector <uint8_t> digest;
			// Если токен не готов либо хэш не посчитан
			if(!this->_impl->ready || !impl_t::digestOf(message, size, digest))
				// Сообщение не подписано
				return false;
			// Подписываем хэш ключом токена
			return this->_impl->token.sign(digest, nts::pkcs11::hash_t::SHA256, static_cast <nts::pkcs11::scheme_t> (this->_impl->scheme), signature);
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
		bool Token::check(const void * message, const size_t size, const vector <uint8_t> & signature) noexcept {
			// Хэш сообщения доказательства
			vector <uint8_t> digest;
			// Если токен не готов либо хэш не посчитан
			if(!this->_impl->ready || !impl_t::digestOf(message, size, digest))
				// Подпись не проверена
				return false;
			// Открытый ключ сертификата ключа токена
			nts::keys::key_t key;
			// Если открытый ключ не разобран
			if(nts::keys::decodeSubjectPublicKeyInfo(this->_impl->cert.key().element, key) != nts::keys::error_t::NONE)
				// Подпись не проверена
				return false;
			// Вид хэша подписи
			const nts::view_t hash(digest.data(), digest.size());
			// Вид проверяемой подписи
			const nts::view_t sign(signature.data(), signature.size());
			/**
			 * Выбираем схему подписи ключа токена
			 */
			switch(this->_impl->scheme){
				// Если это подпись ECDSA
				case scheme_t::ECDSA: {
					// Модуль подписи ECDSA
					nts::sign::ecdsa_t ecdsa;
					// Выводим результат проверки подписи
					return (ecdsa.key(nts::view_t(key.x.data(), key.x.size()), nts::view_t(key.y.data(), key.y.size())) && ecdsa.check(hash, sign));
				}
				// Иначе это подпись RSA
				default: {
					// Модуль подписи RSA
					nts::sign::rsa_t rsa;
					// Схема подписи RSA
					const nts::sign::scheme_t scheme = ((this->_impl->scheme == scheme_t::PSS) ? nts::sign::scheme_t::PSS : nts::sign::scheme_t::PKCS1);
					// Выводим результат проверки подписи
					return (rsa.key(nts::view_t(key.n.data(), key.n.size()), nts::view_t(key.e.data(), key.e.size())) && rsa.check(scheme, nts::digest::hash_t::SHA256, hash, sign));
				}
			}
		}
		/**
		 * @brief Конструктор класса Якорь срока жизни на аппаратном токене PKCS#11
		 *
		 * @param module путь к динамическому модулю PKCS#11
		 * @param uri    адрес токена и ключа в записи RFC 7512
		 * @param pin    PIN пользователя либо пустая строка
		 * @param scheme схема подписи ключом токена
		 * @param clock  якорь, который даёт текущее время
		 *
		 */
		Token::Token(const string & module, const string & uri, const string & pin, const scheme_t scheme, anchor_t & clock) noexcept :
		 _impl(make_unique <impl_t> (module, uri, pin, scheme, clock)) {}
		/**
		 * @brief Деструктор класса Якорь срока жизни на аппаратном токене PKCS#11
		 *
		 */
		Token::~Token() noexcept = default;
	};
};

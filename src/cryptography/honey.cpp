/**
 * @file honey.cpp
 * @date 2026-12-04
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
 * @brief Реализация класса honey-контейнера — фасад над сбором корпуса обманки, обучением модели
 *        и парой кодера с декодером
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
#include <exception>
#include <string_view>

/**
 * Подключаем заголовочные файлы проекта
 */
#include <sys/log.hpp>
#include <cryptography/honey.hpp>

/**
 * Подключаем внутренний заголовочный файл модуля
 */
#include "honey/internal/honey.hpp"

/**
 * Используем стандартное пространство имён
 */
using namespace std;

/**
 * @brief Метод обучения модели на корпусе обманки
 *
 * @return признак того, что модель обучена
 *
 */
bool awh::Honey::train() noexcept {
	// Результат обучения модели на корпусе обманки
	bool result = false;
	// Обучаем модель на корпусе обманки
	this->_ready = result = honey::train(this->_profile, this->_corpus, this->_model);
	// Выводим результат
	return result;
}
/**
 * @brief Метод извлечения признака обученной модели
 *
 * @return признак обученной модели
 *
 */
bool awh::Honey::ready() const noexcept {
	// Выводим признак обученной модели
	return this->_ready;
}
/**
 * @brief Метод извлечения объёма корпуса обманки
 *
 * @return объём корпуса обманки в октетах
 *
 */
size_t awh::Honey::volume() const noexcept {
	// Выводим объём корпуса обманки
	return this->_corpus.size();
}
/**
 * @brief Метод извлечения хэша привязки модели к корпусу
 *
 * @return хэш привязки модели к корпусу
 *
 */
uint64_t awh::Honey::binding() const noexcept {
	// Выводим хэш привязки модели к корпусу
	return this->_binding;
}
/**
 * @brief Метод сбора корпуса обманки
 *
 * @param path путь к каталогу или файлу корпуса, пустая строка - автогенерация
 * @return     признак того, что корпус собран
 *
 */
bool awh::Honey::corpus(string_view path) noexcept {
	// Сбрасываем хэш привязки модели к корпусу
	this->_binding = 0;
	// Результат сбора корпуса обманки
	bool result = false;
	// Снимаем признак обученной модели: корпус сменился
	this->_ready = false;
	// Очищаем корпус обманки
	this->_corpus.clear();
	// Собираем корпус обманки
	result = honey::corpus(this->_profile, path, this->_corpus, this->_binding);
	// Выводим результат
	return result;
}
/**
 * @brief Метод извлечения профиля модели
 *
 * @return профиль модели
 *
 */
awh::honey::profile_t awh::Honey::profile() const noexcept {
	// Выводим профиль модели
	return this->_profile;
}
/**
 * @brief Метод установки профиля модели
 *
 * @param profile профиль модели
 *
 */
void awh::Honey::profile(const honey::profile_t profile) noexcept {
	// Снимаем признак обученной модели: статистика чужого профиля не годится
	this->_ready = false;
	// Устанавливаем профиль модели
	this->_profile = profile;
	// Очищаем квантованную статистику модели
	this->_model.clear();
}
/**
 * @brief Метод извлечения квантованной статистики модели
 *
 * @return квантованная статистика модели
 *
 */
const awh::honey::model_t & awh::Honey::model() const noexcept {
	// Выводим квантованную статистику модели
	return this->_model;
}
/**
 * @brief Метод установки квантованной статистики модели
 *
 * @param model квантованная статистика модели
 * @return      признак того, что статистика принята
 *
 */
bool awh::Honey::model(const honey::model_t & model) noexcept {
	// Результат приёма квантованной статистики модели
	bool result = false;
	// Снимаем признак обученной модели
	this->_ready = false;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		/**
		 * Если статистика профиля пригодна
		 */
		if((result = honey::valid(this->_profile, model))){
			// Устанавливаем признак обученной модели
			this->_ready = true;
			// Принимаем квантованную статистику модели
			this->_model.assign(model.begin(), model.end());
		}
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		// Снимаем признак принятой статистики
		result = false;
		// Снимаем признак обученной модели
		this->_ready = false;
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в журнал
			log::debug("%s", __PRETTY_FUNCTION__, {}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в журнал
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
	// Выводим результат
	return result;
}
/**
 * @brief Метод кодирования груза в семя
 *
 * @param payload буфер данных груза
 * @param length  размер груза в октетах
 * @param seed    семя, в которое кодируется груз
 * @param limit   предельный размер семени в октетах
 * @return        признак того, что семя сформировано
 *
 */
bool awh::Honey::encode(const void * payload, const size_t length, vector <uint8_t> & seed, const size_t limit) noexcept {
	// Кодируем груз в семя
	return honey::encode(this->_profile, this->_model, payload, length, seed, limit);
}
/**
 * @brief Метод декодирования семени в груз
 *
 * @param seed    буфер данных семени
 * @param size    размер семени в октетах
 * @param length  размер груза в октетах
 * @param payload груз, в который декодируется семя
 * @param offset  смещение начала чтения в семени
 * @return        признак того, что груз сформирован
 *
 */
bool awh::Honey::decode(const void * seed, const size_t size, const size_t length, vector <uint8_t> & payload, const size_t offset) noexcept {
	// Декодируем семя в груз
	return honey::decode(this->_profile, this->_model, seed, size, length, offset, payload);
}
/**
 * @brief Метод чтения контейнера
 *
 * @param container буфер данных контейнера
 * @param size      размер контейнера в октетах
 * @param password  пароль вывода ключа
 * @param payload   груз, в который декодируется контейнер
 * @param verify    открытый ключ проверки подписи Ed25519 в 32 октета либо пустой вид
 * @return          признак того, что груз сформирован
 *
 */
bool awh::Honey::read(const void * container, const size_t size, const nts::view_t & password, vector <uint8_t> & payload, const nts::view_t & verify) noexcept {
	// Читаем контейнер
	return honey::read(container, size, password, payload, verify);
}
/**
 * @brief Метод записи контейнера
 *
 * @param payload   буфер данных груза
 * @param length    размер груза в октетах
 * @param password  пароль вывода ключа
 * @param container контейнер, в который пишется груз
 * @param limit     предельный размер контейнера в октетах
 * @param policy    поля политики: криптографией не обеспечены и на вывод не влияют
 * @param params    параметры вывода ключа из пароля
 * @param secret    закрытый ключ подписи Ed25519 в 32 октета либо пустой вид
 * @return          признак того, что контейнер записан
 *
 */
bool awh::Honey::write(const void * payload, const size_t length, const nts::view_t & password, vector <uint8_t> & container, const size_t limit, const uint32_t policy, const honey::params_t & params, const nts::view_t & secret) noexcept {
	// Записываем контейнер
	return honey::write(this->_profile, this->_model, payload, length, password, container, limit, policy, params, secret);
}
/**
 * @brief Конструктор
 *
 */
awh::Honey::Honey() noexcept :
 _ready(false), _binding(0),
 _profile(honey::profile_t::BINARY) {}
/**
 * @brief Деструктор
 *
 */
awh::Honey::~Honey() noexcept = default;

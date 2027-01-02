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
#include <cstring>
#include <exception>
#include <string_view>

/**
 * Подключаем заголовочный файл A-NTS
 */
#include <nts/digest/hash.hpp>

/**
 * Подключаем заголовочные файлы проекта
 */
#include "../../include/sys/fs.hpp"
#include "../../include/sys/log.hpp"
#include "../../include/cryptography/honey.hpp"

/**
 * Подключаем внутренний заголовочный файл модуля
 */
#include "honey/internal/honey.hpp"

/**
 * Используем стандартное пространство имён
 */
using namespace std;

/**
 * @brief Пространство имён вспомогательных средств
 *
 */
namespace {
	/**
	 * @brief Размер хэша контейнера в октетах
	 *
	 */
	static constexpr size_t ANCHOR_DIGEST = 32;
	/**
	 * @brief Издание доказательства срока жизни
	 *
	 */
	static constexpr uint8_t ANCHOR_VERSION = 0x01;
	/**
	 * @brief Магия доказательства срока жизни
	 *
	 */
	static constexpr char ANCHOR_MAGIC[] = "A-ANCHOR";
	/**
	 * @brief Размер сообщения доказательства в октетах
	 *
	 */
	static constexpr size_t ANCHOR_MESSAGE = ((sizeof(ANCHOR_MAGIC) - 1) + 1 + sizeof(uint64_t) + ANCHOR_DIGEST);

	/**
	 * @brief Функция перевода вида пароля во внутренний вид
	 *
	 * @param view вид пароля либо ключа
	 * @return     внутренний вид
	 *
	 */
	static __AWH_INLINE__ nts::view_t __awh_view_of__(const string_view view) noexcept {
		// Выводим внутренний вид
		return nts::view_t(reinterpret_cast <const uint8_t *> (view.data()), view.size());
	}
	/**
	 * @brief Функция сборки сообщения доказательства срока жизни
	 *
	 * @param container буфер данных контейнера
	 * @param size      размер контейнера в октетах
	 * @param expires   срок жизни в секундах
	 * @param message   сообщение доказательства
	 * @return          признак того, что сообщение собрано
	 *
	 */
	static __AWH_INLINE__ bool __awh_anchor_message__(const void * container, const size_t size, const uint64_t expires, uint8_t * message) noexcept {
		// Хэш контейнера
		uint8_t digest[ANCHOR_DIGEST];
		// Если хэш контейнера не посчитан
		if(!nts::digest::hash(nts::digest::hash_t::SHA256, nts::view_t(static_cast <const uint8_t *> (container), size), digest, sizeof(digest)))
			// Сообщение не собрано
			return false;
		// Записываем магию доказательства
		::memcpy(message, ANCHOR_MAGIC, (sizeof(ANCHOR_MAGIC) - 1));
		// Записываем издание доказательства
		message[sizeof(ANCHOR_MAGIC) - 1] = ANCHOR_VERSION;
		/**
		 * Записываем срок жизни от младшего октета к старшему
		 */
		for(size_t i = 0; i < sizeof(uint64_t); i++)
			// Записываем очередной октет срока жизни
			message[(sizeof(ANCHOR_MAGIC) + i)] = static_cast <uint8_t> ((expires >> (i * 8)) & 0xFF);
		// Записываем хэш контейнера
		::memcpy((message + sizeof(ANCHOR_MAGIC) + sizeof(uint64_t)), digest, sizeof(digest));
		// Сообщение собрано
		return true;
	}
	/**
	 * @brief Функция проверки доказательства срока жизни
	 *
	 * @param container буфер данных контейнера
	 * @param size      размер контейнера в октетах
	 * @param proof     буфер доказательства
	 * @param proofSize размер доказательства в октетах
	 * @param anchor    якорь срока жизни либо пустой указатель
	 * @return          признак того, что доказательство верно и срок не истёк
	 *
	 */
	static __AWH_INLINE__ bool __awh_anchor_verify__(const void * container, const size_t size, const void * proof, const size_t proofSize, awh::honey::anchor_t * anchor) noexcept {
		// Результат проверки
		bool result = false;
		// Данные доказательства
		const uint8_t * data = static_cast <const uint8_t *> (proof);
		// Если якоря нет либо доказательство короче сообщения с длиной подписи
		if((anchor == nullptr) || (data == nullptr) || (proofSize <= (ANCHOR_MESSAGE + sizeof(uint32_t))) || (::memcmp(data, ANCHOR_MAGIC, (sizeof(ANCHOR_MAGIC) - 1)) != 0) || (data[sizeof(ANCHOR_MAGIC) - 1] != ANCHOR_VERSION))
			// Доказательство не прошло проверку
			return false;
		// Длина подписи
		uint64_t length = 0;
		/**
		 * Читаем длину подписи от младшего октета к старшему
		 */
		for(size_t i = 0; i < sizeof(uint32_t); i++)
			// Дописываем очередной октет длины подписи
			length |= (static_cast <uint64_t> (data[(ANCHOR_MESSAGE + i)]) << (i * 8));
		// Срок жизни
		uint64_t expires = 0;
		/**
		 * Читаем срок жизни от младшего октета к старшему
		 */
		for(size_t i = 0; i < sizeof(uint64_t); i++)
			// Дописываем очередной октет срока жизни
			expires |= (static_cast <uint64_t> (data[(sizeof(ANCHOR_MAGIC) + i)]) << (i * 8));
		// Подпись доказательства
		const vector <uint8_t> signature((data + ANCHOR_MESSAGE + sizeof(uint32_t)), (data + proofSize));
		// Текущее время якоря
		uint64_t now = 0;
		// Сообщение доказательства
		uint8_t message[ANCHOR_MESSAGE];
		// Если длина подписи сошлась, подпись верна и срок не истёк
		if((length == signature.size()) && (length > 0) && ::__awh_anchor_message__(container, size, expires, message) && anchor->check(message, sizeof(message), signature) && anchor->now(now) && (now < expires))
			// Доказательство прошло проверку
			result = true;
		// Выводим результат
		return result;
	}
};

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
 * @brief Метод получения доказательства срока жизни
 *
 * @param container буфер данных контейнера
 * @param size      размер контейнера в октетах
 * @param expires   срок жизни в секундах
 * @param anchor    якорь срока жизни
 * @param proof     доказательство срока жизни
 * @return          признак того, что доказательство получено
 *
 */
bool awh::Honey::stamp(const void * container, const size_t size, const uint64_t expires, honey::anchor_t & anchor, vector <uint8_t> & proof) noexcept {
	// Результат получения доказательства
	bool result = false;
	// Подпись сообщения доказательства
	vector <uint8_t> signature;
	// Сообщение доказательства
	uint8_t message[ANCHOR_MESSAGE];
	// Очищаем доказательство
	proof.clear();
	// Если сообщение собрано и подпись получена
	if((container != nullptr) && (size > 0) && ::__awh_anchor_message__(container, size, expires, message) && anchor.sign(message, sizeof(message), signature) && !signature.empty() && (signature.size() <= 0xFFFFFFFF)){
		// Записываем сообщение доказательства
		proof.insert(proof.end(), message, (message + sizeof(message)));
		/**
		 * Записываем длину подписи от младшего октета к старшему
		 */
		for(size_t i = 0; i < sizeof(uint32_t); i++)
			// Дописываем очередной октет длины подписи
			proof.push_back(static_cast <uint8_t> ((signature.size() >> (i * 8)) & 0xFF));
		// Записываем подпись сообщения
		proof.insert(proof.end(), signature.begin(), signature.end());
		// Доказательство получено
		result = true;
	}
	// Выводим результат
	return result;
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
bool awh::Honey::read(const void * container, const size_t size, const string_view password, vector <uint8_t> & payload, const string_view verify, const void * proof, const size_t proofSize, honey::anchor_t * anchor) noexcept {
	// Результат чтения
	bool result = false;
	// Контейнер, извлечённый из каркаса
	vector <uint8_t> inner;
	// Разновидность каркаса
	honey::frame_t frame = honey::frame_t::NONE;
	// Если доказательство задано и не прошло проверку
	if((proof != nullptr) && (proofSize > 0) && !::__awh_anchor_verify__(container, size, proof, proofSize, anchor))
		// Читать контейнер нельзя
		return false;
	// Если файл разобран
	if(honey::unwrap(container, size, inner, frame)){
		// Если это голый контейнер
		if(frame == honey::frame_t::NONE)
			// Читаем контейнер
			result = honey::read(container, size, ::__awh_view_of__(password), payload, ::__awh_view_of__(verify));
		// Иначе читаем контейнер из каркаса
		else
			// Читаем контейнер
			result = honey::read(inner.data(), inner.size(), ::__awh_view_of__(password), payload, ::__awh_view_of__(verify));
	}
	// Выводим результат
	return result;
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
 * @param frame     разновидность открытого каркаса вокруг контейнера
 * @return          признак того, что контейнер записан
 *
 */
bool awh::Honey::write(const void * payload, const size_t length, const string_view password, vector <uint8_t> & container, const size_t limit, const uint32_t policy, const honey::params_t & params, const string_view secret, const honey::frame_t frame, const string_view decoy) noexcept {
	// Результат записи
	bool result = false;
	// Контейнер без каркаса
	vector <uint8_t> inner;
	// Буфер файла обманки
	vector <uint8_t> housing;
	// Очищаем файл
	container.clear();
	// Если файл обманки задан
	if(!decoy.empty())
		// Читаем файл обманки
		fs::readfile(decoy, 0x10000, [&housing](const void * buffer, const size_t size) noexcept -> void {
			// Данные очередной части файла
			const uint8_t * data = static_cast <const uint8_t *> (buffer);
			// Дописываем часть файла в буфер
			housing.insert(housing.end(), data, (data + size));
		});
	// Если контейнер записан и файл обманки прочитан
	if(honey::write(this->_profile, this->_model, payload, length, ::__awh_view_of__(password), inner, limit, policy, params, ::__awh_view_of__(secret)) && (decoy.empty() || !housing.empty())){
		// Если каркас не задан
		if((result = (frame == honey::frame_t::NONE)))
			// Отдаём голый контейнер
			container.swap(inner);
		// Иначе упаковываем контейнер в каркас
		else {
			// Если каркас не построен или файл не помещается в предел
			if(!(result = honey::wrap(frame, inner.data(), inner.size(), container, housing) && (container.size() <= limit)))
				// Очищаем файл
				container.clear();
		}
	}
	// Выводим результат
	return result;
}
/**
 * @brief Конструктор класса honey-контейнера
 *
 */
awh::Honey::Honey() noexcept :
 _ready(false), _binding(0),
 _profile(honey::profile_t::BINARY) {}
/**
 * @brief Деструктор класса honey-контейнера
 *
 */
awh::Honey::~Honey() noexcept = default;

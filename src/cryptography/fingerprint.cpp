/**
 * @file fingerprint.cpp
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
 * @brief Реализация отпечатков приветствия клиента
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартные заголовочные файлы
 */
#include <string>
#include <vector>
#include <memory>
#include <utility>

/**
 * Подключаем заголовочный файл модуля
 */
#include "../../include/cryptography/fingerprint.hpp"

/**
 * Подключаем внутренний заголовочный файл модуля
 */
#include "internal/fingerprint.hpp"

/**
 * Подписываемся на стандартное пространство имён
 */
using namespace std;

/**
 * @brief Функция получения склада отпечатков A-NTS
 *
 * @param source склад отпечатков приветствия клиента
 * @return       склад отпечатков A-NTS
 *
 */
const nts::fingerprint::store_t * awh::fingerprint::Access::store(const fingerprint::store_t * source) noexcept {
	// Если склад не передан
	if(source == nullptr)
		// Выводим пустоту
		return nullptr;
	// Выводим склад отпечатков A-NTS
	return &source->_impl->store;
}
/**
 * @brief Функция получения профиля отпечатка A-NTS
 *
 * @param source профиль отпечатка приветствия клиента
 * @return       профиль отпечатка A-NTS либо nullptr
 *
 */
const nts::fingerprint::profile_t * awh::fingerprint::Access::profile(const fingerprint::profile_t & source) noexcept {
	// Если тела профиля нет
	if(source._impl == nullptr)
		// Выводим пустоту
		return nullptr;
	// Выводим собственный либо заимствованный профиль A-NTS
	return (source._impl->owned ? &source._impl->own : source._impl->view);
}
/**
 * @brief Функция заимствования профиля отпечатка A-NTS
 *
 * @param target профиль отпечатка приветствия клиента, принимающий заимствование
 * @param source заимствуемый профиль отпечатка A-NTS
 *
 */
void awh::fingerprint::Access::borrow(awh::fingerprint::profile_t & target, const nts::fingerprint::profile_t * source) noexcept {
	// Если тела профиля нет
	if(target._impl == nullptr)
		// Заводим тело профиля
		target._impl = make_unique <profile_t::Impl> ();
	// Запоминаем заимствованный профиль A-NTS
	target._impl->view = source;
	// Собственный профиль больше не является действующим
	target._impl->owned = false;
}
/**
 * @brief Функция принятия профиля отпечатка A-NTS во владение
 *
 * @param target профиль отпечатка приветствия клиента, принимающий владение
 * @param source собственный профиль отпечатка A-NTS
 *
 */
void awh::fingerprint::Access::adopt(awh::fingerprint::profile_t & target, const nts::fingerprint::profile_t & source) noexcept {
	// Если тела профиля нет
	if(target._impl == nullptr)
		// Заводим тело профиля
		target._impl = make_unique <profile_t::Impl> ();
	// Запоминаем собственный профиль A-NTS
	target._impl->own = source;
	// Заимствованный профиль больше не является действующим
	target._impl->view = nullptr;
	// Профиль принадлежит самому объекту
	target._impl->owned = true;
}

/**
 * @brief Оператор присваивания перемещением
 *
 * @param other присваиваемый профиль отпечатка
 * @return      ссылка на текущий объект
 *
 */
awh::fingerprint::Profile & awh::fingerprint::Profile::operator = (profile_t && other) noexcept {
	// Если присваивается другой объект
	if(this != &other)
		// Забираем тело перемещаемого профиля
		this->_impl = ::move(other._impl);
	// Выводим ссылку на текущий объект
	return *this;
}
/**
 * @brief Оператор присваивания копированием
 *
 * @param other присваиваемый профиль отпечатка
 * @return      ссылка на текущий объект
 *
 */
awh::fingerprint::Profile & awh::fingerprint::Profile::operator=(const profile_t & other) noexcept {
	// Если присваивается другой объект
	if(this != &other){
		// Профиль отпечатка A-NTS присваиваемого объекта
		const nts::fingerprint::profile_t * source = Access::profile(other);
		// Если присваиваемый профиль имеет тело
		if(source != nullptr)
			// Заводим собственную копию профиля отпечатка A-NTS
			Access::adopt(*this, * source);
		// Иначе тела у профиля не остаётся
		else this->_impl.reset();
	}
	// Выводим ссылку на текущий объект
	return *this;
}
/**
 * @brief Конструктор перемещения
 *
 * @param other перемещаемый профиль отпечатка
 *
 */
awh::fingerprint::Profile::Profile(profile_t && other) noexcept : _impl(::move(other._impl)) {}
/**
 * @brief Конструктор копирования
 *
 * @param other копируемый профиль отпечатка
 *
 */
awh::fingerprint::Profile::Profile(const profile_t & other) noexcept : _impl(make_unique <Impl> ()) {
	// Профиль отпечатка A-NTS копируемого объекта
	const nts::fingerprint::profile_t * source = Access::profile(other);
	// Если копируемый профиль имеет тело
	if(source != nullptr)
		// Заводим собственную копию профиля отпечатка A-NTS
		Access::adopt(*this, * source);
}
/**
 * @brief Конструктор класса Профиль отпечатка приветствия клиента
 *
 */
awh::fingerprint::Profile::Profile() noexcept : _impl(make_unique <Impl> ()) {}
/**
 * @brief Деструктор класса Профиль отпечатка приветствия клиента
 *
 */
awh::fingerprint::Profile::~Profile() noexcept = default;

/**
 * @brief Конструктор структуры Отпечатки приветствия клиента
 *
 */
awh::fingerprint::Imprint::Imprint() noexcept :
 record(0), negotiated(0),
 ja3{""}, ja3hash{""},
 ja4{""}, ja4r{""}, ja4o{""},
 random{""}, session{""},
 peethash{""}, peetprint{""} {}

/**
 * @brief Метод получения числа профилей склада
 *
 * @return число профилей склада
 *
 */
size_t awh::fingerprint::Store::count() const noexcept {
	// Выводим число профилей склада
	return this->_impl->store.size();
}
/**
 * @brief Метод изъятия профиля из склада
 *
 * @param id опознаватель изымаемого профиля
 * @return   признак того, что профиль был и изъят
 *
 */
bool awh::fingerprint::Store::remove(const uint8_t id) noexcept {
	// Изымаем профиль из склада и выводим признак изъятия
	return this->_impl->store.remove(static_cast <nts::fingerprint::id_t> (id));
}
/**
 * @brief Метод добавления профиля в склад
 *
 * @param profile добавляемый профиль отпечатка
 * @return        опознаватель профиля, ноль при отказе
 *
 */
uint8_t awh::fingerprint::Store::add(const profile_t & profile) noexcept {
	// Профиль отпечатка A-NTS
	const nts::fingerprint::profile_t * source = Access::profile(profile);
	// Если профиль не задан
	if(source == nullptr)
		// Выводим отказ добавления профиля
		return 0;
	// Добавляем профиль в склад и выводим выданный опознаватель
	return static_cast <uint8_t> (this->_impl->store.add(* source));
}
/**
 * @brief Метод поиска профиля в складе по опознавателю
 *
 * @param id      опознаватель искомого профиля
 * @param profile накопитель, в который помещается найденный профиль
 * @return        признак того, что профиль найден
 *
 */
bool awh::fingerprint::Store::get(const uint8_t id, profile_t & profile) const noexcept {
	// Ищем профиль отпечатка в складе
	const nts::fingerprint::profile_t * found = this->_impl->store.get(static_cast <nts::fingerprint::id_t> (id));
	// Если профиль не найден
	if(found == nullptr)
		// Выводим отказ поиска профиля
		return false;
	// Заимствуем найденный профиль до ближайшей смены склада
	Access::borrow(profile, found);
	// Выводим положительный результат
	return true;
}
/**
 * @brief Метод получения перечня опознавателей склада
 *
 * @param ids накопитель, в который помещается перечень опознавателей в порядке добавления
 * @return    признак того, что перечень получен
 *
 */
bool awh::fingerprint::Store::list(vector <uint8_t> & ids) const noexcept {
	// Очищаем прежнее содержимое накопителя
	ids.clear();
	// Запрашиваем перечень опознавателей склада
	return (this->_impl->store.list(ids) == nts::fingerprint::error_t::NONE);
}
/**
 * @brief Метод снятия переносимого снимка склада
 *
 * @param data накопитель, в который помещается снимок склада
 * @return     признак того, что снимок снят
 *
 */
bool awh::fingerprint::Store::snapshot(vector <uint8_t> & data) const noexcept {
	// Снимок склада отпечатков
	vector <uint8_t> snapshot;
	// Снимаем переносимый снимок всего склада
	if(this->_impl->store.dump(snapshot) != nts::fingerprint::error_t::NONE)
		// Выводим отказ снятия снимка
		return false;
	// Замещаем содержимое накопителя снимком
	data = ::move(snapshot);
	// Выводим положительный результат
	return true;
}
/**
 * @brief Метод подъёма склада из переносимого снимка
 *
 * @param data разбираемый снимок склада
 * @param size размер снимка склада в октетах
 * @return     признак того, что склад поднят
 *
 */
bool awh::fingerprint::Store::load(const uint8_t * data, const size_t size) noexcept {
	// Если снимок склада передан некорректно
	if((data == nullptr) || (size == 0))
		// Выводим отказ подъёма склада
		return false;
	// Поднимаем склад из переносимого снимка
	return (this->_impl->store.load(nts::view_t(data, size)) == nts::fingerprint::error_t::NONE);
}
/**
 * @brief Конструктор класса склада отпечатков приветствия клиента
 *
 */
awh::fingerprint::Store::Store() noexcept : _impl(make_unique <Impl> ()) {}
/**
 * @brief Деструктор класса склада отпечатков приветствия клиента
 *
 */
awh::fingerprint::Store::~Store() noexcept = default;

/**
 * @brief Функция проверки того, что отпечатки похожи на отпечатки браузера
 *
 * @param imprint проверяемые отпечатки приветствия клиента
 * @return        признак похожести на браузер
 *
 */
bool awh::fingerprint::browser(const imprint_t & imprint) noexcept {
	// Отпечатки приветствия клиента A-NTS
	nts::fingerprint::imprint_t source;
	// Переносим строку JA3
	source.ja3 = imprint.ja3;
	// Переносим хеш строки JA3
	source.ja3hash = imprint.ja3hash;
	// Переносим отпечаток JA4
	source.ja4 = imprint.ja4;
	// Переносим отпечаток JA4_r
	source.ja4r = imprint.ja4r;
	// Переносим отпечаток JA4_o
	source.ja4o = imprint.ja4o;
	// Переносим случайное значение приветствия
	source.random = imprint.random;
	// Переносим опознаватель связи приветствия
	source.session = imprint.session;
	// Переносим хеш строки PeetPrint
	source.peethash = imprint.peethash;
	// Переносим строку PeetPrint
	source.peetprint = imprint.peetprint;
	// Переносим издание слоя записей
	source.record = imprint.record;
	// Переносим согласуемое издание
	source.negotiated = imprint.negotiated;
	// Выводим признак сходства отпечатков с обозревателем
	return nts::fingerprint::browser(source);
}
/**
 * @brief Функция печати профиля отпечатка в текст
 *
 * @param profile профиль отпечатка приветствия клиента
 * @param text    строка, в которую помещается печать профиля
 * @return        признак того, что профиль напечатан
 *
 */
bool awh::fingerprint::print(const profile_t & profile, string & text) noexcept {
	// Профиль отпечатка A-NTS
	const nts::fingerprint::profile_t * source = Access::profile(profile);
	// Если профиль не задан
	if(source == nullptr)
		// Выводим отказ печати профиля
		return false;
	// Печатаем профиль отпечатка в текст
	return (nts::fingerprint::print(* source, text) == nts::fingerprint::error_t::NONE);
}
/**
 * @brief Функция вычисления отпечатков профиля приветствия клиента
 *
 * @param profile профиль отпечатка приветствия клиента
 * @param result  накопитель, в который помещаются вычисленные отпечатки
 * @return        признак того, что отпечатки вычислены
 *
 */
bool awh::fingerprint::imprint(const profile_t & profile, imprint_t & result) noexcept {
	// Профиль отпечатка A-NTS
	const nts::fingerprint::profile_t * source = Access::profile(profile);
	// Если профиль не задан
	if(source == nullptr)
		// Выводим отказ вычисления отпечатков
		return false;
	// Отпечатки приветствия клиента A-NTS
	nts::fingerprint::imprint_t computed;
	// Вычисляем отпечатки профиля
	if(nts::fingerprint::imprint(* source, computed) != nts::fingerprint::error_t::NONE)
		// Выводим отказ вычисления отпечатков
		return false;
	// Переносим строку JA3
	result.ja3 = ::move(computed.ja3);
	// Переносим хеш строки JA3
	result.ja3hash = ::move(computed.ja3hash);
	// Переносим отпечаток JA4
	result.ja4 = ::move(computed.ja4);
	// Переносим отпечаток JA4_r
	result.ja4r = ::move(computed.ja4r);
	// Переносим отпечаток JA4_o
	result.ja4o = ::move(computed.ja4o);
	// Переносим случайное значение приветствия
	result.random = ::move(computed.random);
	// Переносим опознаватель связи приветствия
	result.session = ::move(computed.session);
	// Переносим хеш строки PeetPrint
	result.peethash = ::move(computed.peethash);
	// Переносим строку PeetPrint
	result.peetprint = ::move(computed.peetprint);
	// Переносим издание слоя записей
	result.record = computed.record;
	// Переносим согласуемое издание
	result.negotiated = computed.negotiated;
	// Выводим положительный результат
	return true;
}
/**
 * @brief Функция снятия переносимого снимка профиля отпечатка
 *
 * @param profile снимаемый профиль отпечатка приветствия клиента
 * @param data    накопитель, в который помещается снимок профиля
 * @return        признак того, что снимок снят
 *
 */
bool awh::fingerprint::snapshot(const profile_t & profile, vector <uint8_t> & data) noexcept {
	// Профиль отпечатка A-NTS
	const nts::fingerprint::profile_t * source = Access::profile(profile);
	// Если профиль не задан
	if(source == nullptr)
		// Выводим отказ снятия снимка
		return false;
	// Снимок профиля отпечатка
	vector <uint8_t> snapshot;
	// Снимаем переносимый снимок профиля
	if(nts::fingerprint::dump(* source, snapshot) != nts::fingerprint::error_t::NONE)
		// Выводим отказ снятия снимка
		return false;
	// Замещаем содержимое накопителя снимком
	data = ::move(snapshot);
	// Выводим положительный результат
	return true;
}
/**
 * @brief Функция подъёма профиля отпечатка из переносимого снимка
 *
 * @param data    разбираемый снимок профиля
 * @param size    размер снимка профиля в октетах
 * @param profile накопитель, в который помещается поднятый профиль
 * @return        признак того, что профиль поднят
 *
 */
bool awh::fingerprint::load(const uint8_t * data, const size_t size, profile_t & profile) noexcept {
	// Если снимок профиля передан некорректно
	if((data == nullptr) || (size == 0))
		// Выводим отказ подъёма профиля
		return false;
	// Поднятый профиль отпечатка A-NTS
	nts::fingerprint::profile_t loaded;
	// Поднимаем профиль из переносимого снимка
	if(nts::fingerprint::load(nts::view_t(data, size), loaded) != nts::fingerprint::error_t::NONE)
		// Выводим отказ подъёма профиля
		return false;
	// Принимаем поднятый профиль во владение объектом
	Access::adopt(profile, loaded);
	// Выводим положительный результат
	return true;
}

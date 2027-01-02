/**
 * @file vault.cpp
 * @date 2026-08-22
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
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартные заголовочные файлы
 */
#include <cstring>

/**
 * Заголовочные файлы библиотеки A-NTS
 */
#include <nts/sys/wipe.hpp>
#include <nts/sys/vault.hpp>
#include <nts/entropy/entropy.hpp>

/**
 * Подключаем заголовочные файлы проекта
 */
#include "../../include/sys/log.hpp"
#include "../../include/cryptography/vault.hpp"

/**
 * Если сборка идёт под DragonFly с подъёмом предела закреплённой памяти
 */
#if defined(__DragonFly__) && defined(AWH_BOOSTING_VAULT)
	/**
	 * Системные заголовочные файлы доступа к памяти ядра и счётчика страниц
	 */
	#include <fcntl.h>
	#include <kvm.h>
	#include <nlist.h>
	#include <sys/sysctl.h>

	/**
	 * Подключаем заголовочный файл средств операционной системы
	 */
	#include "../../include/sys/os.hpp"
#endif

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
	 * Пространство имён библиотеки
	 */
	using namespace awh;

	/**
	 * @brief Длина случайного ключа склада
	 *
	 * @details Ключ этот наружу не выдаётся и человеком не читается, оттого длина его выбрана
	 *          не удобством записи, а запасом стойкости.
	 *
	 */
	static constexpr size_t KEYSIZE = 32;

	/**
	 * @brief Функция получения случайных октетов
	 *
	 * @param buffer буфер под случайные октеты
	 * @param size   размер буфера
	 * @return       признак удавшегося набора
	 *
	 */
	static __AWH_INLINE__ bool __awh_entropy__(uint8_t * buffer, const size_t size) noexcept {
		// Выводим признак удавшегося набора случайных октетов
		return nts::entropy::bytes(buffer, size);
	}
	/**
	 * @brief Функция записи октетов шестнадцатеричным текстом
	 *
	 * @note Пароль средству шифрования передаётся текстом, а случайные октеты текстом
	 *       не являются: нулевой октет оборвал бы его посередине
	 *
	 * @param buffer случайные октеты
	 * @param size   размер буфера
	 * @return       текст шестнадцатеричной записи
	 *
	 */
	static __AWH_INLINE__ string __awh_hexify__(const uint8_t * buffer, const size_t size) noexcept {
		// Знаки шестнадцатеричной записи
		static constexpr const char DIGITS[] = "0123456789abcdef";
		// Текст шестнадцатеричной записи
		string result = "";
		// Отводим место под запись
		result.reserve(size * 2);
		/**
		 * Перебираем октеты буфера
		 */
		for(size_t i = 0; i < size; i++){
			// Записываем старший полуоктет
			result.push_back(DIGITS[(buffer[i] >> 4) & 0x0F]);
			// Записываем младший полуоктет
			result.push_back(DIGITS[buffer[i] & 0x0F]);
		}
		// Выводим текст шестнадцатеричной записи
		return result;
	}

	/**
	 * Если сборка идёт под DragonFly с подъёмом предела закреплённой памяти
	 */
	#if defined(__DragonFly__) && defined(AWH_BOOSTING_VAULT)
		/**
		 * @brief Функция подъёма общесистемного предела закреплённых страниц
		 *
		 * @details Ядро DragonFly 6.4 выставляет предел vm_page_max_wired единожды при
		 *          первой настройке pageout-демона как треть свободных страниц того
		 *          момента и более его не пересчитывает; ни sysctl, ни tunable у предела
		 *          нет. За месяцы работы ядро закрепляет больше этого числа, и mlock
		 *          отвечает EAGAIN всякому, включая root, на любом размере. Предел
		 *          поднимается записью одного числа в память ядра через kvm - иного
		 *          интерфейса у него нет. Подъём идёт только вверх и только до трети
		 *          всех страниц машины. Сам mlock на DragonFly доступен лишь root,
		 *          потому без прав суперпользователя подъём не делается вовсе
		 *
		 * @return признак того, что предел не ниже нужного
		 *
		 */
		static __AWH_INLINE__ bool __awh_wiredboost__() noexcept {
			// Если права суперпользователя не получены
			if(!os::isAdmin())
				// Выводим отказ подъёма
				return false;
			/**
			 * Выполняем перехват ошибок
			 */
			try {
				// Число всех страниц машины
				int32_t pages = 0;
				// Длина выданного значения
				size_t length = sizeof(pages);
				// Если число страниц не прочитано
				if(::sysctlbyname("vm.stats.vm.v_page_count", &pages, &length, nullptr, 0) != 0 || pages <= 0)
					// Выводим отказ подъёма
					return false;
				// Нужный предел: треть всех страниц машины
				const int32_t fresh = pages / 3;
				// Текст ошибки доступа к памяти ядра
				char error[1024];
				// Открываем доступ к памяти ядра на чтение и запись
				kvm_t * access = ::kvm_openfiles(nullptr, nullptr, nullptr, O_RDWR, error);
				// Если доступ не открыт
				if(access == nullptr){
					// Записываем отказ в журнал
					log::print("Vault wired boost: kernel memory access is unavailable", log::flag_t::WARNING);
					// Выводим отказ подъёма
					return false;
				}
				// Признак того, что предел не ниже нужного
				bool raised = false;
				// Таблица искомых символов ядра
				struct nlist symbols[2];
				// Ищем предел закреплённых страниц
				symbols[0].n_name = "vm_page_max_wired";
				// Завершаем таблицу символов
				symbols[1].n_name = nullptr;
				// Если символ предела найден
				if(::kvm_nlist(access, symbols) >= 0 && symbols[0].n_type != 0){
					// Текущее значение предела
					int32_t current = 0;
					// Если текущее значение прочитано и разумно
					if(::kvm_read(access, symbols[0].n_value, &current, sizeof(current)) == static_cast <ssize_t> (sizeof(current)) && current >= 0 && current < pages){
						// Если предел уже не ниже нужного
						if(current >= fresh)
							// Отмечаем, что подъём не требуется
							raised = true;
						// Если предел ниже нужного
						else {
							// Если новое значение записано
							if(::kvm_write(access, symbols[0].n_value, &fresh, sizeof(fresh)) == static_cast <ssize_t> (sizeof(fresh))){
								// Значение предела после записи
								int32_t check = 0;
								// Перечитываем записанное и сверяем
								raised = (::kvm_read(access, symbols[0].n_value, &check, sizeof(check)) == static_cast <ssize_t> (sizeof(check)) && check == fresh);
							}
						}
					}
				}
				// Закрываем доступ к памяти ядра
				::kvm_close(access);
				// Если предел не поднят
				if(!raised){
					// Записываем отказ в журнал
					log::print("Vault wired boost: wired pages limit was not raised", log::flag_t::WARNING);
					// Выводим отказ подъёма
					return false;
				}
				// Выводим успешность подъёма
				return true;
			/**
			 * Если возникает ошибка
			 */
			} catch(const exception & error) {
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					log::debug("%s", __PRETTY_FUNCTION__, {}, log::flag_t::CRITICAL, error.what());
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог
					log::print("%s", log::flag_t::CRITICAL, error.what());
				#endif
				// Выводим отказ подъёма
				return false;
			}
		}
	#endif
};

/**
 * @brief Метод получения размера тайны
 *
 * @return размер тайны в байтах
 *
 */
size_t awh::Vault::Handle::size() const noexcept {
	// Выводим размер тайны
	return this->_plain.size();
}
/**
 * @brief Метод получения признака удавшегося взятия
 *
 * @return признак удавшегося взятия
 *
 */
bool awh::Vault::Handle::valid() const noexcept {
	// Выводим признак удавшегося взятия
	return this->_valid;
}
/**
 * @brief Оператор переноса
 *
 * @param handle переносимая рукоять
 * @return       текущая рукоять
 *
 */
awh::Vault::Handle & awh::Vault::Handle::operator = (handle_t && handle) noexcept {
	// Если переносится не сама рукоять
	if(this != &handle){
		// Затираем открытый текст, лежавший в рукояти прежде
		if(!this->_plain.empty())
			// Затираем содержимое рукояти
			nts::sys::wipe(this->_plain.data(), this->_plain.size());
		// Переносим открытый текст тайны
		this->_plain = ::move(handle._plain);
		// Переносим признак удавшегося взятия
		this->_valid = handle._valid;
		// Отмечаем отданную рукоять негодной
		handle._valid = false;
		// Очищаем отданную рукоять
		handle._plain.clear();
	}
	// Выводим текущую рукоять
	return (* this);
}
/**
 * @brief Конструктор по умолчанию класса рукояти тайны
 *
 */
awh::Vault::Handle::Handle() noexcept : _valid(false) {}
/**
 * @brief Конструктор переноса
 *
 * @param handle переносимая рукоять
 *
 */
awh::Vault::Handle::Handle(handle_t && handle) noexcept :
 _valid(handle._valid), _plain(::move(handle._plain)) {
	// Отмечаем отданную рукоять негодной
	handle._valid = false;
	// Очищаем отданную рукоять
	handle._plain.clear();
}
/**
 * @brief Конструктор перемещения: заводит объект переносом (рукояти тайны)
 *
 * @param plain открытый текст тайны
 *
 */
awh::Vault::Handle::Handle(buffer_t && plain) noexcept :
 _valid(true), _plain(::move(plain)) {}
/**
 * @brief Деструктор класса рукояти тайны
 *
 */
awh::Vault::Handle::~Handle() noexcept {
	/**
	 * Затираем открытый текст немедля
	 *
	 * Затирание обещано и самой укрытой памятью - при возврате её распределителю, - но
	 * буфер вправе пережить рукоять переносом, а обещание рукояти гласит: открытый
	 * текст живёт лишь пока рукоять цела
	 */
	if(!this->_plain.empty())
		// Затираем содержимое рукояти
		nts::sys::wipe(this->_plain.data(), this->_plain.size());
}
/**
 * @brief Метод получения признака заведённого склада
 *
 * @return признак заведённого склада
 *
 */
bool awh::Vault::ready() const noexcept {
	// Выводим признак заведённого склада
	return this->_ready;
}
/**
 * @brief Метод получения сведений о состоявшейся защите памяти склада
 *
 * @return сведения о состоявшейся защите
 *
 */
const awh::Vault::shelter_t & awh::Vault::shelter() const noexcept {
	// Выводим сведения о состоявшейся защите
	return this->_shelter;
}
/**
 * @brief Метод укладки тайны на склад
 *
 * @param name название тайны
 * @param data содержимое тайны
 * @param size размер содержимого
 * @return     признак удавшейся укладки
 *
 */
bool awh::Vault::store(const string & name, const void * data, const size_t size) noexcept {
	/**
	 * @brief Охранник состава склада
	 *
	 * @note Замок ведётся лишь у склада, поделённого между потоками
	 *
	 * @details Склад, принадлежащий одному потоку, делить не с кем, и замок на горячем пути
	 *          стоил бы дороже того, что стережёт. Стережёт он СОГЛАСОВАННОСТЬ СОСТАВА, а не
	 *          страницы: доступность области считает сам распределитель.
	 *
	 */
	unique_lock <std::mutex> lock(this->_mutex, std::defer_lock);
	// Если склад делится между потоками
	if(this->_threading == threading_t::SHARED)
		// Берём замок состава склада
		lock.lock();
	// Если склад заведён не был либо название тайны не задано
	if(!this->ready() || name.empty())
		// Отвечаем отказом
		return false;
	// Если содержимое не передано, а размер его заявлен
	if((data == nullptr) && (size > 0))
		// Отвечаем отказом
		return false;
	// Шифротекст тайны
	vector <char> cipher;
	// Шифруем содержимое тайны
	if(!this->_crypto.encrypt(data, size, cipher, awh::Crypto::hash_t::SHA256, awh::Crypto::cipher_t::AES256)){
		// Затираем то, что успело лечь в буфер
		if(!cipher.empty())
			// Затираем буфер шифротекста
			nts::sys::wipe(cipher.data(), cipher.size());
		// Отвечаем отказом
		return false;
	}
	/**
	 * @brief Выполняем поиск прежней тайны того же названия
	 *
	 * @note Прежний шифротекст затирается ПРЕЖДЕ перезаписи
	 *
	 * @details Перенос поверх прежнего значения возвращает старый буфер куче незатёртым, и
	 *          шифротекст, снятый со склада перезаписью, остался бы лежать в памяти - тогда
	 *          как снятие через `erase` и роспуск склада его затирают. Перезапись была
	 *          единственным путём, каким содержимое покидало склад нетронутым.
	 *
	 */
	auto i = this->_secrets.find(name);
	// Если тайна того же названия на складе уже лежит
	if((i != this->_secrets.end()) && !i->second.empty())
		// Затираем прежний шифротекст тайны
		nts::sys::wipe(i->second.data(), i->second.size());
	// Укладываем шифротекст тайны на склад
	this->_secrets[name] = ::move(cipher);
	// Отвечаем успехом
	return true;
}
/**
 * @brief Метод укладки тайны на склад из приёмника тайн
 *
 * @param name   название тайны
 * @param vessel приёмник с содержимым тайны
 * @return       признак удавшейся укладки
 *
 */
bool awh::Vault::store(const string & name, alloc::vessel_t & vessel) noexcept {
	// Признак удавшейся укладки
	bool result = false;
	/**
	 * @brief Содержимое берётся из защищённой области приёмника
	 *
	 * @details Обращение через обработчик здесь не удобство, а суть дела: приёмник раскрывает
	 *          область лишь на время вызова и запечатывает её обратно сам, и содержимое нигде
	 *          не ложится вместилищем языка по дороге.
	 *
	 */
	static_cast <void> (vessel.apply([this, &name, &result](const uint8_t * data, const size_t size) noexcept -> void {
		// Укладываем содержимое приёмника на склад
		result = this->store(name, static_cast <const void *> (data), size);
	}));
	// Выводим признак удавшейся укладки
	return result;
}
/**
 * @brief Метод взятия тайны со склада
 *
 * @param name название тайны
 * @return     рукоять тайны
 *
 */
awh::Vault::handle_t awh::Vault::borrow(const string & name) noexcept {
	/**
	 * @brief Охранник состава склада
	 *
	 * @note Замок ведётся лишь у склада, поделённого между потоками
	 *
	 * @details Склад, принадлежащий одному потоку, делить не с кем, и замок на горячем пути
	 *          стоил бы дороже того, что стережёт. Стережёт он СОГЛАСОВАННОСТЬ СОСТАВА, а не
	 *          страницы: доступность области считает сам распределитель.
	 *
	 */
	unique_lock <std::mutex> lock(this->_mutex, std::defer_lock);
	// Если склад делится между потоками
	if(this->_threading == threading_t::SHARED)
		// Берём замок состава склада
		lock.lock();
	// Если склад заведён не был
	if(!this->ready())
		// Выводим негодную рукоять
		return handle_t();
	// Выполняем поиск тайны на складе
	auto i = this->_secrets.find(name);
	// Если тайна на складе не найдена
	if(i == this->_secrets.end())
		// Выводим негодную рукоять
		return handle_t();
	/**
	 * @brief Открытый текст ложится в УКРЫТУЮ память
	 *
	 * @details Обычное хранилище языка отдало бы его в общую кучу - оттуда он ушёл бы в
	 *          подкачку и попал бы в снимок памяти при падении, то есть ровно туда, ради чего
	 *          склад и заведён.
	 *
	 */
	buffer_t plain;
	// Расшифровываем содержимое тайны
	if(!this->_crypto.decrypt(i->second.data(), i->second.size(), plain, awh::Crypto::hash_t::SHA256, awh::Crypto::cipher_t::AES256)){
		// Затираем то, что успело лечь в буфер
		if(!plain.empty())
			// Затираем буфер открытого текста
			nts::sys::wipe(plain.data(), plain.size());
		// Выводим негодную рукоять
		return handle_t();
	}
	// Выводим рукоять тайны
	return handle_t(::move(plain));
}
/**
 * @brief Метод снятия тайны со склада
 *
 * @param name название тайны
 * @return     признак снятой тайны
 *
 */
bool awh::Vault::erase(const string & name) noexcept {
	/**
	 * @brief Охранник состава склада
	 *
	 * @note Замок ведётся лишь у склада, поделённого между потоками
	 *
	 * @details Склад, принадлежащий одному потоку, делить не с кем, и замок на горячем пути
	 *          стоил бы дороже того, что стережёт. Стережёт он СОГЛАСОВАННОСТЬ СОСТАВА, а не
	 *          страницы: доступность области считает сам распределитель.
	 *
	 */
	unique_lock <std::mutex> lock(this->_mutex, std::defer_lock);
	// Если склад делится между потоками
	if(this->_threading == threading_t::SHARED)
		// Берём замок состава склада
		lock.lock();
	// Выполняем поиск тайны на складе
	auto i = this->_secrets.find(name);
	// Если тайна на складе не найдена
	if(i == this->_secrets.end())
		// Отвечаем отказом
		return false;
	// Затираем шифротекст тайны прежде снятия
	if(!i->second.empty())
		// Затираем буфер шифротекста
		nts::sys::wipe(i->second.data(), i->second.size());
	// Снимаем тайну со склада
	this->_secrets.erase(i);
	// Отвечаем успехом
	return true;
}
/**
 * @brief Метод снятия шифротекста тайны
 *
 * @param name   название тайны
 * @param cipher буфер, куда ложится шифротекст
 * @return       признак снятого шифротекста
 *
 */
bool awh::Vault::sealed(const string & name, vector <char> & cipher) const noexcept {
	/**
	 * @brief Охранник состава склада
	 *
	 * @note Замок ведётся лишь у склада, поделённого между потоками
	 *
	 * @details Склад, принадлежащий одному потоку, делить не с кем, и замок на горячем пути
	 *          стоил бы дороже того, что стережёт. Стережёт он СОГЛАСОВАННОСТЬ СОСТАВА, а не
	 *          страницы: доступность области считает сам распределитель.
	 *
	 */
	unique_lock <std::mutex> lock(this->_mutex, std::defer_lock);
	// Если склад делится между потоками
	if(this->_threading == threading_t::SHARED)
		// Берём замок состава склада
		lock.lock();
	// Выполняем поиск тайны на складе
	auto i = this->_secrets.find(name);
	// Если тайна на складе не найдена
	if(i == this->_secrets.end())
		// Отвечаем отказом
		return false;
	// Записываем шифротекст тайны
	cipher = i->second;
	// Отвечаем успехом
	return true;
}
/**
 * @brief Метод проверки наличия тайны на складе
 *
 * @param name название тайны
 * @return     признак наличия тайны
 *
 */
bool awh::Vault::has(const string & name) const noexcept {
	/**
	 * @brief Охранник состава склада
	 *
	 * @note Замок ведётся лишь у склада, поделённого между потоками
	 *
	 * @details Склад, принадлежащий одному потоку, делить не с кем, и замок на горячем пути
	 *          стоил бы дороже того, что стережёт. Стережёт он СОГЛАСОВАННОСТЬ СОСТАВА, а не
	 *          страницы: доступность области считает сам распределитель.
	 *
	 */
	unique_lock <std::mutex> lock(this->_mutex, std::defer_lock);
	// Если склад делится между потоками
	if(this->_threading == threading_t::SHARED)
		// Берём замок состава склада
		lock.lock();
	// Выводим признак наличия тайны на складе
	return (this->_secrets.find(name) != this->_secrets.end());
}
/**
 * @brief Метод получения числа тайн на складе
 *
 * @return число тайн на складе
 *
 */
size_t awh::Vault::count() const noexcept {
	/**
	 * @brief Охранник состава склада
	 *
	 * @note Замок ведётся лишь у склада, поделённого между потоками
	 *
	 * @details Склад, принадлежащий одному потоку, делить не с кем, и замок на горячем пути
	 *          стоил бы дороже того, что стережёт. Стережёт он СОГЛАСОВАННОСТЬ СОСТАВА, а не
	 *          страницы: доступность области считает сам распределитель.
	 *
	 */
	unique_lock <std::mutex> lock(this->_mutex, std::defer_lock);
	// Если склад делится между потоками
	if(this->_threading == threading_t::SHARED)
		// Берём замок состава склада
		lock.lock();
	// Выводим число тайн на складе
	return this->_secrets.size();
}
/**
 * @brief Метод получения склада, общего на процесс
 *
 * @return склад, общий на процесс
 *
 */
awh::Vault & awh::Vault::shared() noexcept {
	/**
	 * @brief Заводится склад при первом обращении и живёт до конца работы программы
	 *
	 * @details Заведение это потокобезопасно само по себе: языком положено, что статический
	 *          объект внутри хода заводится единожды, а прочие потоки ждут окончания заведения.
	 *
	 */
	static vault_t vault(alloc::secrecy_t::STRICT, threading_t::SHARED);
	// Выводим склад, общий на процесс
	return vault;
}
/**
 * @brief Метод получения склада, своего у каждого потока
 *
 * @return склад, свой у каждого потока
 *
 */
awh::vault_t & awh::Vault::local() noexcept {
	/**
	 * @brief Свой склад у каждого потока замка не ведёт: делить его не с кем
	 *
	 * @details Память тем взята по числу потоков, обратившихся к нему, - это и есть плата за
	 *          снятие замка с горячего пути, и назначена она намеренно.
	 *
	 */
	static thread_local vault_t vault(alloc::secrecy_t::STRICT, threading_t::LOCAL);
	// Выводим склад, свой у текущего потока
	return vault;
}
/**
 * @brief Конструктор класса склада тайн
 *
 * @param secrecy   строгость склада
 * @param threading вид многопоточности склада
 *
 */
awh::Vault::Vault(const alloc::secrecy_t secrecy, const threading_t threading) noexcept :
 _ready(false), _threading(threading), _secrecy(secrecy) {
	/**
	 * @brief Спрашиваем у распределителя, какая защита состоялась НА ДЕЛЕ
	 *
	 * @details Спрашивается это единожды при заведении склада пробной выдачей: обещания у
	 *          систем разные, а само хранилище языка спросить об этом неоткуда - оно передаёт
	 *          распределителю пустоту вместо сведений. Не спроси склад здесь, о молчаливом
	 *          понижении защиты не узнал бы никто.
	 *
	 */
	{
		/**
		 * Если сборка идёт под DragonFly с подъёмом предела закреплённой памяти:
		 * поднимаем предел ДО пробной выдачи, иначе проба откажет по пределу ядра
		 */
		#if defined(__DragonFly__) && defined(AWH_BOOSTING_VAULT)
			// Поднимаем общесистемный предел закреплённых страниц
			::__awh_wiredboost__();
		#endif
		// Устанавливаем требование укрытия по строгости склада
		nts::sys::vault_t::instance().demand(this->_secrecy == alloc::secrecy_t::STRICT);
		// Выполняем пробную укрытую выдачу
		void * probe = nts::sys::vault_t::instance().take(KEYSIZE);
		// Если пробная выдача удалась
		if(probe != nullptr)
			// Возвращаем пробную выдачу хранилищу
			nts::sys::vault_t::instance().give(probe, KEYSIZE);
		// Снимаем сведения о состоявшейся защите памяти
		const nts::sys::shelter_t shelter = nts::sys::vault_t::instance().shelter();
		// Переносим признак запрета подкачки
		this->_shelter.wired = shelter.wired;
		// Переносим признак затёртости у потомка процесса
		this->_shelter.forked = shelter.forked;
		// Переносим признак укрытия от снимков памяти
		this->_shelter.hidden = shelter.hidden;
	}
	/**
	 * @brief Строгий склад отвечает отказом, не получив обещанной защиты
	 *
	 * @details Молчаливое понижение защиты хуже честного отказа: заводящий склад вправе знать,
	 *          что тайны его уйдут в подкачку, ПРЕЖДЕ чем он туда что-то положит. Судится это
	 *          запретом подкачки, а не укрытием от снимка: укрытие даётся не всюду, и требовать
	 *          его значило бы закрыть склад на системах, где защита лишь ниже, а не отсутствует.
	 *
	 */
	if(!this->_shelter.wired){
		// Если склад заведён строгим
		if(this->_secrecy == alloc::secrecy_t::STRICT){
			// Записываем отказ заведения в журнал
			log::print("Vault is not prepared: memory locking is unavailable, strict vault refuses to hold the secrets", log::flag_t::CRITICAL);
			// Склад заведённым не отмечаем: работать он отказывается целиком
			return;
		}
		// Записываем понижение защиты в журнал
		log::print("Vault: memory locking is unavailable, the secrets may reach the swap", log::flag_t::WARNING);
	}
	// Случайный ключ склада
	uint8_t key[KEYSIZE];
	// Случайная соль склада
	uint8_t salt[KEYSIZE];
	/**
	 * @brief Ключ берётся случайным при заведении склада
	 *
	 * @details Пароля, заданного человеком, здесь нет намеренно: склад переживает лишь работу
	 *          программы, и хранить его между запусками нечем.
	 *
	 */
	if(::__awh_entropy__(key, sizeof(key)) && ::__awh_entropy__(salt, sizeof(salt))){
		// Записываем ключ шестнадцатеричным текстом
		string password = ::__awh_hexify__(key, sizeof(key));
		// Записываем соль шестнадцатеричным текстом
		string flavour = ::__awh_hexify__(salt, sizeof(salt));
		// Устанавливаем соль шифрования
		this->_crypto.salt(flavour);
		// Устанавливаем пароль шифрования
		this->_crypto.password(password);
		// Затираем текст пароля: средство шифрования вывело из него ключ и в тексте больше не нуждается
		nts::sys::wipe(&password[0], password.size());
		// Затираем текст соли
		nts::sys::wipe(&flavour[0], flavour.size());
		// Отмечаем склад заведённым
		this->_ready = true;
	/**
	 * Если случайного ключа взять неоткуда
	 */
	} else
		// Выводим сообщение об ошибке
		log::print("Vault is not prepared: the source of randomness is not available", log::flag_t::CRITICAL);
	// Затираем случайные октеты
	nts::sys::wipe(key, sizeof(key));
	// Затираем случайные октеты соли
	nts::sys::wipe(salt, sizeof(salt));
}
/**
 * @brief Деструктор класса склада тайн
 *
 */
awh::Vault::~Vault() noexcept {
	/**
	 * Перебираем тайны склада
	 */
	for(auto & item : this->_secrets){
		// Затираем шифротекст тайны
		if(!item.second.empty())
			// Затираем буфер шифротекста
			nts::sys::wipe(item.second.data(), item.second.size());
	}
}

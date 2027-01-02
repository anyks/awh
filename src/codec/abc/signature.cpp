/**
 * @file signature.cpp
 * @date 2026-08-19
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
 * @brief Файл реализации подписи владельца бинарного контейнера ABC
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартные заголовочные файлы
 */
#include <limits>
#include <cstring>

/**
 * Подключаем заголовочный файл проекта
 */
#include "../../../include/sys/log.hpp"

/**
 * Подключаем заголовочный файл кадра контейнера: свёртка листа снимает учётный
 * разряд мусора с признаков кадра, и знать о них дереву приходится
 */
#include "../../../include/codec/abc/chunk.hpp"

/**
 * Подключаем заголовочный файл модуля
 */
#include "../../../include/codec/abc/signature.hpp"

/**
 * Используем стандартное пространство имён
 */
using namespace std;

/**
 * @brief Пространство имён работ, доступных лишь этому файлу
 *
 */
namespace {
	/**
	 * Пространство имён библиотеки
	 */
	using namespace awh;

	/**
	 * @brief Приставка свёртки листа дерева
	 *
	 */
	constexpr uint8_t __awh_leaf__ = 0x00;
	/**
	 * @brief Приставка свёртки узла дерева
	 *
	 */
	constexpr uint8_t __awh_node__ = 0x01;
	/**
	 * @brief Вид хэш-суммы дерева свёрток
	 *
	 */
	constexpr crypto_t::hash_t __awh_digest__ = crypto_t::hash_t::SHA256;
};

/**
 * @brief Метод установки модуля шифрования
 *
 * @param value устанавливаемый модуль шифрования, ноль - снятие модуля
 *
 */
void awh::codec::abc::Merkle::crypto(const crypto_t * value) noexcept {
	// Выполняем установку модуля шифрования
	this->_crypto = value;
}
/**
 * @brief Метод внесения кадра свёрткой в дерево
 *
 * @param buffer буфер октетов вносимого кадра
 * @param size   размер октетов вносимого кадра
 * @return       признак успешного внесения
 *
 */
bool awh::codec::abc::Merkle::add(const void * buffer, const size_t size) noexcept {
	/**
	 * Если модуль шифрования не отдан либо кадр не передан
	 */
	if((this->_crypto == nullptr) || (buffer == nullptr) || (size == 0) || (size == numeric_limits <size_t>::max())){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("ABC: %s", __PRETTY_FUNCTION__, {buffer, size}, log::flag_t::WARNING, "Merkle tree: the module of the encryption or the chunk is not given");
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("ABC: %s", log::flag_t::WARNING, "Merkle tree: the module of the encryption or the chunk is not given");
		#endif
		// Объявляем отказ
		return false;
	}
	/**
	 * Выполняем сборку буфера свёртки листа с приставкой: без приставки узел
	 * можно было бы выдать за лист, а лист за узел
	 */
	vector <uint8_t> payload;
	// Выполняем заведение места под буфер свёртки листа
	payload.reserve(size + 1);
	// Выполняем внесение приставки свёртки листа
	payload.push_back(__awh_leaf__);
	// Выполняем внесение октетов вносимого кадра
	payload.insert(payload.end(), reinterpret_cast <const uint8_t *> (buffer), reinterpret_cast <const uint8_t *> (buffer) + size);
	/**
	 * Выполняем снятие разряда мусора с признаков кадра перед выработкой свёртки
	 *
	 * @details Разряд этот УЧЁТНЫЙ, а не содержательный: им фиксация метит прежнее
	 *          оглавление, обращённое в мусор, правкою одного октета внутри уже
	 *          подписанного тела. Свёртка, следующая за ним, ломала подпись ПРЕЖНЕГО
	 *          поколения при целых записях: обрыв фиксации сразу после пометки оставлял
	 *          контейнер, где все записи читаются, а подпись не сходится.
	 *
	 * @note Порядком записи это не лечится - испробовано и отвергнуто замером: пометка
	 *       последней спасает прежнее поколение, но ломает подпись у ФИКСАЦИИ УДАВШЕЙСЯ,
	 *       ибо свёртка снимается с кадра непомеченным, а на носителе он помечен
	 *
	 * @note Дерево это сводит КАДРЫ контейнера и ничего иного, оттого снятие разряда
	 *       стоит здесь, у единственного места выработки свёртки листа, а не у мест
	 *       внесения, каковых ВОСЕМЬ - сочтено 07.09.2026 розыском `merkle.add(` по
	 *       исходникам `src/codec/abc`: два у контейнера, пять у правщика и одно здесь.
	 *       Прежняя запись числила их шестью
	 *
	 */
	if(size > CHUNK_FLAGS)
		// Выполняем снятие разряда мусора с признаков вносимого кадра
		payload[1 + CHUNK_FLAGS] = static_cast <uint8_t> (payload[1 + CHUNK_FLAGS] & ~CHUNK_WASTE);
	// Выполняем выработку свёртки листа дерева
	vector <uint8_t> result = this->_crypto->hash <vector <uint8_t>, vector <uint8_t>> (payload, __awh_digest__, crypto_t::format_t::RAW);
	/**
	 * Если свёртка листа выработана не той длины
	 *
	 * @note Заслон ПОСЛЕДНЕЙ РУКИ наравне с близнецом своим у свёртки узла: вид свёртки
	 *       задан постоянной `__awh_digest__` и равен SHA256, а та выдаёт ровно `DIGEST_LENGTH`
	 *       октетов всегда. Условие достижимо лишь отказом самой подсистемы шифрования,
	 *       поддельной у набора нет, - оттого сплошной щуп 17.09.2026 нашёл молчащими оба.
	 *       Убирать нельзя: свёртка иной длины легла бы в дерево, и корень сошёлся бы не с
	 *       тем, а беду искали бы в подписи
	 *
	 */
	if(result.size() != DIGEST_LENGTH){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("ABC: %s", __PRETTY_FUNCTION__, {buffer, size}, log::flag_t::WARNING, "Merkle tree: the digest of a leaf is of a wrong length");
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("ABC: %s", log::flag_t::WARNING, "Merkle tree: the digest of a leaf is of a wrong length");
		#endif
		// Объявляем отказ
		return false;
	}
	// Выполняем внесение свёртки листа в дерево
	this->_leaves.push_back(::move(result));
	// Выводим признак успешного внесения кадра
	return true;
}
/**
 * @brief Метод сведения дерева к корню с приданной свёрткой
 *
 * @param result буфер, куда следует положить корень дерева
 * @param buffer буфер октетов приданного кадра
 * @param size   размер октетов приданного кадра
 * @return       признак успешно сведённого дерева
 *
 */
bool awh::codec::abc::Merkle::root(vector <uint8_t> & result, const void * buffer, const size_t size) const noexcept {
	// Независимая копия входа, лежащего в выходном буфере
	vector <uint8_t> copied;
	// Если вход лежит в выходном буфере
	if((buffer != nullptr) && (size > 0) && !result.empty()){
		// Выполняем получение адреса входа
		const uintptr_t address = reinterpret_cast <uintptr_t> (buffer);
		// Выполняем получение адреса начала выходного буфера
		const uintptr_t begin = reinterpret_cast <uintptr_t> (result.data());
		// Если адрес входа принадлежит выходному буферу
		if((address >= begin) && (address < (begin + result.size()))){
			// Выполняем копирование входа до очистки выходного буфера
			copied.assign(reinterpret_cast <const uint8_t *> (buffer), (reinterpret_cast <const uint8_t *> (buffer) + size));
			// Перенаправляем чтение входа в независимую копию
			buffer = copied.data();
		}
	}
	// Выполняем очистку буфера корня дерева
	result.clear();
	/**
	 * Если модуль шифрования не отдан либо приданный кадр не передан
	 *
	 * @note Заслон этот ИЗБЫТОЧЕН, и это измерено, а не выведено: щуп нужности 07.09.2026
	 *       обесточил его, и не покраснело ничего. Причина в том, что внесение кадра ниже
	 *       (`merkle.add`) отвергает ровно те же три условия само, и отказ приходит от
	 *       него. Держится заслон ради ВНЯТНОСТИ доклада: свой довод называет беду прямо,
	 *       а нижний говорит лишь о внесении кадра
	 *
	 * @note Договор трёхдоводного сведения закреплён проверкою
	 *       `SignatureFixture.MerkleRootWithAnAppendedChunkRefusesWithoutItsGear`. Она
	 *       стережёт ОТКАЗ, а не этот заслон: обесточение его проверку не красит, ибо
	 *       отказывает нижний. Прежде на дорогу эту ссылались проверкою внесения кадра,
	 *       и довод был шире правды - трёхдоводного сведения без оснастки не звал никто
	 *
	 */
	if((this->_crypto == nullptr) || (buffer == nullptr) || (size == 0) || (size == numeric_limits <size_t>::max())){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("ABC: %s", __PRETTY_FUNCTION__, {buffer, size}, log::flag_t::WARNING, "Merkle tree: the module of the encryption or the appended chunk is not given");
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("ABC: %s", log::flag_t::WARNING, "Merkle tree: the module of the encryption or the appended chunk is not given");
		#endif
		// Объявляем отказ
		return false;
	}
	// Дерево свёрток с приданным кадром
	merkle_t merkle;
	// Выполняем установку модуля шифрования дереву свёрток
	merkle.crypto(this->_crypto);
	// Выполняем перенесение свёрток нынешнего дерева
	merkle._leaves = this->_leaves;
	/**
	 * Если внести приданный кадр свёрткой в дерево не вышло
	 */
	if(!merkle.add(buffer, size))
		// Выводим признак неудачного сведения дерева
		return false;
	// Выводим результат сведения дерева с приданной свёрткой к корню
	return merkle.root(result);
}
/**
 * @brief Метод сведения дерева к корню
 *
 * @param result буфер, куда следует положить корень дерева
 * @return       признак успешно сведённого дерева
 *
 */
bool awh::codec::abc::Merkle::root(vector <uint8_t> & result) const noexcept {
	// Выполняем очистку буфера корня дерева
	result.clear();
	/**
	 * Если модуль шифрования не отдан либо кадров в дереве нет
	 */
	if((this->_crypto == nullptr) || this->_leaves.empty()){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем отказ в журнал работы
			log::debug("ABC: %s", __PRETTY_FUNCTION__, {}, log::flag_t::WARNING, "Merkle tree: the module of the encryption is not given or the tree is empty");
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем отказ в журнал работы
			log::print("ABC: %s", log::flag_t::WARNING, "Merkle tree: the module of the encryption is not given or the tree is empty");
		#endif
		// Объявляем отказ
		return false;
	}
	// Свёртки нынешнего яруса дерева
	vector <vector <uint8_t>> tier = this->_leaves;
	/**
	 * Выполняем сведение ярусов дерева, покуда свёртка не останется одна
	 */
	while(tier.size() > 1){
		// Свёртки яруса, следующего за нынешним
		vector <vector <uint8_t>> next;
		// Выполняем заведение места под свёртки следующего яруса
		next.reserve((tier.size() + 1) / 2);
		/**
		 * Выполняем перебор свёрток нынешнего яруса парами
		 */
		for(size_t i = 0; i < tier.size(); i += 2){
			/**
			 * Если пары свёртке не досталось, поднимаем её ярусом выше как есть.
			 *
			 * Сдваивать её саму с собой нельзя: сдваивание позволяет двум разным
			 * чередам кадров дать один корень
			 */
			if((i + 1) >= tier.size()){
				// Выполняем поднятие свёртки на ярус выше
				next.push_back(tier.at(i));
				// Прекращаем перебор свёрток нынешнего яруса
				break;
			}
			// Буфер свёртки узла дерева
			vector <uint8_t> payload;
			// Выполняем заведение места под буфер свёртки узла
			payload.reserve((DIGEST_LENGTH * 2) + 1);
			// Выполняем внесение приставки свёртки узла
			payload.push_back(__awh_node__);
			// Выполняем внесение свёртки левой ветви узла
			payload.insert(payload.end(), tier.at(i).begin(), tier.at(i).end());
			// Выполняем внесение свёртки правой ветви узла
			payload.insert(payload.end(), tier.at(i + 1).begin(), tier.at(i + 1).end());
			// Выполняем выработку свёртки узла дерева
			vector <uint8_t> node = this->_crypto->hash <vector <uint8_t>, vector <uint8_t>> (payload, __awh_digest__, crypto_t::format_t::RAW);
			/**
			 * Если свёртка узла выработана не той длины
			 */
			if(node.size() != DIGEST_LENGTH){
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем отказ в журнал работы
					log::debug("ABC: %s", __PRETTY_FUNCTION__, {}, log::flag_t::WARNING, "Merkle tree: the digest of a node is of a wrong length");
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем отказ в журнал работы
					log::print("ABC: %s", log::flag_t::WARNING, "Merkle tree: the digest of a node is of a wrong length");
				#endif
				// Объявляем отказ
				return false;
			}
			// Выполняем внесение свёртки узла в следующий ярус
			next.push_back(::move(node));
		}
		// Выполняем переход к следующему ярусу дерева
		tier = ::move(next);
	}
	// Выполняем выдачу корня сведённого дерева
	result = tier.front();
	// Выводим признак успешно сведённого дерева
	return true;
}
/**
 * @brief Метод извлечения количества внесённых кадров
 *
 * @return количество внесённых кадров
 *
 */
size_t awh::codec::abc::Merkle::leaves() const noexcept {
	// Выводим количество внесённых кадров
	return this->_leaves.size();
}
/**
 * @brief Метод очистки дерева свёрток
 *
 */
void awh::codec::abc::Merkle::clear() noexcept {
	// Выполняем очистку свёрток кадров контейнера
	this->_leaves.clear();
}
/**
 * @brief Функция подбора вида хэш-суммы под вид подписи
 *
 * @param kind вид подписи владельца контейнера
 * @param hash желаемый вид хэш-суммы
 * @return     вид хэш-суммы, годный виду подписи
 *
 */
awh::crypto_t::hash_t awh::codec::abc::digest(const crypto_t::signature_t kind, const crypto_t::hash_t hash) noexcept {
	/**
	 * Определяем вид подписи владельца контейнера
	 */
	switch(static_cast <uint8_t> (kind)){
		/**
		 * Если подпись выработана схемой Ed25519 либо по ГОСТ, хэш-сумма не задаётся:
		 * у первой её нет вовсе, у второй она предписана самой схемой
		 */
		case static_cast <uint8_t> (crypto_t::signature_t::GOST):
		case static_cast <uint8_t> (crypto_t::signature_t::ED25519):
		case static_cast <uint8_t> (crypto_t::signature_t::GOST512):
			/**
			 * @note Ветвь `GOST512` прибавлена к перечню 01.09.2026 и поведения НЕ
			 *       меняет: прежде вид этот уходил в выдачу по умолчанию, дающую то же
			 *       отсутствие хэша. Проверено снятием ветви - набор остаётся зелёным.
			 *       Стоит она здесь ради полноты перечня: вид, в перечне не названный,
			 *       читается забытым, и разбор кода к нему возвращается снова и снова
			 *
			 */
			return crypto_t::hash_t::NONE;
		/**
		 * Если подпись выработана схемой RSA либо ECDSA, хэш-сумма обязательна
		 */
		case static_cast <uint8_t> (crypto_t::signature_t::RSA):
		case static_cast <uint8_t> (crypto_t::signature_t::ECDSA):
			// Выводим желаемый вид хэш-суммы, а при отсутствии его - вид по умолчанию
			return ((hash == crypto_t::hash_t::NONE) ? crypto_t::hash_t::SHA256 : hash);
	}
	// Выводим отсутствие вида хэш-суммы
	return crypto_t::hash_t::NONE;
}
/**
 * @brief Функция укладки записи подписи контейнера
 *
 * @param sign   укладываемая подпись контейнера
 * @param result буфер, куда следует уложить запись подписи
 * @return       признак успешно уложенной записи подписи
 *
 */
bool awh::codec::abc::pack(const sign_t & sign, vector <uint8_t> & result) noexcept {
	/**
	 * Если длина подписи либо длина корня шире шестнадцати разрядов, запись негодна
	 *
	 * @details Обе длины кладутся двумя октетами, и укладка обрезала бы их молча:
	 *          запись вышла бы разборной, а подпись - несходящейся, и повод искали бы
	 *          не там
	 *
	 * @note Предел этот не тесен: подпись RSA-16384 занимает 2048 октетов, а самая
	 *       широкая у схем послеквантовых - около 50 000. Сторож стоит впрок, и сегодня
	 *       ни одна из поддержанных схем его не достаёт
	 *
	 * @note Отказ объявляется ВЫДАЧЕЙ, а прежде объявлялся пустотою записи, и довод
	 *       ссылался на сторожа у зовущего. Сторожа того не было НИ У ОДНОГО из троих:
	 *       запись оставалась пустой, обёртка кадром принимала пустое содержимое
	 *       безропотно, и на носитель ложился безупречный кадр в 32 октета при заголовке,
	 *       объявляющем контейнер подписанным. Отказ всплывал лишь у читающего, да ещё и
	 *       не тем кодом - `internal parsing error` вместо обрыва подписи. Замерено щупом
	 *       03.09.2026, закреплено `SignatureFixture.OversizedRecordIsRefusedOutright`
	 *
	 */
	if((sign.signature.size() > 0xFFFF) || (sign.root.size() > 0xFFFF))
		// Сообщаем, что запись подписи не уложена
		return false;
	// Выполняем получение смещения начала укладываемой записи подписи
	const size_t start = result.size();
	// Выполняем заведение места под заголовок записи подписи
	result.resize(start + SIGNATURE_HEADER, 0);
	// Выполняем укладку вида подписи владельца контейнера
	result[start] = static_cast <uint8_t> (sign.kind);
	// Выполняем укладку вида хэш-суммы, какой подпись выработана
	result[start + 1] = static_cast <uint8_t> (sign.hash);
	// Выполняем укладку длины подписи владельца контейнера
	result[start + 2] = static_cast <uint8_t> (sign.signature.size() & 0xFF);
	// Выполняем укладку старшего октета длины подписи владельца контейнера
	result[start + 3] = static_cast <uint8_t> ((sign.signature.size() >> 8) & 0xFF);
	// Выполняем укладку длины корня дерева свёрток
	result[start + 4] = static_cast <uint8_t> (sign.root.size() & 0xFF);
	// Выполняем укладку старшего октета длины корня дерева свёрток
	result[start + 5] = static_cast <uint8_t> ((sign.root.size() >> 8) & 0xFF);
	// Выполняем внесение корня дерева свёрток
	result.insert(result.end(), sign.root.begin(), sign.root.end());
	// Выполняем внесение октетов подписи владельца контейнера
	result.insert(result.end(), sign.signature.begin(), sign.signature.end());
	// Сообщаем, что запись подписи уложена
	return true;
}
/**
 * @brief Функция снятия записи подписи контейнера
 *
 * @param buffer буфер поданных октетов
 * @param size   размер поданных октетов
 * @param sign   снятая подпись контейнера
 * @param error  код отказа, если снять подпись не удалось
 * @return       признак успешно снятой подписи
 *
 */
bool awh::codec::abc::unpack(const void * buffer, const size_t size, sign_t & sign, error_t & error) noexcept {
	// Независимая копия входа, лежащего в полях выходной записи
	vector <uint8_t> copied;
	// Если вход подан из полей выходной записи
	if((buffer != nullptr) && (size > 0)){
		// Выполняем получение адреса входа
		const uintptr_t address = reinterpret_cast <uintptr_t> (buffer);
		// Признак входа в корень дерева свёрток
		const bool rooted = (!sign.root.empty() && (address >= reinterpret_cast <uintptr_t> (sign.root.data())) &&
			(address < (reinterpret_cast <uintptr_t> (sign.root.data()) + sign.root.size())));
		// Признак входа в октеты подписи
		const bool signedOctets = (!sign.signature.empty() && (address >= reinterpret_cast <uintptr_t> (sign.signature.data())) &&
			(address < (reinterpret_cast <uintptr_t> (sign.signature.data()) + sign.signature.size())));
		// Если адрес входа принадлежит одному из полей
		if(rooted || signedOctets){
			// Выполняем копирование входа до очистки полей
			copied.assign(reinterpret_cast <const uint8_t *> (buffer), (reinterpret_cast <const uint8_t *> (buffer) + size));
			// Перенаправляем чтение входа в независимую копию
			buffer = copied.data();
		}
	}
	// Выполняем сброс кода отказа снятия подписи
	error = error_t::NONE;
	// Выполняем очистку корня дерева свёрток
	sign.root.clear();
	// Выполняем очистку октетов подписи владельца контейнера
	sign.signature.clear();
	/**
	 * Если октеты нам переданы неверно
	 */
	if(buffer == nullptr){
		// Выполняем установку кода отказа снятия подписи
		error = error_t::INTERNAL;
		// Выводим признак неудачного снятия подписи
		return false;
	}
	/**
	 * Если поданных октетов недостаёт на заголовок записи подписи
	 *
	 * @note Закреплено `SignatureFixture.TheShortSignatureRecordLeavesTheFieldsUntouched`:
	 *       щуп нужности 08.09.2026 нашёл место МОЛЧАЩИМ. Причину утверждать здесь
	 *       нельзя - сосед ниже отвечает тою же самой, - оттого проверка утверждает
	 *       НЕПРИКОСНОВЕННОСТЬ полей: без заслона вид подписи и вид хэш-суммы успевают
	 *       лечь из октетов заголовка, каковых у короткого буфера нет
	 *
	 * @warning **Проверкою заслон этот БОЛЕЕ НЕ ЗАКРЕПИТЬ, и виною тому правка 16.09.2026.**
	 *          Прежде он стерёг поля: без него вид подписи и вид хэш-суммы успевали лечь из
	 *          октетов, каковых у короткого буфера нет, - и `TheShortSignatureRecordLeavesTheFieldsUntouched`
	 *          ловила это. Ныне поля ложатся ПОСЛЕ всех сличений, наблюдаемой разницы не
	 *          осталось, и обесточенный заслон проверку зелёной оставляет: сосед ниже,
	 *          сличающий длину с объявленной записью, отвечает тою же причиною
	 *
	 * @note Стережёт он ныне ОДНО - чтение за концом поданного буфера, - и доказать это
	 *       можно лишь адресным надзирателем. Замер 17.09.2026 на буфере РОВНО в четыре
	 *       октета: обесточенный заслон даёт `heap-buffer-overflow` на снятии длины корня,
	 *       целый - отказ `TRUNCATED_SIGNATURE` и молчание надзирателя. Сам надзиратель при
	 *       том поверен нарочным чтением за концом в щупе: без такой поверки молчание его
	 *       ничего не значит
	 *
	 * @warning Прогон под адресным надзирателем требует КЛЮЧА `CMAKE_BUILD_ALLOCATOR=OFF`:
	 *          покуда выдачу памяти ведёт распределитель AWH, надзиратель кучи не видит
	 *          вовсе - перехват его подменён. Замерено тем же щупом: связанный с объектами
	 *          AWH, он не ловит даже заведомого чтения за концом. Разобрано это в
	 *          `CMakeLists.txt` 15.09.2026, где и предписаны ДВА прогона под надзирателями
	 *
	 */
	if(size < SIGNATURE_HEADER){
		// Выполняем установку кода отказа обрыва подписи
		error = error_t::TRUNCATED_SIGNATURE;
		// Выводим признак неудачного снятия подписи
		return false;
	}
	// Выполняем получение указателя на поданные октеты
	const uint8_t * octets = reinterpret_cast <const uint8_t *> (buffer);
	/**
	 * Выполняем снятие вида подписи и вида хэш-суммы В СТОРОНЕ от выдаваемой записи
	 *
	 * @warning Класть их прямо в запись нельзя: ниже стоят ЧЕТЫРЕ сличения, и всякое
	 *          отвечает отказом. Прежде поля эти ложились здесь, и отвергнутое снятие
	 *          оставляло зовущему вид подписи с провода - замер щупом 16.09.2026 на
	 *          записи, объявляющей Ed25519 с хэш-суммой SHA256: отказ дан, а поля несли
	 *          3 и 4. Договор неприкосновенности объявлен заслоном короткого буфера
	 *          выше, и держаться он обязан НА ВСЕХ путях отказа, а не на одном.
	 *          Закреплено `SignatureFixture.TheRefusedSignatureRecordIsLeftIntact`
	 *
	 */
	const crypto_t::signature_t kind = static_cast <crypto_t::signature_t> (octets[0]);
	// Выполняем снятие вида хэш-суммы, какой подпись выработана
	const crypto_t::hash_t hash = static_cast <crypto_t::hash_t> (octets[1]);
	// Выполняем снятие длины подписи владельца контейнера
	const size_t length = (static_cast <size_t> (octets[2]) | (static_cast <size_t> (octets[3]) << 8));
	// Выполняем снятие длины корня дерева свёрток
	const size_t width = (static_cast <size_t> (octets[4]) | (static_cast <size_t> (octets[5]) << 8));
	/**
	 * Если поданных октетов недостаёт на объявленную запись подписи
	 */
	if(size < (SIGNATURE_HEADER + width + length)){
		// Выполняем установку кода отказа обрыва подписи
		error = error_t::TRUNCATED_SIGNATURE;
		// Выводим признак неудачного снятия подписи
		return false;
	}
	/**
	 * Если вид подписи владельца неведом либо не задан вовсе
	 */
	if((kind == crypto_t::signature_t::NONE) || (static_cast <uint8_t> (kind) > static_cast <uint8_t> (crypto_t::signature_t::GOST512))){
		// Выполняем установку кода отказа повреждённой подписи
		error = error_t::INVALID_SIGNATURE;
		// Выводим признак неудачного снятия подписи
		return false;
	}
	/**
	 * Если вид хэш-суммы не отвечает виду подписи.
	 *
	 * Судит об этом ТОТ ЖЕ посредник `digest`, каким выбирает хэш сама укладка: завести
	 * здесь свой список значило бы развести двух судей об одном, и разошлись бы они
	 * молча. Запись, объявляющая пару, какой кодек не уложил бы никогда, - подделана
	 * либо испорчена, и подавать её работам шифрования нечего
	 */
	if(abc::digest(kind, hash) != hash){
		// Выполняем установку кода отказа повреждённой подписи
		error = error_t::INVALID_SIGNATURE;
		// Выводим признак неудачного снятия подписи
		return false;
	}
	/**
	 * Если хвостовые октеты заголовка записи несут неведомое.
	 *
	 * Два октета эти оставлены впрок, укладка кладёт их нулями, и требование нулей
	 * равняется на то же требование у строки оглавления: поле приходит с провода и
	 * обязано быть опознано. Без него занятые кем-то октеты проходили бы молча, а
	 * запись числилась бы понятой целиком
	 */
	if((static_cast <size_t> (octets[6]) | (static_cast <size_t> (octets[7]) << 8)) != 0){
		// Выполняем установку кода отказа повреждённой подписи
		error = error_t::INVALID_SIGNATURE;
		// Выводим признак неудачного снятия подписи
		return false;
	}
	/**
	 * Если корень дерева свёрток объявлен не той длины либо подпись пуста
	 */
	if((width != DIGEST_LENGTH) || (length == 0)){
		// Выполняем установку кода отказа повреждённой подписи
		error = error_t::INVALID_SIGNATURE;
		// Выводим признак неудачного снятия подписи
		return false;
	}
	/**
	 * Выполняем установку вида подписи владельца контейнера
	 *
	 * @warning Всякое новое сличение ставить ВЫШЕ этой черты, а не ниже
	 *
	 */
	sign.kind = kind;
	// Выполняем установку вида хэш-суммы, какой подпись выработана
	sign.hash = hash;
	// Выполняем снятие корня дерева свёрток
	sign.root.assign(octets + SIGNATURE_HEADER, octets + SIGNATURE_HEADER + width);
	// Выполняем снятие октетов подписи владельца контейнера
	sign.signature.assign(octets + SIGNATURE_HEADER + width, octets + SIGNATURE_HEADER + width + length);
	// Выводим признак успешно снятой подписи
	return true;
}
/**
 * @brief Функция выработки отпечатка открытого ключа владельца
 *
 * @param crypto модуль шифрования, отданный потребителем
 * @param name   имя ключа владельца контейнера
 * @param result буфер, куда следует положить усечённый отпечаток
 * @return       признак успешно выработанного отпечатка
 *
 */
bool awh::codec::abc::fingerprint(const crypto_t & crypto, const string & name, vector <uint8_t> & result) noexcept {
	// Выполняем очистку буфера усечённого отпечатка
	result.clear();
	// Выполняем выработку полного отпечатка открытого ключа владельца
	const vector <uint8_t> full = crypto.fingerprint <vector <uint8_t>> (name, crypto_t::format_t::RAW);
	/**
	 * Если отпечаток открытого ключа выработать не вышло
	 *
	 * @note Закреплено `SignatureFixture.TheFingerprintOfAnAbsentKeyIsRefused`: щуп
	 *       нужности 08.09.2026 нашёл место МОЛЧАЩИМ. Без заслона усечение пустого
	 *       отпечатка дало бы пустой же итог, а работа объявила бы себя УДАВШЕЙСЯ:
	 *       пустой отпечаток лёг бы в заголовок, и беда вскрылась бы лишь сличением с
	 *       чужим - сиречь никогда, ибо пустой не сойдётся ни с чем и будет сочтён
	 *       чужою подписью
	 *
	 */
	if(full.empty())
		// Выводим признак неудачной выработки отпечатка
		return false;
	/**
	 * Выполняем усечение отпечатка от начала до длины, отведённой заголовком:
	 * усечение именно от начала, ибо сличать его станут с чужим полным
	 */
	result.assign(full.begin(), full.begin() + static_cast <ptrdiff_t> ((full.size() < FINGERPRINT_LENGTH) ? full.size() : FINGERPRINT_LENGTH));
	// Выводим признак успешно выработанного отпечатка
	return true;
}
/**
 * @brief Конструктор класса дерева свёрток по кадрам контейнера
 *
 */
awh::codec::abc::Merkle::Merkle() noexcept : _crypto(nullptr) {}

/**
 * @brief Конструктор структуры параметров авторизации подписью HMAC (RFC 9421)
 *
 */
awh::codec::abc::Sign::Sign() noexcept :
 hash(crypto_t::hash_t::NONE),
 kind(crypto_t::signature_t::NONE) {}

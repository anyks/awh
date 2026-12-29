/**
 * @file crypto.cpp
 * @date 2026-01-20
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
 * @brief Реализация модуля криптографии — симметричное шифрование блоками AES, хеширование (MD5, SHA, HMAC),
 *        кодирование Base64 и работа с ключами RSA поверх криптографической библиотеки
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Заголовочные файлы криптографической библиотеки A-NTS
 */
#include <nts/sys/wipe.hpp>
#include <nts/sys/vault.hpp>
#include <nts/pem/pem.hpp>
#include <nts/keys/keys.hpp>
#include <nts/codec/base64.hpp>
#include <nts/digest/hash.hpp>
#include <nts/digest/hmac.hpp>
#include <nts/digest/pbkdf2.hpp>
#include <nts/digest/argon2.hpp>
#include <nts/sign/rsa.hpp>
#include <nts/sign/gost.hpp>
#include <nts/sign/ecdsa.hpp>
#include <nts/sign/ed25519.hpp>
#include <nts/cipher/mgm.hpp>
#include <nts/cipher/aes.hpp>
#include <nts/cipher/gcm.hpp>
#include <nts/cipher/ccm.hpp>
#include <nts/cipher/mode.hpp>
#include <nts/cipher/magma.hpp>
#include <nts/cipher/stream.hpp>
#include <nts/cipher/kuznyechik.hpp>
#include <nts/curve/parameters.hpp>
#include <nts/agreement/vko.hpp>
#include <nts/agreement/ecdhe.hpp>
#include <nts/agreement/x25519.hpp>

/**
 * Для операционной системы отличной от MS Windows
 */
#if !defined(_WIN32) && !defined(_WIN64)
	/**
	 * Стандартные заголовочные файлы работы с файловыми дескрипторами
	 */
	#include <fcntl.h>
	#include <unistd.h>
/**
 * Для операционной системы MS Windows
 */
#else
	/**
	 * Стандартные заголовочные файлы работы с файловыми дескрипторами
	 */
	#include <io.h>
	#include <fcntl.h>
#endif

/**
 * Если размер имитовставки режима с проверкой подлинности не определён
 */
#if !defined(AWH_CRYPTO_TAG_SIZE)
	/**
	 * Устанавливаем размер имитовставки по умолчанию — полную разрядность счётчика Галуа
	 */
	#define AWH_CRYPTO_TAG_SIZE 16
#endif

/**
 * Если наименьшая разрядность ключа RSA не определена
 */
#if !defined(AWH_CRYPTO_RSA_BITS)
	/**
	 * Устанавливаем наименьшую разрядность ключа RSA — ключ короче стойкости не имеет
	 */
	#define AWH_CRYPTO_RSA_BITS 2048
#endif

/**
 * Если разрядность хэш-суммы дополнения OAEP не определена
 */
#if !defined(AWH_CRYPTO_OAEP_HASH_SIZE)
	/**
	 * Устанавливаем разрядность хэш-суммы дополнения OAEP — она равна SHA-256
	 */
	#define AWH_CRYPTO_OAEP_HASH_SIZE 32
#endif

/**
 * Стандартные заголовочные файлы
 */
#include <cstdio>
#include <cstring>
#include <csignal>

/**
 * Стандартный заголовочный файл отказа выдачи памяти
 */
#include <new>

/**
 * Стандартный заголовочный файл словаря
 */
#include <map>

/**
 * Стандартный заголовочный файл работы с файловыми потоками
 */
#include <fstream>

/**
 * @brief Если собиратель даёт набор команд SSE2
 *
 * @note Набор этот есть у всякого процессора x86-64 по своду самой архитектуры, оттого
 *       ни проверки во время работы, ни запасного пути под x86-64 не требуется. У
 *       прочих архитектур ветвь эта не собирается вовсе - см. описание метода lps
 *
 */
#if defined(__SSE2__)
	/**
	 * Заголовочный файл набора команд SSE2
	 */
	#include <emmintrin.h>
#endif

/**
 * @brief Стандартный заголовочный файл однократного выполнения
 *
 * @note Требуется одним лишь счётом предвычисленных кратных точки основания схемы
 *       ГОСТ Р 34.10-2012: таблица снимается при первом обращении к набору свойств
 *       кривой, и обращение это может прийти из нескольких потоков разом
 *
 */
#include <mutex>

/**
 * Системные заголовочные файлы
 */
#include <sys/stat.h>
#include <sys/types.h>

/**
 * Подключаем заголовочные файлы проекта
 */
#include "../../include/sys/fmk.hpp"
#include "../../include/sys/log.hpp"
#include "../../include/num/bignum.hpp"

/**
 * Подключаем заголовочный файл модуля
 */
#include "../../include/cryptography/crypto.hpp"

/**
 * Для операционной системы MS Windows
 */
#if defined(_WIN32) || defined(_WIN64)
	/**
	 * Заголовочный файл работы со списками управления доступом
	 *
	 * @note Место включения обязательно. Заголовок этот самостоятельным не является
	 *       и требует, чтобы заголовки MS Windows были подключены прежде него, - оттого
	 *       он и стоит после заголовка модуля, тянущего за собой sys/macro/win32.hpp. А выше
	 *       «using namespace std» он стоит потому, что тянет за собой объявления COM,
	 *       а те заводят тип «byte», сталкивающийся с «std::byte»: подключение ниже
	 *       отвечало отказом «reference to 'byte' is ambiguous» в четырёх десятках мест
	 *       самих заголовков MS Windows
	 *
	 */
	#include <aclapi.h>
#endif

/**
 * Используем стандартное пространство имён
 */
using namespace std;

/**
 * Для операционной системы MS Windows
 */
#if defined(_WIN32) || defined(_WIN64)
	/**
	 * @brief Пространство имён вспомогательных средств
	 *
	 */
	namespace {
		/**
		 * @brief Функция заведения файла, доступного одному лишь заводящему
		 *
		 * @details Средство это отвечает у MS Windows тому, чем у POSIX служит открытие
		 *          с правами «S_IRUSR | S_IWUSR»: приватный ключ не должен ложиться на
		 *          диск доступным прочим в системе. Разрядов прав POSIX у MS Windows нет
		 *          вовсе, и та же защита выражается там списком управления доступом, где
		 *          дозволение выдано одному лишь заводящему.
		 *
		 *          Заводимому файлу выдаётся список из единственной записи, дозволяющей
		 *          чтение, запись и снятие тому пользователю, от имени которого работает
		 *          процесс. Наследование дозволений от каталога при этом пресекается:
		 *          список подаётся заведению своим, а не берётся у родителя.
		 *
		 * @note Список ставится дважды - при заведении и уже заведённому файлу. Причина
		 *       та же, по которой у POSIX права ставятся ещё и снятому дескриптору:
		 *       поданный заведению список берётся лишь при появлении нового файла, а
		 *       перезапись прежнего усекает содержимое, оставляя дозволения как есть
		 *
		 * @param path путь к заводимому файлу
		 * @return     поток записи заведённого файла, либо nullptr при отказе
		 *
		 */
		static __AWH_INLINE__ FILE * __awh_open_private_file__(const wstring & path) noexcept {
			// Дескриптор маркера доступа процесса
			HANDLE token = nullptr;
			// Если маркер доступа процесса получить не удалось
			if(!::OpenProcessToken(::GetCurrentProcess(), TOKEN_QUERY, &token))
				// Выводим признак отказа
				return nullptr;
			// Размер сведений о пользователе процесса
			DWORD size = 0;
			/**
			 * Размер сведений запрашивается отдельным вызовом: длина записи о пользователе
			 * зависит от длины его защитного обозначения и наперёд не известна
			 */
			::GetTokenInformation(token, TokenUser, nullptr, 0, &size);
			// Если размер сведений о пользователе процесса получить не удалось
			if(size == 0){
				// Закрываем дескриптор маркера доступа процесса
				::CloseHandle(token);
				// Выводим признак отказа
				return nullptr;
			}
			// Буфер сведений о пользователе процесса
			vector <uint8_t> user(static_cast <size_t> (size), 0);
			// Если сведения о пользователе процесса получить не удалось
			if(!::GetTokenInformation(token, TokenUser, user.data(), size, &size)){
				// Закрываем дескриптор маркера доступа процесса
				::CloseHandle(token);
				// Выводим признак отказа
				return nullptr;
			}
			// Закрываем дескриптор маркера доступа процесса
			::CloseHandle(token);
			// Защитное обозначение пользователя процесса
			PSID sid = reinterpret_cast <TOKEN_USER *> (user.data())->User.Sid;
			// Если защитное обозначение пользователя процесса негодно
			if((sid == nullptr) || !::IsValidSid(sid))
				// Выводим признак отказа
				return nullptr;
			/**
			 * @brief Размер списка управления доступом
			 *
			 * @details Размер списка складывается из его заголовка и единственной записи. Разряд
			 *          SidStart записи уже отведён её объявлением, оттого он и вычитается.
			 *
			 */
			const DWORD length = static_cast <DWORD> (sizeof(ACL) + sizeof(ACCESS_ALLOWED_ACE) - sizeof(DWORD) + ::GetLengthSid(sid));
			// Буфер списка управления доступом
			vector <uint8_t> buffer(static_cast <size_t> (length), 0);
			// Список управления доступом
			PACL dacl = reinterpret_cast <PACL> (buffer.data());
			// Если список управления доступом подготовить не удалось
			if(!::InitializeAcl(dacl, length, ACL_REVISION))
				// Выводим признак отказа
				return nullptr;
			// Если дозволение пользователю процесса в список внести не удалось
			if(!::AddAccessAllowedAce(dacl, ACL_REVISION, (GENERIC_READ | GENERIC_WRITE | DELETE), sid))
				// Выводим признак отказа
				return nullptr;
			// Описатель защиты заводимого файла
			SECURITY_DESCRIPTOR descriptor;
			// Если описатель защиты подготовить не удалось
			if(!::InitializeSecurityDescriptor(&descriptor, SECURITY_DESCRIPTOR_REVISION))
				// Выводим признак отказа
				return nullptr;
			/**
			 * @brief Если список управления доступом описателю защиты задать не удалось
			 *
			 * @details Последним доводом подаётся ложь: список задан явно, а не унаследован, и
			 *          помечать его унаследованным нельзя.
			 *
			 */
			if(!::SetSecurityDescriptorDacl(&descriptor, TRUE, dacl, FALSE))
				// Выводим признак отказа
				return nullptr;
			// Приметы защиты заводимого файла
			SECURITY_ATTRIBUTES attributes;
			// Устанавливаем размер примет защиты
			attributes.nLength = sizeof(attributes);
			// Устанавливаем описатель защиты
			attributes.lpSecurityDescriptor = &descriptor;
			// Запрещаем наследование дескриптора порождаемыми процессами
			attributes.bInheritHandle = FALSE;
			/**
			 * @brief Заводим файл приватного ключа
			 *
			 * @details Право WRITE_DAC запрашивается затем, что список ставится ещё и заведённому
			 *          файлу, а без этого права поставить его дескриптору нельзя.
			 *
			 */
			HANDLE handle = ::CreateFileW(path.c_str(), (GENERIC_WRITE | WRITE_DAC | DELETE), 0, &attributes, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
			// Если файл приватного ключа завести не удалось
			if(handle == INVALID_HANDLE_VALUE)
				// Выводим признак отказа
				return nullptr;
			/**
			 * @brief Если список управления доступом заведённому файлу поставить не удалось
			 *
			 * @details Список ставится ещё и заведённому файлу - к этой поре файл усечён и ключа
			 *          в нём нет, а стало быть доступным с прежними дозволениями он не побывал.
			 *
			 */
			if(::SetSecurityInfo(handle, SE_FILE_OBJECT, (DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION), nullptr, nullptr, dacl, nullptr) != ERROR_SUCCESS){
				// Закрываем дескриптор заведённого файла
				::CloseHandle(handle);
				// Снимаем файл, дозволений не получивший
				::DeleteFileW(path.c_str());
				// Выводим признак отказа
				return nullptr;
			}
			// Получаем файловый дескриптор заведённого файла
			const int32_t fd = ::_open_osfhandle(reinterpret_cast <intptr_t> (handle), (_O_WRONLY | _O_BINARY));
			// Если файловый дескриптор получить не удалось
			if(fd < 0){
				// Закрываем дескриптор заведённого файла
				::CloseHandle(handle);
				// Снимаем файл, потока записи не получивший
				::DeleteFileW(path.c_str());
				// Выводим признак отказа
				return nullptr;
			}
			/**
			 * @brief Получаем поток записи заведённого файла
			 *
			 * @details Дескриптор системы дальше не закрывается: он перешёл во владение файлового
			 *          дескриптора, и закрытие его здесь оставило бы тот указывать в никуда.
			 *
			 */
			FILE * result = ::_fdopen(fd, "wb");
			// Если поток записи получить не удалось
			if(result == nullptr){
				// Закрываем файловый дескриптор
				::_close(fd);
				// Снимаем файл, потока записи не получивший
				::DeleteFileW(path.c_str());
			}
			// Выводим поток записи заведённого файла
			return result;
		}
	}
#endif

/**
 * @brief Пространство имён общих помощников затирания
 *
 */
namespace secret {
	/**
	 * @brief Шаблон функции затирания всего отведённого буфером
	 *
	 * @tparam T тип буфера
	 *
	 */
	template <typename T>
	/**
	 * @brief Функция затирания всего отведённого буфером
	 *
	 * @details Затирается вся отведённая ёмкость, а не занятая длина: работа отводит
	 *          буфер с запасом и укорачивает его до настоящей длины выхода, а
	 *          укорочение содержимого не гасит - тайна оставалась лежать в хвосте
	 *          буфера за его длиной.
	 *
	 *          Длина буфера наращивается до ёмкости прежде затирания и возвращается
	 *          после. Прямая запись за длину дала бы то же самое на всякой известной
	 *          сборке, но по букве языка была бы обращением к тому, чего нет: у
	 *          набора за длиной лежит не значение, а голая память, а у строки - лишь
	 *          завершающий ноль. Наращивание длины до ёмкости отведения памяти не
	 *          требует и потому отказать не может, а хвост оно к тому же само и
	 *          гасит.
	 *
	 *          Длина буфера работой этой не меняется - удерживаемый вектор
	 *          инициализации на том и стоит.
	 *
	 * @param buffer буфер, подлежащий затиранию
	 *
	 */
	static void erase(T & buffer) noexcept {
		// Если буфер памяти под собой не имеет
		if(buffer.capacity() == 0)
			// Выходим из функции
			return;
		// Запоминаем длину буфера
		const size_t length = buffer.size();
		// Наращиваем длину буфера до его ёмкости
		buffer.resize(buffer.capacity(), typename T::value_type());
		// Выполняем затирание всего отведённого буфером
		nts::sys::wipe(buffer.data(), buffer.size());
		// Возвращаем буферу прежнюю длину
		buffer.resize(length, typename T::value_type());
	}
	/**
	 * @brief Шаблон типа буфера
	 *
	 * @tparam T тип буфера
	 *
	 */
	template <typename T>
	/**
	 * @brief Функция затирания буфера с освобождением отведённой под него памяти
	 *
	 * @details Затирание идёт по всей ёмкости, и ёмкость эта у удерживаемого хвоста
	 *          потока берётся от самой крупной порции, какую работа когда-либо
	 *          принимала: хвост накапливает поданную порцию целиком. Одно лишь
	 *          опустошение ёмкости не отпускает, и всякое следующее завершение
	 *          потока гасило бы эту ёмкость снова - работа по величине наибольшей
	 *          порции за всю жизнь объекта, сколь бы мал ни был сам поток.
	 *
	 *          Освобождение памяти вслед за затиранием эту зависимость снимает:
	 *          цена завершения отвечает поданному потоку, а не памяти прежних
	 *          потоков.
	 *
	 * @param buffer буфер, подлежащий затиранию и освобождению
	 *
	 */
	static void release(T & buffer) noexcept {
		// Выполняем затирание всего отведённого буфером
		secret::erase(buffer);
		// Выполняем освобождение отведённой буфером памяти
		T().swap(buffer);
	}
};

/**
 * @brief Шаблон распределителя укрытой памяти
 *
 * @tparam T тип хранимого значения
 *
 */
template <typename T>
/**
 * @brief Метод выдачи укрытой памяти под значения
 *
 * @param count число значений
 * @return      адрес выданной памяти
 *
 */
T * awh::Concealed<T>::allocate(const size_t count){
	// Если выдавать нечего
	if(count == 0)
		// Выводим пустоту
		return nullptr;
	// Если размер выдачи переполняет счётчик
	if(count > (static_cast <size_t> (-1) / sizeof(T)))
		// Отвечаем отказом языку
		throw std::bad_alloc();
	// Берём участок укрытого хранилища
	void * result = nts::sys::vault_t::instance().take(count * sizeof(T));
	// Если участок не выдан
	if(result == nullptr)
		// Отвечаем отказом языку
		throw std::bad_alloc();
	// Выводим выданную память
	return reinterpret_cast <T *> (result);
}
/**
 * @brief Шаблон распределителя укрытой памяти
 *
 * @tparam T тип хранимого значения
 *
 */
template <typename T>
/**
 * @brief Метод возврата укрытой памяти
 *
 * @note Затирание содержимого обещано самим укрытым хранилищем
 *
 * @param addr  адрес возвращаемой памяти
 * @param count число значений
 *
 */
void awh::Concealed<T>::deallocate(T * addr, const size_t count) noexcept {
	// Возвращаем участок укрытому хранилищу: возврат затирает содержимое
	nts::sys::vault_t::instance().give(addr, count * sizeof(T));
}
/**
 * @brief Явный специализированный шаблон распределителя укрытой памяти
 *
 * @note Инстанциируется здесь, а не у потребителя: телам методов нужен заголовок
 *       укрытого хранилища, а в открытый договор он не входит
 *
 */
template class awh::Concealed <uint8_t>;

/**
 * @brief Пространство имён AWH
 *
 */
namespace awh {
	/**
	 * @brief Класс полного определения непрозрачного контекста стейта AES-шифрования
	 *
	 * @details Обёртка над контекстом OpenSSL, скрывающая
	 *          прямую зависимость от OpenSSL в публичном заголовке.
	 *
	 */
	typedef class State {
		public:
			/**
			 * @brief Количество итераций вывода ключа
			 *
			 * @details Ключ выводится из пароля и соли за это число итераций, и от него
			 *          зависит наравне с ними. Хранится здесь затем, чтобы условие
			 *          перевывода судило обо всех приметах вывода, а не о части из них.
			 *
			 */
			uint32_t rounds;
		public:
			// Ключ шифрования, выводимый из пароля и соли
			bytes_t key;
		public:
			// Тип хэш-суммы
			crypto_t::hash_t hash;
			// Режим блочного шифрования
			crypto_t::mode_t mode;
			// Тип шифрования
			crypto_t::cipher_t cipher;
		public:
			/**
			 * @brief Направление работы потокового шифрования
			 *
			 * @details Направление задаётся при заведении контекста и им же
			 *          определяется: контекст, заведённый на шифрование, расшифровать
			 *          не может. Прежде оно нигде не хранилось, и вызов расшифровки
			 *          поверх контекста шифрования молча шифровал ещё раз.
			 *
			 */
			crypto_t::event_t event;
		public:
			/**
			 * @brief Базовый шифр AES с развёрнутым ключом
			 *
			 * @details Раундовые ключи живут здесь и затираются сбросом: выведенный из
			 *          пароля ключ не должен оставаться в памяти после освобождения.
			 *
			 */
			nts::cipher::aes_t aes;
			/**
			 * @brief Поточная обёртка шифрования
			 *
			 * @details Ведёт вектор инициализации и удерживаемый хвост сама по договору
			 *          поточного шифрования: при шифровании вектор уходит первым в выход,
			 *          имитовставка GCM дописывается в хвост на завершении; при расшифровке
			 *          вектор копится из головы, метка удерживается и сличается лишь на
			 *          завершении. Ручное накопление хвоста более не нужно.
			 *
			 */
			nts::cipher::stream_t stream;
			/**
			 * @brief Базовый шифр «Кузнечик» с развёрнутым ключом
			 *
			 * @details Шифр по ГОСТ Р 34.12-2015 с блоком в 128 разрядов и ключом в 256:
			 *          договор потока его не различает и принимает наравне с AES.
			 *
			 */
			nts::cipher::kuznyechik_t kuznyechik;
		public:
			/**
			 * @brief Метод сброса стейта AES-шифрования
			 *
			 * @details Стейт сбрасывался присвоением заново созданного объекта, а
			 *          контекст шифрования принадлежит библиотеке криптографии и
			 *          присвоением не освобождается: смена пароля, соли либо числа
			 *          итераций после начала потокового шифрования теряла контекст
			 *          безвозвратно.
			 *
			 *          Ключ и вектор инициализации затираются, а не просто
			 *          освобождаются: выведенный из пароля ключ остаётся в памяти
			 *          после освобождения набора и достаётся тому, кому эта память
			 *          выдана следующей.
			 *
			 */
			void reset() noexcept {
				// Сбрасываем количество итераций вывода ключа
				this->rounds = 0;
				// Освобождаем ключ шифрования
				this->key.clear();
				// Затираем раундовые ключи базового шифра
				this->aes.clear();
				// Сбрасываем поточную обёртку шифрования
				this->stream.clear();
				// Затираем раундовые ключи шифра «Кузнечик»
				this->kuznyechik.clear();
				/**
				 * @brief Выполняем затирание ключа шифрования
				 *
				 * @details Гасится вся отведённая ёмкость, а не длина: укорочение набора
				 *          содержимое его не трогает, и хвост прежнего значения оставался
				 *          бы лежать за длиной.
				 *
				 */
				secret::erase(this->key);
				// Сбрасываем режим блочного шифрования
				this->mode = crypto_t::mode_t::NONE;
				// Сбрасываем тип хэш-суммы
				this->hash = crypto_t::hash_t::NONE;
				// Сбрасываем направление работы потокового шифрования
				this->event = crypto_t::event_t::NONE;
				// Сбрасываем тип шифрования
				this->cipher = crypto_t::cipher_t::NONE;
			}
			/**
			 * @brief Метод сброса примет потока при сохранении выведенного ключа
			 *
			 * @details Заведение потока сбрасывало стейт целиком и выводило ключ заново,
			 *          а вывод ключа стоит ста тысяч итераций - на замере 6.69 мс против
			 *          сотых долей у самого шифрования. Пароль, соль и число итераций
			 *          своими установками стейт сбрасывают, и уцелевший ключ означает,
			 *          что выведен он из них же: сбрасывать довольно приметы одного лишь
			 *          потока - поточную обёртку и направление работы.
			 *
			 */
			void renew() noexcept {
				// Сбрасываем поточную обёртку шифрования, сохраняя выведенный ключ
				this->stream.clear();
				// Сбрасываем направление работы потокового шифрования
				this->event = crypto_t::event_t::NONE;
			}
		public:
			/**
			 * @brief Метод получения базового шифра под текущий тип шифрования
			 *
			 * @return базовый шифр в обёртке блочного шифра
			 *
			 */
			nts::cipher::block_t block() const noexcept {
				// Если шифрование ведётся шифром «Кузнечик»
				if(this->cipher == crypto_t::cipher_t::KUZNECHIK)
					// Выводим шифр «Кузнечик»
					return nts::cipher::block_t(this->kuznyechik);
				// Выводим шифр AES
				return nts::cipher::block_t(this->aes);
			}
		public:
			/**
			 * @brief Конструктор класса "State"
			 *
			 */
			explicit State() noexcept :
			 rounds(0),
			 hash(crypto_t::hash_t::NONE),
			 mode(crypto_t::mode_t::NONE),
			 cipher(crypto_t::cipher_t::NONE),
			 event(crypto_t::event_t::NONE) {}
			/**
			 * @brief Деструктор класса "State"
			 *
			 */
			~State() noexcept {
				// Выполняем сброс стейта AES-шифрования
				this->reset();
			}
	} state_t;
	/**
	 * @brief Касс полного определения непрозрачной связки ключей подписи
	 *
	 * @details Ключи держатся под своими именами: один контейнер подписывают владелец и
	 *          заверитель, а проверяющая сторона сличает с несколькими открытыми ключами
	 *          подряд. Вид подписи хранится рядом с ключом, а не выводится из него всякий
	 *          раз: выводится он при вводе ключа, и вывод этот один на всю его жизнь.
	 *
	 */
	typedef class Keyring {
		public:
			/**
			 * @brief Класс записи ключа подписи в связке
			 *
			 */
			typedef class Record {
				public:
					// Разобранный ключ подписи
					nts::keys::key_t key;
					// Вид подписи ключа
					crypto_t::signature_t type;
					// Модуль подписи RSA
					unique_ptr <nts::sign::rsa_t> rsa;
					// Модуль подписи ГОСТ
					unique_ptr <nts::sign::gost_t> gost;
					// Модуль подписи ECDSA
					unique_ptr <nts::sign::ecdsa_t> ecdsa;
					// Кривая ключа у ECDSA и ГОСТ: в куче, чтобы адрес её был устойчив для модуля
					unique_ptr <nts::curve::curve_t> curve;
					// Модуль подписи Ed25519
					unique_ptr <nts::sign::ed25519_t> ed25519;
				public:
					/**
					 * @brief Метод проверки наличия подготовленного ключа
					 *
					 * @return результат проверки
					 *
					 */
					bool ready() const noexcept {
						// Выводим признак наличия подготовленного ключа
						return (
							(this->rsa != nullptr) ||
							(this->gost != nullptr) ||
							(this->ecdsa != nullptr) ||
							(this->ed25519 != nullptr)
						);
					}
				public:
					/**
					 * @brief Конструктор класса "Record"
					 *
					 */
					explicit Record() noexcept :
					 type(crypto_t::signature_t::NONE),
					 rsa(nullptr), gost(nullptr),
					 ecdsa(nullptr), curve(nullptr), ed25519(nullptr) {}
			} record_t;
		public:
			/**
			 * Признак потока проверки подписи
			 *
			 * Поток на объекте один, а работы у него две - выработка подписи и её проверка, -
			 * и хэшер их между собой не взаимозаменяем: подача проверяемого в поток выработки
			 * принята была бы молча, а подпись вышла бы не той, которой ждут
			 */
			bool checking;
		public:
			// Имя ключа, которым заведён поток подписи
			string name;
		public:
			// Ключи подписи, заведённые под своими именами
			map <string, record_t> keys;
		public:
			// Хэшер потока подписи
			nts::digest::hasher_t stream;
		public:
			/**
			 * @brief Метод проверки наличия заведённого потока
			 *
			 * @details Наличие потока сводится к заведённому алгоритму хэшера: у хэшера без
			 *          алгоритма поток не заведён, а сверка его с пустотой объявляла бы
			 *          заведённый поток отсутствующим.
			 *
			 * @return результат проверки
			 *
			 */
			bool live() const noexcept {
				// Выводим признак наличия заведённого потока
				return (this->stream.type() != nts::digest::hash_t::NONE);
			}
		public:
			/**
			 * @brief Метод сброса потока подписи
			 *
			 */
			void reset() noexcept {
				// Выполняем сброс хэшера потока подписи
				this->stream.reset(nts::digest::hash_t::NONE);
				// Сбрасываем признак потока проверки подписи
				this->checking = false;
				// Выполняем очистку имени ключа потока подписи
				this->name.clear();
			}
		public:
			/**
			 * @brief Конструктор класса "Keyring"
			 *
			 */
			explicit Keyring() noexcept : checking(false), name{""} {}
			/**
			 * @brief Деструктор класса "Keyring"
			 *
			 * @details Ключи освобождаются здесь по тому же доводу, что и ключ RSA: владеет
			 *          ими эта структура, и освобождение, вынесенное наружу, держалось бы на
			 *          том, что наружное место о нём не забудет.
			 *
			 */
			~Keyring() noexcept {
				// Выполняем сброс потока подписи
				this->reset();
				// Выполняем очистку связки ключей
				this->keys.clear();
			}
	} keyring_t;
	/**
	 * @brief Класс полного определения непрозрачного контекста ключа RSA
	 *
	 * @details Обёртка над контекстом OpenSSL, скрывающая
	 *          прямую зависимость от OpenSSL в публичном заголовке.
	 *
	 */
	typedef class Key_RSA {
		public:
			// Примитив RSA с установленным ключом
			nts::sign::rsa_t rsa;
			// Тип RSA ключа
			crypto_t::key_type_t type;
		public:
			/**
			 * @brief Конструктор класса "Key_RSA"
			 *
			 */
			explicit Key_RSA() noexcept :
			 type(crypto_t::key_type_t::NONE) {}
			/**
			 * @brief Деструктор класса "Key_RSA"
			 *
			 * @details Секретные составляющие ключа затираются здесь: владеет им эта
			 *          структура, и затирание, вынесенное наружу, держалось бы на том,
			 *          что наружное место о нём не забудет.
			 *
			 */
			~Key_RSA() noexcept {
				// Выполняем затирание секретных составляющих ключа RSA
				this->rsa.clear();
			}
	} key_rsa_t;
};

/**
 * @brief пространство имён драйвера
 *
 */
namespace driver {
	/**
	 * Подписываемся на пространства имён AWH
	 */
	using namespace awh;

	/**
	 * @brief Шаблон функции затирания и очистки буфера результата
	 *
	 * @tparam T тип буфера результата
	 *
	 */
	template <typename T>
	/**
	 * @brief Функция затирания и очистки буфера результата
	 *
	 * @details Отказ работы буфер лишь очищал, тогда как очистка содержимого не
	 *          гасит: открытый текст, уже выписанный в буфер, оставался лежать в
	 *          памяти до тех пор, покуда её не выдадут кому-то ещё. Подделка
	 *          шифротекста тем самым выдавала открытый текст в кучу.
	 *
	 * @param result буфер результата, подлежащий затиранию
	 *
	 */
	static __AWH_INLINE__ void wipe(T & result) noexcept {
		// Выполняем затирание всего отведённого буфером результата
		secret::erase(result);
		// Выполняем очистку буфера результата
		result.clear();
	}
	/**
	 * @brief Функция обмена половин подписи ГОСТ местами
	 *
	 * @details Библиотека криптографии пишет числа половин подписи от старшего байта
	 *          к младшему и кладёт первой половиной r, а провод схемы - числа тем же
	 *          порядком, но первой половиной s (раздел 5.3 RFC 7091): выработанная
	 *          подпись обменивается половинами на выдачу, принятая - на вход.
	 *
	 * @param signature подпись с обмениваемыми половинами
	 *
	 */
	static __AWH_INLINE__ void swapHalves(vector <uint8_t> & signature) noexcept {
		// Размер половины подписи
		const size_t half = (signature.size() / 2);
		/**
		 * Перебираем октеты половин подписи
		 */
		for(size_t i = 0; i < half; i++){
			// Октет первой половины подписи
			uint8_t octet = signature[i];
			// Дописываем октет второй половины на место первой
			signature[i] = signature[half + i];
			// Дописываем удержанный октет на место второй половины
			signature[half + i] = octet;
		}
	}
	/**
	 * @brief Функция приведения хэш-суммы к числу уравнения схемы ГОСТ
	 *
	 * @details Раздел 6.1 ГОСТ Р 34.10-2012 читает хэш-сумму числом от младшего байта
	 *          к старшему, - тогда как хэш-сумма выдаётся от старшего байта к младшему
	 *          (раздел 7 ГОСТ Р 34.11-2012). Чужие работы (gost-engine) подают числом
	 *          уравнения всю хэш-сумму без усечения и у схемы на 512 разрядов, и этому
	 *          порядку записи сторон сверяются взаимно.
	 *
	 * @param digest хэш-сумма, вычисленная от старшего байта к младшему
	 * @param result место, в которое помещается развёрнутая хэш-сумма
	 * @return       размер развёрнутой хэш-суммы
	 *
	 */
	static __AWH_INLINE__ size_t alphaOf(const vector <uint8_t> & digest, uint8_t * result) noexcept {
		// Размер развёрнутой хэш-суммы
		const size_t size = digest.size();
		/**
		 * Перебираем октеты хэш-суммы
		 */
		for(size_t i = 0; i < size; i++)
			// Дописываем зеркальный октет хэш-суммы
			result[i] = digest[size - 1 - i];
		// Выводим размер развёрнутой хэш-суммы
		return size;
	}
	/**
	 * @brief Шаблон функции снятия с буфера дописанного работой
	 *
	 * @tparam T тип буфера результата
	 *
	 */
	template <typename T>
	/**
	 * @brief Функция снятия с буфера дописанного работой
	 *
	 * @details Работа завершения потока буфер лишь дополняет, и при отказе трогать
	 *          она вправе только то, что сама же и дописала: содержимое, лежавшее
	 *          в буфере до неё, принадлежит вызывающему. Затирается дописанное
	 *          всегда, а всё содержимое целиком - лишь при расшифровке: там в
	 *          буфере лежит открытый текст, подлинности не прошедший, и оставлять
	 *          его после отказа не за чем.
	 *
	 * @param result буфер результата
	 * @param origin размер буфера до работы
	 * @param whole  признак снятия содержимого буфера целиком
	 *
	 */
	static __AWH_INLINE__ void truncate(T & result, const size_t origin, const bool whole) noexcept {
		// Если работа буфер дописала
		if(result.size() > origin)
			// Выполняем затирание дописанного работой
			nts::sys::wipe(result.data() + origin, result.size() - origin);
		// Если снимается содержимое буфера целиком
		if(whole)
			// Выполняем затирание и очистку буфера целиком
			wipe(result);
		// Снимаем с буфера дописанное работой
		else result.resize(origin);
	}
	/**
	 * @brief Шаблон функции преобразования бинарного буфера в HEX-строку
	 *
	 * @tparam T тип результирующего буфера
	 *
	 */
	template <typename T>
	/**
	 * @brief Функция преобразования бинарного буфера в HEX-строку
	 *
	 * @param digest бинарный буфер для преобразования
	 * @param length размер бинарного буфера в байтах
	 * @param result результирующий буфер (должен быть выделен под length * 2 байт)
	 *
	 */
	static __AWH_INLINE__ void hex(const uint8_t * digest, const size_t length, T & result) noexcept {
		// Таблица символов для формирования HEX-строки (кросс-платформенно, без sprintf/snprintf)
		static constexpr char alphabet[] = "0123456789abcdef";
		/**
		 * Выполняем перебор всех байт бинарного буфера
		 */
		for(size_t i = 0; i < length; i++){
			// Формируем старший полубайт
			result[i * 2] = alphabet[(digest[i] >> 4) & 0x0F];
			// Формируем младший полубайт
			result[(i * 2) + 1] = alphabet[digest[i] & 0x0F];
		}
	}
	/**
	 * @brief Функция получения длины записи выработанной хэш-суммы
	 *
	 * @param length размер двоичного вида хэш-суммы в октетах
	 * @param format вид записи выработанной хэш-суммы
	 * @return       длина записи хэш-суммы в октетах
	 *
	 */
	static __AWH_INLINE__ size_t width(const size_t length, const crypto_t::format_t format) noexcept {
		// Выводим длину записи: шестнадцатеричная вдвое длиннее двоичного вида
		return ((format == crypto_t::format_t::HEX) ? (length * 2) : length);
	}
	/**
	 * @brief Шаблон функции выписывания выработанной хэш-суммы
	 *
	 * @tparam T тип результирующего буфера
	 *
	 */
	template <typename T>
	/**
	 * @brief Функция выписывания выработанной хэш-суммы
	 *
	 * @details Вид записи выбирается вызывающим: шестнадцатеричная запись нужна
	 *          проверке подлинности Digest, двоичный вид - подписи сообщений,
	 *          кодирующей BASE64 саму имитовставку, а не её запись.
	 *
	 * @param digest двоичный вид выработанной хэш-суммы
	 * @param length размер двоичного вида хэш-суммы в октетах
	 * @param format вид записи выработанной хэш-суммы
	 * @param result результирующий буфер, отведённый под длину записи
	 *
	 */
	static __AWH_INLINE__ void emit(const uint8_t * digest, const size_t length, const crypto_t::format_t format, T & result) noexcept {
		// Если запись выполняется шестнадцатеричным видом
		if(format == crypto_t::format_t::HEX)
			// Выполняем формирование шестнадцатеричной записи
			driver::hex(digest, length, result);
		/**
		 * Выполняем перебор всех октетов двоичного вида
		 */
		else for(size_t i = 0; i < length; i++)
			// Выписываем октет двоичного вида как он есть
			result[i] = static_cast <typename T::value_type> (digest[i]);
	}
	/**
	 * @brief Шаблон функции хэширования текста
	 *
	 * @tparam A тип возвращаемого результата
	 * @tparam B тип буфера данных
	 *
	 */
	template <typename A, typename B>
	/**
	 * @brief Функция хэширования текста
	 *
	 * @param buffer буфер для хэширования
	 * @param hash   тип хэш-суммы
	 * @param format вид записи выработанной хэш-суммы
	 * @param result результат хэширования
	 *
	 */
	static __AWH_INLINE__ void hash(const B & buffer, const crypto_t::hash_t hash, const crypto_t::format_t format, A & result) noexcept {
		/**
		 * @brief Если вид записи разбору не знаком
		 *
		 * @details Вид записи, разбору не знакомый, отвергается явно: выбор шёл сличением с
		 *          одной лишь шестнадцатеричной записью, и значение, ни одному из видов не
		 *          отвечающее, молча выдавалось бы двоичным - вдвое короче ожидаемого и
		 *          вызывающим не заказанного. Тот же довод стоит у режима блочного шифрования (5.27).
		 *
		 */
		if((format != crypto_t::format_t::HEX) && (format != crypto_t::format_t::RAW)){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Digest format is unsupported", __PRETTY_FUNCTION__, {buffer.size(), static_cast <uint16_t> (hash), static_cast <uint16_t> (format)}, log::flag_t::CRITICAL);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Digest format is unsupported", log::flag_t::CRITICAL);
			#endif
			// Выходим из функции
			return;
		}
		// Если буфер для хэширования передан
		if(!buffer.empty()){
			/**
			 * Выполняем отлов ошибок
			 */
			try {
				// Выполняем очистку блока с результатом
				result.clear();
				// Буфер промежуточных значений
				vector <uint8_t> digest;
				// Определяем разрядность хэш-суммы по её виду: перечень библиотеки един
				const size_t length = nts::digest::length(static_cast <nts::digest::hash_t> (hash));
				// Если вид хэш-суммы библиотеке не знаком
				if(length == 0){
					// Выполняем очистку блока с результатом
					result.clear();
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						log::debug("Unsupported hash type", __PRETTY_FUNCTION__, {buffer.size(), static_cast <uint16_t> (hash), static_cast <uint16_t> (format)}, log::flag_t::CRITICAL);
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						log::print("Unsupported hash type", log::flag_t::CRITICAL);
					#endif
				// Если размер хэш-суммы передан правильно
				} else {
					// Выделяем память для промежуточных значений
					digest.resize(length, 0);
					// Выделяем память для буфера данных
					result.resize(driver::width(length, format), 0);
					/**
					 * @brief Выполняем выработку хэш-суммы единым вызовом библиотеки
					 *
					 * @details Код возврата проверяется: отказ оставлял в буфере нули, и наружу
					 *          уходила их шестнадцатеричная запись, от настоящей суммы неотличимая.
					 *
					 */
					if(!nts::digest::hash(static_cast <nts::digest::hash_t> (hash), nts::view_t(reinterpret_cast <const uint8_t *> (buffer.data()), buffer.size()), digest.data(), length))
						// Выполняем очистку блока с результатом
						result.clear();
					// Формируем данные хэш-суммы
					else driver::emit(digest.data(), length, format, result);
				}
				/**
				 * @brief Выполняем затирание буфера промежуточных значений
				 *
				 * @details Промежуточные значения гасятся: шестнадцатеричная запись уже снята,
				 *          а двоичный вид суммы остался бы лежать в памяти до тех пор, покуда
				 *          её не выдадут кому-то ещё.
				 *
				 */
				secret::erase(digest);
			/**
			 * Если возникает ошибка
			 */
			} catch(const exception & error) {
				/**
				 * @brief Выполняем затирание и очистку блока с результатом
				 *
				 * @details Буфер результата гасится, а не очищается: к поре срыва в нём может
				 *          лежать выработанная сумма либо её часть, а очистка содержимого не
				 *          гасит (3.10).
				 *
				 */
				driver::wipe(result);
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					log::debug("%s", __PRETTY_FUNCTION__, {buffer.size(), static_cast <uint16_t> (hash), static_cast <uint16_t> (format)}, log::flag_t::CRITICAL, error.what());
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог в лог
					log::print("%s", log::flag_t::CRITICAL, error.what());
				#endif
			}
		}
	}
	/**
	 * @brief Шаблон функции хэширования текста с ключом
	 *
	 * @tparam A тип возвращаемого результата
	 * @tparam B тип буфера данных
	 *
	 */
	template <typename A, typename B, typename C>
	/**
	 * @brief Функция хэширования текста с ключом
	 *
	 * @param key    ключ для подписи
	 * @param buffer буфер для хэширования
	 * @param hash   тип хэш-суммы
	 * @param format вид записи выработанной хэш-суммы
	 * @param result результат хэширования
	 *
	 */
	static __AWH_INLINE__ void hmac(const C & key, const B & buffer, const crypto_t::hash_t hash, const crypto_t::format_t format, A & result) noexcept {
		/**
		 * @brief Если вид записи разбору не знаком
		 *
		 * @details Вид записи, разбору не знакомый, отвергается явно: выбор шёл сличением с
		 *          одной лишь шестнадцатеричной записью, и значение, ни одному из видов не
		 *          отвечающее, молча выдавалось бы двоичным - вдвое короче ожидаемого и
		 *          вызывающим не заказанного. Тот же довод стоит у режима блочного шифрования (5.27).
		 *
		 */
		if((format != crypto_t::format_t::HEX) && (format != crypto_t::format_t::RAW)){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Digest format is unsupported", __PRETTY_FUNCTION__, {key.size(), buffer.size(), static_cast <uint16_t> (hash), static_cast <uint16_t> (format)}, log::flag_t::CRITICAL);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Digest format is unsupported", log::flag_t::CRITICAL);
			#endif
			// Выходим из функции
			return;
		}
		/**
		 * @brief Если длина ключа превышает предел разрядности библиотеки криптографии
		 *
		 * @details Предел разрядности довода библиотеки криптографии отвергается и здесь:
		 *          длина ключа приводится к знаковому числу, и ключ свыше двух гигаоктетов
		 *          пошёл бы в подпись по своей обрезанной части.
		 *
		 */
		if(key.size() > static_cast <size_t> (INT32_MAX)){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Key size exceeds the limit of the cryptography library", __PRETTY_FUNCTION__, {key.size(), buffer.size(), static_cast <uint16_t> (hash), static_cast <uint16_t> (format)}, log::flag_t::CRITICAL);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Key size exceeds the limit of the cryptography library", log::flag_t::CRITICAL);
			#endif
			// Выходим из функции
			return;
		}
		/**
		 * @brief Если ключ подписи не задан
		 *
		 * @details Незаданный ключ называется причиной: подпись без ключа выдавала пустоту,
		 *          от отказа выработки неотличимую, и вызывающий видел лишь общую запись о
		 *          невыполненной работе. Сообщение, октетов не имеющее, причиной не
		 *          называется: отказ его - договор всего фреймворка, оглашённый особо (7.3).
		 *
		 */
		if(key.empty() && !buffer.empty()){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Key of the signature is not set", __PRETTY_FUNCTION__, {key.size(), buffer.size(), static_cast <uint16_t> (hash), static_cast <uint16_t> (format)}, log::flag_t::CRITICAL);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Key of the signature is not set", log::flag_t::CRITICAL);
			#endif
			// Выходим из функции
			return;
		}
		// Если ключ и текст для хэширования переданы
		if(!key.empty() && !buffer.empty()){
			/**
			 * Выполняем отлов ошибок
			 */
			try {
				// Выполняем очистку блока с результатом
				result.clear();
				// Определяем разрядность имитовставки по виду хэш-суммы: перечень библиотеки един
				const size_t length = nts::digest::length(static_cast <nts::digest::hash_t> (hash));
				// Если вид хэш-суммы библиотеке не знаком
				if(length == 0){
					// Выполняем очистку блока с результатом
					result.clear();
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						log::debug("Unsupported hash type", __PRETTY_FUNCTION__, {key.size(), buffer.size(), static_cast <uint16_t> (hash), static_cast <uint16_t> (format)}, log::flag_t::CRITICAL);
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						log::print("Unsupported hash type", log::flag_t::CRITICAL);
					#endif
				// Если размер хэш-суммы передан правильно
				} else {
					// Выделяем память для буфера данных
					result.resize(driver::width(length, format), 0);
					// Буфер для бинарного результата подписи
					vector <uint8_t> digest(length, 0);
					/**
					 * @brief Выполняем получение подписи единым вызовом библиотеки
					 *
					 * @details Код возврата проверяется: отказ оставлял в буфере нули, и наружу
					 *          уходила их шестнадцатеричная запись, от настоящей подписи неотличимая.
					 *
					 */
					if(!nts::digest::hmac(static_cast <nts::digest::hash_t> (hash), nts::view_t(reinterpret_cast <const uint8_t *> (key.data()), key.size()), nts::view_t(reinterpret_cast <const uint8_t *> (buffer.data()), buffer.size()), digest.data(), length))
						// Выполняем очистку блока с результатом
						result.clear();
					// Формируем данные имитовставки
					else driver::emit(digest.data(), length, format, result);
					// Выполняем затирание буфера промежуточных значений
					nts::sys::wipe(digest);
				}
			/**
			 * Если возникает ошибка
			 */
			} catch(const exception & error) {
				/**
				 * @brief Выполняем затирание и очистку блока с результатом
				 *
				 * @details Буфер результата гасится, а не очищается: к поре срыва в нём может
				 *          лежать выработанная сумма либо её часть, а очистка содержимого не
				 *          гасит (3.10).
				 *
				 */
				driver::wipe(result);
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					log::debug("%s", __PRETTY_FUNCTION__, {key.size(), buffer.size(), static_cast <uint16_t> (hash), static_cast <uint16_t> (format)}, log::flag_t::CRITICAL, error.what());
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог в лог
					log::print("%s", log::flag_t::CRITICAL, error.what());
				#endif
			}
		}
	}
	/**
	 * @brief Шаблон функции хэширования данных
	 *
	 * @tparam T сигнатура функции
	 *
	 */
	template <typename T>
	/**
	 * @brief Функция хэширования данных
	 *
	 * @param buffer буфер данных для шифрования
	 * @param size   размер данных для шифрования
	 * @param cipher тип шифрования (BASE64, AES128, AES192, AES256)
	 * @param state  объект стейта шифрования
	 * @param result строка куда следует положить результат
	 *
	 * @return       признак успешно выполненной работы
	 */
	static __AWH_INLINE__ bool hash(const char * buffer, const size_t size, const crypto_t::cipher_t cipher, const crypto_t::event_t event, state_t & state, T & result) noexcept {
		/**
		 * @brief Если размер данных превышает предел разрядности библиотеки криптографии
		 *
		 * @details Предел разрядности довода библиотеки криптографии отвергается явно:
		 *          приведение размера к знаковому 32-битному числу молча обрезало буфер,
		 *          и работа выдавала шифротекст части поданных данных за шифротекст всех.
		 *
		 */
		if(size > static_cast <size_t> (INT32_MAX)){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Buffer size exceeds the limit of the cryptography library", __PRETTY_FUNCTION__, {size, static_cast <uint16_t> (cipher), static_cast <uint16_t> (event)}, log::flag_t::CRITICAL);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Buffer size exceeds the limit of the cryptography library", log::flag_t::CRITICAL);
			#endif
			// Выходим из функции с признаком отказа
			return false;
		}
		/**
		 * @brief Если буфер данных передан
		 *
		 * @details Пустое сообщение работой принимается: у него есть шифротекст - вектор
		 *          инициализации и имитовставка, - и разовая работа обязана выдать его так же,
		 *          как выдаёт потоковая.
		 *
		 */
		if((buffer != nullptr) || (size == 0)){
			/**
			 * Выполняем отлов ошибок
			 */
			try {
				// Выполняем очистку блока с результатом
				result.clear();
				/**
				 * Определяем тип шифрования
				 */
				switch(static_cast <uint16_t> (cipher)){
					// Если производится работы с BASE64
					case static_cast <uint16_t> (crypto_t::cipher_t::BASE64): {
						/**
						 * @brief Признак успешно выполненной работы
						 *
						 * @details Признак работы выводится и здесь: прежде ветвь BASE64 доходила
						 *          до общего успешного выхода при любом исходе, и негодный BASE64
						 *          был неотличим от разбора в пустоту.
						 *
						 */
						bool success = false;
						/**
						 * Определяем событие кодирование или декодирование
						 */
						switch(static_cast <uint8_t> (event)){
							// Если производится кодирование данных
							case static_cast <uint8_t> (crypto_t::event_t::ENCODE): {
								// Буфер текстового представления BASE64
								string encoded;
								/**
								 * @brief Если сообщение пусто либо кодирование выполнено
								 *
								 * @details Пустое сообщение кодируется в пустоту: работы здесь нет
								 *          вовсе, и отказом это звать нельзя - договор пустого входа.
								 *
								 */
								if((size == 0) || nts::codec::encode(nts::view_t(reinterpret_cast <const uint8_t *> (buffer), size), encoded)){
									// Переносим запись в буфер результата
									result.assign(encoded.begin(), encoded.end());
									// Запоминаем признак успешно выполненной работы
									success = true;
								// Отказ гасит буфер, а не очищает: часть выхода могла выписаться (3.10)
								} else driver::wipe(result);
							} break;
							// Если производится декодирование данных
							case static_cast <uint8_t> (crypto_t::event_t::DECODE): {
								// Буфер двоичного содержания записи BASE64
								vector <uint8_t> decoded;
								/**
								 * @brief Если запись пуста либо декодирование выполнено
								 *
								 * @details Пустая запись разбирается в пустоту: работы здесь нет
								 *          вовсе, и отказом это звать нельзя - договор пустого входа.
								 *
								 */
								if((size == 0) || nts::codec::decode(nts::view_t(reinterpret_cast <const uint8_t *> (buffer), size), decoded)){
									// Переносим содержание в буфер результата
									result.assign(decoded.begin(), decoded.end());
									// Запоминаем признак успешно выполненной работы
									success = true;
								// Отказ гасит буфер, а не очищает: открытый текст мог выписаться (3.10)
								} else driver::wipe(result);
							} break;
						}
						// Если работа не выполнена
						if(!success)
							// Выходим из функции с признаком отказа
							return false;
					} break;
					// Если производится работы с AES128
					case static_cast <uint16_t> (crypto_t::cipher_t::AES128):
					// Если производится работы с AES192
					case static_cast <uint16_t> (crypto_t::cipher_t::AES192):
					// Если производится работы с AES256
					case static_cast <uint16_t> (crypto_t::cipher_t::AES256):
					// Если производится работа шифром «Кузнечик»
					case static_cast <uint16_t> (crypto_t::cipher_t::KUZNECHIK): {
						// Режим потока по режиму блочного шифрования
						const nts::cipher::regime_t regime = ((state.mode == crypto_t::mode_t::GCM) ? nts::cipher::regime_t::GCM : nts::cipher::regime_t::FEEDBACK);
						// Направление потока по событию
						const nts::cipher::direction_t direction = ((event == crypto_t::event_t::ENCODE) ? nts::cipher::direction_t::ENCRYPT : nts::cipher::direction_t::DECRYPT);
						// Признак того, что отказ завершения означает подделку шифротекста
						const bool tampered = ((event == crypto_t::event_t::DECODE) && (state.mode == crypto_t::mode_t::GCM));
						// Если поток шифрования не заведён (разовая работа)
						if(!state.stream.ready()){
							// Буфер выхода разовой работы
							vector <uint8_t> out;
							// Локальная поточная обёртка разовой работы
							nts::cipher::Stream once;
							/**
							 * @brief Заводим локальный поток разовой работы
							 *
							 * @details Разовая работа заводит локальный поток и прогоняет через него
							 *          весь буфер: вектор инициализации при зашифровании вырабатывается
							 *          из энтропии и уходит первым в выход, при расшифровании копится
							 *          из головы; имитовставку GCM обёртка ведёт сама.
							 *
							 */
							if(!once.start(direction, state.block(), regime)){
								// Затираем и очищаем выходной буфер
								wipe(result);
								/**
								 * Если включён режим отладки
								 */
								#if defined(DEBUG_MODE)
									// Записываем ошибку в лог
									log::debug("Error during AES context initialization", __PRETTY_FUNCTION__, {size, static_cast <uint16_t> (cipher), static_cast <uint16_t> (event)}, log::flag_t::CRITICAL);
								/**
								 * Если режим отладки не включён
								 */
								#else
									// Записываем ошибку в лог
									log::print("Error during AES context initialization", log::flag_t::CRITICAL);
								#endif
								// Выходим из функции с признаком отказа
								return false;
							}
							// Прогоняем весь буфер через локальный поток
							if(!once.update(nts::view_t(reinterpret_cast <const uint8_t *> (buffer), size), out)){
								// Затираем и очищаем выходной буфер
								wipe(result);
								/**
								 * Если включён режим отладки
								 */
								#if defined(DEBUG_MODE)
									// Записываем ошибку в лог
									log::debug("Error cipher update", __PRETTY_FUNCTION__, {size, static_cast <uint16_t> (cipher), static_cast <uint16_t> (event)}, log::flag_t::CRITICAL);
								/**
								 * Если режим отладки не включён
								 */
								#else
									// Записываем ошибку в лог
									log::print("Error cipher update", log::flag_t::CRITICAL);
								#endif
								// Выходим из функции с признаком отказа
								return false;
							}
							// Завершаем локальный поток (сличение/дописывание метки GCM)
							if(!once.finish(out)){
								// Затираем и очищаем выходной буфер
								wipe(result);
								/**
								 * Если включён режим отладки
								 */
								#if defined(DEBUG_MODE)
									// Записываем ошибку в лог
									log::debug((tampered ? "Authentication of the ciphertext failed" : "Error cipher final"), __PRETTY_FUNCTION__, {size, static_cast <uint16_t> (cipher), static_cast <uint16_t> (event)}, log::flag_t::WARNING);
								/**
								 * Если режим отладки не включён
								 */
								#else
									// Записываем ошибку в лог
									log::print((tampered ? "Authentication of the ciphertext failed" : "Error cipher final"), log::flag_t::WARNING);
								#endif
								// Выходим из функции с признаком отказа
								return false;
							}
							// Переносим выход разовой работы в буфер результата
							result.assign(out.begin(), out.end());
						// Если поток шифрования заведён (потоковая работа)
						} else {
							// Очищаем выходной буфер
							result.clear();
							/**
							 * @brief Если направление работы не совпадает с направлением потока
							 *
							 * @details Направление работы сверяется с тем, на которое заведён поток:
							 *          поток, заведённый на шифрование, расшифровать не может, и
							 *          расшифровка поверх него молча шифровала бы ещё раз.
							 *
							 */
							if(state.event != event){
								/**
								 * Если включён режим отладки
								 */
								#if defined(DEBUG_MODE)
									// Записываем ошибку в лог
									log::debug("Direction of the stream cipher does not match the one it was initialized with", __PRETTY_FUNCTION__, {size, static_cast <uint16_t> (cipher), static_cast <uint16_t> (event)}, log::flag_t::CRITICAL);
								/**
								 * Если режим отладки не включён
								 */
								#else
									// Записываем ошибку в лог
									log::print("Direction of the stream cipher does not match the one it was initialized with", log::flag_t::CRITICAL);
								#endif
								// Выходим из функции с признаком отказа
								return false;
							}
							// Буфер выхода порции потока
							vector <uint8_t> out;
							/**
							 * @brief Подаём порцию в поточную обёртку
							 *
							 * @details Порция подаётся в поточную обёртку: вектор инициализации и
							 *          удерживаемый хвост имитовставки GCM обёртка ведёт сама,
							 *          пустая выдача - законный успех.
							 *
							 */
							if(!state.stream.update(nts::view_t(reinterpret_cast <const uint8_t *> (buffer), size), out)){
								// Затираем и очищаем выходной буфер
								wipe(result);
								/**
								 * @brief Выполняем сброс стейта шифрования
								 *
								 * @details Стейт сбрасывается: часть потока обёрткой уже поглощена,
								 *          и продолжать работу поверх неё нельзя - поток разошёлся бы
								 *          с шифротекстом безвозвратно.
								 *
								 */
								state.reset();
								/**
								 * Если включён режим отладки
								 */
								#if defined(DEBUG_MODE)
									// Записываем ошибку в лог
									log::debug("Error cipher update", __PRETTY_FUNCTION__, {size, static_cast <uint16_t> (cipher), static_cast <uint16_t> (event)}, log::flag_t::CRITICAL);
								/**
								 * Если режим отладки не включён
								 */
								#else
									// Записываем ошибку в лог
									log::print("Error cipher update", log::flag_t::CRITICAL);
								#endif
								// Выходим из функции с признаком отказа
								return false;
							}
							// Переносим выход порции в буфер результата
							result.assign(out.begin(), out.end());
						}
					} break;
					// Если тип шифрования не установлен либо разбору не знаком
					default: {
						/**
						 * Если включён режим отладки
						 */
						#if defined(DEBUG_MODE)
							// Записываем ошибку в лог
							log::debug("Cipher type is not set", __PRETTY_FUNCTION__, {size, static_cast <uint16_t> (cipher), static_cast <uint16_t> (event)}, log::flag_t::WARNING);
						/**
						 * Если режим отладки не включён
						 */
						#else
							// Записываем ошибку в лог
							log::print("Cipher type is not set", log::flag_t::WARNING);
						#endif
						// Выходим из функции с признаком отказа
						return false;
					}
				}
			/**
			 * Если возникает ошибка
			 */
			} catch(const exception & error) {
				/**
				 * @brief Затираем и очищаем блок с результатом
				 *
				 * @details Стейт сбрасывается наравне с прочими отказами потокового пути (4.6):
				 *          сбой отведения памяти мог застать поток посреди работы - с частью
				 *          порции, уже поглощённой контекстом, либо с испорченным удерживаемым
				 *          хвостом, - и следующая порция разошлась бы с шифротекстом.
				 *
				 * @details Сбрасывается он лишь при работе с симметричным ключом: работа с
				 *          BASE64 стейта не касается вовсе, и сбой её сносил бы заведённый
				 *          поток заодно - при том, что поток этот к сбою отношения не имеет.
				 *
				 */
				wipe(result);
				/**
				 * Определяем тип шифрования
				 */
				switch(static_cast <uint16_t> (cipher)){
					// Если производится работы с AES128
					case static_cast <uint16_t> (crypto_t::cipher_t::AES128):
					// Если производится работы с AES192
					case static_cast <uint16_t> (crypto_t::cipher_t::AES192):
					// Если производится работы с AES256
					case static_cast <uint16_t> (crypto_t::cipher_t::AES256):
					// Если производится работа шифром «Кузнечик»
					case static_cast <uint16_t> (crypto_t::cipher_t::KUZNECHIK): {
						// Если поток шифрования заведён
						if(state.stream.ready())
							// Выполняем сброс стейта шифрования
							state.reset();
					} break;
				}
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					log::debug("%s", __PRETTY_FUNCTION__, {size, static_cast <uint16_t> (cipher), static_cast <uint16_t> (event)}, log::flag_t::CRITICAL, error.what());
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог
					log::print("%s", log::flag_t::CRITICAL, error.what());
				#endif
				// Выходим из функции с признаком отказа
				return false;
			}
			// Выводим признак успешно выполненной работы
			return true;
		}
		// Выводим признак отказа
		return false;
	}

	/**
	 * Для операционной системы отличной от MS Windows
	 */
	#if !defined(_WIN32) && !defined(_WIN64)
		/**
		 * @brief Функция доведения записи файла до носителя
		 *
		 * @details Переименование ставит на место запись, но не обещает, что запись эта
		 *          до носителя дошла: при обрыве питания на месте прежнего ключа мог бы
		 *          оказаться файл пустой либо недописанный - переименование прошло, а
		 *          содержимое ещё лежало в кэше системы. Доводятся оба: сам файл прежде
		 *          переименования и каталог после - имя в каталоге хранится наравне с
		 *          содержимым и своего доведения требует.
		 *
		 * @param path путь к файлу, чей каталог доводится
		 * @return     признак доведения записи каталога
		 *
		 */
		static __AWH_INLINE__ bool settled(const string & path) noexcept {
			// Выполняем поиск конца имени каталога
			const size_t pos = path.rfind('/');
			// Получаем имя каталога, в котором лежит файл
			const string folder((pos == string::npos) ? "." : ((pos == 0) ? "/" : path.substr(0, pos)));
			// Открываем каталог для доведения его записи
			const int32_t fd = ::open(folder.c_str(), O_RDONLY);
			// Если каталог открыть не удалось
			if(fd < 0)
				// Выводим признак отказа
				return false;
			// Выполняем доведение записи каталога до носителя
			const bool result = (::fsync(fd) == 0);
			// Закрываем каталог
			::close(fd);
			// Выводим признак доведения записи каталога
			return result;
		}
	#endif

	/**
	 * @brief Функция чтения файла целиком в строку
	 *
	 * @param path путь к читаемому файлу
	 * @param text строка, в которую помещается содержимое файла
	 * @return     признак успешности чтения файла
	 *
	 */
	static __AWH_INLINE__ bool read(const string & path, string & text) noexcept {
		// Очищаем строку содержимого
		text.clear();
		// Файл для чтения
		FILE * file = nullptr;
		/**
		 * Для операционной системы MS Windows
		 */
		#if defined(_WIN32) || defined(_WIN64)
			// Открываем файл
			file = ::_wfopen(fmk::convert(path).c_str(), L"rb");
		/**
		 * Для других операционных систем
		 */
		#else
			// Открываем файл
			file = ::fopen(path.c_str(), "rb");
		#endif
		// Если файл открыт удачно
		if(file != nullptr){
			// Устанавливаем указатель чтения в конец файла
			::fseek(file, 0, SEEK_END);
			// Получаем размер файла
			const size_t size = static_cast <size_t> (::ftell(file));
			// Возвращаем указатель чтения в начало файла
			::fseek(file, 0, SEEK_SET);
			// Отводим место под содержимое файла
			text.resize(size);
			// Читаем файл целиком
			const size_t length = ::fread(text.data(), 1, size, file);
			// Закрываем файл
			::fclose(file);
			// Если файл прочитан целиком
			if(length == size)
				// Выводим признак успешности чтения
				return true;
			// Снимаем недописанное содержимое
			text.clear();
		}
		// Выводим признак отказа чтения
		return false;
	}
	/**
	 * @brief Функция оглашения разрядности ввозимого ключа RSA
	 *
	 * @details Выработка ключа разрядность ниже порога отвергает, а ввод её лишь
	 *          оглашает, и отказа здесь нет ни для приватного ключа, ни для
	 *          открытого. Довод изложен решением 5.20: вводимый ключ у вызывающей
	 *          стороны уже есть, и работы, которые короткий ключ выполнить в
	 *          состоянии - проверка давней подписи, расшифровка старых данных, -
	 *          отказом на вводе стали бы невыполнимы вовсе. Выбор разрядности
	 *          принадлежит не модулю, а тому, кто ключ подаёт.
	 *
	 *          Прежде того ключ вводился молча, и слабость его наружу ничем не
	 *          выказывалась. Порог оглашения задан меткой сборки и потому переменен.
	 *
	 * @param bits разрядность ввозимого ключа RSA
	 * @param type род ввозимого ключа
	 *
	 */
	static __AWH_INLINE__ void strength(const size_t bits, const crypto_t::key_type_t type) noexcept {
		// Если разрядность ключа порога достигает
		if(bits >= static_cast <size_t> (AWH_CRYPTO_RSA_BITS))
			// Выходим из функции
			return;
		// Если ввозится приватный ключ
		if(type == crypto_t::key_type_t::PRIVATE){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем предупреждение в лог
				log::debug("Private key size %zu bits is below the recommended limit", __PRETTY_FUNCTION__, {bits, static_cast <uint16_t> (type)}, log::flag_t::WARNING, bits);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем предупреждение в лог
				log::print("Private key size %zu bits is below the recommended limit", log::flag_t::WARNING, bits);
			#endif
			// Выходим из функции
			return;
		}
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем предупреждение в лог
			log::debug("Public key size %zu bits is below the recommended limit", __PRETTY_FUNCTION__, {bits, static_cast <uint16_t> (type)}, log::flag_t::WARNING, bits);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем предупреждение в лог
			log::print("Public key size %zu bits is below the recommended limit", log::flag_t::WARNING, bits);
		#endif
	}
	/**
	 * @brief Функция инициализации контекста шифрования
	 *
	 * @param cipher тип шифрования (AES128, AES192, AES256)
	 * @param hash   тип хэш-суммы
	 * @param pass   пароль для шифрования
	 * @param salt   соль для шифрования
	 * @param rounds количество итераций PBKDF2
	 * @param state  стейт шифрования AES
	 * @return       результат инициализации
	 *
	 */
	static __AWH_INLINE__ bool cipher(const crypto_t::cipher_t cipher, const crypto_t::mode_t mode, const crypto_t::hash_t hash, const bytes_t & pass, const bytes_t & salt, const uint32_t rounds, state_t & state) noexcept {
		// Переменная результата
		bool result = false;
		// Если пароль для шифрования не пустой
		if(!pass.empty()){
			/**
			 * Выполняем отлов ошибок
			 */
			try {
				/**
				 * @brief Выполняем затирание прежнего ключа шифрования
				 *
				 * @details Прежние ключ и вектор затираются перед выводом новых: освобождение
				 *          набора содержимое не гасит, и прежний ключ оставался лежать в памяти.
				 *          Гасится вся отведённая ёмкость, а не длина: укорочение набора
				 *          содержимое его не трогает, и хвост прежнего значения оставался бы
				 *          лежать за длиной.
				 *
				 */
				secret::erase(state.key);
				// Обнуляем массив ключа
				state.key.clear();
				/**
				 * Определяем длину шифрования
				 */
				switch(static_cast <uint16_t> (cipher)){
					// Устанавливаем шифрование в 128
					case static_cast <uint16_t> (crypto_t::cipher_t::AES128):
						// Устанавливаем размер массива KEY
						state.key.resize(16, 0);
					break;
					// Устанавливаем шифрование в 192
					case static_cast <uint16_t> (crypto_t::cipher_t::AES192):
						// Устанавливаем размер массива KEY
						state.key.resize(24, 0);
					break;
					// Устанавливаем шифрование в 256
					case static_cast <uint16_t> (crypto_t::cipher_t::AES256):
						// Устанавливаем размер массива KEY
						state.key.resize(32, 0);
					break;
					// Устанавливаем шифр «Кузнечик» по ГОСТ Р 34.12-2015
					case static_cast <uint16_t> (crypto_t::cipher_t::KUZNECHIK):
						// Устанавливаем размер массива KEY
						state.key.resize(32, 0);
					break;
					// Если ничего не выбрано
					default: {
						/**
						 * Если включён режим отладки
						 */
						#if defined(DEBUG_MODE)
							// Записываем ошибку в лог
							log::debug("Unsupported cipher type", __PRETTY_FUNCTION__, {static_cast <uint16_t> (cipher), static_cast <uint16_t> (mode), static_cast <uint16_t> (hash), rounds}, log::flag_t::CRITICAL);
						/**
						 * Если режим отладки не включён
						 */
						#else
							// Записываем ошибку в лог
							log::print("Unsupported cipher type", log::flag_t::CRITICAL);
						#endif
						/**
						 * @brief Выполняем сброс стейта AES-шифрования
						 *
						 * @details Стейт сбрасывается на всяком отказе вывода ключа: ключ к этой поре
						 *          уже отведён и заполнен нулями, а метки разрядности и хэш-суммы
						 *          остались от прежнего вывода - следующий вызов с прежними метками
						 *          счёл бы ключ готовым и зашифровал бы нулевым ключом, никому не сообщив.
						 *
						 */
						state.reset();
						// Возвращаем результат работы функции
						return result;
					}
				}
				/**
				 * @brief Если режим блочного шифрования не задан либо разбору не знаком
				 *
				 * @details Режим блочного шифрования отвергается, если он не задан: прежде
				 *          режим был один и в доводах не значился вовсе. Отвергается и всякий
				 *          иной, разбору не знакомый: отбор шифра ведётся сличением с одним
				 *          лишь счётчиком Галуа, и значение, ни одному из режимов не отвечающее,
				 *          молча ушло бы в гаммирование - в работу без проверки подлинности,
				 *          которой вызывающий не просил. Шифр к этой поре ещё не в деле:
				 *          длина вектора инициализации берётся у него ниже.
				 *
				 */
				if((mode != crypto_t::mode_t::GCM) && (mode != crypto_t::mode_t::CFB)){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						log::debug("Block cipher mode is not set or is unsupported", __PRETTY_FUNCTION__, {static_cast <uint16_t> (cipher), static_cast <uint16_t> (mode), static_cast <uint16_t> (hash), rounds}, log::flag_t::CRITICAL);
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						log::print("Block cipher mode is not set or is unsupported", log::flag_t::CRITICAL);
					#endif
					/**
					 * @brief Выполняем сброс стейта AES-шифрования
					 *
					 * @details Стейт сбрасывается на всяком отказе вывода ключа: ключ к этой поре
					 *          уже отведён и заполнен нулями, а метки разрядности и хэш-суммы
					 *          остались от прежнего вывода - следующий вызов с прежними метками
					 *          счёл бы ключ готовым и зашифровал бы нулевым ключом, никому не сообщив.
					 *
					 */
					state.reset();
					// Возвращаем результат работы функции
					return result;
				}
				// Если вид хэш-суммы библиотеке не знаком
				if(nts::digest::length(static_cast <nts::digest::hash_t> (hash)) == 0){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						log::debug("Unsupported hash type", __PRETTY_FUNCTION__, {static_cast <uint16_t> (cipher), static_cast <uint16_t> (mode), static_cast <uint16_t> (hash), rounds}, log::flag_t::CRITICAL);
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						log::print("Unsupported hash type", log::flag_t::CRITICAL);
					#endif
					/**
					 * @brief Выполняем сброс стейта AES-шифрования
					 *
					 * @details Стейт сбрасывается на всяком отказе вывода ключа: ключ к этой поре
					 *          уже отведён и заполнен нулями, а метки разрядности и хэш-суммы
					 *          остались от прежнего вывода - следующий вызов с прежними метками
					 *          счёл бы ключ готовым и зашифровал бы нулевым ключом, никому не сообщив.
					 *
					 */
					state.reset();
					// Возвращаем результат работы функции
					return result;
				}
				/**
				 * @brief Если длина пароля либо соли превышает предел разрядности библиотеки криптографии
				 *
				 * @details Из пароля выводится один лишь ключ: вектор инициализации выводился
				 *          оттуда же, отчего повторное шифрование теми же паролем и солью
				 *          давало ту же гамму - два сообщения, сложенные по модулю два, выдавали
				 *          друг друга без всякого ключа. Вектор теперь берётся случайным на
				 *          каждое сообщение и выписывается в начало шифротекста.
				 *
				 * @details Предел разрядности довода библиотеки криптографии отвергается явно
				 *          и здесь: длины пароля и соли приводятся к знаковому 32-битному
				 *          числу, и пароль свыше двух гигаоктетов вывелся бы в ключ по своей
				 *          обрезанной части - работа думала бы, что взяла его целиком.
				 *
				 */
				if((pass.size() > static_cast <size_t> (INT32_MAX)) || (salt.size() > static_cast <size_t> (INT32_MAX))){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						log::debug("Password or salt size exceeds the limit of the cryptography library", __PRETTY_FUNCTION__, {static_cast <uint16_t> (cipher), static_cast <uint16_t> (mode), static_cast <uint16_t> (hash), rounds}, log::flag_t::CRITICAL);
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						log::print("Password or salt size exceeds the limit of the cryptography library", log::flag_t::CRITICAL);
					#endif
					/**
					 * @brief Выполняем сброс стейта AES-шифрования
					 *
					 * @details Стейт сбрасывается на всяком отказе вывода ключа: ключ к этой поре
					 *          уже отведён и заполнен нулями, а метки разрядности и хэш-суммы
					 *          остались от прежнего вывода - следующий вызов с прежними метками
					 *          счёл бы ключ готовым и зашифровал бы нулевым ключом, никому не сообщив.
					 *
					 */
					state.reset();
					// Возвращаем результат работы функции
					return result;
				}
				/**
				 * @brief Если соль вывода ключа не установлена
				 *
				 * @details Соль работой не требуется, но без неё вывод ключа теряет всякую
				 *          стойкость к предвычисленным таблицам: один и тот же пароль даёт
				 *          один и тот же ключ у всех, кто им пользуется.
				 *
				 */
				if(salt.empty()){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем предупреждение в лог
						log::debug("Key derivation without a salt is vulnerable to precomputed tables", __PRETTY_FUNCTION__, {static_cast <uint16_t> (cipher), static_cast <uint16_t> (mode), static_cast <uint16_t> (hash), rounds}, log::flag_t::WARNING);
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем предупреждение в лог
						log::print("Key derivation without a salt is vulnerable to precomputed tables", log::flag_t::WARNING);
					#endif
				}
				/**
				 * @brief Выполняем вывод ключа шифрования единым вызовом библиотеки
				 *
				 * @details Вывод ключа шифрования берёт хэш-функцию библиотеки: единый вызов
				 *          PBKDF2 по RFC 8018 закрывает и классические хэши, и ГОСТ Р 34.11-2012,
				 *          оттого отдельная ветка для Стрибога более не нужна.
				 *
				 */
				result = nts::digest::pbkdf2(
					static_cast <nts::digest::hash_t> (hash),
					nts::view_t(pass.data(), pass.size()),
					nts::view_t(salt.data(), salt.size()),
					rounds, state.key.data(), state.key.size()
				);
				// Если инициализация не произошла
				if(!result){
					// Выполняем сброс стейта AES-шифрования
					state.reset();
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						log::debug("Generate key and IV failed", __PRETTY_FUNCTION__, {static_cast <uint16_t> (cipher), static_cast <uint16_t> (mode), static_cast <uint16_t> (hash), rounds}, log::flag_t::CRITICAL);
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						log::print("Generate key and IV failed", log::flag_t::CRITICAL);
					#endif
				// Если инициализация произошла успешно
				} else {
					// Если шифрование ведётся шифром «Кузнечик»
					if(cipher == crypto_t::cipher_t::KUZNECHIK)
						// Разворачиваем ключ шифра «Кузнечик»
						result = state.kuznyechik.key(nts::view_t(state.key.data(), state.key.size()));
					// Разворачиваем ключ базового шифра AES
					else result = state.aes.key(nts::view_t(state.key.data(), state.key.size()));
					// Устанавливаем тип хэш-суммы в стейт
					state.hash = hash;
					// Устанавливаем режим блочного шифрования в стейт
					state.mode = mode;
					// Устанавливаем тип шифрования в стейт
					state.cipher = cipher;
					// Устанавливаем количество итераций вывода ключа в стейт
					state.rounds = rounds;
				}
			/**
			 * Если возникает ошибка
			 */
			} catch(const exception & error) {
				/**
				 * @brief Снимаем признак успешно выполненной работы
				 *
				 * @details Стейт сбрасывается целиком по тому же доводу, что и при отказе
				 *          вывода ключа: сбой мог застать работу после отведения ключа, но
				 *          до его вывода.
				 *
				 */
				result = false;
				// Выполняем сброс стейта AES-шифрования
				state.reset();
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					log::debug("%s", __PRETTY_FUNCTION__, {static_cast <uint16_t> (cipher), static_cast <uint16_t> (mode), static_cast <uint16_t> (hash), rounds}, log::flag_t::CRITICAL, error.what());
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог
					log::print("%s", log::flag_t::CRITICAL, error.what());
				#endif
			}
		}
		// Возвращаем результат работы функции
		return result;
	}
};

/**
 * @brief Конструктор структуры "Params_RSA"
 *
 */
awh::Crypto::Params_RSA::Params_RSA() noexcept :
 rounds(AWH_CRYPTO_AES_ROUNDS),
 mode(crypto_t::mode_t::GCM),
 padding(crypto_t::padding_t::PSS),
 salt(), password(), passwordRSA(),
 state(nullptr), key(nullptr) {}

/**
 * @brief Метод проверки готовности объекта к работе
 *
 * @return результат проверки готовности
 *
 */
bool awh::Crypto::ready() const noexcept {
	// Если стейт шифрования и ключевые данные отведены
	if((this->_params.state != nullptr) && (this->_params.key != nullptr) && (this->_keyring != nullptr))
		// Выводим готовность объекта к работе
		return true;
	/**
	 * Если включён режим отладки
	 */
	#if defined(DEBUG_MODE)
		// Записываем ошибку в лог
		log::debug("Object is not constructed, memory allocation has failed", __PRETTY_FUNCTION__, {}, log::flag_t::CRITICAL);
	/**
	 * Если режим отладки не включён
	 */
	#else
		// Записываем ошибку в лог
		log::print("Object is not constructed, memory allocation has failed", log::flag_t::CRITICAL);
	#endif
	// Выводим неготовность объекта к работе
	return false;
}
/**
 * @brief Метод установки количества итераций PBKDF2 для вывода ключа AES
 *
 * @param round количество итераций PBKDF2
 *
 */
void awh::Crypto::roundAES(const uint32_t round) noexcept {
	// Если объект собран не был
	if(!this->ready())
		// Выходим из метода
		return;
	/**
	 * Выполняем отлов ошибок
	 */
	try {
		/**
		 * @brief Если количество итераций не задано либо предел разрядности превышает
		 *
		 * @details Негодное количество итераций отвергается здесь, а не в глубине вывода
		 *          ключа: оттуда пришёл бы отказ OpenSSL без указания на настоящую причину.
		 *          Отвергается и превышение предела разрядности: количество приводится к
		 *          знаковому 32-битному числу, и большее обращалось бы в отрицательное -
		 *          работа думала бы, что задала перебору цену, а задала бы отказ.
		 *
		 */
		if((round == 0) || (round > static_cast <uint32_t> (INT32_MAX))){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Number of PBKDF2 iterations must be within one and the limit of the cryptography library", __PRETTY_FUNCTION__, {round}, log::flag_t::CRITICAL);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Number of PBKDF2 iterations must be within one and the limit of the cryptography library", log::flag_t::CRITICAL);
			#endif
			// Выходим из функции
			return;
		}
		// Устанавливаем количество раундов шифрования
		this->_params.rounds = round;
		// Сбрасываем стейт шифрования
		this->_params.state->reset();
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {static_cast <uint16_t> (round)}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
}
/**
 * @brief Метод установки соли шифрования
 *
 * @param salt соль для шифрования
 *
 */
void awh::Crypto::salt(string_view salt) noexcept {
	// Если объект собран не был
	if(!this->ready())
		// Выходим из метода
		return;
	/**
	 * Выполняем отлов ошибок
	 */
	try {
		/**
		 * @brief Если длина соли вывода ключа превышает предел разрядности библиотеки криптографии
		 *
		 * @details Предел разрядности довода библиотеки криптографии отвергается на самом
		 *          установщике наравне с паролем защиты ключа (5.13): длина приводится к
		 *          знаковому 32-битному числу при выводе ключа, и отказ, случись он там,
		 *          пришёл бы много позже самой ошибки вызывающего.
		 *
		 */
		if(salt.size() > static_cast <size_t> (INT32_MAX)){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Salt size exceeds the limit of the cryptography library", __PRETTY_FUNCTION__, {salt}, log::flag_t::CRITICAL);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Salt size exceeds the limit of the cryptography library", log::flag_t::CRITICAL);
			#endif
			// Выходим из функции
			return;
		}
		/**
		 * @brief Собираем новое значение прежде правки объекта
		 *
		 * @details Новое значение собирается прежде правки объекта, а не поверх затёртого:
		 *          присвоение отводит память и потому способно отказать, а к поре отказа
		 *          прежнее значение было уже погашено и стейт ещё не сброшен. Объект оставался
		 *          с нулями в поле и с прежним выведенным ключом в стейте, и следующий вывод
		 *          ключа пошёл бы от нулей, никому о том не сообщив.
		 *
		 */
		bytes_t value(reinterpret_cast <const uint8_t *> (salt.data()), reinterpret_cast <const uint8_t *> (salt.data()) + salt.size());
		// Сбрасываем стейт шифрования
		this->_params.state->reset();
		/**
		 * @brief Выполняем затирание прежнего значения
		 *
		 * @details Прежняя соль вывода ключа затирается: строка стандартной библиотеки при записи
		 *          поверх содержимое не гасит, и прежнее значение оставалось лежать в памяти
		 *          до тех пор, покуда её не выдадут кому-то ещё. Гасится вся ёмкость, а не
		 *          длина: короткое значение поверх длинного оставило бы хвост прежнего.
		 *
		 */
		secret::erase(this->_params.salt);
		/**
		 * @brief Переносим собранное значение
		 *
		 * @details Перенос отведения памяти не требует и отказать не может, поэтому объект
		 *          правится им одним. Собранное значение затирается следом по всей его ёмкости,
		 *          а не по длине: короткие строки лежат внутри самого объекта строки, и перенос
		 *          оттуда их не убирает, а длину при этом обнуляет - затирание по длине не
		 *          тронуло бы ничего.
		 *
		 */
		this->_params.salt = ::move(value);
		// Выполняем затирание собранного значения
		secret::erase(value);
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {salt}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
}
/**
 * @brief Метод установки пароля шифрования
 *
 * @param password пароль шифрования
 *
 */
void awh::Crypto::password(string_view password) noexcept {
	// Если объект собран не был
	if(!this->ready())
		// Выходим из метода
		return;
	/**
	 * Выполняем отлов ошибок
	 */
	try {
		/**
		 * @brief Если длина пароля шифрования превышает предел разрядности библиотеки криптографии
		 *
		 * @details Предел разрядности довода библиотеки криптографии отвергается на самом
		 *          установщике наравне с паролем защиты ключа (5.13): длина приводится к
		 *          знаковому 32-битному числу при выводе ключа, и отказ, случись он там,
		 *          пришёл бы много позже самой ошибки вызывающего.
		 *
		 */
		if(password.size() > static_cast <size_t> (INT32_MAX)){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Password size exceeds the limit of the cryptography library", __PRETTY_FUNCTION__, {password}, log::flag_t::CRITICAL);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Password size exceeds the limit of the cryptography library", log::flag_t::CRITICAL);
			#endif
			// Выходим из функции
			return;
		}
		/**
		 * @brief Собираем новое значение прежде правки объекта
		 *
		 * @details Новое значение собирается прежде правки объекта, а не поверх затёртого:
		 *          присвоение отводит память и потому способно отказать, а к поре отказа
		 *          прежнее значение было уже погашено и стейт ещё не сброшен. Объект оставался
		 *          с нулями в поле и с прежним выведенным ключом в стейте, и следующий вывод
		 *          ключа пошёл бы от нулей, никому о том не сообщив.
		 *
		 */
		bytes_t value(reinterpret_cast <const uint8_t *> (password.data()), reinterpret_cast <const uint8_t *> (password.data()) + password.size());
		// Сбрасываем стейт шифрования
		this->_params.state->reset();
		/**
		 * @brief Выполняем затирание прежнего значения
		 *
		 * @details Прежний пароль шифрования затирается: строка стандартной библиотеки при записи
		 *          поверх содержимое не гасит, и прежнее значение оставалось лежать в памяти
		 *          до тех пор, покуда её не выдадут кому-то ещё. Гасится вся ёмкость, а не
		 *          длина: короткое значение поверх длинного оставило бы хвост прежнего.
		 *
		 */
		secret::erase(this->_params.password);
		/**
		 * @brief Переносим собранное значение
		 *
		 * @details Перенос отведения памяти не требует и отказать не может, поэтому объект
		 *          правится им одним. Собранное значение затирается следом по всей его ёмкости,
		 *          а не по длине: короткие строки лежат внутри самого объекта строки, и перенос
		 *          оттуда их не убирает, а длину при этом обнуляет - затирание по длине не
		 *          тронуло бы ничего.
		 *
		 */
		this->_params.password = ::move(value);
		// Выполняем затирание собранного значения
		secret::erase(value);
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {password}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
}
/**
 * @brief Метод установки режима блочного шифрования
 *
 * @param mode режим блочного шифрования
 *
 */
void awh::Crypto::mode(const mode_t mode) noexcept {
	// Если объект собран не был
	if(!this->ready())
		// Выходим из метода
		return;
	/**
	 * Выполняем отлов ошибок
	 */
	try {
		// Устанавливаем режим блочного шифрования
		this->_params.mode = mode;
		// Сбрасываем стейт шифрования
		this->_params.state->reset();
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {static_cast <uint16_t> (mode)}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
}
/**
 * @brief Метод извлечения режима блочного шифрования
 *
 * @return режим блочного шифрования
 *
 */
awh::Crypto::mode_t awh::Crypto::mode() const noexcept {
	// Выводим режим блочного шифрования
	return this->_params.mode;
}
/**
 * @brief Метод установки схемы дополнения подписи RSA
 *
 * @param padding схема дополнения подписи RSA
 *
 */
void awh::Crypto::padding(const padding_t padding) noexcept {
	// Если объект собран не был
	if(!this->ready())
		// Выходим из метода
		return;
	// Устанавливаем схему дополнения подписи RSA
	this->_params.padding = padding;
}
/**
 * @brief Метод извлечения схемы дополнения подписи RSA
 *
 * @return схема дополнения подписи RSA
 *
 */
awh::Crypto::padding_t awh::Crypto::padding() const noexcept {
	// Выводим схему дополнения подписи RSA
	return this->_params.padding;
}
/**
 * @brief Метод установки пароля защиты приватного ключа RSA
 *
 * @param password пароль защиты приватного ключа RSA
 *
 */
void awh::Crypto::passwordRSA(string_view password) noexcept {
	// Если объект собран не был
	if(!this->ready())
		// Выходим из метода
		return;
	/**
	 * @brief Если длина пароля защиты приватного ключа предел выдачи превышает
	 *
	 * @details Предел выдачи пароля отвергается установкой: пароль длиннее защитил бы ключ
	 *          целиком, а обратно подавался бы обрезанным - и ключ, только что выписанный,
	 *          тем же объектом не открывался. Установка отвергается, а прежний пароль
	 *          сохраняется: объектом и дальше открываются ключи, им защищённые.
	 *
	 */
	if(password.size() > static_cast <size_t> (1024)){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Private key password size exceeds the limit of the cryptography library", __PRETTY_FUNCTION__, {password}, log::flag_t::CRITICAL);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Private key password size exceeds the limit of the cryptography library", log::flag_t::CRITICAL);
		#endif
		// Выходим из метода
		return;
	}
	/**
	 * Выполняем отлов ошибок
	 */
	try {
		/**
		 * @brief Собираем новое значение прежде правки объекта
		 *
		 * @details Новое значение собирается прежде правки объекта, а не поверх затёртого:
		 *          присвоение отводит память и потому способно отказать, а к поре отказа
		 *          прежнее значение было уже погашено. Объект оставался с нулями в поле, и
		 *          следующая выдача ключа защитила бы его нулевым паролем, никому о том не
		 *          сообщив. Стейт AES этот пароль не трогает вовсе и сбрасывать его незачем -
		 *          тем и отличается порядок здесь от порядка у пароля шифрования данных (3.9).
		 *
		 */
		bytes_t value(reinterpret_cast <const uint8_t *> (password.data()), reinterpret_cast <const uint8_t *> (password.data()) + password.size());
		/**
		 * @brief Выполняем затирание прежнего значения
		 *
		 * @details Прежний пароль защиты приватного ключа затирается: строка стандартной библиотеки при записи
		 *          поверх содержимое не гасит, и прежнее значение оставалось лежать в памяти
		 *          до тех пор, покуда её не выдадут кому-то ещё. Гасится вся ёмкость, а не
		 *          длина: короткое значение поверх длинного оставило бы хвост прежнего.
		 *
		 */
		secret::erase(this->_params.passwordRSA);
		/**
		 * @brief Переносим собранное значение
		 *
		 * @details Перенос отведения памяти не требует и отказать не может, поэтому объект
		 *          правится им одним. Собранное значение затирается следом по всей его ёмкости,
		 *          а не по длине: короткие строки лежат внутри самого объекта строки, и перенос
		 *          оттуда их не убирает, а длину при этом обнуляет - затирание по длине не
		 *          тронуло бы ничего.
		 *
		 */
		this->_params.passwordRSA = ::move(value);
		// Выполняем затирание собранного значения
		secret::erase(value);
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {password}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
}
/**
 * @brief Метод преобразования 128-битного хэша в 64-битный
 *
 * @details Половины хэша сводятся функцией слияния: свёртка перемешиванием мультипликативна, и
 *          нулевая половина обнуляет её целиком - хэш с одной нулевой половиной сворачивался в ноль
 *          независимо от второй половины. Слияние перемешивает каждую половину по отдельности и
 *          складывает результаты по модулю два, поэтому обе половины значимы при любом своём значении.
 *
 * @param hash 128-битный хэш
 * @return     64-битный хэш
 *
 */
uint64_t awh::Crypto::hash128to64(const uint128_t & hash) const noexcept {
	// Первая половина 128-битного хэша
	uint64_t value1 = 0;
	// Вторая половина 128-битного хэша
	uint64_t value2 = 0;
	// Копируем первую половину 128-битного хэша
	::memcpy(&value1, hash.data(), sizeof(value1));
	// Копируем вторую половину 128-битного хэша
	::memcpy(&value2, hash.data() + sizeof(value1), sizeof(value2));
	// Выводим слияние половин 128-битного хэша
	return hashing::merge(value1, value2);
}
/**
 * @brief Шаблон метода хэширования текста
 *
 * @tparam T тип возвращаемого результата
 *
 */
template <typename T>
/**
 * @brief Метод хэширования текста
 *
 * @param buffer буфер данных для хэширования
 * @param hash   тип хэш-суммы
 * @param format вид записи выработанной хэш-суммы
 * @return       результат хэширования
 *
 */
auto awh::Crypto::hash(string_view buffer, const hash_t hash, const format_t format) const noexcept -> T {
	// Переменная результата
	T result;
	// Если текст передан
	if(!buffer.empty()){
		// Выполняем хэширование
		driver::hash(buffer, hash, format, result);
		// Если хэширование не вышло
		if(result.empty()){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug(
					"Hashing of the text of %zu octets could not be performed",
					__PRETTY_FUNCTION__, {
						buffer.size(),
						static_cast <uint16_t> (hash),
						static_cast <uint16_t> (format)
					}, log::flag_t::WARNING,
					buffer.size()
				);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print(
					"Hashing of the text of %zu octets could not be performed",
					log::flag_t::WARNING,
					buffer.size()
				);
			#endif
		}
	}
	// Возвращаем результат работы функции
	return result;
}
/**
 * @brief Явный специализированный шаблон метода хэширования текста с выводом результата в строку
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ string awh::Crypto::hash <string> (string_view, const hash_t, const format_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода хэширования текста с выводом результата в буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ vector <char> awh::Crypto::hash <vector <char>> (string_view, const hash_t, const format_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода хэширования текста с выводом результата в бинарный буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ vector <uint8_t> awh::Crypto::hash <vector <uint8_t>> (string_view, const hash_t, const format_t) const noexcept;
/**
 * @brief Шаблон метода хэширования текста
 *
 * @tparam A тип возвращаемого результата
 * @tparam B тип буфера данных
 *
 */
template <typename A, typename B>
/**
 * @brief Метод хэширования текста
 *
 * @param buffer буфер данных для хэширования
 * @param hash   тип хэш-суммы
 * @param format вид записи выработанной хэш-суммы
 * @return       результат хэширования
 *
 */
auto awh::Crypto::hash(const B & buffer, const hash_t hash, const format_t format) const noexcept -> A {
	// Переменная результата
	A result;
	// Если текст передан
	if(!buffer.empty()){
		// Выполняем хэширование
		driver::hash(buffer, hash, format, result);
		// Если хэширование не вышло
		if(result.empty()){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug(
					"Hashing of the text of %zu octets could not be performed",
					__PRETTY_FUNCTION__, {
						buffer.size(),
						static_cast <uint16_t> (hash),
						static_cast <uint16_t> (format)
					}, log::flag_t::WARNING,
					buffer.size()
				);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print(
					"Hashing of the text of %zu octets could not be performed",
					log::flag_t::WARNING,
					buffer.size()
				);
			#endif
		}
	}
	// Возвращаем результат работы функции
	return result;
}
/**
 * @brief Явный специализированный шаблон метода хэширования текста с выводом результата в строку
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ string awh::Crypto::hash <string> (const string &, const hash_t, const format_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода хэширования буфера данных с выводом результата в строку
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ string awh::Crypto::hash <string> (const vector <char> &, const hash_t, const format_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода хэширования бинарного буфера данных с выводом результата в строку
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ string awh::Crypto::hash <string> (const vector <uint8_t> &, const hash_t, const format_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода хэширования текста с выводом результата в буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ vector <char> awh::Crypto::hash <vector <char>> (const string &, const hash_t, const format_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода хэширования буфера данных с выводом результата в буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ vector <char> awh::Crypto::hash <vector <char>> (const vector <char> &, const hash_t, const format_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода хэширования бинарного буфера данных с выводом результата в буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ vector <char> awh::Crypto::hash <vector <char>> (const vector <uint8_t> &, const hash_t, const format_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода хэширования текста с выводом результата в бинарный буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ vector <uint8_t> awh::Crypto::hash <vector <uint8_t>> (const string &, const hash_t, const format_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода хэширования буфера данных с выводом результата в бинарный буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ vector <uint8_t> awh::Crypto::hash <vector <uint8_t>> (const vector <char> &, const hash_t, const format_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода хэширования бинарного буфера данных с выводом результата в бинарный буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ vector <uint8_t> awh::Crypto::hash <vector <uint8_t>> (const vector <uint8_t> &, const hash_t, const format_t) const noexcept;
/**
 * @brief Шаблон метода хэширования текста с ключом
 *
 * @tparam T тип возвращаемого результата
 *
 */
template <typename T>
/**
 * @brief Метод хэширования текста с ключом
 *
 * @param key    ключ для подписи
 * @param buffer буфер данных для хэширования
 * @param hash   тип хэш-суммы
 * @param format вид записи выработанной хэш-суммы
 * @return       результат хэширования
 *
 */
auto awh::Crypto::hmac(string_view key, string_view buffer, const hash_t hash, const format_t format) const noexcept -> T {
	// Переменная результата
	T result;
	// Если текст передан
	if(!buffer.empty()){
		// Выполняем хэширование
		driver::hmac(key, buffer, hash, format, result);
		// Если хэширование не вышло
		if(result.empty()){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug(
					"Hashing of the text of %zu octets with the key of %zu octets could not be performed",
					__PRETTY_FUNCTION__, {
						key, buffer,
						static_cast <uint16_t> (hash),
						static_cast <uint16_t> (format)
					}, log::flag_t::WARNING,
					buffer.size(),
					key.size()
				);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print(
					"Hashing of the text of %zu octets with the key of %zu octets could not be performed",
					log::flag_t::WARNING,
					buffer.size(),
					key.size()
				);
			#endif
		}
	}
	// Возвращаем результат работы функции
	return result;
}
/**
 * @brief Явный специализированный шаблон метода хэширования текста с ключом и выводом результата в строку
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ string awh::Crypto::hmac(string_view, string_view, const hash_t, const format_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода хэширования текста с ключом и выводом результата в буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ vector <char> awh::Crypto::hmac(string_view, string_view, const hash_t, const format_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода хэширования текста с ключом и выводом результата в бинарный буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ vector <uint8_t> awh::Crypto::hmac(string_view, string_view, const hash_t, const format_t) const noexcept;
/**
 * @brief Шаблон метода хэширования текста с ключом
 *
 * @tparam T тип возвращаемого результата
 *
 */
template <typename T>
/**
 * @brief Метод хэширования текста с ключом
 *
 * @param key    ключ для подписи
 * @param buffer буфер данных для хэширования
 * @param hash   тип хэш-суммы
 * @param format вид записи выработанной хэш-суммы
 * @return       результат хэширования
 *
 */
auto awh::Crypto::hmac(const string & key, string_view buffer, const hash_t hash, const format_t format) const noexcept -> T {
	// Переменная результата
	T result;
	// Если текст передан
	if(!buffer.empty()){
		// Выполняем хэширование
		driver::hmac(key, buffer, hash, format, result);
		// Если хэширование не вышло
		if(result.empty()){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug(
					"Hashing of the text of %zu octets with the key of %zu octets could not be performed",
					__PRETTY_FUNCTION__, {
						key, buffer,
						static_cast <uint16_t> (hash),
						static_cast <uint16_t> (format)
					}, log::flag_t::WARNING,
					buffer.size(),
					key.size()
				);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print(
					"Hashing of the text of %zu octets with the key of %zu octets could not be performed",
					log::flag_t::WARNING,
					buffer.size(),
					key.size()
				);
			#endif
		}
	}
	// Возвращаем результат работы функции
	return result;
}
/**
 * @brief Явный специализированный шаблон метода хэширования текста с ключом и выводом результата в строку
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ string awh::Crypto::hmac(const string &, string_view, const hash_t, const format_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода хэширования текста с ключом и выводом результата в буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ vector <char> awh::Crypto::hmac(const string &, string_view, const hash_t, const format_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода хэширования текста с ключом и выводом результата в бинарный буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ vector <uint8_t> awh::Crypto::hmac(const string &, string_view, const hash_t, const format_t) const noexcept;
/**
 * @brief Шаблон метода хэширования текста с ключом
 *
 * @tparam A тип возвращаемого результата
 * @tparam B тип буфера данных
 *
 */
template <typename A, typename B>
/**
 * @brief Метод хэширования текста с ключом
 *
 * @param key    ключ для подписи
 * @param buffer буфер данных для хэширования
 * @param hash   тип хэш-суммы
 * @param format вид записи выработанной хэш-суммы
 * @return       результат хэширования
 *
 */
auto awh::Crypto::hmac(string_view key, const B & buffer, const hash_t hash, const format_t format) const noexcept -> A {
	// Переменная результата
	A result;
	// Если текст передан
	if(!buffer.empty()){
		// Выполняем хэширование
		driver::hmac(key, buffer, hash, format, result);
		// Если хэширование не вышло
		if(result.empty()){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug(
					"Hashing of the text of %zu octets with the key of %zu octets could not be performed",
					__PRETTY_FUNCTION__, {
						key, buffer.size(),
						static_cast <uint16_t> (hash),
						static_cast <uint16_t> (format)
					}, log::flag_t::WARNING,
					buffer.size(),
					key.size()
				);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print(
					"Hashing of the text of %zu octets with the key of %zu octets could not be performed",
					log::flag_t::WARNING,
					buffer.size(),
					key.size()
				);
			#endif
		}
	}
	// Возвращаем результат работы функции
	return result;
}
/**
 * @brief Явный специализированный шаблон метода хэширования текста с ключом и выводом результата в строку
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ string awh::Crypto::hmac(string_view, const string &, const hash_t, const format_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода хэширования буфера данных с ключом и выводом результата в строку
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ string awh::Crypto::hmac(string_view, const vector <char> &, const hash_t, const format_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода хэширования бинарного буфера данных с ключом и выводом результата в строку
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ string awh::Crypto::hmac(string_view, const vector <uint8_t> &, const hash_t, const format_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода хэширования текста с ключом и выводом результата в буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ vector <char> awh::Crypto::hmac(string_view, const string &, const hash_t, const format_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода хэширования буфера данных с ключом и выводом результата в буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ vector <char> awh::Crypto::hmac(string_view, const vector <char> &, const hash_t, const format_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода хэширования бинарного буфера данных с ключом и выводом результата в буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ vector <char> awh::Crypto::hmac(string_view, const vector <uint8_t> &, const hash_t, const format_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода хэширования текста с ключом и выводом результата в бинарный буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ vector <uint8_t> awh::Crypto::hmac(string_view, const string &, const hash_t, const format_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода хэширования буфера данных с ключом и выводом результата в бинарный буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ vector <uint8_t> awh::Crypto::hmac(string_view, const vector <char> &, const hash_t, const format_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода хэширования бинарного буфера данных с ключом и выводом результата в бинарный буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ vector <uint8_t> awh::Crypto::hmac(string_view, const vector <uint8_t> &, const hash_t, const format_t) const noexcept;
/**
 * @brief Шаблон метода хэширования текста с ключом
 *
 * @tparam A тип возвращаемого результата
 * @tparam B тип буфера данных
 *
 */
template <typename A, typename B>
/**
 * @brief Метод хэширования текста с ключом
 *
 * @param key    ключ для подписи
 * @param buffer буфер данных для хэширования
 * @param hash   тип хэш-суммы
 * @param format вид записи выработанной хэш-суммы
 * @return       результат хэширования
 *
 */
auto awh::Crypto::hmac(const string & key, const B & buffer, const hash_t hash, const format_t format) const noexcept -> A {
	// Переменная результата
	A result;
	// Если текст передан
	if(!buffer.empty()){
		// Выполняем хэширование
		driver::hmac(key, buffer, hash, format, result);
		// Если хэширование не вышло
		if(result.empty()){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug(
					"Hashing of the text of %zu octets with the key of %zu octets could not be performed",
					__PRETTY_FUNCTION__, {
						key, buffer.size(),
						static_cast <uint16_t> (hash),
						static_cast <uint16_t> (format)
					}, log::flag_t::WARNING,
					buffer.size(),
					key.size()
				);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print(
					"Hashing of the text of %zu octets with the key of %zu octets could not be performed",
					log::flag_t::WARNING,
					buffer.size(),
					key.size()
				);
			#endif
		}
	}
	// Возвращаем результат работы функции
	return result;
}
/**
 * @brief Явный специализированный шаблон метода хэширования текста с ключом и выводом результата в строку
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ string awh::Crypto::hmac(const string &, const string &, const hash_t, const format_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода хэширования буфера данных с ключом и выводом результата в строку
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ string awh::Crypto::hmac(const string &, const vector <char> &, const hash_t, const format_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода хэширования бинарного буфера данных с ключом и выводом результата в строку
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ string awh::Crypto::hmac(const string &, const vector <uint8_t> &, const hash_t, const format_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода хэширования текста с ключом и выводом результата в буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ vector <char> awh::Crypto::hmac(const string &, const string &, const hash_t, const format_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода хэширования буфера данных с ключом и выводом результата в буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ vector <char> awh::Crypto::hmac(const string &, const vector <char> &, const hash_t, const format_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода хэширования бинарного буфера данных с ключом и выводом результата в буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ vector <char> awh::Crypto::hmac(const string &, const vector <uint8_t> &, const hash_t, const format_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода хэширования текста с ключом и выводом результата в бинарный буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ vector <uint8_t> awh::Crypto::hmac(const string &, const string &, const hash_t, const format_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода хэширования буфера данных с ключом и выводом результата в бинарный буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ vector <uint8_t> awh::Crypto::hmac(const string &, const vector <char> &, const hash_t, const format_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода хэширования бинарного буфера данных с ключом и выводом результата в бинарный буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ vector <uint8_t> awh::Crypto::hmac(const string &, const vector <uint8_t> &, const hash_t, const format_t) const noexcept;
/**
 * @brief Шаблон метода кодирования
 *
 * @tparam T тип возвращаемого результата
 *
 */
template <typename T>
/**
 * @brief Метод финализации контекста шифрования
 *
 * @param buffer буфер куда следует положить результат
 * @return       результат финализации
 *
 */
bool awh::Crypto::finalize(T & buffer) noexcept {
	// Если объект собран не был
	if(!this->ready())
		// Выходим из метода
		return false;
	// Переменная результата
	bool result = false;
	/**
	 * @brief Размер поданного буфера до работы завершения
	 *
	 * @details Размер поданного буфера запоминается до всякой работы: завершение буфер
	 *          лишь дополняет (4.34), и при отказе трогать оно вправе только то, что само
	 *          же и дописало.
	 *
	 */
	const size_t origin = buffer.size();
	/**
	 * Выполняем отлов ошибок
	 */
	try {
		// Получаем состояние объекта
		state_t & state = (* this->_params.state);
		// Если поток шифрования заведён
		if((result = state.stream.ready())){
			// Буфер завершающих данных потока
			vector <uint8_t> ending;
			/**
			 * @brief Признак того, что отказ завершения означает подделку шифротекста
			 *
			 * @details Признак проверки подлинности снимается до сброса стейта: сброс
			 *          обнуляет направление работы, и сообщение об отказе читало уже
			 *          сброшенное значение - подделка объявлялась сбоем завершения.
			 *
			 */
			const bool tampered = ((state.event == event_t::DECODE) && (state.mode == mode_t::GCM));
			/**
			 * @brief Выполняем завершение работы шифрования
			 *
			 * @details Завершение потока ведёт поточная обёртка: при расшифровке она
			 *          сличает удержанную имитовставку GCM и отказывает при подделке,
			 *          при зашифровании дописывает имитовставку в хвост; вектор
			 *          инициализации, не выписанный ни одной порцией, уходит здесь же.
			 *
			 */
			if(!(result = state.stream.finish(ending))){
				// Снимаем с буфера то, что дописала работа завершения
				driver::truncate(buffer, origin, (state.event == event_t::DECODE));
				// Выполняем сброс стейта шифрования
				state.reset();
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					log::debug((tampered ? "Authentication of the ciphertext failed" : "Error cipher final"), __PRETTY_FUNCTION__, {buffer.size()}, log::flag_t::WARNING);
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог
					log::print((tampered ? "Authentication of the ciphertext failed" : "Error cipher final"), log::flag_t::WARNING);
				#endif
				// Выходим из метода
				return result;
			}
			/**
			 * @brief Дописываем завершающие данные потока в конец поданного буфера
			 *
			 * @details Завершающие данные дописываются в конец поданного буфера, а не
			 *          вставляются в начало: работа завершения буфер лишь дополняет,
			 *          а что в нём лежало до неё - дело вызывающего.
			 *
			 */
			buffer.insert(buffer.end(), ending.begin(), ending.end());
			/**
			 * @brief Выполняем сброс примет одного лишь потока
			 *
			 * @details Успешно завершённый поток снимает приметы одного лишь потока, а ключ
			 *          удерживает: без этого всякий новый поток выводил бы его заново - сто
			 *          тысяч итераций, 6.4 мс на замере, - тогда как разовое шифрование ключ
			 *          удерживало всегда. Отказы же сбрасывают стейт целиком - см. 4.26.
			 *
			 */
			state.renew();
		/**
		 * @brief Если контекст потокового шифрования не заведён
		 *
		 * @details Завершение потока, не заведённого вовсе, называет свою причину: прежде оно
		 *          отказывало молча, а отказ этот от прочих отличить нечем - буфер завершение
		 *          не трогает, и признак остаётся единственной приметой.
		 *
		 */
		} else {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Stream is not initialized", __PRETTY_FUNCTION__, {buffer.size()}, log::flag_t::WARNING);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Stream is not initialized", log::flag_t::WARNING);
			#endif
		}
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * @brief Снимаем признак успешно выполненной работы
		 *
		 * @details Признак работы гасится, буфер затирается, а стейт сбрасывается: признак
		 *          взводился наперёд, по одному лишь наличию контекста, и сбой посреди
		 *          завершения выдавался бы за успех - при живом контексте и открытом тексте,
		 *          подлинности не прошедшем.
		 *
		 */
		result = false;
		// Снимаем с буфера то, что дописала работа завершения
		driver::truncate(buffer, origin, (this->_params.state->event == event_t::DECODE));
		// Выполняем сброс стейта AES-шифрования
		this->_params.state->reset();
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {buffer.size()}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
	// Возвращаем результат работы функции
	return result;
}
/**
 * @brief Явный специализированный шаблон метода финализации контекста шифрования
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ bool awh::Crypto::finalize(string &) noexcept;
/**
 * @brief Явный специализированный шаблон метода финализации контекста шифрования
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ bool awh::Crypto::finalize(vector <char> &) noexcept;
/**
 * @brief Явный специализированный шаблон метода финализации контекста шифрования
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ bool awh::Crypto::finalize(vector <uint8_t> &) noexcept;
/**
 * @brief Метод инициализации контекста шифрования
 *
 * @param event  событие шифрования (ENCODE, DECODE)
 * @param hash   тип хэш-суммы
 * @param cipher тип шифрования (BASE64, AES128, AES192, AES256)
 * @return       результат инициализации
 *
 */
bool awh::Crypto::initialize(const event_t event, const hash_t hash, const cipher_t cipher) noexcept {
	// Если объект собран не был
	if(!this->ready())
		// Выходим из метода
		return false;
	// Переменная результата
	bool result = false;
	/**
	 * @brief Если работа заводится кодированием BASE64
	 *
	 * @details Кодирование BASE64 потоком не выполняется и отвергается здесь по имени, а не
	 *          в глубине заведения ключа: там оно попадало в отбор разрядности шифра, своей
	 *          разрядности среди них не находило и отвергалось как шифрование неизвестного
	 *          вида. Потоком оно не выполняется потому, что записью BASE64 три октета входа
	 *          дают четыре знака выхода: разрежь поток не по трём октетам - и стыки порций
	 *          дадут запись, которую обратно не разобрать.
	 *
	 */
	if(cipher == cipher_t::BASE64){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("BASE64 encoding is performed by a single call and has no stream", __PRETTY_FUNCTION__, {static_cast <uint16_t> (event), static_cast <uint16_t> (hash), static_cast <uint16_t> (cipher)}, log::flag_t::CRITICAL);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("BASE64 encoding is performed by a single call and has no stream", log::flag_t::CRITICAL);
		#endif
		// Выходим из метода
		return result;
	}
	/**
	 * Выполняем отлов ошибок
	 */
	try {
		// Если пароль установлен
		if(!this->_params.password.empty()){
			// Получаем состояние объекта
			state_t & state = (* this->_params.state);
			{
				/**
				 * @brief Если контекст шифрования уцелел, прежний поток завершён не был
				 *
				 * @note Заведённый прежде контекст шифрования сбрасывается, а не отменяет
				 *       работу: повторная инициализация иначе всегда отвечала отказом, и
				 *       сменить направление либо шифр после первого раза было нечем
				 *
				 * @details Завершение потока состояние сбрасывает, оттого уцелевший
				 *          контекст означает поток, брошенный на середине. Сброс его
				 *          законен и работу не отменяет, но молчать о нём нельзя:
				 *          вызывающая сторона, забывшая завершить поток, получала бы
				 *          верную работу нового потока и никакого признака того, что
				 *          написанное прежде пропало. Оглашается тем же словом, что и
				 *          у потока подписи (5а.18).
				 *
				 * @details Ключ, выведенный теми же приметами, выводится не заново, а удерживается:
				 *          вывод его стоит ста тысяч итераций, и всякий новый поток платил их сполна.
				 *          Разовое шифрование ключ удерживало и прежде, поток же - нет, и та же самая
				 *          работа обходилась ему в тысячи раз дороже. Пароль, соль и число итераций
				 *          своими установками стейт сбрасывают, и уцелевший ключ означает, что выведен
				 *          он из них же (5.21).
				 *
				 */
				if(state.stream.ready()){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем предупреждение в лог
						log::debug("Unfinished stream is discarded by the new initialization", __PRETTY_FUNCTION__, {static_cast <uint16_t> (event), static_cast <uint16_t> (hash), static_cast <uint16_t> (cipher)}, log::flag_t::WARNING);
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем предупреждение в лог
						log::print("Unfinished stream is discarded by the new initialization", log::flag_t::WARNING);
					#endif
				}
				// Определяем, выведен ли ключ теми же приметами
				const bool derived = (
					!state.key.empty() && (state.hash == hash) &&
					(state.cipher == cipher) && (state.mode == this->_params.mode) &&
					(state.rounds == this->_params.rounds)
				);
				// Если ключ выведен теми же приметами
				if(derived)
					// Выполняем сброс примет одного лишь потока
					state.renew();
				// Выполняем сброс стейта AES-шифрования
				else state.reset();
				// Если инициализация ключей не выполнена
				if(!derived && !driver::cipher(cipher, this->_params.mode, hash, this->_params.password, this->_params.salt, this->_params.rounds, state)){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						log::debug("Unable to initialize AES cipher for encoding data", __PRETTY_FUNCTION__, {static_cast <uint16_t> (event), static_cast <uint16_t> (hash), static_cast <uint16_t> (cipher)}, log::flag_t::CRITICAL);
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						log::print("Unable to initialize AES cipher for encoding data", log::flag_t::CRITICAL);
					#endif
					// Выходим из метода
					return result;
				}
				// Направление потока шифрования
				nts::cipher::direction_t direction = nts::cipher::direction_t::NONE;
				/**
				 * Определяем событие кодирование или декодирование
				 */
				switch(static_cast <uint8_t> (event)){
					// Если производится кодирование данных
					case static_cast <uint8_t> (event_t::ENCODE):
						// Устанавливаем направление зашифрования
						direction = nts::cipher::direction_t::ENCRYPT;
					break;
					// Если производится декодирование данных
					case static_cast <uint8_t> (event_t::DECODE):
						// Устанавливаем направление расшифрования
						direction = nts::cipher::direction_t::DECRYPT;
					break;
					// Если направление работы не задано
					default: {
						/**
						 * @brief Выполняем сброс стейта шифрования
						 *
						 * @details Направление, разбору не знакомое, отменяет инициализацию:
						 *          поток без направления не заводится и работу не продолжает.
						 *
						 */
						state.reset();
						/**
						 * Если включён режим отладки
						 */
						#if defined(DEBUG_MODE)
							// Записываем ошибку в лог
							log::debug("Direction of the stream cipher is not set", __PRETTY_FUNCTION__, {static_cast <uint16_t> (event), static_cast <uint16_t> (hash), static_cast <uint16_t> (cipher)}, log::flag_t::CRITICAL);
						/**
						 * Если режим отладки не включён
						 */
						#else
							// Записываем ошибку в лог
							log::print("Direction of the stream cipher is not set", log::flag_t::CRITICAL);
						#endif
						// Выходим из метода
						return result;
					}
				}
				// Определяем режим потока по режиму блочного шифрования
				const nts::cipher::regime_t regime = ((this->_params.mode == crypto_t::mode_t::GCM) ? nts::cipher::regime_t::GCM : nts::cipher::regime_t::FEEDBACK);
				/**
				 * @brief Выполняем заведение потока шифрования
				 *
				 * @details Заводим поточную обёртку шифрования: вектор инициализации при
				 *          зашифровании вырабатывается из энтропии и уходит первым в выход,
				 *          при расшифровании копится из головы потока; имитовставку GCM
				 *          обёртка ведёт сама, дополнение блока потоковым режимам не нужно.
				 *
				 */
				if(!(result = state.stream.start(direction, state.block(), regime))){
					/**
					 * @brief Выполняем сброс стейта шифрования
					 *
					 * @details Стейт сбрасывается наравне с прочими отказами заведения потока:
					 *          ключ к этой поре уже выведен, и состояние «ключ есть, потока
					 *          нет» расходилось бы с прочими отказами (4.26).
					 *
					 */
					state.reset();
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						log::debug("Error during AES context initialization", __PRETTY_FUNCTION__, {static_cast <uint16_t> (event), static_cast <uint16_t> (hash), static_cast <uint16_t> (cipher)}, log::flag_t::CRITICAL);
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						log::print("Error during AES context initialization", log::flag_t::CRITICAL);
					#endif
					// Выходим из метода
					return result;
				}
				// Запоминаем направление работы потокового шифрования
				state.event = event;
			}
		/**
		 * Если пароль шифрования не установлен
		 */
		} else {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Password of the stream cipher is not set", __PRETTY_FUNCTION__, {static_cast <uint16_t> (event), static_cast <uint16_t> (hash), static_cast <uint16_t> (cipher)}, log::flag_t::CRITICAL);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Password of the stream cipher is not set", log::flag_t::CRITICAL);
			#endif
		}
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * @brief Снимаем признак успешно выполненной работы
		 *
		 * @details Стейт сбрасывается наравне с прочими отказами заведения потока (4.26,
		 *          4.31): сбой отведения памяти мог застать работу после заведения контекста
		 *          и вывода ключа - поток остался бы заведённым наполовину.
		 *
		 */
		result = false;
		// Выполняем сброс стейта AES-шифрования
		this->_params.state->reset();
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {static_cast <uint16_t> (event), static_cast <uint16_t> (hash), static_cast <uint16_t> (cipher)}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
	// Возвращаем результат работы функции
	return result;
}
/**
 * @brief Шаблон метода кодирования
 *
 * @tparam T тип возвращаемого результата
 *
 */
template <typename T>
/**
 * @brief Метод кодирования
 *
 * @param buffer буфер данных для шифрования
 * @param hash   тип хэш-суммы
 * @param cipher тип шифрования (BASE64, AES128, AES192, AES256)
 * @return       результат кодирования
 *
 */
auto awh::Crypto::encrypt(string_view buffer, const hash_t hash, const cipher_t cipher) const noexcept -> T {
	// Выполняем кодирование
	return this->encrypt <T> (buffer.data(), buffer.size(), hash, cipher);
}
/**
 * @brief Явный специализированный шаблон метода кодирования данных из строки с выводом результата в строку
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ string awh::Crypto::encrypt(string_view, const hash_t, const cipher_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода кодирования данных из строки с выводом результата в буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ vector <char> awh::Crypto::encrypt(string_view, const hash_t, const cipher_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода кодирования данных из строки с выводом результата в бинарный буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ vector <uint8_t> awh::Crypto::encrypt(string_view, const hash_t, const cipher_t) const noexcept;
/**
 * @brief Шаблон метода кодирования
 *
 * @tparam A тип возвращаемого результата
 * @tparam B тип буфера данных
 *
 */
template <typename A, typename B>
/**
 * @brief Метод кодирования
 *
 * @param buffer буфер данных для шифрования
 * @param hash   тип хэш-суммы
 * @param cipher тип шифрования (BASE64, AES128, AES192, AES256)
 * @return       результат кодирования
 *
 */
auto awh::Crypto::encrypt(const B & buffer, const hash_t hash, const cipher_t cipher) const noexcept -> A {
	// Выполняем кодирование
	return this->encrypt <A> (buffer.data(), buffer.size(), hash, cipher);
}
/**
 * @brief Явный специализированный шаблон метода кодирования данных из строки с выводом результата в строку
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ string awh::Crypto::encrypt(const string &, const hash_t, const cipher_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода кодирования данных из буфера с выводом результата в строку
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ string awh::Crypto::encrypt(const vector <char> &, const hash_t, const cipher_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода кодирования данных из бинарного буфера с выводом результата в строку
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ string awh::Crypto::encrypt(const vector <uint8_t> &, const hash_t, const cipher_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода кодирования данных из строки с выводом результата в буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ vector <char> awh::Crypto::encrypt(const string &, const hash_t, const cipher_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода кодирования данных из буфера с выводом результата в буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ vector <char> awh::Crypto::encrypt(const vector <char> &, const hash_t, const cipher_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода кодирования данных из бинарного буфера с выводом результата в буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ vector <char> awh::Crypto::encrypt(const vector <uint8_t> &, const hash_t, const cipher_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода кодирования данных из строки с выводом результата в бинарный буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ vector <uint8_t> awh::Crypto::encrypt(const string &, const hash_t, const cipher_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода кодирования данных из буфера с выводом результата в бинарный буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ vector <uint8_t> awh::Crypto::encrypt(const vector <char> &, const hash_t, const cipher_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода кодирования данных из бинарного буфера с выводом результата в бинарный буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ vector <uint8_t> awh::Crypto::encrypt(const vector <uint8_t> &, const hash_t, const cipher_t) const noexcept;
/**
 * @brief Шаблон метода кодирования
 *
 * @tparam T тип возвращаемого результата
 *
 */
template <typename T>
/**
 * @brief Метод кодирования
 *
 * @param buffer буфер данных для шифрования
 * @param size   размер данных для шифрования
 * @param result буфер, куда следует положить результат
 * @param hash   тип хэш-суммы
 * @param cipher тип шифрования (BASE64, AES128, AES192, AES256)
 * @return       признак успешно выполненной работы
 *
 */
bool awh::Crypto::encrypt(const void * buffer, const size_t size, T & result, const hash_t hash, const cipher_t cipher) const noexcept {
	// Если объект собран не был
	if(!this->ready())
		// Выходим из метода
		return false;
	/**
	 * @brief Признак успешно выполненной работы
	 *
	 * @details Признак работы выводится наружу отдельно от буфера: пустой буфер отказом
	 *          не является - расшифровка сообщения, октетов не имеющего (4.9), даёт
	 *          пустой открытый текст, - и судить по нему об удаче нельзя.
	 *
	 */
	bool outcome = false;
	// Затираем и очищаем буфер результата
	driver::wipe(result);
	/**
	 * @brief Если буфер данных не передан, а размер его заявлен
	 *
	 * @details Пустое сообщение работой принимается: в режиме с проверкой подлинности
	 *          у него есть шифротекст - вектор инициализации и имитовставка, а потоковый
	 *          путь пустое сообщение принимал и прежде. Отказ по одному лишь нулевому
	 *          размеру расходил one-shot с потоком.
	 *
	 */
	if((buffer == nullptr) && (size > 0)){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Data buffer is not passed while its size is declared as %zu octets", __PRETTY_FUNCTION__, {size, static_cast <uint16_t> (hash), static_cast <uint16_t> (cipher)}, log::flag_t::CRITICAL, size);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Data buffer is not passed while its size is declared as %zu octets", log::flag_t::CRITICAL, size);
		#endif
		// Выходим из метода с признаком отказа
		return outcome;
	}
	// Если буфер данных передан
	if((buffer != nullptr) || (size == 0)){
		/**
		 * @brief Получаем состояние объекта
		 *
		 * @details Состояние берётся изменяемой ссылкой: постоянство работы относится к
		 *          самому объекту, а состояние потока живёт за указателем и его постоянством
		 *          не связано - приведение постоянства здесь лишь скрывало это правило.
		 *
		 */
		state_t & state = (* this->_params.state);
		/**
		 * @brief Признак работы поверх заведённого контекста потокового шифрования
		 *
		 * @details Тип шифрования и тип хэш-суммы берутся у заведённого контекста, когда
		 *          самим вызовом они не заданы: потоковый режим держался на том, что метка
		 *          незаданного шифрования совпадала с меткой AES256 по младшему октету, и
		 *          работа после инициализации попадала в ветвь AES по совпадению значений.
		 *          Теперь она попадает туда по существу - потому что контекст заведён.
		 *
		 */
		const bool stream = state.stream.ready();
		/**
		 * @brief Тип шифрования, которым выполняется работа
		 *
		 * @details Доводы разбираются порознь, а не разом: незаданный берётся у потока,
		 *          заданный с потоком сверяется (4.4). Прежде признаком потока служило
		 *          незадание одного лишь типа шифрования, отчего правило применялось неровно -
		 *          вызов с иной хэш-суммой и незаданным шифром признавался работой по потоку
		 *          и хэш-сумму молча отбрасывал, а вызов со сходящимся шифром и незаданной
		 *          хэш-суммой отвергался, хотя брать её у потока и следовало.
		 *
		 */
		const cipher_t actual = ((stream && (cipher == cipher_t::NONE)) ? state.cipher : cipher);
		// Тип хэш-суммы, которым выводится ключ шифрования
		const hash_t digest = ((stream && (hash == hash_t::NONE)) ? state.hash : hash);
		/**
		 * Определяем тип шифрования
		 */
		switch(static_cast <uint16_t> (actual)){
			// Если производится работы с BASE64
			case static_cast <uint16_t> (cipher_t::BASE64): {
				// Выполняем кодирование строки BASE64 и получаем признак успеха
				outcome = driver::hash(reinterpret_cast <const char *> (buffer), size, actual, event_t::ENCODE, state, result);
				/**
				 * @brief Если кодирование не вышло
				 *
				 * @details В лог выводится размер поданных данных, а не сами данные: BASE64
				 *          ходит и по открытому тексту, и запись его в лог выносила тайну
				 *          туда, где ей не место.
				 *
				 */
				if(!outcome){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						log::debug("Unable to encrypt string data of %zu octets into BASE64 format", __PRETTY_FUNCTION__, {size, static_cast <uint16_t> (hash), static_cast <uint16_t> (cipher)}, log::flag_t::WARNING, size);
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						log::print("Unable to encrypt string data of %zu octets into BASE64 format", log::flag_t::WARNING, size);
					#endif
				}
			} break;
			// Если производится работы с AES128
			case static_cast <uint16_t> (cipher_t::AES128):
			// Если производится работы с AES192
			case static_cast <uint16_t> (cipher_t::AES192):
			// Если производится работа шифром «Кузнечик»
			case static_cast <uint16_t> (cipher_t::KUZNECHIK):
			// Если производится работы с AES256
			case static_cast <uint16_t> (cipher_t::AES256): {
				/**
				 * @brief Если пароль установлен
				 *
				 * @details Отказ определяется признаком работы, а не пустотой выхода: в потоке
				 *          порция без выхода законна - контекст накапливает вектор инициализации
				 *          либо удерживает хвост, - и звать её отказом значило бы засорять лог
				 *          ложными предупреждениями. Пустой выход законен и у разовой работы:
				 *          расшифровка пустого сообщения даёт пустой открытый текст.
				 *
				 */
				if(!this->_params.password.empty()){
					// Если поток шифрования не заведён
					if(!state.stream.ready()){
						/**
						 * @brief Проверяем текущее состояние
						 *
						 * @details Режим блочного шифрования входит в сличение наравне с
						 *          разрядностью и хэш-суммой: он задаёт длину вектора
						 *          инициализации и наличие имитовставки, и полагаться тут на
						 *          то, что установщик режима сбрасывает состояние сам, значит
						 *          держать правильность на связи двух работ вместо одной.
						 *
						 */
						if((state.hash != digest) || (state.cipher != actual) || (state.mode != this->_params.mode) || (state.rounds != this->_params.rounds)){
							// Если инициализация ключей не выполнена
							if(!driver::cipher(actual, this->_params.mode, digest, this->_params.password, this->_params.salt, this->_params.rounds, state)){
								/**
								 * Если включён режим отладки
								 */
								#if defined(DEBUG_MODE)
									// Записываем ошибку в лог
									log::debug("Unable to initialize AES cipher for encoding data", __PRETTY_FUNCTION__, {size, static_cast <uint16_t> (hash), static_cast <uint16_t> (cipher)}, log::flag_t::CRITICAL);
								/**
								 * Если режим отладки не включён
								 */
								#else
									// Записываем ошибку в лог
									log::print("Unable to initialize AES cipher for encoding data", log::flag_t::CRITICAL);
								#endif
								// Выходим из метода с признаком отказа
								return outcome;
							}
						}
						// Выполняем шифрование данных
						outcome = driver::hash(reinterpret_cast <const char *> (buffer), size, actual, event_t::ENCODE, state, result);
					// Если контекст шифрования уже создан
					} else {
						/**
						 * @brief Признак расхождения доводов вызова с заведённым контекстом
						 *
						 * @details Заведённый контекст потокового шифрования переопределить
						 *          доводами вызова нельзя: разрядность и тип хэш-суммы задаются
						 *          при инициализации потока и живут в самом контексте. Прежде
						 *          доводы вызова здесь молча отбрасывались - работа думала, что
						 *          шифрует одной разрядностью, а шифровала другой.
						 *
						 * @details Довод, заданный вызывающей стороной, сверяется с контекстом и тогда,
						 *          когда задан он один: вызов с иной хэш-суммой и незаданным шифром
						 *          признавался работой поверх потока, и хэш-сумма его молча отбрасывалась -
						 *          работа думала, что вывела ключ одной хэш-суммой, а вывела другой.
						 *          Незаданные доводы берутся из потока по-прежнему (4.4).
						 *
						 */
						const bool mismatch = (
							stream && (((cipher != cipher_t::NONE) && (cipher != state.cipher)) ||
							((hash != hash_t::NONE) && (hash != state.hash)))
						);
						// Если доводы вызова расходятся с заведённым контекстом
						if(mismatch){
							/**
							 * Если включён режим отладки
							 */
							#if defined(DEBUG_MODE)
								// Записываем ошибку в лог
								log::debug("Cipher of the call does not match the one the stream was initialized with", __PRETTY_FUNCTION__, {size, static_cast <uint16_t> (hash), static_cast <uint16_t> (cipher)}, log::flag_t::CRITICAL);
							/**
							 * Если режим отладки не включён
							 */
							#else
								// Записываем ошибку в лог
								log::print("Cipher of the call does not match the one the stream was initialized with", log::flag_t::CRITICAL);
							#endif
							// Выходим из метода с признаком отказа
							return outcome;
						}
						// Выполняем шифрование данных
						outcome = driver::hash(reinterpret_cast <const char *> (buffer), size, state.cipher, event_t::ENCODE, state, result);
					}
				/**
				 * @brief Если пароль шифрования не установлен
				 *
				 * @details Пустой пароль отвергается своей записью в лог наравне с заведением
				 *          потока: прежде разовая работа выводила лишь общий отказ, и причину
				 *          его - незаданный пароль - было не отличить от прочих.
				 *
				 */
				} else {
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						log::debug("Password of the cipher is not set", __PRETTY_FUNCTION__, {size, static_cast <uint16_t> (hash), static_cast <uint16_t> (cipher)}, log::flag_t::CRITICAL);
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						log::print("Password of the cipher is not set", log::flag_t::CRITICAL);
					#endif
					// Выходим из метода с признаком отказа, причина уже названа
					return outcome;
				}
				// Если кодирование не вышло
				if(!outcome){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						log::debug("Unable to encrypt data into AES", __PRETTY_FUNCTION__, {size, static_cast <uint16_t> (hash), static_cast <uint16_t> (cipher)}, log::flag_t::WARNING);
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						log::print("Unable to encrypt data into AES", log::flag_t::WARNING);
					#endif
				}
			} break;
			// Если тип шифрования не установлен либо разбору не знаком
			default: {
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					log::debug("Unable to encrypt data, cipher type is not set", __PRETTY_FUNCTION__, {size, static_cast <uint16_t> (hash), static_cast <uint16_t> (cipher)}, log::flag_t::WARNING);
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог
					log::print("Unable to encrypt data, cipher type is not set", log::flag_t::WARNING);
				#endif
			} break;
		}
	}
	// Выводим признак успешно выполненной работы
	return outcome;
}
/**
 * @brief Явный специализированный шаблон метода кодирования с выводом результата в строку
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ bool awh::Crypto::encrypt(const void *, const size_t, string &, const hash_t, const cipher_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода кодирования с выводом результата в буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ bool awh::Crypto::encrypt(const void *, const size_t, vector <char> &, const hash_t, const cipher_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода кодирования с выводом результата в бинарный буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ bool awh::Crypto::encrypt(const void *, const size_t, vector <uint8_t> &, const hash_t, const cipher_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода кодирования с выводом результата в укрытый буфер
 *
 * @note Нужен складу тайн: открытый текст там не вправе лечь в общую кучу
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ bool awh::Crypto::encrypt(const void *, const size_t, awh::bytes_t &, const hash_t, const cipher_t) const noexcept;
/**
 * @brief Шаблон метода кодирования
 *
 * @tparam T тип возвращаемого результата
 *
 */
template <typename T>
/**
 * @brief Метод кодирования
 *
 * @details Работа выводит один лишь буфер: пустой буфер отказом не является, и
 *          если удачу работы нужно различать, следует брать перегрузку с
 *          признаком работы.
 *
 * @param buffer буфер данных для шифрования
 * @param size   размер данных для шифрования
 * @param hash   тип хэш-суммы
 * @param cipher тип шифрования (BASE64, AES128, AES192, AES256)
 * @return       результат кодирования
 *
 */
auto awh::Crypto::encrypt(const void * buffer, const size_t size, const hash_t hash, const cipher_t cipher) const noexcept -> T {
	// Переменная результата
	T result;
	// Выполняем работу, признак её отбрасывая
	this->encrypt <T> (buffer, size, result, hash, cipher);
	// Возвращаем результат работы функции
	return result;
}
/**
 * @brief Явный специализированный шаблон метода кодирования с выводом результата в строку
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ string awh::Crypto::encrypt(const void *, const size_t, const hash_t, const cipher_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода кодирования с выводом результата в буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ vector <char> awh::Crypto::encrypt(const void *, const size_t, const hash_t, const cipher_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода кодирования с выводом результата в бинарный буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ vector <uint8_t> awh::Crypto::encrypt(const void *, const size_t, const hash_t, const cipher_t) const noexcept;
/**
 * @brief Шаблон метода декодирования
 *
 * @tparam T тип возвращаемого результата
 *
 */
template <typename T>
/**
 * @brief Метод декодирования
 *
 * @param buffer буфер данных для шифрования
 * @param hash   тип хэш-суммы
 * @param cipher тип шифрования (BASE64, AES128, AES192, AES256)
 * @return       результат кодирования
 *
 */
auto awh::Crypto::decrypt(string_view buffer, const hash_t hash, const cipher_t cipher) const noexcept -> T {
	// Выполняем декодирование
	return this->decrypt <T> (buffer.data(), buffer.size(), hash, cipher);
}
/**
 * @brief Явный специализированный шаблон метода декодирования данных из строки с выводом результата в строку
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ string awh::Crypto::decrypt(string_view, const hash_t, const cipher_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода декодирования данных из строки с выводом результата в буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ vector <char> awh::Crypto::decrypt(string_view, const hash_t, const cipher_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода декодирования данных из строки с выводом результата в бинарный буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ vector <uint8_t> awh::Crypto::decrypt(string_view, const hash_t, const cipher_t) const noexcept;
/**
 * @brief Шаблон метода декодирования
 *
 * @tparam A тип возвращаемого результата
 * @tparam B тип буфера данных
 *
 */
template <typename A, typename B>
/**
 * @brief Метод декодирования
 *
 * @param buffer буфер данных для шифрования
 * @param hash   тип хэш-суммы
 * @param cipher тип шифрования (BASE64, AES128, AES192, AES256)
 * @return       результат кодирования
 *
 */
auto awh::Crypto::decrypt(const B & buffer, const hash_t hash, const cipher_t cipher) const noexcept -> A {
	// Выполняем декодирование
	return this->decrypt <A> (buffer.data(), buffer.size(), hash, cipher);
}
/**
 * @brief Явный специализированный шаблон метода декодирования данных из строки с выводом результата в строку
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ string awh::Crypto::decrypt(const string &, const hash_t, const cipher_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода декодирования данных из буфера с выводом результата в строку
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ string awh::Crypto::decrypt(const vector <char> &, const hash_t, const cipher_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода декодирования данных из бинарного буфера с выводом результата в строку
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ string awh::Crypto::decrypt(const vector <uint8_t> &, const hash_t, const cipher_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода декодирования данных из строки с выводом результата в буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ vector <char> awh::Crypto::decrypt(const string &, const hash_t, const cipher_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода декодирования данных из буфера с выводом результата в буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ vector <char> awh::Crypto::decrypt(const vector <char> &, const hash_t, const cipher_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода декодирования данных из бинарного буфера с выводом результата в буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ vector <char> awh::Crypto::decrypt(const vector <uint8_t> &, const hash_t, const cipher_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода декодирования данных из строки с выводом результата в бинарный буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ vector <uint8_t> awh::Crypto::decrypt(const string &, const hash_t, const cipher_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода декодирования данных из буфера с выводом результата в бинарный буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ vector <uint8_t> awh::Crypto::decrypt(const vector <char> &, const hash_t, const cipher_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода декодирования данных из бинарного буфера с выводом результата в бинарный буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ vector <uint8_t> awh::Crypto::decrypt(const vector <uint8_t> &, const hash_t, const cipher_t) const noexcept;
/**
 * @brief Шаблон метода декодирования
 *
 * @tparam T тип возвращаемого результата
 *
 */
template <typename T>
/**
 * @brief Метод декодирования
 *
 * @param buffer буфер данных для шифрования
 * @param size   размер данных для шифрования
 * @param result буфер, куда следует положить результат
 * @param hash   тип хэш-суммы
 * @param cipher тип шифрования (BASE64, AES128, AES192, AES256)
 * @return       признак успешно выполненной работы
 *
 */
bool awh::Crypto::decrypt(const void * buffer, const size_t size, T & result, const hash_t hash, const cipher_t cipher) const noexcept {
	// Если объект собран не был
	if(!this->ready())
		// Выходим из метода
		return false;
	/**
	 * @brief Признак успешно выполненной работы
	 *
	 * @details Признак работы выводится наружу отдельно от буфера: пустой буфер отказом
	 *          не является - расшифровка сообщения, октетов не имеющего (4.9), даёт
	 *          пустой открытый текст, - и судить по нему об удаче нельзя.
	 *
	 */
	bool outcome = false;
	// Затираем и очищаем буфер результата
	driver::wipe(result);
	/**
	 * @brief Если буфер данных не передан, а размер его заявлен
	 *
	 * @details Пустое сообщение работой принимается: в режиме с проверкой подлинности
	 *          у него есть шифротекст - вектор инициализации и имитовставка, а потоковый
	 *          путь пустое сообщение принимал и прежде. Отказ по одному лишь нулевому
	 *          размеру расходил one-shot с потоком.
	 *
	 */
	if((buffer == nullptr) && (size > 0)){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Data buffer is not passed while its size is declared as %zu octets", __PRETTY_FUNCTION__, {size, static_cast <uint16_t> (hash), static_cast <uint16_t> (cipher)}, log::flag_t::CRITICAL, size);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Data buffer is not passed while its size is declared as %zu octets", log::flag_t::CRITICAL, size);
		#endif
		// Выходим из метода с признаком отказа
		return outcome;
	}
	// Если буфер данных передан
	if((buffer != nullptr) || (size == 0)){
		/**
		 * @brief Получаем состояние объекта
		 *
		 * @details Состояние берётся изменяемой ссылкой: постоянство работы относится к
		 *          самому объекту, а состояние потока живёт за указателем и его постоянством
		 *          не связано - приведение постоянства здесь лишь скрывало это правило.
		 *
		 */
		state_t & state = (* this->_params.state);
		/**
		 * @brief Признак работы поверх заведённого контекста потокового шифрования
		 *
		 * @details Тип шифрования и тип хэш-суммы берутся у заведённого контекста, когда
		 *          самим вызовом они не заданы: потоковый режим держался на том, что метка
		 *          незаданного шифрования совпадала с меткой AES256 по младшему октету, и
		 *          работа после инициализации попадала в ветвь AES по совпадению значений.
		 *          Теперь она попадает туда по существу - потому что контекст заведён.
		 *
		 */
		const bool stream = state.stream.ready();
		/**
		 * @brief Тип шифрования, которым выполняется работа
		 *
		 * @details Доводы разбираются порознь, а не разом: незаданный берётся у потока,
		 *          заданный с потоком сверяется (4.4). Прежде признаком потока служило
		 *          незадание одного лишь типа шифрования, отчего правило применялось неровно -
		 *          вызов с иной хэш-суммой и незаданным шифром признавался работой по потоку
		 *          и хэш-сумму молча отбрасывал, а вызов со сходящимся шифром и незаданной
		 *          хэш-суммой отвергался, хотя брать её у потока и следовало.
		 *
		 */
		const cipher_t actual = ((stream && (cipher == cipher_t::NONE)) ? state.cipher : cipher);
		// Тип хэш-суммы, которым выводится ключ шифрования
		const hash_t digest = ((stream && (hash == hash_t::NONE)) ? state.hash : hash);
		/**
		 * Определяем тип шифрования
		 */
		switch(static_cast <uint16_t> (actual)){
			// Если производится работы с BASE64
			case static_cast <uint16_t> (cipher_t::BASE64): {
				// Выполняем декодирование строки BASE64 и получаем признак успеха
				outcome = driver::hash(reinterpret_cast <const char *> (buffer), size, actual, event_t::DECODE, state, result);
				// Если декодирование не вышло
				if(!outcome){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						log::debug("Unable to extract data from BASE64 encoded digest of %zu octets", __PRETTY_FUNCTION__, {size, static_cast <uint16_t> (hash), static_cast <uint16_t> (cipher)}, log::flag_t::WARNING, size);
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						log::print("Unable to extract data from BASE64 encoded digest of %zu octets", log::flag_t::WARNING, size);
					#endif
				}
			} break;
			// Если производится работы с AES128
			case static_cast <uint16_t> (cipher_t::AES128):
			// Если производится работы с AES192
			case static_cast <uint16_t> (cipher_t::AES192):
			// Если производится работы с AES256
			case static_cast <uint16_t> (cipher_t::AES256):
			// Если производится работа шифром «Кузнечик»
			case static_cast <uint16_t> (cipher_t::KUZNECHIK): {
				/**
				 * @brief Если пароль установлен
				 *
				 * @details Отказ определяется признаком работы, а не пустотой выхода: в потоке
				 *          порция без выхода законна - контекст накапливает вектор инициализации
				 *          либо удерживает хвост, - и звать её отказом значило бы засорять лог
				 *          ложными предупреждениями. Пустой выход законен и у разовой работы:
				 *          расшифровка пустого сообщения даёт пустой открытый текст.
				 *
				 */
				if(!this->_params.password.empty()){
					// Если поток шифрования не заведён
					if(!state.stream.ready()){
						/**
						 * @brief Проверяем текущее состояние
						 *
						 * @details Режим блочного шифрования входит в сличение наравне с
						 *          разрядностью и хэш-суммой: он задаёт длину вектора
						 *          инициализации и наличие имитовставки, и полагаться тут на
						 *          то, что установщик режима сбрасывает состояние сам, значит
						 *          держать правильность на связи двух работ вместо одной.
						 *
						 */
						if((state.hash != digest) || (state.cipher != actual) || (state.mode != this->_params.mode) || (state.rounds != this->_params.rounds)){
							// Если инициализация ключей не выполнена
							if(!driver::cipher(actual, this->_params.mode, digest, this->_params.password, this->_params.salt, this->_params.rounds, state)){
								/**
								 * Если включён режим отладки
								 */
								#if defined(DEBUG_MODE)
									// Записываем ошибку в лог
									log::debug("Unable to initialize AES cipher for decoding data", __PRETTY_FUNCTION__, {size, static_cast <uint16_t> (hash), static_cast <uint16_t> (cipher)}, log::flag_t::CRITICAL);
								/**
								 * Если режим отладки не включён
								 */
								#else
									// Записываем ошибку в лог
									log::print("Unable to initialize AES cipher for decoding data", log::flag_t::CRITICAL);
								#endif
								// Выходим из метода с признаком отказа
								return outcome;
							}
						}
						// Выполняем дешифрование данных
						outcome = driver::hash(reinterpret_cast <const char *> (buffer), size, actual, event_t::DECODE, state, result);
					// Если контекст шифрования уже создан
					} else {
						/**
						 * @brief Признак расхождения доводов вызова с заведённым контекстом
						 *
						 * @details Заведённый контекст потокового шифрования переопределить
						 *          доводами вызова нельзя: разрядность и тип хэш-суммы задаются
						 *          при инициализации потока и живут в самом контексте. Прежде
						 *          доводы вызова здесь молча отбрасывались - работа думала, что
						 *          расшифровывает одной разрядностью, а расшифровывала другой.
						 *
						 * @details Довод, заданный вызывающей стороной, сверяется с контекстом и тогда,
						 *          когда задан он один: вызов с иной хэш-суммой и незаданным шифром
						 *          признавался работой поверх потока, и хэш-сумма его молча отбрасывалась -
						 *          работа думала, что вывела ключ одной хэш-суммой, а вывела другой.
						 *          Незаданные доводы берутся из потока по-прежнему (4.4).
						 *
						 */
						const bool mismatch = (
							stream && (((cipher != cipher_t::NONE) && (cipher != state.cipher)) ||
						    ((hash != hash_t::NONE) && (hash != state.hash)))
						);
						// Если доводы вызова расходятся с заведённым контекстом
						if(mismatch){
							/**
							 * Если включён режим отладки
							 */
							#if defined(DEBUG_MODE)
								// Записываем ошибку в лог
								log::debug("Cipher of the call does not match the one the stream was initialized with", __PRETTY_FUNCTION__, {size, static_cast <uint16_t> (hash), static_cast <uint16_t> (cipher)}, log::flag_t::CRITICAL);
							/**
							 * Если режим отладки не включён
							 */
							#else
								// Записываем ошибку в лог
								log::print("Cipher of the call does not match the one the stream was initialized with", log::flag_t::CRITICAL);
							#endif
							// Выходим из метода с признаком отказа
							return outcome;
						}
						// Выполняем дешифрование данных
						outcome = driver::hash(reinterpret_cast <const char *> (buffer), size, state.cipher, event_t::DECODE, state, result);
					}
				/**
				 * @brief Если пароль шифрования не установлен
				 *
				 * @details Пустой пароль отвергается своей записью в лог наравне с заведением
				 *          потока: прежде разовая работа выводила лишь общий отказ, и причину
				 *          его - незаданный пароль - было не отличить от прочих.
				 *
				 */
				} else {
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						log::debug("Password of the cipher is not set", __PRETTY_FUNCTION__, {size, static_cast <uint16_t> (hash), static_cast <uint16_t> (cipher)}, log::flag_t::CRITICAL);
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						log::print("Password of the cipher is not set", log::flag_t::CRITICAL);
					#endif
					// Выходим из метода с признаком отказа, причина уже названа
					return outcome;
				}
				// Если дешифрование не вышло
				if(!outcome){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						log::debug("Unable to decrypt data from AES", __PRETTY_FUNCTION__, {size, static_cast <uint16_t> (hash), static_cast <uint16_t> (cipher)}, log::flag_t::WARNING);
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						log::print("Unable to decrypt data from AES", log::flag_t::WARNING);
					#endif
				}
			} break;
			// Если тип шифрования не установлен либо разбору не знаком
			default: {
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					log::debug("Unable to decrypt data, cipher type is not set", __PRETTY_FUNCTION__, {size, static_cast <uint16_t> (hash), static_cast <uint16_t> (cipher)}, log::flag_t::WARNING);
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог
					log::print("Unable to decrypt data, cipher type is not set", log::flag_t::WARNING);
				#endif
			} break;
		}
	}
	// Выводим признак успешно выполненной работы
	return outcome;
}
/**
 * @brief Явный специализированный шаблон метода декодирования с выводом результата в строку
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ bool awh::Crypto::decrypt(const void *, const size_t, string &, const hash_t, const cipher_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода декодирования с выводом результата в буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ bool awh::Crypto::decrypt(const void *, const size_t, vector <char> &, const hash_t, const cipher_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода декодирования с выводом результата в бинарный буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ bool awh::Crypto::decrypt(const void *, const size_t, vector <uint8_t> &, const hash_t, const cipher_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода декодирования с выводом результата в укрытый буфер
 *
 * @note Нужен складу тайн: открытый текст там не вправе лечь в общую кучу
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ bool awh::Crypto::decrypt(const void *, const size_t, awh::bytes_t &, const hash_t, const cipher_t) const noexcept;
/**
 * @brief Шаблон метода декодирования
 *
 * @tparam T тип возвращаемого результата
 *
 */
template <typename T>
/**
 * @brief Метод декодирования
 *
 * @details Работа выводит один лишь буфер: пустой буфер отказом не является, и
 *          если удачу работы нужно различать, следует брать перегрузку с
 *          признаком работы.
 *
 * @param buffer буфер данных для шифрования
 * @param size   размер данных для шифрования
 * @param hash   тип хэш-суммы
 * @param cipher тип шифрования (BASE64, AES128, AES192, AES256)
 * @return       результат декодирования
 *
 */
auto awh::Crypto::decrypt(const void * buffer, const size_t size, const hash_t hash, const cipher_t cipher) const noexcept -> T {
	// Переменная результата
	T result;
	// Выполняем работу, признак её отбрасывая
	this->decrypt <T> (buffer, size, result, hash, cipher);
	// Возвращаем результат работы функции
	return result;
}
/**
 * @brief Явный специализированный шаблон метода декодирования с выводом результата в строку
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ string awh::Crypto::decrypt(const void *, const size_t, const hash_t, const cipher_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода декодирования с выводом результата в буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ vector <char> awh::Crypto::decrypt(const void *, const size_t, const hash_t, const cipher_t) const noexcept;
/**
 * @brief Явный специализированный шаблон метода декодирования с выводом результата в бинарный буфер
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ vector <uint8_t> awh::Crypto::decrypt(const void *, const size_t, const hash_t, const cipher_t) const noexcept;
/**
 * @brief Метод генерации приватного ключа RSA
 *
 * @param size размер ключа в битах, от 2048 и выше (0 — по умолчанию)
 * @return     результат генерации ключа
 *
 */
bool awh::Crypto::generatePrivateKeyRSA(const size_t size) noexcept {
	// Если объект собран не был
	if(!this->ready())
		// Выходим из метода
		return false;
	// Переменная результата
	bool result = false;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		/**
		 * @brief Разрядность вырабатываемого ключа
		 *
		 * @details Разрядность ключа отвергается здесь, а не в глубине выработки: ключ
		 *          короче двух тысяч разрядов стойкости не имеет, а незаданная разрядность
		 *          означает разрядность по умолчанию, а не отказ.
		 *
		 */
		const size_t bits = ((size == 0) ? AWH_CRYPTO_RSA_BITS : size);
		// Если разрядность ключа стойкости не имеет
		if(bits < AWH_CRYPTO_RSA_BITS){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Private key size is too small to be secure", __PRETTY_FUNCTION__, {size}, log::flag_t::CRITICAL);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Private key size is too small to be secure", log::flag_t::CRITICAL);
			#endif
			// Выходим из метода
			return result;
		}
		// Получаем ссылку на объект ключа RSA
		key_rsa_t & key = (* this->_params.key);
		/**
		 * @brief Выполняем генерацию ключа RSA
		 *
		 * @details Генерация сбрасывает прежний ключ примитива: разрядность проверена выше,
		 *          и отказ выработки при годной разрядности — отказ памяти, а не стойкости.
		 *
		 */
		if(!key.rsa.generate(bits)){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Private key generation failed", __PRETTY_FUNCTION__, {size}, log::flag_t::CRITICAL);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Private key generation failed", log::flag_t::CRITICAL);
			#endif
			// Возвращаем результат
			return result;
		}
		// Устанавливаем тип ключа
		key.type = key_type_t::PRIVATE;
		// Формируем итоговый результат
		result = key.rsa.ready();
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {size}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
	// Возвращаем результат
	return result;
}
/**
 * @brief Метод получения публичного ключа RSA
 *
 * @return публичный ключ RSA
 *
 */
string awh::Crypto::getPublicKeyRSA() const noexcept {
	// Если объект собран не был
	if(!this->ready())
		// Выходим из метода
		return "";
	// Переменная результата
	string result = "";
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Получаем ссылку на объект ключа RSA
		const key_rsa_t & key = (* this->_params.key);
		// Если ключ загружен
		if(key.rsa.ready()){
			// Собираем открытый ключ RSA для выписки
			nts::keys::key_t pub;
			// Устанавливаем вид ключа RSA
			pub.kind = nts::keys::kind_t::RSA;
			// Отводим буфер модуля n
			pub.n.resize(key.rsa.length(nts::sign::part_t::MODULUS));
			// Выписываем модуль n
			key.rsa.part(nts::sign::part_t::MODULUS, pub.n.data(), pub.n.size());
			// Отводим буфер открытого показателя e
			pub.e.resize(key.rsa.length(nts::sign::part_t::PUBLIC));
			// Выписываем открытый показатель e
			key.rsa.part(nts::sign::part_t::PUBLIC, pub.e.data(), pub.e.size());
			// Буфер DER записи SubjectPublicKeyInfo
			vector <uint8_t> der;
			/**
			 * @brief Кодируем открытый ключ в SubjectPublicKeyInfo
			 *
			 * @details Итог снимается только по удавшейся выписке: отказ кодирования оставлял
			 *          бы наружу непустой итог - как будто ключ выписан целиком.
			 *
			 */
			if(nts::keys::encodeSubjectPublicKeyInfo(pub, der) != nts::keys::error_t::NONE){
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					log::debug("Public key export failed", __PRETTY_FUNCTION__, {}, log::flag_t::CRITICAL);
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог
					log::print("Public key export failed", log::flag_t::CRITICAL);
				#endif
			// Если открытый ключ удачно закодирован в SubjectPublicKeyInfo
			} else {
				// Запись PEM открытого ключа
				nts::pem::block_t block;
				// Устанавливаем метку записи PUBLIC KEY
				block.label = "PUBLIC KEY";
				// Переносим тело DER в запись
				block.data = ::move(der);
				// Выписываем запись PEM в результат
				if(nts::pem::encode(block, result) != nts::pem::error_t::NONE){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						log::debug("Public key export failed", __PRETTY_FUNCTION__, {}, log::flag_t::CRITICAL);
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						log::print("Public key export failed", log::flag_t::CRITICAL);
					#endif
				}
			}
		// Если путь к файлу не передан или публичный ключ не загружен
		} else {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Public key is not loaded", __PRETTY_FUNCTION__, {}, log::flag_t::WARNING);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Public key is not loaded", log::flag_t::WARNING);
			#endif
		}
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
	}
	// Возвращаем результат
	return result;
}
/**
 * @brief Метод установки публичного ключа RSA
 *
 * @param key публичный ключ RSA
 * @return    результат установки ключа
 *
 */
bool awh::Crypto::setPublicKeyRSA(string_view key) noexcept {
	// Если объект собран не был
	if(!this->ready())
		// Выходим из метода
		return false;
	// Переменная результата
	bool result = false;
	/**
	 * @brief Если публичный ключ передан и предела разрядности не превышает
	 *
	 * @details Предел разрядности довода библиотеки криптографии отвергается и здесь:
	 *          длина ключа приводится к знаковому 32-битному числу, и ключ свыше двух
	 *          гигаоктетов разбирался бы по своей обрезанной части.
	 *
	 */
	if(!key.empty() && (key.size() <= static_cast <size_t> (INT32_MAX))){
		/**
		 * Выполняем перехват ошибок
		 */
		try {
			// Признак удавшегося ввоза открытого ключа
			bool imported = false;
			// Текст PEM ключа
			const string text(key.data(), key.size());
			// Буфер записей DER открытого ключа
			vector <vector <uint8_t>> blocks;
			// Если текст PEM по метке PUBLIC KEY разобран
			if((nts::pem::decode(text, "PUBLIC KEY", blocks) == nts::pem::error_t::NONE) && !blocks.empty()){
				// Разобранный ключ RSA
				nts::keys::key_t pub;
				// Если запись SubjectPublicKeyInfo разобрана
				if(nts::keys::decodeSubjectPublicKeyInfo(nts::view_t(blocks.front().data(), blocks.front().size()), pub) == nts::keys::error_t::NONE){
					// Получаем ссылку на объект ключа RSA
					key_rsa_t & key = (* this->_params.key);
					// Если открытый ключ в примитив RSA установлен
					if(pub.load(key.rsa)){
						// Оглашаем разрядность ввозимого ключа
						driver::strength(key.rsa.bits(), key_type_t::PUBLIC);
						// Устанавливаем тип ключа
						key.type = key_type_t::PUBLIC;
						// Запоминаем признак удавшегося ввоза ключа
						imported = true;
					}
				}
			}
			// Если открытый ключ ввезён
			if(imported)
				// Формируем итоговый результат
				result = true;
			// Если открытый ключ не ввезён
			else {
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					log::debug("Public key import failed", __PRETTY_FUNCTION__, {key}, log::flag_t::CRITICAL);
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог
					log::print("Public key import failed", log::flag_t::CRITICAL);
				#endif
			}
		/**
		 * Если возникает ошибка
		 */
		} catch(const exception & error) {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("%s", __PRETTY_FUNCTION__, {key}, log::flag_t::CRITICAL, error.what());
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("%s", log::flag_t::CRITICAL, error.what());
			#endif
		}
	// Если ключ пуст либо предел разрядности превышает
	} else {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Public key is empty or its size exceeds the limit of the cryptography library", __PRETTY_FUNCTION__, {key}, log::flag_t::CRITICAL);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Public key is empty or its size exceeds the limit of the cryptography library", log::flag_t::CRITICAL);
		#endif
	}
	// Возвращаем результат
	return result;
}
/**
 * @brief Метод установки приватного ключа RSA
 *
 * @param key приватный ключ RSA
 * @return    результат установки ключа
 *
 */
bool awh::Crypto::setPrivateKeyRSA(string_view key) noexcept {
	// Если объект собран не был
	if(!this->ready())
		// Выходим из метода
		return false;
	// Переменная результата
	bool result = false;
	/**
	 * @brief Если приватный ключ передан и предела разрядности не превышает
	 *
	 * @details Предел разрядности довода библиотеки криптографии отвергается и здесь:
	 *          длина ключа приводится к знаковому 32-битному числу, и ключ свыше двух
	 *          гигаоктетов разбирался бы по своей обрезанной части.
	 *
	 */
	if(!key.empty() && (key.size() <= static_cast <size_t> (INT32_MAX))){
		/**
		 * Выполняем перехват ошибок
		 */
		try {
			// Текст PEM ключа
			const string text(key.data(), key.size());
			// Разобранный ключ RSA
			nts::keys::key_t priv;
			// Признак удавшегося ввоза приватного ключа
			bool imported = false;
			// Буфер записей DER приватного ключа
			vector <vector <uint8_t>> blocks;
			// Если текст PEM по метке PRIVATE KEY разобран
			if((nts::pem::decode(text, "PRIVATE KEY", blocks) == nts::pem::error_t::NONE) && !blocks.empty())
				// Разбираем запись PrivateKeyInfo
				imported = (nts::keys::decodePrivateKeyInfo(nts::view_t(blocks.front().data(), blocks.front().size()), priv) == nts::keys::error_t::NONE);
			// Если записи PRIVATE KEY нет
			else {
				// Если текст PEM по метке RSA PRIVATE KEY разобран
				if((nts::pem::decode(text, "RSA PRIVATE KEY", blocks) == nts::pem::error_t::NONE) && !blocks.empty())
					// Разбираем запись RSAPrivateKey
					imported = (nts::keys::decodeRSAPrivateKey(nts::view_t(blocks.front().data(), blocks.front().size()), priv) == nts::keys::error_t::NONE);
				// Если записи RSA PRIVATE KEY нет
				else if((nts::pem::decode(text, "ENCRYPTED PRIVATE KEY", blocks) == nts::pem::error_t::NONE) && !blocks.empty())
					// Разбираем запись EncryptedPrivateKeyInfo по паролю
					imported = (nts::keys::decodeEncryptedPrivateKeyInfo(nts::view_t(blocks.front().data(), blocks.front().size()), nts::view_t(reinterpret_cast <const uint8_t *> (this->_params.passwordRSA.data()), this->_params.passwordRSA.size()), priv) == nts::keys::error_t::NONE);
			}
			// Если приватный ключ разобран
			if(imported){
				// Получаем ссылку на объект ключа RSA
				key_rsa_t & key = (* this->_params.key);
				// Если приватный ключ в примитив RSA установлен
				if(priv.load(key.rsa)){
					// Оглашаем разрядность ввозимого ключа
					driver::strength(key.rsa.bits(), key_type_t::PRIVATE);
					// Устанавливаем тип ключа
					key.type = key_type_t::PRIVATE;
					// Формируем итоговый результат
					result = true;
				}
			// Если приватный ключ не разобран
			} else {
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					log::debug("Private key import failed", __PRETTY_FUNCTION__, {key}, log::flag_t::CRITICAL);
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог
					log::print("Private key import failed", log::flag_t::CRITICAL);
				#endif
			}
		/**
		 * Если возникает ошибка
		 */
		} catch(const exception & error) {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("%s", __PRETTY_FUNCTION__, {key}, log::flag_t::CRITICAL, error.what());
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("%s", log::flag_t::CRITICAL, error.what());
			#endif
		}
	// Если ключ пуст либо предел разрядности превышает
	} else {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Private key is empty or its size exceeds the limit of the cryptography library", __PRETTY_FUNCTION__, {key}, log::flag_t::CRITICAL);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Private key is empty or its size exceeds the limit of the cryptography library", log::flag_t::CRITICAL);
		#endif
	}
	// Возвращаем результат
	return result;
}
/**
 * @brief Метод получения приватного ключа RSA
 *
 * @param cipher тип шифрования приватного ключа
 * @return       приватный ключ RSA
 *
 */
string awh::Crypto::getPrivateKeyRSA(const cipher_t cipher) const noexcept {
	// Если объект собран не был
	if(!this->ready())
		// Выходим из метода
		return "";
	// Переменная результата
	string result = "";
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Получаем ссылку на объект ключа RSA
		const key_rsa_t & key = (* this->_params.key);
		// Если ключ загружен
		if(key.rsa.ready()){
			// Если ключ является приватным
			if(key.type == key_type_t::PRIVATE){
				// Разобранный ключ RSA
				nts::keys::key_t priv;
				// Устанавливаем вид ключа RSA
				priv.kind = nts::keys::kind_t::RSA;
				// Отводим буфер модуля n
				priv.n.resize(key.rsa.length(nts::sign::part_t::MODULUS));
				// Выписываем модуль n
				key.rsa.part(nts::sign::part_t::MODULUS, priv.n.data(), priv.n.size());
				// Отводим буфер открытого показателя e
				priv.e.resize(key.rsa.length(nts::sign::part_t::PUBLIC));
				// Выписываем открытый показатель e
				key.rsa.part(nts::sign::part_t::PUBLIC, priv.e.data(), priv.e.size());
				// Отводим буфер секретного показателя d
				priv.d.resize(key.rsa.length(nts::sign::part_t::SECRET));
				// Выписываем секретный показатель d
				key.rsa.part(nts::sign::part_t::SECRET, priv.d.data(), priv.d.size());
				// Отводим буфер первого сомножителя p
				priv.p.resize(key.rsa.length(nts::sign::part_t::PRIME1));
				// Выписываем первый сомножитель p
				key.rsa.part(nts::sign::part_t::PRIME1, priv.p.data(), priv.p.size());
				// Отводим буфер второго сомножителя q
				priv.q.resize(key.rsa.length(nts::sign::part_t::PRIME2));
				// Выписываем второй сомножитель q
				key.rsa.part(nts::sign::part_t::PRIME2, priv.q.data(), priv.q.size());
				// Отводим буфер показателя dP
				priv.dP.resize(key.rsa.length(nts::sign::part_t::EXPONENT1));
				// Выписываем показатель dP
				key.rsa.part(nts::sign::part_t::EXPONENT1, priv.dP.data(), priv.dP.size());
				// Отводим буфер показателя dQ
				priv.dQ.resize(key.rsa.length(nts::sign::part_t::EXPONENT2));
				// Выписываем показатель dQ
				key.rsa.part(nts::sign::part_t::EXPONENT2, priv.dQ.data(), priv.dQ.size());
				// Отводим буфер коэффициента qInv
				priv.qInv.resize(key.rsa.length(nts::sign::part_t::COEFFICIENT));
				// Выписываем коэффициент qInv
				key.rsa.part(nts::sign::part_t::COEFFICIENT, priv.qInv.data(), priv.qInv.size());
				// Буфер DER записи приватного ключа
				vector <uint8_t> der;
				// Если пароль защиты приватного ключа не установлен
				if(this->_params.passwordRSA.empty()){
					// Кодируем приватный ключ в PrivateKeyInfo
					if(nts::keys::encodePrivateKeyInfo(priv, der) != nts::keys::error_t::NONE){
						/**
						 * Если включён режим отладки
						 */
						#if defined(DEBUG_MODE)
							// Записываем ошибку в лог
							log::debug("Private key export failed", __PRETTY_FUNCTION__, {static_cast <uint16_t> (cipher)}, log::flag_t::CRITICAL);
						/**
						 * Если режим отладки не включён
						 */
						#else
							// Записываем ошибку в лог
							log::print("Private key export failed", log::flag_t::CRITICAL);
						#endif
					// Если приватный ключ удачно закодировался в PrivateKeyInfo
					} else {
						// Запись PEM приватного ключа
						nts::pem::block_t block;
						// Устанавливаем метку записи PRIVATE KEY
						block.label = "PRIVATE KEY";
						// Переносим тело DER в запись
						block.data = ::move(der);
						// Выписываем запись PEM в результат
						if(nts::pem::encode(block, result) != nts::pem::error_t::NONE){
							/**
							 * Если включён режим отладки
							 */
							#if defined(DEBUG_MODE)
								// Записываем ошибку в лог
								log::debug("Private key export failed", __PRETTY_FUNCTION__, {static_cast <uint16_t> (cipher)}, log::flag_t::CRITICAL);
							/**
							 * Если режим отладки не включён
							 */
							#else
								// Записываем ошибку в лог
								log::print("Private key export failed", log::flag_t::CRITICAL);
							#endif
						}
					}
				// Если пароль установлен
				} else {
					// Разрядность шифрования ключа
					size_t bits = 256;
					// Признак годности типа шифрования
					bool suitable = true;
					/**
					 * Определяем длину шифрования
					 */
					switch(static_cast <uint16_t> (cipher)){
						// Устанавливаем шифрование в 128
						case static_cast <uint16_t> (cipher_t::AES128):
							// Устанавливаем разрядность шифрования
							bits = 128;
						break;
						// Устанавливаем шифрование в 192
						case static_cast <uint16_t> (cipher_t::AES192):
							// Устанавливаем разрядность шифрования
							bits = 192;
						break;
						// Разрядность шифрования по умолчанию равна наибольшей
						case static_cast <uint16_t> (cipher_t::NONE):
						case static_cast <uint16_t> (cipher_t::AES256):
							// Устанавливаем разрядность шифрования
							bits = 256;
						break;
						/**
						 * @brief Если тип шифрования разбору не знаком
						 *
						 * @details Тип шифрования, защите ключа не подходящий, отвергается явно: прежде
						 *          он молча подменялся наибольшей разрядностью, и работа думала, что ключ
						 *          защищён тем шифром, который она назвала.
						 *
						 */
						default:
							// Снимаем признак годности типа шифрования
							suitable = false;
							/**
							 * Если включён режим отладки
							 */
							#if defined(DEBUG_MODE)
								// Записываем ошибку в лог
								log::debug("Cipher type is not suitable for private key protection", __PRETTY_FUNCTION__, {static_cast <uint16_t> (cipher)}, log::flag_t::CRITICAL);
							/**
							 * Если режим отладки не включён
							 */
							#else
								// Записываем ошибку в лог
								log::print("Cipher type is not suitable for private key protection", log::flag_t::CRITICAL);
							#endif
					}
					// Если тип шифрования защите ключа подходит
					if(suitable){
						// Кодируем приватный ключ в EncryptedPrivateKeyInfo
						if(nts::keys::encodeEncryptedPrivateKeyInfo(priv, nts::view_t(reinterpret_cast <const uint8_t *> (this->_params.passwordRSA.data()), this->_params.passwordRSA.size()), der, bits) != nts::keys::error_t::NONE){
							/**
							 * Если включён режим отладки
							 */
							#if defined(DEBUG_MODE)
								// Записываем ошибку в лог
								log::debug("Private key export failed", __PRETTY_FUNCTION__, {static_cast <uint16_t> (cipher)}, log::flag_t::CRITICAL);
							/**
							 * Если режим отладки не включён
							 */
							#else
								// Записываем ошибку в лог
								log::print("Private key export failed", log::flag_t::CRITICAL);
							#endif
						// Если приватный ключ закодирован удачно в EncryptedPrivateKeyInfo
						} else {
							// Запись PEM приватного ключа
							nts::pem::block_t block;
							// Переносим тело DER в запись
							block.data = ::move(der);
							// Устанавливаем метку записи ENCRYPTED PRIVATE KEY
							block.label = "ENCRYPTED PRIVATE KEY";
							// Выписываем запись PEM в результат
							if(nts::pem::encode(block, result) != nts::pem::error_t::NONE){
								/**
								 * Если включён режим отладки
								 */
								#if defined(DEBUG_MODE)
									// Записываем ошибку в лог
									log::debug("Private key export failed", __PRETTY_FUNCTION__, {static_cast <uint16_t> (cipher)}, log::flag_t::CRITICAL);
								/**
								 * Если режим отладки не включён
								 */
								#else
									// Записываем ошибку в лог
									log::print("Private key export failed", log::flag_t::CRITICAL);
								#endif
							}
						}
					}
				}
			// Если ключ не является приватным
			} else {
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					log::debug("Key cannot be export because it is not private", __PRETTY_FUNCTION__, {static_cast <uint16_t> (cipher)}, log::flag_t::CRITICAL);
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог
					log::print("Key cannot be export because it is not private", log::flag_t::CRITICAL);
				#endif
			}
		// Если ключ не загружен
		} else {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Private key is not loaded", __PRETTY_FUNCTION__, {static_cast <uint16_t> (cipher)}, log::flag_t::WARNING);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Private key is not loaded", log::flag_t::WARNING);
			#endif
		}
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {static_cast <uint16_t> (cipher)}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
	// Возвращаем результат
	return result;
}
/**
 * @brief Метод загрузки публичного ключа RSA из файла
 *
 * @param path путь к файлу с публичным ключом
 * @return     результат загрузки ключа
 *
 */
bool awh::Crypto::loadPublicKeyRSA(string_view path) noexcept {
	// Если объект собран не был
	if(!this->ready())
		// Выходим из метода
		return false;
	// Переменная результата
	bool result = false;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Если путь к файлу передан правильно
		if(!path.empty()){
			// Текст PEM ключа
			string text = "";
			// Если файл прочитан
			if(driver::read(string(path), text)){
				// Признак удавшегося ввоза открытого ключа
				bool imported = false;
				// Буфер записей DER открытого ключа
				vector <vector <uint8_t>> blocks;
				// Если текст PEM по метке PUBLIC KEY разобран
				if((nts::pem::decode(text, "PUBLIC KEY", blocks) == nts::pem::error_t::NONE) && !blocks.empty()){
					// Разобранный ключ RSA
					nts::keys::key_t pub;
					// Если запись SubjectPublicKeyInfo разобрана
					if(nts::keys::decodeSubjectPublicKeyInfo(nts::view_t(blocks.front().data(), blocks.front().size()), pub) == nts::keys::error_t::NONE){
						// Получаем ссылку на объект ключа RSA
						key_rsa_t & key = (* this->_params.key);
						// Если открытый ключ в примитив RSA установлен
						if((imported = pub.load(key.rsa))){
							// Оглашаем разрядность ввозимого ключа
							driver::strength(key.rsa.bits(), key_type_t::PUBLIC);
							// Устанавливаем тип ключа
							key.type = key_type_t::PUBLIC;
						}
					}
				}
				// Если открытый ключ ввезён
				if(imported)
					// Формируем итоговый результат
					result = true;
				// Если открытый ключ не ввезён
				else {
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						log::debug("Public key reading failed", __PRETTY_FUNCTION__, {path}, log::flag_t::CRITICAL);
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						log::print("Public key reading failed", log::flag_t::CRITICAL);
					#endif
				}
			// Если файл не прочитан
			} else {
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					log::debug("Public key file opening failed", __PRETTY_FUNCTION__, {path}, log::flag_t::WARNING);
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог
					log::print("Public key file opening failed", log::flag_t::WARNING);
				#endif
			}
		// Если путь к файлу не передан
		} else {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Invalid path for public key", __PRETTY_FUNCTION__, {path}, log::flag_t::WARNING);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Invalid path for public key", log::flag_t::WARNING);
			#endif
		}
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {path}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
	// Возвращаем результат
	return result;
}
/**
 * @brief Метод загрузки приватного ключа RSA из файла
 *
 * @param path путь к файлу с приватным ключом
 * @return     результат загрузки ключа
 *
 */
bool awh::Crypto::loadPrivateKeyRSA(string_view path) noexcept {
	// Если объект собран не был
	if(!this->ready())
		// Выходим из метода
		return false;
	// Переменная результата
	bool result = false;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Если путь к файлу передан правильно
		if(!path.empty()){
			// Текст PEM ключа
			string text = "";
			// Если файл прочитан
			if(driver::read(string(path), text)){
				// Признак удавшегося ввоза приватного ключа
				bool imported = false;
				// Разобранный ключ RSA
				nts::keys::key_t priv;
				// Буфер записей DER приватного ключа
				vector <vector <uint8_t>> blocks;
				// Если текст PEM по метке PRIVATE KEY разобран
				if((nts::pem::decode(text, "PRIVATE KEY", blocks) == nts::pem::error_t::NONE) && !blocks.empty())
					// Разбираем запись PrivateKeyInfo
					imported = (nts::keys::decodePrivateKeyInfo(nts::view_t(blocks.front().data(), blocks.front().size()), priv) == nts::keys::error_t::NONE);
				// Если записи PRIVATE KEY нет
				else {
					// Если текст PEM по метке RSA PRIVATE KEY разобран
					if((nts::pem::decode(text, "RSA PRIVATE KEY", blocks) == nts::pem::error_t::NONE) && !blocks.empty())
						// Разбираем запись RSAPrivateKey
						imported = (nts::keys::decodeRSAPrivateKey(nts::view_t(blocks.front().data(), blocks.front().size()), priv) == nts::keys::error_t::NONE);
					// Если записи RSA PRIVATE KEY нет
					else if((nts::pem::decode(text, "ENCRYPTED PRIVATE KEY", blocks) == nts::pem::error_t::NONE) && !blocks.empty())
						// Разбираем запись EncryptedPrivateKeyInfo по паролю
						imported = (nts::keys::decodeEncryptedPrivateKeyInfo(nts::view_t(blocks.front().data(), blocks.front().size()), nts::view_t(reinterpret_cast <const uint8_t *> (this->_params.passwordRSA.data()), this->_params.passwordRSA.size()), priv) == nts::keys::error_t::NONE);
				}
				// Если приватный ключ разобран
				if(imported){
					// Получаем ссылку на объект ключа RSA
					key_rsa_t & key = (* this->_params.key);
					// Если приватный ключ в примитив RSA установлен
					if((result = priv.load(key.rsa))){
						// Оглашаем разрядность ввозимого ключа
						driver::strength(key.rsa.bits(), key_type_t::PRIVATE);
						// Устанавливаем тип ключа
						key.type = key_type_t::PRIVATE;
					}
				// Если приватный ключ не разобран
				} else {
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						log::debug("Private key reading failed", __PRETTY_FUNCTION__, {path}, log::flag_t::CRITICAL);
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						log::print("Private key reading failed", log::flag_t::CRITICAL);
					#endif
				}
			// Если файл не прочитан
			} else {
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					log::debug("Private key file opening failed", __PRETTY_FUNCTION__, {path}, log::flag_t::WARNING);
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог
					log::print("Private key file opening failed", log::flag_t::WARNING);
				#endif
			}
		// Если путь к файлу не передан
		} else {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Invalid path for private key", __PRETTY_FUNCTION__, {path}, log::flag_t::WARNING);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Invalid path for private key", log::flag_t::WARNING);
			#endif
		}
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {path}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
	// Возвращаем результат
	return result;
}
/**
 * @brief Метод сохранения публичного ключа RSA в файл
 *
 * @param path путь к файлу для сохранения публичного ключа
 * @return     результат сохранения ключа
 *
 */
bool awh::Crypto::savePublicKeyRSA(string_view path) const noexcept {
	// Если объект собран не был
	if(!this->ready())
		// Выходим из метода
		return false;
	// Переменная результата
	bool result = false;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Получаем ссылку на объект ключа RSA
		const key_rsa_t & key = (* this->_params.key);
		// Если путь к файлу передан правильно
		if(!path.empty() && key.rsa.ready()){
			// Текст PEM открытого ключа
			string text = "";
			// Буфер DER записи SubjectPublicKeyInfo
			vector <uint8_t> der;
			// Разобранный ключ RSA
			nts::keys::key_t pub;
			// Устанавливаем вид ключа RSA
			pub.kind = nts::keys::kind_t::RSA;
			// Отводим буфер модуля n
			pub.n.resize(key.rsa.length(nts::sign::part_t::MODULUS));
			// Выписываем модуль n
			key.rsa.part(nts::sign::part_t::MODULUS, pub.n.data(), pub.n.size());
			// Отводим буфер открытого показателя e
			pub.e.resize(key.rsa.length(nts::sign::part_t::PUBLIC));
			// Выписываем открытый показатель e
			key.rsa.part(nts::sign::part_t::PUBLIC, pub.e.data(), pub.e.size());
			// Если открытый ключ в SubjectPublicKeyInfo закодирован
			if(nts::keys::encodeSubjectPublicKeyInfo(pub, der) == nts::keys::error_t::NONE){
				// Запись PEM открытого ключа
				nts::pem::block_t block;
				// Переносим тело DER в запись
				block.data = ::move(der);
				// Устанавливаем метку записи PUBLIC KEY
				block.label = "PUBLIC KEY";
				// Если запись PEM выписана
				if(nts::pem::encode(block, text) == nts::pem::error_t::NONE){
					/**
					 * Для операционной системы MS Windows
					 */
					#if defined(_WIN32) || defined(_WIN64)
						// Имя файла открытого ключа в широкой записи
						const wstring filename = fmk::convert(path);
						// Имя отдельного файла, в который ключ выписывается
						const wstring temporary(filename + L".tmp");
						// Сохраняем публичный ключ
						FILE * file = ::_wfopen(temporary.c_str(), L"wb");
						// Если файл открыт удачно
						if(file != nullptr){
							// Если файл не может быть записан
							if(!(result = (::fwrite(text.data(), 1, text.size(), file) == text.size()))){
								/**
								 * Если включён режим отладки
								 */
								#if defined(DEBUG_MODE)
									// Записываем ошибку в лог
									log::debug("Public key saving failed", __PRETTY_FUNCTION__, {path}, log::flag_t::CRITICAL);
								/**
								 * Если режим отладки не включён
								 */
								#else
									// Записываем ошибку в лог
									log::print("Public key saving failed", log::flag_t::CRITICAL);
								#endif
							}
							// Закрываем файл
							::fclose(file);
							// Если запись ключа удалась
							if(result){
								// Если поставить ключ на место переименованием не удалось
								if(!::MoveFileExW(temporary.c_str(), filename.c_str(), (MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))){
									/**
									 * Если включён режим отладки
									 */
									#if defined(DEBUG_MODE)
										// Записываем ошибку в лог
										log::debug("Public key file renaming failed", __PRETTY_FUNCTION__, {path}, log::flag_t::CRITICAL);
									/**
									 * Если режим отладки не включён
									 */
									#else
										// Записываем ошибку в лог
										log::print("Public key file renaming failed", log::flag_t::CRITICAL);
									#endif
									// Снимаем отдельный файл, на место не ставший
									::DeleteFileW(temporary.c_str());
									// Запоминаем, что выписывание ключа не удалось
									result = false;
								}
							// Если запись ключа не удалась
							} else
								// Удаляем отдельный файл, записанный не до конца
								::DeleteFileW(temporary.c_str());
						// Если файл не открыт
						} else {
							/**
							 * Если включён режим отладки
							 */
							#if defined(DEBUG_MODE)
								// Записываем ошибку в лог
								log::debug("Public key file opening failed", __PRETTY_FUNCTION__, {path}, log::flag_t::WARNING);
							/**
							 * Если режим отладки не включён
							 */
							#else
								// Записываем ошибку в лог
								log::print("Public key file opening failed", log::flag_t::WARNING);
							#endif
						}
					/**
					 * Для других операционных систем
					 */
					#else
						// Имя файла, завершающим нулём оканчивающееся
						const string filename(path);
						// Имя отдельного файла, в который ключ выписывается
						const string temporary(filename + ".tmp");
						// Сохраняем публичный ключ
						FILE * file = ::fopen(temporary.c_str(), "wb");
						// Если файл открыт удачно
						if(file != nullptr){
							// Если файл не может быть записан
							if(!(result = (::fwrite(text.data(), 1, text.size(), file) == text.size()))){
								/**
								 * Если включён режим отладки
								 */
								#if defined(DEBUG_MODE)
									// Записываем ошибку в лог
									log::debug("Public key saving failed", __PRETTY_FUNCTION__, {path}, log::flag_t::CRITICAL);
								/**
								 * Если режим отладки не включён
								 */
								#else
									// Записываем ошибку в лог
									log::print("Public key saving failed", log::flag_t::CRITICAL);
								#endif
							}
							// Если довести запись файла до носителя не удалось
							if(result && ((::fflush(file) != 0) || (::fsync(::fileno(file)) != 0))){
								/**
								 * Если включён режим отладки
								 */
								#if defined(DEBUG_MODE)
									// Записываем ошибку в лог
									log::debug("Public key file syncing failed", __PRETTY_FUNCTION__, {path}, log::flag_t::CRITICAL);
								/**
								 * Если режим отладки не включён
								 */
								#else
									// Записываем ошибку в лог
									log::print("Public key file syncing failed", log::flag_t::CRITICAL);
								#endif
								// Запоминаем признак отказа работы
								result = false;
							}
							// Закрываем файл
							::fclose(file);
							// Если запись ключа удалась
							if(result){
								// Если поставить записанный ключ на место не удалось
								if(::rename(temporary.c_str(), filename.c_str()) != 0){
									/**
									 * Если включён режим отладки
									 */
									#if defined(DEBUG_MODE)
										// Записываем ошибку в лог
										log::debug("Public key file renaming failed", __PRETTY_FUNCTION__, {path}, log::flag_t::CRITICAL);
									/**
									 * Если режим отладки не включён
									 */
									#else
										// Записываем ошибку в лог
										log::print("Public key file renaming failed", log::flag_t::CRITICAL);
									#endif
									// Удаляем файл, на место не ставший
									::remove(temporary.c_str());
									// Запоминаем признак отказа работы
									result = false;
								// Если довести запись каталога до носителя не удалось
								} else if(!driver::settled(filename)) {
									/**
									 * Если включён режим отладки
									 */
									#if defined(DEBUG_MODE)
										// Записываем ошибку в лог
										log::debug("Public key folder syncing failed", __PRETTY_FUNCTION__, {path}, log::flag_t::WARNING);
									/**
									 * Если режим отладки не включён
									 */
									#else
										// Записываем ошибку в лог
										log::print("Public key folder syncing failed", log::flag_t::WARNING);
									#endif
								}
							// Если запись ключа не удалась, снимаем файл, записанный не до конца
							} else ::remove(temporary.c_str());
						// Если файл не открыт
						} else {
							/**
							 * Если включён режим отладки
							 */
							#if defined(DEBUG_MODE)
								// Записываем ошибку в лог
								log::debug("Public key file opening failed", __PRETTY_FUNCTION__, {path}, log::flag_t::WARNING);
							/**
							 * Если режим отладки не включён
							 */
							#else
								// Записываем ошибку в лог
								log::print("Public key file opening failed", log::flag_t::WARNING);
							#endif
						}
					#endif
				// Если запись PEM не выписана
				} else {
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						log::debug("Public key saving failed", __PRETTY_FUNCTION__, {path}, log::flag_t::CRITICAL);
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						log::print("Public key saving failed", log::flag_t::CRITICAL);
					#endif
				}
			// Если открытый ключ в SubjectPublicKeyInfo не закодирован
			} else {
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					log::debug("Public key saving failed", __PRETTY_FUNCTION__, {path}, log::flag_t::CRITICAL);
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог
					log::print("Public key saving failed", log::flag_t::CRITICAL);
				#endif
			}
		// Если путь к файлу не передан или публичный ключ не загружен
		} else {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Invalid path or public key is not loaded", __PRETTY_FUNCTION__, {path}, log::flag_t::WARNING);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Invalid path or public key is not loaded", log::flag_t::WARNING);
			#endif
		}
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {path}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
	// Возвращаем результат
	return result;
}
/**
 * @brief Метод сохранения приватного ключа RSA в файл
 *
 * @param path   путь к файлу для сохранения приватного ключа
 * @param cipher тип шифрования приватного ключа
 * @return       результат сохранения ключа
 *
 */
bool awh::Crypto::savePrivateKeyRSA(string_view path, const cipher_t cipher) const noexcept {
	// Если объект собран не был
	if(!this->ready())
		// Выходим из метода
		return false;
	// Переменная результата
	bool result = false;
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Получаем ссылку на объект ключа RSA
		const key_rsa_t & key = (* this->_params.key);
		// Если путь к файлу передан правильно
		if(!path.empty() && key.rsa.ready()){
			// Если ключ является приватным
			if(key.type == key_type_t::PRIVATE){
				// Текст PEM приватного ключа
				string text = "";
				// Буфер DER записи приватного ключа
				vector <uint8_t> der;
				// Признак удавшейся выписки ключа
				bool exported = false;
				/**
				 * @brief Разобранный ключ RSA
				 *
				 * @details Выписка ключа готовится прежде открытия файла: открытие усекает прежний файл
				 *          сразу, а отказ выписки - негодный тип шифрования, отказ кодирования -
				 *          отвергался бы уже после, и годный ключ, на диске лежавший, погибал бы от
				 *          вызова, который и работы не начал.
				 *
				 */
				nts::keys::key_t priv;
				// Устанавливаем вид ключа RSA
				priv.kind = nts::keys::kind_t::RSA;
				// Отводим буфер модуля n
				priv.n.resize(key.rsa.length(nts::sign::part_t::MODULUS));
				// Выписываем модуль n
				key.rsa.part(nts::sign::part_t::MODULUS, priv.n.data(), priv.n.size());
				// Отводим буфер открытого показателя e
				priv.e.resize(key.rsa.length(nts::sign::part_t::PUBLIC));
				// Выписываем открытый показатель e
				key.rsa.part(nts::sign::part_t::PUBLIC, priv.e.data(), priv.e.size());
				// Отводим буфер секретного показателя d
				priv.d.resize(key.rsa.length(nts::sign::part_t::SECRET));
				// Выписываем секретный показатель d
				key.rsa.part(nts::sign::part_t::SECRET, priv.d.data(), priv.d.size());
				// Отводим буфер первого сомножителя p
				priv.p.resize(key.rsa.length(nts::sign::part_t::PRIME1));
				// Выписываем первый сомножитель p
				key.rsa.part(nts::sign::part_t::PRIME1, priv.p.data(), priv.p.size());
				// Отводим буфер второго сомножителя q
				priv.q.resize(key.rsa.length(nts::sign::part_t::PRIME2));
				// Выписываем второй сомножитель q
				key.rsa.part(nts::sign::part_t::PRIME2, priv.q.data(), priv.q.size());
				// Отводим буфер показателя dP
				priv.dP.resize(key.rsa.length(nts::sign::part_t::EXPONENT1));
				// Выписываем показатель dP
				key.rsa.part(nts::sign::part_t::EXPONENT1, priv.dP.data(), priv.dP.size());
				// Отводим буфер показателя dQ
				priv.dQ.resize(key.rsa.length(nts::sign::part_t::EXPONENT2));
				// Выписываем показатель dQ
				key.rsa.part(nts::sign::part_t::EXPONENT2, priv.dQ.data(), priv.dQ.size());
				// Отводим буфер коэффициента qInv
				priv.qInv.resize(key.rsa.length(nts::sign::part_t::COEFFICIENT));
				// Выписываем коэффициент qInv
				key.rsa.part(nts::sign::part_t::COEFFICIENT, priv.qInv.data(), priv.qInv.size());
				// Если пароль защиты приватного ключа не установлен
				if(this->_params.passwordRSA.empty()){
					// Если приватный ключ в PrivateKeyInfo закодирован
					if(nts::keys::encodePrivateKeyInfo(priv, der) == nts::keys::error_t::NONE){
						// Запись PEM приватного ключа
						nts::pem::block_t block;
						// Переносим тело DER в запись
						block.data = ::move(der);
						// Устанавливаем метку записи PRIVATE KEY
						block.label = "PRIVATE KEY";
						// Выписываем запись PEM в текст
						exported = (nts::pem::encode(block, text) == nts::pem::error_t::NONE);
					}
				// Если пароль установлен
				} else {
					// Разрядность шифрования ключа
					size_t bits = 256;
					/**
					 * Определяем длину шифрования
					 */
					switch(static_cast <uint16_t> (cipher)){
						// Устанавливаем шифрование в 128
						case static_cast <uint16_t> (cipher_t::AES128):
							// Устанавливаем разрядность шифрования
							bits = 128;
						break;
						// Устанавливаем шифрование в 192
						case static_cast <uint16_t> (cipher_t::AES192):
							// Устанавливаем разрядность шифрования
							bits = 192;
						break;
						// Разрядность шифрования по умолчанию равна наибольшей
						case static_cast <uint16_t> (cipher_t::NONE):
						case static_cast <uint16_t> (cipher_t::AES256):
							// Устанавливаем разрядность шифрования
							bits = 256;
						break;
						/**
						 * @brief Если тип шифрования разбору не знаком
						 *
						 * @details Тип шифрования, защите ключа не подходящий, отвергается явно: прежде
						 *          он молча подменялся наибольшей разрядностью, и работа думала, что ключ
						 *          защищён тем шифром, который она назвала.
						 *
						 */
						default:
							/**
							 * Если включён режим отладки
							 */
							#if defined(DEBUG_MODE)
								// Записываем ошибку в лог
								log::debug("Cipher type is not suitable for private key protection", __PRETTY_FUNCTION__, {path, static_cast <uint16_t> (cipher)}, log::flag_t::CRITICAL);
							/**
							 * Если режим отладки не включён
							 */
							#else
								// Записываем ошибку в лог
								log::print("Cipher type is not suitable for private key protection", log::flag_t::CRITICAL);
							#endif
							// Выходим из метода с признаком отказа
							return result;
					}
					// Если приватный ключ в EncryptedPrivateKeyInfo закодирован
					if(nts::keys::encodeEncryptedPrivateKeyInfo(priv, nts::view_t(reinterpret_cast <const uint8_t *> (this->_params.passwordRSA.data()), this->_params.passwordRSA.size()), der, bits) == nts::keys::error_t::NONE){
						// Запись PEM приватного ключа
						nts::pem::block_t block;
						// Переносим тело DER в запись
						block.data = ::move(der);
						// Устанавливаем метку записи ENCRYPTED PRIVATE KEY
						block.label = "ENCRYPTED PRIVATE KEY";
						// Выписываем запись PEM в текст
						exported = (nts::pem::encode(block, text) == nts::pem::error_t::NONE);
					}
				}
				// Если выписка ключа не удалась
				if(!exported){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						log::debug("Private key saving failed", __PRETTY_FUNCTION__, {path, static_cast <uint16_t> (cipher)}, log::flag_t::CRITICAL);
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						log::print("Private key saving failed", log::flag_t::CRITICAL);
					#endif
					// Выходим из метода с признаком отказа
					return result;
				}
				/**
				 * Для операционной системы MS Windows
				 */
				#if defined(_WIN32) || defined(_WIN64)
					// Имя файла приватного ключа в широкой записи
					const wstring filename = fmk::convert(path);
					/**
					 * @brief Имя отдельного файла, в который ключ выписывается
					 *
					 * @details Ключ выписывается в отдельный файл, а на место его ставится
					 *          переименованием - тем же порядком и по тем же доводам, что и у
					 *          прочих операционных систем: запись прямо в конечный файл усекает
					 *          прежний ключ первым же открытием, и всякий отказ письма оставлял
					 *          бы вызывающего вовсе без ключа.
					 *
					 */
					const wstring temporary(filename + L".tmp");
					/**
					 * @brief Сохраняем приватный ключ
					 *
					 * @details Файл заводится дозволением одному лишь заводящему: обычное открытие
					 *          берёт дозволения у каталога, а те у многих дозволяют чтение прочим,
					 *          и приватный ключ ложился бы на диск доступным им.
					 *
					 */
					FILE * file = ::__awh_open_private_file__(temporary);
					// Если файл открыт удачно
					if(file != nullptr){
						// Если файл не может быть записан
						if(!(result = (::fwrite(text.data(), 1, text.size(), file) == text.size()))){
							/**
							 * Если включён режим отладки
							 */
							#if defined(DEBUG_MODE)
								// Записываем ошибку в лог
								log::debug("Private key saving failed", __PRETTY_FUNCTION__, {path, static_cast <uint16_t> (cipher)}, log::flag_t::CRITICAL);
							/**
							 * Если режим отладки не включён
							 */
							#else
								// Записываем ошибку в лог
								log::print("Private key saving failed", log::flag_t::CRITICAL);
							#endif
						}
						// Закрываем файл
						::fclose(file);
						/**
						 * @brief Если запись ключа удалась
						 *
						 * @details Файл, записанный не до конца, снимается тем же порядком, что
						 *          и у прочих операционных систем: наполовину выписанный ключ
						 *          ключом не является, а лежит он под тем же именем, под которым
						 *          вызывающий ждёт годный.
						 *
						 */
						if(result){
							/**
							 * @brief Если поставить ключ на место переименованием не удалось
							 *
							 * @details Признак MOVEFILE_REPLACE_EXISTING дозволяет замену на месте:
							 *          без него переименование поверх existing файла отвечает отказом.
							 *          Признак MOVEFILE_WRITE_THROUGH велит вернуться лишь по
							 *          достижении записью диска - без него отказ питания между
							 *          возвратом и сбросом кэша оставлял бы на месте ни то ни сё.
							 *
							 */
							if(!::MoveFileExW(temporary.c_str(), filename.c_str(), (MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))){
								/**
								 * Если включён режим отладки
								 */
								#if defined(DEBUG_MODE)
									// Записываем ошибку в лог
									log::debug("Private key file renaming failed", __PRETTY_FUNCTION__, {path, static_cast <uint16_t> (cipher)}, log::flag_t::CRITICAL);
								/**
								 * Если режим отладки не включён
								 */
								#else
									// Записываем ошибку в лог
									log::print("Private key file renaming failed", log::flag_t::CRITICAL);
								#endif
								// Снимаем отдельный файл, на место не ставший
								::DeleteFileW(temporary.c_str());
								// Запоминаем, что выписывание ключа не удалось
								result = false;
							}
						// Если запись ключа не удалась
						} else
							// Удаляем отдельный файл, записанный не до конца
							::DeleteFileW(temporary.c_str());
					// Если файл не открыт
					} else {
						/**
						 * Если включён режим отладки
						 */
						#if defined(DEBUG_MODE)
							// Записываем ошибку в лог
							log::debug("Private key file opening failed", __PRETTY_FUNCTION__, {path, static_cast <uint16_t> (cipher)}, log::flag_t::WARNING);
						/**
						 * Если режим отладки не включён
						 */
						#else
							// Записываем ошибку в лог
							log::print("Private key file opening failed", log::flag_t::WARNING);
						#endif
					}
				/**
				 * Для других операционных систем
				 */
				#else
					/**
					 * @brief Имя файла, завершающим нулём оканчивающееся
					 *
					 * @details Путь снимается в свою строку: обозрение строки завершающего нуля
					 *          не обещает, и подача его указателя открывала бы не тот файл либо
					 *          уводила чтение за границу обозреваемого.
					 *
					 */
					const string filename(path);
					/**
					 * @brief Имя отдельного файла, в который ключ выписывается
					 *
					 * @details Ключ выписывается в отдельный файл, а на место его ставится
					 *          переименованием. Запись прямо в конечный файл усекает прежний
					 *          ключ первым же открытием, и всякий отказ письма - негодный тип
					 *          шифрования, отказ самой выписки, нехватка места - оставлял бы
					 *          вызывающего вовсе без ключа: прежний уничтожен, новый не
					 *          записан. Переименование же в пределах одной файловой системы
					 *          неделимо: до него на месте лежит прежний ключ, после - новый,
					 *          и промежутка между ними нет.
					 *
					 */
					const string temporary(filename + ".tmp");
					/**
					 * @brief Заводим файл приватного ключа правами владельца
					 *
					 * @details Файл заводится правами на чтение и запись одному лишь владельцу:
					 *          обычное открытие берёт права у маски создания, а та у многих
					 *          дозволяет чтение всем, и приватный ключ ложился бы на диск
					 *          доступным любому в системе. Права задаются при самом заведении,
					 *          а не правкой после: между заведением и правкой файл был бы
					 *          доступен, и того довольно.
					 *
					 */
					const int32_t fd = ::open(temporary.c_str(), O_WRONLY | O_CREAT | O_TRUNC, S_IRUSR | S_IWUSR);
					/**
					 * @brief Если файл заведён, ставим права владельца и перезаписанному файлу
					 *
					 * @details Права, поданные открытию, берутся им лишь при заведении нового
					 *          файла: перезапись прежнего усекает его содержимое, а права
					 *          оставляет как есть, и ключ ложился бы в файл, доступный всем.
					 *          Оттого права ставятся ещё и снятому дескриптору - к этой поре
					 *          файл усечён и ключа в нём нет, а стало быть открытым он не побывал.
					 *
					 */
					if((fd >= 0) && (::fchmod(fd, S_IRUSR | S_IWUSR) != 0)){
						/**
						 * Если включён режим отладки
						 */
						#if defined(DEBUG_MODE)
							// Записываем ошибку в лог
							log::debug("Private key file rights setting failed", __PRETTY_FUNCTION__, {path, static_cast <uint16_t> (cipher)}, log::flag_t::CRITICAL);
						/**
						 * Если режим отладки не включён
						 */
						#else
							// Записываем ошибку в лог
							log::print("Private key file rights setting failed", log::flag_t::CRITICAL);
						#endif
						// Закрываем заведённый файловый дескриптор
						::close(fd);
						// Удаляем файл, ключа не получивший
						::remove(temporary.c_str());
						// Выходим из метода с признаком отказа
						return result;
					}
					// Сохраняем приватный ключ
					FILE * file = ((fd < 0) ? nullptr : ::fdopen(fd, "wb"));
					/**
					 * @brief Если файл заведён, но поток записи по нему не открылся
					 *
					 * @details Заведённый файл снимается и здесь: отказ открытия потока записи
					 *          оставлял на диске пустой файл под именем отдельного, а снятие его
					 *          стояло лишь у отказа правки прав. Файл этот вызывающему не нужен
					 *          и убран быть должен всяким путём отказа.
					 *
					 */
					if((fd >= 0) && (file == nullptr)){
						// Закрываем заведённый файловый дескриптор
						::close(fd);
						// Удаляем файл, ключа не получивший
						::remove(temporary.c_str());
					}
					// Если файл открыт удачно
					if(file != nullptr){
						// Если файл не может быть записан
						if(!(result = (::fwrite(text.data(), 1, text.size(), file) == text.size()))){
							/**
							 * Если включён режим отладки
							 */
							#if defined(DEBUG_MODE)
								// Записываем ошибку в лог
								log::debug("Private key saving failed", __PRETTY_FUNCTION__, {path, static_cast <uint16_t> (cipher)}, log::flag_t::CRITICAL);
							/**
							 * Если режим отладки не включён
							 */
							#else
								// Записываем ошибку в лог
								log::print("Private key saving failed", log::flag_t::CRITICAL);
							#endif
						}
						// Закрываем файл
						::fclose(file);
						// Если запись ключа удалась
						if(result){
							// Если поставить записанный ключ на место не удалось
							if(::rename(temporary.c_str(), filename.c_str()) != 0){
								/**
								 * Если включён режим отладки
								 */
								#if defined(DEBUG_MODE)
									// Записываем ошибку в лог
									log::debug("Private key file renaming failed", __PRETTY_FUNCTION__, {path, static_cast <uint16_t> (cipher)}, log::flag_t::CRITICAL);
								/**
								 * Если режим отладки не включён
								 */
								#else
									// Записываем ошибку в лог
									log::print("Private key file renaming failed", log::flag_t::CRITICAL);
								#endif
								// Удаляем файл, на место не ставший
								::remove(temporary.c_str());
								// Запоминаем признак отказа работы
								result = false;
							// Если довести запись каталога до носителя не удалось
							} else if(!driver::settled(filename)) {
								/**
								 * Если включён режим отладки
								 */
								#if defined(DEBUG_MODE)
									// Записываем ошибку в лог
									log::debug("Private key folder syncing failed", __PRETTY_FUNCTION__, {path, static_cast <uint16_t> (cipher)}, log::flag_t::WARNING);
								/**
								 * Если режим отладки не включён
								 */
								#else
									// Записываем ошибку в лог
									log::print("Private key folder syncing failed", log::flag_t::WARNING);
								#endif
							}
						/**
						 * @brief Если запись ключа не удалась
						 *
						 * @details Файл, записанный не до конца, снимается: наполовину выписанный
						 *          ключ ключом не является, а прежний, на месте лежащий, остаётся
						 *          нетронутым - его этот вызов не касался вовсе.
						 *
						 */
						} else ::remove(temporary.c_str());
					// Если файл не открыт
					} else {
						/**
						 * Если включён режим отладки
						 */
						#if defined(DEBUG_MODE)
							// Записываем ошибку в лог
							log::debug("Private key file opening failed", __PRETTY_FUNCTION__, {path, static_cast <uint16_t> (cipher)}, log::flag_t::WARNING);
						/**
						 * Если режим отладки не включён
						 */
						#else
							// Записываем ошибку в лог
							log::print("Private key file opening failed", log::flag_t::WARNING);
						#endif
					}
				#endif
			// Если ключ не является приватным
			} else {
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					log::debug("Key cannot be saved because it is not private", __PRETTY_FUNCTION__, {path, static_cast <uint16_t> (cipher)}, log::flag_t::CRITICAL);
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог
					log::print("Key cannot be saved because it is not private", log::flag_t::CRITICAL);
				#endif
			}
		// Если путь к файлу не передан или приватный ключ не сгенерирован
		} else {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Invalid path or private key is not generated", __PRETTY_FUNCTION__, {path, static_cast <uint16_t> (cipher)}, log::flag_t::WARNING);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Invalid path or private key is not generated", log::flag_t::WARNING);
			#endif
		}
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {path, static_cast <uint16_t> (cipher)}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
	// Возвращаем результат
	return result;
}
/**
 * @brief Метод шифрования данных публичным ключом RSA
 *
 * @param buffer буфер данных для шифрования
 * @param result буфер куда следует положить результат
 *
 */
bool awh::Crypto::encryptWithPublicKey(const vector <uint8_t> & buffer, vector <uint8_t> & result) const noexcept {
	// Вызываем метод шифрования данных публичным ключом RSA
	return this->encryptWithPublicKey(buffer.data(), buffer.size(), result);
}
/**
 * @brief Метод шифрования данных публичным ключом RSA
 *
 * @param buffer буфер данных для шифрования
 * @param size   размер данных для шифрования
 * @param result буфер куда следует положить результат
 *
 */
bool awh::Crypto::encryptWithPublicKey(const uint8_t * buffer, const size_t size, vector <uint8_t> & result) const noexcept {
	// Если объект собран не был
	if(!this->ready())
		// Выходим из метода
		return false;
	/**
	 * @brief Затираем и очищаем буфер результата
	 *
	 * @details Буфер результата затирается и очищается на входе: отказ, случившийся до
	 *          отведения буфера, оставлял в нём итог прежней работы - подпись прежних
	 *          данных выглядела бы подписью нынешних. Затирается он наравне с буферами
	 *          работы по симметричному ключу (4.18): очистка содержимого не гасит, а
	 *          расшифровка ключом RSA держит в нём открытый текст.
	 *
	 */
	driver::wipe(result);
	/**
	 * @brief Признак успешно выполненной работы
	 *
	 * @details Признак работы выводится наружу отдельно от буфера наравне с разовой
	 *          работой по симметричному ключу (4.22): пустой буфер отказом не является,
	 *          и судить по нему об удаче нельзя.
	 *
	 */
	bool outcome = false;
	/**
	 * @brief Если буфер данных не передан, а размер его заявлен
	 *
	 * @details Отсутствующий буфер при заявленном размере отвергается с записью в лог
	 *          наравне с работой по симметричному ключу (4.27): молчаливый отказ не давал
	 *          отличить негодный довод вызова от отказа самой работы.
	 *
	 */
	if((buffer == nullptr) && (size > 0)){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Data buffer is not passed while its size is declared as %zu octets", __PRETTY_FUNCTION__, {size}, log::flag_t::CRITICAL, size);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Data buffer is not passed while its size is declared as %zu octets", log::flag_t::CRITICAL, size);
		#endif
		// Выходим из метода с признаком отказа
		return outcome;
	}
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Если буфер данных и размер данных переданы правильно
		if((buffer != nullptr) || (size == 0)){
			// Получаем ссылку на объект ключа RSA
			const key_rsa_t & key = (* this->_params.key);
			// Если публичный ключ сгенерирован
			if(key.rsa.ready()){
				/**
				 * @brief Определяем размер ключа RSA в октетах: модуль и длина шифротекста
				 *
				 * @details Дополнение OAEP отводит под себя две хэш-суммы и ещё два октета,
				 *          и сообщение длиннее остатка ключом RSA не шифруется вовсе. Предел
				 *          этот отвергается здесь, а не в глубине библиотеки: оттуда пришёл
				 *          бы отказ без указания на настоящую причину и без самого предела.
				 *
				 */
				const size_t width = key.rsa.size();
				/**
				 * @brief Если размер ключа RSA под одно дополнение OAEP недостаточен
				 *
				 * @details Ключ, под одно дополнение слишком короткий, отвергается до вычитания:
				 *          разность считается беззнаковой, и у ключа короче 66 октетов - а такой
				 *          приходит вводом со стороны, где разрядность не проверяется, - она
				 *          обращалась в число огромное. Предел переставал отвергать что бы то ни
				 *          было, и отказ приходил из глубины библиотеки без внятной причины.
				 *
				 */
				if(width <= ((2 * AWH_CRYPTO_OAEP_HASH_SIZE) + 2)){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						log::debug("RSA key of %zu octets is too short for OAEP padding, at least %zu octets are required", __PRETTY_FUNCTION__, {size}, log::flag_t::CRITICAL, width, static_cast <size_t> ((2 * AWH_CRYPTO_OAEP_HASH_SIZE) + 3));
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						log::print("RSA key of %zu octets is too short for OAEP padding, at least %zu octets are required", log::flag_t::CRITICAL, width, static_cast <size_t> ((2 * AWH_CRYPTO_OAEP_HASH_SIZE) + 3));
					#endif
					// Выходим из метода с признаком отказа
					return outcome;
				}
				// Определяем наибольший размер сообщения, ключом RSA шифруемого
				const size_t limit = (width - (2 * AWH_CRYPTO_OAEP_HASH_SIZE) - 2);
				// Если размер сообщения предел шифрования ключом RSA превышает
				if(size > limit){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						log::debug("Message of %zu octets exceeds the limit of %zu octets for the RSA key in use", __PRETTY_FUNCTION__, {size}, log::flag_t::CRITICAL, size, limit);
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						log::print("Message of %zu octets exceeds the limit of %zu octets for the RSA key in use", log::flag_t::CRITICAL, size, limit);
					#endif
					// Выходим из метода с признаком отказа
					return outcome;
				}
				// Затираем и очищаем буфер результата
				driver::wipe(result);
				// Выделяем память под шифротекст размером модуля RSA
				result.resize(width, 0);
				// Шифруем сообщение дополнением OAEP по хэшу SHA-256
				if(!key.rsa.encrypt(nts::sign::scheme_t::OAEP, nts::digest::hash_t::SHA256, nts::view_t(reinterpret_cast <const uint8_t *> (buffer), size), reinterpret_cast <uint8_t *> (result.data()))){
					/**
					 * @brief Затираем и очищаем буфер результата
					 *
					 * @details Результат очищается: буфер под него уже отведён и заполнен нулями,
					 *          и работа, судящая об удаче по его непустоте, приняла бы нули за
					 *          готовый результат.
					 *
					 */
					driver::wipe(result);
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						log::debug("Encrypt data failed", __PRETTY_FUNCTION__, {size}, log::flag_t::CRITICAL);
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						log::print("Encrypt data failed", log::flag_t::CRITICAL);
					#endif
					// Выходим из метода с признаком отказа
					return outcome;
				}
				// Запоминаем признак успешно выполненной работы
				outcome = true;
			// Если публичный ключ не сгенерирован или не загружен
			} else {
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					log::debug("Public or private key is not generated", __PRETTY_FUNCTION__, {size}, log::flag_t::WARNING);
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог
					log::print("Public or private key is not generated", log::flag_t::WARNING);
				#endif
			}
		// Если буфер данных или размер данных переданы неправильно
		} else {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Invalid buffer or size for encryption", __PRETTY_FUNCTION__, {size}, log::flag_t::WARNING);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Invalid buffer or size for encryption", log::flag_t::WARNING);
			#endif
		}
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * @brief Затираем и очищаем буфер результата
		 *
		 * @details Буфер результата затирается наравне с прочими отказами (4.18, 5.11):
		 *          сбой отведения памяти мог застать работу после того, как в буфер уже
		 *          лёг открытый текст либо подпись.
		 *
		 */
		driver::wipe(result);
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {size}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
	// Выводим признак успешно выполненной работы
	return outcome;
}
/**
 * @brief Метод дешифрования данных приватным ключом RSA
 *
 * @param buffer буфер данных для дешифрования
 * @param result буфер куда следует положить результат
 *
 */
bool awh::Crypto::decryptWithPrivateKey(const vector <uint8_t> & buffer, vector <uint8_t> & result) const noexcept {
	// Вызываем метод дешифрования данных приватным ключом RSA
	return this->decryptWithPrivateKey(buffer.data(), buffer.size(), result);
}
/**
 * @brief Метод дешифрования данных приватным ключом RSA
 *
 * @param buffer буфер данных для дешифрования
 * @param size   размер данных для дешифрования
 * @param result буфер куда следует положить результат
 *
 */
bool awh::Crypto::decryptWithPrivateKey(const uint8_t * buffer, const size_t size, vector <uint8_t> & result) const noexcept {
	// Если объект собран не был
	if(!this->ready())
		// Выходим из метода
		return false;
	/**
	 * @brief Затираем и очищаем буфер результата
	 *
	 * @details Буфер результата затирается и очищается на входе: отказ, случившийся до
	 *          отведения буфера, оставлял в нём итог прежней работы - подпись прежних
	 *          данных выглядела бы подписью нынешних. Затирается он наравне с буферами
	 *          работы по симметричному ключу (4.18): очистка содержимого не гасит, а
	 *          расшифровка ключом RSA держит в нём открытый текст.
	 *
	 */
	driver::wipe(result);
	/**
	 * @brief Признак успешно выполненной работы
	 *
	 * @details Признак работы выводится наружу отдельно от буфера наравне с разовой
	 *          работой по симметричному ключу (4.22): пустой буфер отказом не является,
	 *          и судить по нему об удаче нельзя.
	 *
	 */
	bool outcome = false;
	/**
	 * @brief Если буфер данных не передан, а размер его заявлен
	 *
	 * @details Отсутствующий буфер при заявленном размере отвергается с записью в лог
	 *          наравне с работой по симметричному ключу (4.27): молчаливый отказ не давал
	 *          отличить негодный довод вызова от отказа самой работы.
	 *
	 */ 
	if((buffer == nullptr) && (size > 0)){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Data buffer is not passed while its size is declared as %zu octets", __PRETTY_FUNCTION__, {size}, log::flag_t::CRITICAL, size);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Data buffer is not passed while its size is declared as %zu octets", log::flag_t::CRITICAL, size);
		#endif
		// Выходим из метода с признаком отказа
		return outcome;
	}
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Если буфер данных и размер данных переданы правильно
		if((buffer != nullptr) || (size == 0)){
			// Получаем ссылку на объект ключа RSA
			const key_rsa_t & key = (* this->_params.key);
			// Если приватный ключ сгенерирован
			if(key.rsa.ready()){
				// Если ключ является приватным
				if(key.type == key_type_t::PRIVATE){
					// Длина расшифрованного сообщения
					size_t length = 0;
					// Размер ключа RSA в октетах: модуль и длина шифротекста
					const size_t width = key.rsa.size();
					// Затираем и очищаем буфер результата
					driver::wipe(result);
					// Выделяем память под сообщение не больше модуля RSA
					result.resize(width, 0);
					// Расшифровываем сообщение дополнением OAEP по хэшу SHA-256
					if(!key.rsa.decrypt(nts::sign::scheme_t::OAEP, nts::digest::hash_t::SHA256, nts::view_t(reinterpret_cast <const uint8_t *> (buffer), size), reinterpret_cast <uint8_t *> (result.data()), length)){
						/**
						 * @brief Затираем и очищаем буфер результата
						 *
						 * @details Результат очищается: буфер под него уже отведён и заполнен нулями,
						 *          и работа, судящая об удаче по его непустоте, приняла бы нули за
						 *          готовый результат.
						 *
						 */
						driver::wipe(result);
						/**
						 * Если включён режим отладки
						 */
						#if defined(DEBUG_MODE)
							// Записываем ошибку в лог
							log::debug("Decrypt data failed", __PRETTY_FUNCTION__, {size}, log::flag_t::CRITICAL);
						/**
						 * Если режим отладки не включён
						 */
						#else
							// Записываем ошибку в лог
							log::print("Decrypt data failed", log::flag_t::CRITICAL);
						#endif
						// Выходим из метода с признаком отказа
						return outcome;
					}
					// Изменяем размер буфера под фактический размер расшифрованного сообщения
					result.resize(length);
					// Запоминаем признак успешно выполненной работы
					outcome = true;
				// Если ключ не является приватным
				} else {
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						log::debug("Unable to decrypt because the key is not private", __PRETTY_FUNCTION__, {size}, log::flag_t::CRITICAL);
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						log::print("Unable to decrypt because the key is not private", log::flag_t::CRITICAL);
					#endif
				}
			// Если приватный ключ не сгенерирован или не загружен
			} else {
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					log::debug("Private key is not generated", __PRETTY_FUNCTION__, {size}, log::flag_t::WARNING);
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог
					log::print("Private key is not generated", log::flag_t::WARNING);
				#endif
			}
		// Если буфер данных или размер данных переданы неправильно
		} else {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Invalid buffer or size for decryption", __PRETTY_FUNCTION__, {size}, log::flag_t::WARNING);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Invalid buffer or size for decryption", log::flag_t::WARNING);
			#endif
		}
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * @brief Затираем и очищаем буфер результата
		 *
		 * @details Буфер результата затирается наравне с прочими отказами (4.18, 5.11):
		 *          сбой отведения памяти мог застать работу после того, как в буфер уже
		 *          лёг открытый текст либо подпись.
		 *
		 */
		driver::wipe(result);
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {size}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
	// Выводим признак успешно выполненной работы
	return outcome;
}
/**
 * @brief Метод подписания данных приватным ключом RSA
 *
 * @param buffer буфер данных для подписи
 * @param hash   тип хэш-суммы
 * @param result буфер куда следует положить результат
 *
 */
bool awh::Crypto::signWithPrivateKey(const vector <uint8_t> & buffer, const hash_t hash, vector <uint8_t> & result) const noexcept {
	// Вызываем метод подписания данных приватным ключом RSA
	return this->signWithPrivateKey(buffer.data(), buffer.size(), hash, result);
}
/**
 * @brief Метод подписания данных приватным ключом RSA
 *
 * @param buffer буфер данных для подписи
 * @param size   размер данных для подписи
 * @param hash   тип хэш-суммы
 * @param result буфер куда следует положить результат
 *
 */
bool awh::Crypto::signWithPrivateKey(const uint8_t * buffer, const size_t size, const hash_t hash, vector <uint8_t> & result) const noexcept {
	// Если объект собран не был
	if(!this->ready())
		// Выходим из метода
		return false;
	/**
	 * @brief Затираем и очищаем буфер результата
	 *
	 * @details Буфер результата затирается и очищается на входе: отказ, случившийся до
	 *          отведения буфера, оставлял в нём итог прежней работы - подпись прежних
	 *          данных выглядела бы подписью нынешних. Затирается он наравне с буферами
	 *          работы по симметричному ключу (4.18): очистка содержимого не гасит, а
	 *          расшифровка ключом RSA держит в нём открытый текст.
	 *
	 */
	driver::wipe(result);
	/**
	 * @brief Признак успешно выполненной работы
	 *
	 * @details Признак работы выводится наружу отдельно от буфера наравне с разовой
	 *          работой по симметричному ключу (4.22): пустой буфер отказом не является,
	 *          и судить по нему об удаче нельзя.
	 *
	 */
	bool outcome = false;
	/**
	 * @brief Если буфер данных не передан, а размер его заявлен
	 *
	 * @details Отсутствующий буфер при заявленном размере отвергается с записью в лог
	 *          наравне с работой по симметричному ключу (4.27): молчаливый отказ не давал
	 *          отличить негодный довод вызова от отказа самой работы.
	 *
	 */
	if((buffer == nullptr) && (size > 0)){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Data buffer is not passed while its size is declared as %zu octets", __PRETTY_FUNCTION__, {size, static_cast <uint16_t> (hash)}, log::flag_t::CRITICAL, size);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Data buffer is not passed while its size is declared as %zu octets", log::flag_t::CRITICAL, size);
		#endif
		// Выходим из метода с признаком отказа
		return outcome;
	}
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Если буфер данных и размер данных переданы правильно
		if((buffer != nullptr) || (size == 0)){
			// Получаем ссылку на объект ключа RSA
			const key_rsa_t & key = (* this->_params.key);
			// Если приватный ключ сгенерирован
			if(key.rsa.ready()){
				// Если ключ является приватным
				if(key.type == key_type_t::PRIVATE){
					// Разрядность хэш-суммы по её виду
					const size_t dlen = nts::digest::length(static_cast <nts::digest::hash_t> (hash));
					// Если вид хэш-суммы библиотеке не знаком
					if(dlen == 0){
						/**
						 * Если включён режим отладки
						 */
						#if defined(DEBUG_MODE)
							// Записываем ошибку в лог
							log::debug("Unsupported hash type", __PRETTY_FUNCTION__, {size, static_cast <uint16_t> (hash)}, log::flag_t::CRITICAL);
						/**
						 * Если режим отладки не включён
						 */
						#else
							// Записываем ошибку в лог
							log::print("Unsupported hash type", log::flag_t::CRITICAL);
						#endif
						// Выходим из метода с признаком отказа
						return outcome;
					}
					// Буфер хэш-суммы данных
					vector <uint8_t> digest(dlen, 0);
					// Вырабатываем хэш-сумму данных единым вызовом библиотеки
					if(!nts::digest::hash(static_cast <nts::digest::hash_t> (hash), nts::view_t(reinterpret_cast <const uint8_t *> (buffer), size), digest.data(), dlen)){
						/**
						 * Если включён режим отладки
						 */
						#if defined(DEBUG_MODE)
							// Записываем ошибку в лог
							log::debug("Digest signature update failed", __PRETTY_FUNCTION__, {size, static_cast <uint16_t> (hash)}, log::flag_t::CRITICAL);
						/**
						 * Если режим отладки не включён
						 */
						#else
							// Записываем ошибку в лог
							log::print("Digest signature update failed", log::flag_t::CRITICAL);
						#endif
						// Выходим из метода с признаком отказа
						return outcome;
					}
					// Схема дополнения подписи RSA
					nts::sign::scheme_t scheme;
					// Если схема дополнения подписи вероятностная
					if(this->_params.padding == crypto_t::padding_t::PSS)
						// Устанавливаем вероятностную схему PSS
						scheme = nts::sign::scheme_t::PSS;
					// Если схема дополнения подписи PKCS#1
					else if(this->_params.padding == crypto_t::padding_t::PKCS1)
						// Устанавливаем схему PKCS#1
						scheme = nts::sign::scheme_t::PKCS1;
					// Если схема дополнения подписи не задана либо разбору не знакома
					else {
						/**
						 * Если включён режим отладки
						 */
						#if defined(DEBUG_MODE)
							// Записываем ошибку в лог
							log::debug("Signature padding scheme is not set or is unsupported", __PRETTY_FUNCTION__, {size, static_cast <uint16_t> (hash)}, log::flag_t::CRITICAL);
						/**
						 * Если режим отладки не включён
						 */
						#else
							// Записываем ошибку в лог
							log::print("Signature padding scheme is not set or is unsupported", log::flag_t::CRITICAL);
						#endif
						// Выходим из метода с признаком отказа
						return outcome;
					}
					// Затираем и очищаем буфер результата
					driver::wipe(result);
					// Выделяем память под подпись размером модуля RSA
					result.resize(key.rsa.size(), 0);
					// Вырабатываем подпись данных по хэш-сумме (соль PSS по умолчанию равна хэшу)
					if(!key.rsa.make(scheme, static_cast <nts::digest::hash_t> (hash), nts::view_t(digest.data(), dlen), reinterpret_cast <uint8_t *> (result.data()))){
						/**
						 * @brief Затираем и очищаем буфер результата
						 *
						 * @details Результат очищается: буфер под него уже отведён и заполнен нулями,
						 *          и работа, судящая об удаче по его непустоте, приняла бы нули за
						 *          готовый результат.
						 *
						 */
						driver::wipe(result);
						/**
						 * Если включён режим отладки
						 */
						#if defined(DEBUG_MODE)
							// Записываем ошибку в лог
							log::debug("Digest signature final (get signature) failed", __PRETTY_FUNCTION__, {size, static_cast <uint16_t> (hash)}, log::flag_t::CRITICAL);
						/**
						 * Если режим отладки не включён
						 */
						#else
							// Записываем ошибку в лог
							log::print("Digest signature final (get signature) failed", log::flag_t::CRITICAL);
						#endif
						// Выходим из метода с признаком отказа
						return outcome;
					}
					// Запоминаем признак успешно выполненной работы
					outcome = true;
				// Если ключ не является приватным
				} else {
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						log::debug("Unable to sign because the key is not private", __PRETTY_FUNCTION__, {size, static_cast <uint16_t> (hash)}, log::flag_t::CRITICAL);
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						log::print("Unable to sign because the key is not private", log::flag_t::CRITICAL);
					#endif
				}
			// Если приватный ключ не сгенерирован или не загружен
			} else {
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					log::debug("Private key is not generated", __PRETTY_FUNCTION__, {size, static_cast <uint16_t> (hash)}, log::flag_t::WARNING);
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог
					log::print("Private key is not generated", log::flag_t::WARNING);
				#endif
			}
		// Если буфер данных или размер данных переданы неправильно
		} else {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Invalid buffer or size for signing", __PRETTY_FUNCTION__, {size, static_cast <uint16_t> (hash)}, log::flag_t::WARNING);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Invalid buffer or size for signing", log::flag_t::WARNING);
			#endif
		}
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * @brief Затираем и очищаем буфер результата
		 *
		 * @details Буфер результата затирается наравне с прочими отказами (4.18, 5.11):
		 *          сбой отведения памяти мог застать работу после того, как в буфер уже
		 *          лёг открытый текст либо подпись.
		 *
		 */
		driver::wipe(result);
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {size, static_cast <uint16_t> (hash)}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
	// Выводим признак успешно выполненной работы
	return outcome;
}
/**
 * @brief Метод верификации данных публичным ключом RSA
 *
 * @param buffer    буфер данных для верификации
 * @param signature буфер с подписью данных
 * @param hash      тип хэш-суммы
 * @return          результат верификации
 *
 */
bool awh::Crypto::verifyWithPublicKey(const vector <uint8_t> & buffer, const vector <uint8_t> & signature, const hash_t hash) const noexcept {
	// Вызываем метод верификации данных публичным ключом RSA
	return this->verifyWithPublicKey(buffer.data(), buffer.size(), signature, hash);
}
/**
 * @brief Метод верификации данных публичным ключом RSA
 *
 * @param buffer    буфер данных для верификации
 * @param size      размер данных для верификации
 * @param signature буфер с подписью данных
 * @param hash      тип хэш-суммы
 * @return          результат верификации
 *
 */
bool awh::Crypto::verifyWithPublicKey(const uint8_t * buffer, const size_t size, const vector <uint8_t> & signature, const hash_t hash) const noexcept {
	// Если объект собран не был
	if(!this->ready())
		// Выходим из метода
		return false;
	// Переменная результата
	bool result = false;
	/**
	 * @brief Если буфер данных не передан, а размер его заявлен
	 *
	 * @details Отсутствующий буфер при заявленном размере отвергается с записью в лог
	 *          наравне с работой по симметричному ключу (4.27): молчаливый отказ не давал
	 *          отличить негодный довод вызова от отказа самой работы.
	 *
	 */
	if((buffer == nullptr) && (size > 0)){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Data buffer is not passed while its size is declared as %zu octets", __PRETTY_FUNCTION__, {size, signature.size(), static_cast <uint16_t> (hash)}, log::flag_t::CRITICAL, size);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Data buffer is not passed while its size is declared as %zu octets", log::flag_t::CRITICAL, size);
		#endif
		// Выходим из метода с признаком отказа
		return result;
	}
	/**
	 * Выполняем перехват ошибок
	 */
	try {
		// Если буфер данных и размер данных переданы правильно
		if(((buffer != nullptr) || (size == 0)) && !signature.empty()){
			// Получаем ссылку на объект ключа RSA
			const key_rsa_t & key = (* this->_params.key);
			// Если публичный ключ сгенерирован
			if(key.rsa.ready()){
				// Разрядность хэш-суммы по её виду
				const size_t dlen = nts::digest::length(static_cast <nts::digest::hash_t> (hash));
				// Если вид хэш-суммы библиотеке не знаком
				if(dlen == 0){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						log::debug("Unsupported hash type", __PRETTY_FUNCTION__, {size, signature.size(), static_cast <uint16_t> (hash)}, log::flag_t::CRITICAL);
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						log::print("Unsupported hash type", log::flag_t::CRITICAL);
					#endif
					// Выходим из метода
					return result;
				}
				// Буфер хэш-суммы данных
				vector <uint8_t> digest(dlen, 0);
				// Вырабатываем хэш-сумму данных единым вызовом библиотеки
				if(!nts::digest::hash(static_cast <nts::digest::hash_t> (hash), nts::view_t(reinterpret_cast <const uint8_t *> (buffer), size), digest.data(), dlen)){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						log::debug("Error during signature verification data update", __PRETTY_FUNCTION__, {size, signature.size(), static_cast <uint16_t> (hash)}, log::flag_t::CRITICAL);
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						log::print("Error during signature verification data update", log::flag_t::CRITICAL);
					#endif
					// Выходим из метода
					return result;
				}
				// Схема дополнения подписи RSA
				nts::sign::scheme_t scheme;
				// Если схема дополнения подписи вероятностная
				if(this->_params.padding == crypto_t::padding_t::PSS)
					// Устанавливаем вероятностную схему PSS
					scheme = nts::sign::scheme_t::PSS;
				// Если схема дополнения подписи PKCS#1
				else if(this->_params.padding == crypto_t::padding_t::PKCS1)
					// Устанавливаем схему PKCS#1
					scheme = nts::sign::scheme_t::PKCS1;
				// Если схема дополнения подписи не задана либо разбору не знакома
				else {
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						log::debug("Signature padding scheme is not set or is unsupported", __PRETTY_FUNCTION__, {size, signature.size(), static_cast <uint16_t> (hash)}, log::flag_t::CRITICAL);
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						log::print("Signature padding scheme is not set or is unsupported", log::flag_t::CRITICAL);
					#endif
					// Выходим из метода
					return result;
				}
				/**
				 * @brief Выполняем проверку подписи по хэш-сумме
				 *
				 * @details Несовпадение подписи — законный ответ работы, и записывать его в лог
				 *          незачем; сбой заведения ответом не является и оглашается выше.
				 *
				 */
				result = key.rsa.check(scheme, static_cast <nts::digest::hash_t> (hash), nts::view_t(digest.data(), dlen), nts::view_t(signature.data(), signature.size()));
			// Если публичный ключ не сгенерирован или не загружен
			} else {
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					log::debug("Public key is not generated", __PRETTY_FUNCTION__, {size, signature.size(), static_cast <uint16_t> (hash)}, log::flag_t::WARNING);
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог
					log::print("Public key is not generated", log::flag_t::WARNING);
				#endif
			}
		// Если буфер данных или размер данных переданы неправильно
		} else {
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Invalid buffer or size for verification signature", __PRETTY_FUNCTION__, {size, signature.size(), static_cast <uint16_t> (hash)}, log::flag_t::WARNING);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Invalid buffer or size for verification signature", log::flag_t::WARNING);
			#endif
		}
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {size, signature.size(), static_cast <uint16_t> (hash)}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
	// Возвращаем результат
	return result;
}
/**
 * @brief Метод проверки поточности вида подписи
 *
 * @param type вид подписи
 * @return     признак поточной работы вида подписи
 *
 */
bool awh::Crypto::streamable(const signature_t type) const noexcept {
	/**
	 * @brief Выводим признак поточной работы вида подписи
	 *
	 * @details Поточной подписи Ed25519 не имеет по своему устройству: выработка его подписи
	 *          требует двух проходов по сообщению, и поточная её разновидность - схема
	 *          отдельная (Ed25519ph по RFC 8032), дающая иную подпись. Схемы RSA, ECDSA и
	 *          ГОСТ Р 34.10 подписывают хэш-сумму, а та набирается порциями.
	 *
	 */ 
	return (
		(type == signature_t::RSA) ||
		(type == signature_t::GOST) ||
		(type == signature_t::ECDSA) ||
		(type == signature_t::GOST512)
	);
}
/**
 * @brief Метод получения вида подписи ключа из связки
 *
 * @param name имя ключа в связке
 * @return     вид подписи ключа, либо NONE если ключа под таким именем нет
 *
 */
awh::Crypto::signature_t awh::Crypto::signature(const string & name) const noexcept {
	// Если объект собран не был
	if(!this->ready())
		// Выходим из метода
		return signature_t::NONE;
	// Выполняем поиск ключа в связке
	auto i = this->_keyring->keys.find(name);
	// Если ключ в связке найден
	if(i != this->_keyring->keys.end())
		// Выводим вид подписи найденного ключа
		return i->second.type;
	// Выводим отсутствие вида подписи
	return signature_t::NONE;
}
/**
 * @brief Метод удаления ключа из связки
 *
 * @param name имя ключа в связке
 * @return     признак успешно выполненной работы
 *
 */
bool awh::Crypto::removeKey(const string & name) noexcept {
	// Если объект собран не был
	if(!this->ready())
		// Выходим из метода
		return false;
	// Выполняем поиск ключа в связке
	auto i = this->_keyring->keys.find(name);
	// Если ключа под таким именем в связке нет
	if(i == this->_keyring->keys.end())
		// Выходим из метода
		return false;
	// Выполняем удаление ключа из связки
	this->_keyring->keys.erase(i);
	// Выводим признак успешно выполненной работы
	return true;
}
/**
 * @brief Метод выработки ключа подписи
 *
 * @param name имя ключа в связке
 * @param type вид подписи
 * @param bits разрядность ключа, значима одному лишь виду RSA
 * @return     признак успешно выполненной работы
 *
 */
bool awh::Crypto::generateKey(const string & name, const signature_t type, const uint16_t bits) noexcept {
	// Если объект собран не был
	if(!this->ready())
		// Выходим из метода
		return false;
	// Признак успешно выполненной работы
	bool outcome = false;
	// Разобранный ключ подписи
	nts::keys::key_t key;
	// Модуль подписи RSA
	unique_ptr <nts::sign::rsa_t> rsa = nullptr;
	// Модуль подписи ГОСТ
	unique_ptr <nts::sign::gost_t> gost = nullptr;
	// Модуль подписи ECDSA
	unique_ptr <nts::sign::ecdsa_t> ecdsa = nullptr;
	// Кривая ключа у ECDSA и ГОСТ
	unique_ptr <nts::curve::curve_t> curve = nullptr;
	// Модуль подписи Ed25519
	unique_ptr <nts::sign::ed25519_t> ed25519 = nullptr;
	/**
	 * Выполняем отлов ошибок
	 */
	try {
		/**
		 * Определяем вид вырабатываемой подписи
		 */
		switch(static_cast <uint8_t> (type)){
			// Если вид подписи указан как RSA
			case static_cast <uint8_t> (signature_t::RSA): {
				// Разрядность вырабатываемого ключа
				const size_t width = ((bits > 0) ? static_cast <size_t> (bits) : static_cast <size_t> (AWH_CRYPTO_RSA_BITS));
				/**
				 * @brief Если разрядность вырабатываемого ключа ниже порога
				 *
				 * @details Разрядность ниже порога отвергается тем же порядком, что и у выработки
				 *          ключа RSA прежним договором (5.20): ключ короче стойкости не имеет.
				 *
				 */
				if(width < static_cast <size_t> (AWH_CRYPTO_RSA_BITS)){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						log::debug("Signature key width is below the threshold", __PRETTY_FUNCTION__, {name, static_cast <uint16_t> (type), bits}, log::flag_t::WARNING);
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						log::print("Signature key width is below the threshold", log::flag_t::WARNING);
					#endif
					// Выходим из метода
					return false;
				}
				// Заводим модуль подписи RSA
				rsa = make_unique <nts::sign::rsa_t> ();
				// Если ключ RSA не выработан
				if(!rsa->generate(width)){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						log::debug("Generate signature key failed", __PRETTY_FUNCTION__, {name, static_cast <uint16_t> (type), bits}, log::flag_t::WARNING);
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						log::print("Generate signature key failed", log::flag_t::WARNING);
					#endif
					// Выходим из метода
					return false;
				}
				// Устанавливаем вид ключа RSA
				key.kind = nts::keys::kind_t::RSA;
				// Отводим буфер модуля n
				key.n.resize(rsa->length(nts::sign::part_t::MODULUS));
				// Выписываем модуль n
				rsa->part(nts::sign::part_t::MODULUS, key.n.data(), key.n.size());
				// Отводим буфер открытого показателя e
				key.e.resize(rsa->length(nts::sign::part_t::PUBLIC));
				// Выписываем открытый показатель e
				rsa->part(nts::sign::part_t::PUBLIC, key.e.data(), key.e.size());
				// Отводим буфер секретного показателя d
				key.d.resize(rsa->length(nts::sign::part_t::SECRET));
				// Выписываем секретный показатель d
				rsa->part(nts::sign::part_t::SECRET, key.d.data(), key.d.size());
				// Отводим буфер первого сомножителя p
				key.p.resize(rsa->length(nts::sign::part_t::PRIME1));
				// Выписываем первый сомножитель p
				rsa->part(nts::sign::part_t::PRIME1, key.p.data(), key.p.size());
				// Отводим буфер второго сомножителя q
				key.q.resize(rsa->length(nts::sign::part_t::PRIME2));
				// Выписываем второй сомножитель q
				rsa->part(nts::sign::part_t::PRIME2, key.q.data(), key.q.size());
				// Отводим буфер показателя dP
				key.dP.resize(rsa->length(nts::sign::part_t::EXPONENT1));
				// Выписываем показатель dP
				rsa->part(nts::sign::part_t::EXPONENT1, key.dP.data(), key.dP.size());
				// Отводим буфер показателя dQ
				key.dQ.resize(rsa->length(nts::sign::part_t::EXPONENT2));
				// Выписываем показатель dQ
				rsa->part(nts::sign::part_t::EXPONENT2, key.dQ.data(), key.dQ.size());
				// Отводим буфер коэффициента qInv
				key.qInv.resize(rsa->length(nts::sign::part_t::COEFFICIENT));
				// Выписываем коэффициент qInv
				rsa->part(nts::sign::part_t::COEFFICIENT, key.qInv.data(), key.qInv.size());
			} break;
			// Если вид подписи указан как ECDSA
			case static_cast <uint8_t> (signature_t::ECDSA): {
				// Заводим кривую P-256
				curve = make_unique <nts::curve::curve_t> ();
				// Если кривую по опознавателю установить не удалось
				if(!nts::curve::parameters(string("1.2.840.10045.3.1.7"), *curve)){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						log::debug("Generate signature key failed", __PRETTY_FUNCTION__, {name, static_cast <uint16_t> (type), bits}, log::flag_t::WARNING);
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						log::print("Generate signature key failed", log::flag_t::WARNING);
					#endif
					// Выходим из метода
					return false;
				}
				// Заводим модуль подписи ECDSA
				ecdsa = make_unique <nts::sign::ecdsa_t> ();
				// Если кривую в модуль установить не удалось
				if(!ecdsa->start(*curve)){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						log::debug("Generate signature key failed", __PRETTY_FUNCTION__, {name, static_cast <uint16_t> (type), bits}, log::flag_t::WARNING);
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						log::print("Generate signature key failed", log::flag_t::WARNING);
					#endif
					// Выходим из метода
					return false;
				}
				// Место ключа подписи
				uint8_t secret[64];
				// Размер порядка подгруппы кривой
				const size_t size = curve->order().size();
				// Если ключ подписи не выработан
				if(!ecdsa->generate(secret, size)){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						log::debug("Generate signature key failed", __PRETTY_FUNCTION__, {name, static_cast <uint16_t> (type), bits}, log::flag_t::WARNING);
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						log::print("Generate signature key failed", log::flag_t::WARNING);
					#endif
					// Выходим из метода
					return false;
				}
				// Устанавливаем вид ключа на кривой
				key.kind = nts::keys::kind_t::EC;
				// Устанавливаем опознаватель кривой P-256
				key.oid = "1.2.840.10045.3.1.7";
				// Переносим секретный скаляр
				key.d.assign(secret, secret + size);
				// Отводим буфер первой координаты точки
				key.x.resize(size);
				// Отводим буфер второй координаты точки
				key.y.resize(size);
				// Если ключ проверки подписи не получен
				if(!ecdsa->key(key.x.data(), key.y.data(), size)){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						log::debug("Generate signature key failed", __PRETTY_FUNCTION__, {name, static_cast <uint16_t> (type), bits}, log::flag_t::WARNING);
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						log::print("Generate signature key failed", log::flag_t::WARNING);
					#endif
					// Выходим из метода
					return false;
				}
			} break;
			// Если вид подписи указан как Ed25519
			case static_cast <uint8_t> (signature_t::ED25519): {
				// Место ключа подписи
				uint8_t secret[32];
				// Заводим модуль подписи Ed25519
				ed25519 = make_unique <nts::sign::ed25519_t> ();
				// Если ключ подписи не выработан
				if(!ed25519->generate(secret, sizeof(secret))){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						log::debug("Generate signature key failed", __PRETTY_FUNCTION__, {name, static_cast <uint16_t> (type), bits}, log::flag_t::WARNING);
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						log::print("Generate signature key failed", log::flag_t::WARNING);
					#endif
					// Выходим из метода
					return false;
				}
				// Устанавливаем вид ключа Ed25519
				key.kind = nts::keys::kind_t::ED25519;
				// Переносим секретное зерно
				key.d.assign(secret, secret + sizeof(secret));
				// Отводим буфер открытого ключа
				key.key.resize(32);
				// Если открытый ключ не получен
				if(!ed25519->key(key.key.data(), key.key.size())){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						log::debug("Generate signature key failed", __PRETTY_FUNCTION__, {name, static_cast <uint16_t> (type), bits}, log::flag_t::WARNING);
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						log::print("Generate signature key failed", log::flag_t::WARNING);
					#endif
					// Выходим из метода
					return false;
				}
			} break;
			/**
			 * @brief Если вид подписи указан как ГОСТ Р 34.10-2012
			 *
			 * @details Ключ ГОСТ вырабатывается на кривой, отвечающей разрядности: у схемы на
			 *          256 разрядов это CryptoPro-A, у схемы на 512 - ТК26 A.
			 *
			 */
			case static_cast <uint8_t> (signature_t::GOST):
			case static_cast <uint8_t> (signature_t::GOST512): {
				// Признак схемы подписи на 512 разрядов
				const bool wide = (type == signature_t::GOST512);
				// Заводим кривую ГОСТ
				curve = make_unique <nts::curve::curve_t> ();
				// Если кривую по опознавателю установить не удалось
				if(!nts::curve::parameters(string(wide ? "1.2.643.7.1.2.1.2.1" : "1.2.643.2.2.35.1"), *curve)){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						log::debug("Generate signature key failed", __PRETTY_FUNCTION__, {name, static_cast <uint16_t> (type), bits}, log::flag_t::WARNING);
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						log::print("Generate signature key failed", log::flag_t::WARNING);
					#endif
					// Выходим из метода
					return false;
				}
				// Заводим модуль подписи ГОСТ
				gost = make_unique <nts::sign::gost_t> ();
				// Если кривую в модуль установить не удалось
				if(!gost->start(*curve)){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						log::debug("Generate signature key failed", __PRETTY_FUNCTION__, {name, static_cast <uint16_t> (type), bits}, log::flag_t::WARNING);
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						log::print("Generate signature key failed", log::flag_t::WARNING);
					#endif
					// Выходим из метода
					return false;
				}
				// Место ключа подписи
				uint8_t secret[64];
				// Размер порядка подгруппы кривой
				const size_t size = curve->order().size();
				// Если ключ подписи не выработан
				if(!gost->generate(secret, size)){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						log::debug("Generate signature key failed", __PRETTY_FUNCTION__, {name, static_cast <uint16_t> (type), bits}, log::flag_t::WARNING);
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						log::print("Generate signature key failed", log::flag_t::WARNING);
					#endif
					// Выходим из метода
					return false;
				}
				// Устанавливаем вид ключа ГОСТ
				key.kind = nts::keys::kind_t::GOST;
				// Устанавливаем опознаватель кривой ГОСТ
				key.oid = (wide ? "1.2.643.7.1.2.1.2.1" : "1.2.643.2.2.35.1");
				// Устанавливаем опознаватель хэш-функции схемы ГОСТ
				key.digest = (wide ? "1.2.643.7.1.1.2.3" : "1.2.643.7.1.1.2.2");
				// Устанавливаем опознаватель схемы подписи ГОСТ
				key.algorithm = (wide ? "1.2.643.7.1.1.1.2" : "1.2.643.7.1.1.1.1");
				// Отводим буфер первой координаты точки
				key.x.resize(size);
				// Отводим буфер второй координаты точки
				key.y.resize(size);
				// Переносим секретный скаляр
				key.d.assign(secret, secret + size);
				// Если ключ проверки подписи не получен
				if(!gost->key(key.x.data(), key.y.data(), size)){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						log::debug("Generate signature key failed", __PRETTY_FUNCTION__, {name, static_cast <uint16_t> (type), bits}, log::flag_t::WARNING);
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						log::print("Generate signature key failed", log::flag_t::WARNING);
					#endif
					// Выходим из метода
					return false;
				}
			} break;
			/**
			 * @brief Если вид подписи разбору не знаком либо работой не заведён
			 *
			 * @details Вид подписи, работой не заведённый, отвергается с названной причиной:
			 *          молчаливый отказ не дал бы отличить незаведённую схему от сбоя работы.
			 *
			 */
			default: {
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					log::debug("Signature kind is unsupported", __PRETTY_FUNCTION__, {name, static_cast <uint16_t> (type), bits}, log::flag_t::WARNING);
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог
					log::print("Signature kind is unsupported", log::flag_t::WARNING);
				#endif
				// Выходим из метода
				return false;
			}
		}
		// Запоминаем признак успешно выполненной работы
		outcome = true;
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		// Снимаем признак успешно выполненной работы
		outcome = false;
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {name, static_cast <uint16_t> (type), bits}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
	/**
	 * @brief Если ключ подписи выработан
	 *
	 * @details Ключ кладётся в связку одним лишь успехом работы: отказ, случившийся после
	 *          снятия прежнего ключа, оставил бы имя пустым, а вызывающая сторона считала бы
	 *          ключ прежним. Прежний ключ потому снимается здесь, а не в начале работы.
	 *
	 */
	if(outcome){
		// Выполняем снятие ключа, лежавшего под этим именем прежде
		this->removeKey(name);
		// Получаем запись ключа в связке
		keyring_t::record_t & record = this->_keyring->keys[name];
		// Переносим разобранный ключ
		record.key = key;
		// Устанавливаем вид подписи выработанного ключа
		record.type = type;
		// Переносим модуль подписи RSA
		record.rsa = ::move(rsa);
		// Переносим модуль подписи ГОСТ
		record.gost = ::move(gost);
		// Переносим кривую ключа
		record.curve = ::move(curve);
		// Переносим модуль подписи ECDSA
		record.ecdsa = ::move(ecdsa);
		// Переносим модуль подписи Ed25519
		record.ed25519 = ::move(ed25519);
	}
	// Выводим признак успешно выполненной работы
	return outcome;
}
/**
 * @brief Метод получения точной длины подписи
 *
 * @param name имя ключа в связке
 * @return     точная длина подписи в октетах, либо ноль если длина непостоянна
 *
 */
size_t awh::Crypto::length(const string & name) const noexcept {
	// Если объект собран не был
	if(!this->ready())
		// Выходим из метода
		return 0;
	// Выполняем поиск ключа в связке
	auto i = this->_keyring->keys.find(name);
	// Если ключа под таким именем в связке нет либо ключ не подготовлен
	if((i == this->_keyring->keys.end()) || !i->second.ready())
		// Выходим из метода
		return 0;
	/**
	 * Определяем вид подписи ключа
	 */
	switch(static_cast <uint8_t> (i->second.type)){
		/**
		 * @brief Если вид подписи указан как Ed25519
		 *
		 * @details Подпись Ed25519 длину имеет постоянную и от ключа не зависящую вовсе:
		 *          шестьдесят четыре октета по RFC 8032.
		 *
		 */ 
		case static_cast <uint8_t> (signature_t::ED25519):
			// Выводим постоянную длину подписи Ed25519
			return 64;
		/**
		 * @brief Если вид подписи указан как ГОСТ Р 34.10-2012
		 *
		 * @details Подпись ГОСТ Р 34.10-2012 длину имеет постоянную: два числа шириною с
		 *          порядок подгруппы, оттого длина от сообщения не зависит - в отличие от
		 *          записи DER у схемы ECDSA.
		 *
		 */ 
		case static_cast <uint8_t> (signature_t::GOST):
		case static_cast <uint8_t> (signature_t::GOST512):
			// Выводим постоянную длину подписи ГОСТ
			return i->second.gost->size();
		/**
		 * @brief Если вид подписи указан как RSA
		 *
		 * @details Подпись RSA равна разрядности ключа и от подписываемого не зависит.
		 *
		 */
		case static_cast <uint8_t> (signature_t::RSA):
			// Выводим длину подписи, равную разрядности ключа
			return i->second.rsa->size();
		/**
		 * @brief Если вид подписи указан как ECDSA
		 *
		 * @details Подпись ECDSA постоянной длины не имеет: запись DER несёт два числа
		 *          переменной длины, и старший разряд числа требует нулевого предшествования -
		 *          оттого одна и та же пара ключей даёт подписи разной длины на разных
		 *          сообщениях. Место под такую подпись резервируется по верхнему пределу.
		 *
		 */
		case static_cast <uint8_t> (signature_t::ECDSA):
			// Выводим отсутствие постоянной длины подписи
			return 0;
	}
	// Выводим отсутствие постоянной длины подписи
	return 0;
}
/**
 * @brief Метод получения верхнего предела длины подписи
 *
 * @param name имя ключа в связке
 * @return     верхний предел длины подписи в октетах
 *
 */
size_t awh::Crypto::limit(const string & name) const noexcept {
	// Если объект собран не был
	if(!this->ready())
		// Выходим из метода
		return 0;
	// Выполняем поиск ключа в связке
	auto i = this->_keyring->keys.find(name);
	// Если ключа под таким именем в связке нет либо ключ не подготовлен
	if((i == this->_keyring->keys.end()) || !i->second.ready())
		// Выходим из метода
		return 0;
	// Если вид подписи ключа договору не отвечает
	if(i->second.type == signature_t::NONE)
		// Выходим из метода
		return 0;
	/**
	 * Определяем вид подписи ключа
	 */
	switch(static_cast <uint8_t> (i->second.type)){
		/**
		 * @brief Если вид подписи указан как ГОСТ Р 34.10-2012
		 *
		 * @details Подпись ГОСТ Р 34.10-2012 длину имеет постоянную, оттого предел равен ей
		 *          самой - двум числам шириною с порядок подгруппы.
		 *
		 */
		case static_cast <uint8_t> (signature_t::GOST):
		case static_cast <uint8_t> (signature_t::GOST512):
			// Выводим постоянную длину подписи ГОСТ
			return i->second.gost->limit();
		// Если вид подписи указан как RSA
		case static_cast <uint8_t> (signature_t::RSA):
			// Выводим предел, равный разрядности ключа
			return i->second.rsa->limit();
		/**
		 * @brief Если вид подписи указан как ECDSA
		 *
		 * @details Предел ECDSA учитывает наибольшую запись DER - подпись переменной длины.
		 *
		 */ 
		case static_cast <uint8_t> (signature_t::ECDSA):
			// Выводим верхний предел длины подписи ECDSA
			return i->second.ecdsa->limit();
		// Если вид подписи указан как Ed25519
		case static_cast <uint8_t> (signature_t::ED25519):
			// Выводим постоянную длину подписи Ed25519
			return i->second.ed25519->limit();
	}
	// Выводим отсутствие верхнего предела длины подписи
	return 0;
}
/**
 * @brief Метод получения записи ключа подписи
 *
 * @param name имя ключа в связке
 * @param type тип выдаваемого ключа
 * @return     запись ключа в виде PEM, либо пустая запись при отказе
 *
 */
string awh::Crypto::getKey(const string & name, const key_type_t type) const noexcept {
	// Если объект собран не был
	if(!this->ready())
		// Выходим из метода
		return "";
	// Переменная результата
	string result = "";
	/**
	 * Выполняем отлов ошибок
	 */
	try {
		// Выполняем поиск ключа в связке
		auto i = this->_keyring->keys.find(name);
		// Если ключа под таким именем в связке нет либо ключ не подготовлен
		if((i == this->_keyring->keys.end()) || !i->second.ready())
			// Выходим из метода
			return result;
		// Если выдаче подлежит закрытый ключ, а секретной части у него нет
		if((type == key_type_t::PRIVATE) && !i->second.key.secret())
			// Выходим из метода
			return result;
		// Буфер DER записи ключа
		vector <uint8_t> der;
		// Метка записи PEM
		const char * label = nullptr;
		// Если выдаче подлежит открытый ключ
		if(type == key_type_t::PUBLIC){
			// Устанавливаем метку записи PUBLIC KEY
			label = "PUBLIC KEY";
			// Если открытый ключ в SubjectPublicKeyInfo не закодирован
			if(nts::keys::encodeSubjectPublicKeyInfo(i->second.key, der) != nts::keys::error_t::NONE){
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					log::debug("Signature key export failed", __PRETTY_FUNCTION__, {name, static_cast <uint16_t> (type)}, log::flag_t::CRITICAL);
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог
					log::print("Signature key export failed", log::flag_t::CRITICAL);
				#endif
				// Выходим из метода
				return result;
			}
		// Если выдаче подлежит закрытый ключ
		} else if(type == key_type_t::PRIVATE) {
			// Если пароль защиты закрытого ключа установлен
			if(!this->_params.passwordRSA.empty()){
				// Устанавливаем метку записи ENCRYPTED PRIVATE KEY
				label = "ENCRYPTED PRIVATE KEY";
				// Если закрытый ключ в EncryptedPrivateKeyInfo не закодирован
				if(nts::keys::encodeEncryptedPrivateKeyInfo(i->second.key, nts::view_t(reinterpret_cast <const uint8_t *> (this->_params.passwordRSA.data()), this->_params.passwordRSA.size()), der) != nts::keys::error_t::NONE){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						log::debug("Signature key export failed", __PRETTY_FUNCTION__, {name, static_cast <uint16_t> (type)}, log::flag_t::CRITICAL);
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						log::print("Signature key export failed", log::flag_t::CRITICAL);
					#endif
					// Выходим из метода
					return result;
				}
			// Если пароль защиты закрытого ключа не установлен
			} else {
				// Устанавливаем метку записи PRIVATE KEY
				label = "PRIVATE KEY";
				// Если закрытый ключ в PrivateKeyInfo не закодирован
				if(nts::keys::encodePrivateKeyInfo(i->second.key, der) != nts::keys::error_t::NONE){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						log::debug("Signature key export failed", __PRETTY_FUNCTION__, {name, static_cast <uint16_t> (type)}, log::flag_t::CRITICAL);
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						log::print("Signature key export failed", log::flag_t::CRITICAL);
					#endif
					// Выходим из метода
					return result;
				}
			}
		// Если тип выдаваемого ключа разбору не знаком
		} else
			// Выходим из метода
			return result;
		// Запись PEM ключа
		nts::pem::block_t block;
		// Устанавливаем метку записи
		block.label = label;
		// Переносим тело DER в запись
		block.data = ::move(der);
		// Если запись PEM не выписана
		if(nts::pem::encode(block, result) != nts::pem::error_t::NONE){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Signature key export failed", __PRETTY_FUNCTION__, {name, static_cast <uint16_t> (type)}, log::flag_t::CRITICAL);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Signature key export failed", log::flag_t::CRITICAL);
			#endif
		}
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		// Выполняем затирание записи ключа
		secret::erase(result);
		// Выполняем очистку записи ключа
		result.clear();
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {name, static_cast <uint16_t> (type)}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
	// Выводим полученную запись ключа
	return result;
}
/**
 * @brief Метод ввода записи ключа подписи
 *
 * @param name имя ключа в связке
 * @param key  запись ключа в виде PEM
 * @param type тип вводимого ключа
 * @return     признак успешно выполненной работы
 *
 */
bool awh::Crypto::setKey(const string & name, const string & key, const key_type_t type) noexcept {
	// Если объект собран не был
	if(!this->ready())
		// Выходим из метода
		return false;
	// Если запись ключа не передана
	if(key.empty())
		// Выходим из метода
		return false;
	// Признак успешно выполненной работы
	bool outcome = false;
	/**
	 * Выполняем отлов ошибок
	 */
	try {
		// Признак удавшегося разбора ключа
		bool imported = false;
		// Разобранный ключ подписи
		nts::keys::key_t parsed;
		// Буфер записей DER ключа
		vector <vector <uint8_t>> blocks;
		// Если вводу подлежит открытый ключ
		if(type == key_type_t::PUBLIC){
			// Если текст PEM по метке PUBLIC KEY разобран
			if((nts::pem::decode(key, "PUBLIC KEY", blocks) == nts::pem::error_t::NONE) && !blocks.empty())
				// Разбираем запись SubjectPublicKeyInfo
				imported = (nts::keys::decodeSubjectPublicKeyInfo(nts::view_t(blocks.front().data(), blocks.front().size()), parsed) == nts::keys::error_t::NONE);
		// Если вводу подлежит закрытый ключ
		} else if(type == key_type_t::PRIVATE) {
			// Если текст PEM по метке PRIVATE KEY разобран
			if((nts::pem::decode(key, "PRIVATE KEY", blocks) == nts::pem::error_t::NONE) && !blocks.empty())
				// Разбираем запись PrivateKeyInfo
				imported = (nts::keys::decodePrivateKeyInfo(nts::view_t(blocks.front().data(), blocks.front().size()), parsed) == nts::keys::error_t::NONE);
			// Если записи PRIVATE KEY нет
			else {
				// Если текст PEM по метке RSA PRIVATE KEY разобран
				if((nts::pem::decode(key, "RSA PRIVATE KEY", blocks) == nts::pem::error_t::NONE) && !blocks.empty())
					// Разбираем запись RSAPrivateKey
					imported = (nts::keys::decodeRSAPrivateKey(nts::view_t(blocks.front().data(), blocks.front().size()), parsed) == nts::keys::error_t::NONE);
				// Если записи RSA PRIVATE KEY нет
				else if((nts::pem::decode(key, "ENCRYPTED PRIVATE KEY", blocks) == nts::pem::error_t::NONE) && !blocks.empty())
					// Разбираем запись EncryptedPrivateKeyInfo по паролю
					imported = (nts::keys::decodeEncryptedPrivateKeyInfo(nts::view_t(blocks.front().data(), blocks.front().size()), nts::view_t(reinterpret_cast <const uint8_t *> (this->_params.passwordRSA.data()), this->_params.passwordRSA.size()), parsed) == nts::keys::error_t::NONE);
			}
		}
		// Если ключ не разобран
		if(!imported){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Signature key import failed", __PRETTY_FUNCTION__, {name, key, static_cast <uint16_t> (type)}, log::flag_t::CRITICAL);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Signature key import failed", log::flag_t::CRITICAL);
			#endif
			// Выходим из метода
			return outcome;
		}
		// Вид подписи разобранного ключа
		signature_t kind = signature_t::NONE;
		/**
		 * Определяем вид подписи разобранного ключа
		 */
		switch(static_cast <uint8_t> (parsed.kind)){
			// Если ключ является ключом RSA
			case static_cast <uint8_t> (nts::keys::kind_t::RSA):
				// Устанавливаем вид подписи RSA
				kind = signature_t::RSA;
			break;
			// Если ключ является ключом Ed25519
			case static_cast <uint8_t> (nts::keys::kind_t::ED25519):
				// Устанавливаем вид подписи Ed25519
				kind = signature_t::ED25519;
			break;
			// Если ключ является ключом на кривой Вейерштрасса
			case static_cast <uint8_t> (nts::keys::kind_t::EC): {
				// Если кривая ключа является кривой P-256
				if(parsed.oid.compare("1.2.840.10045.3.1.7") == 0)
					// Устанавливаем вид подписи ECDSA
					kind = signature_t::ECDSA;
			} break;
			// Если ключ является ключом ГОСТ Р 34.10-2012
			case static_cast <uint8_t> (nts::keys::kind_t::GOST):
				// Устанавливаем вид подписи по разрядности ключа
				kind = ((parsed.size() == 64) ? signature_t::GOST512 : signature_t::GOST);
			break;
		}
		/**
		 * @brief Если вид подписи разобранного ключа договору не отвечает
		 *
		 * @details Ключ, договору не отвечающий, отвергается с названной причиной: вид подписи
		 *          выводится у самого ключа, и ключ на иной кривой либо иной схемы подписывался
		 *          бы тем, чего вызывающая сторона не просила.
		 *
		 */ 
		if(kind == signature_t::NONE){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Signature key kind is unsupported", __PRETTY_FUNCTION__, {name, key, static_cast <uint16_t> (type)}, log::flag_t::WARNING);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Signature key kind is unsupported", log::flag_t::WARNING);
			#endif
			// Выходим из метода
			return outcome;
		}
		// Запись ключа подписи
		keyring_t::record_t record;
		// Устанавливаем вид подписи записи
		record.type = kind;
		// Переносим разобранный ключ
		record.key = parsed;
		/**
		 * Определяем вид ключа и заводим модуль подписи
		 */
		switch(static_cast <uint8_t> (kind)){
			// Если ключ является ключом RSA
			case static_cast <uint8_t> (signature_t::RSA): {
				// Заводим модуль подписи RSA
				record.rsa = make_unique <nts::sign::rsa_t> ();
				// Если ключ в модуль подписи RSA не установлен
				if(!parsed.load(* record.rsa)){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						log::debug("Signature key import failed", __PRETTY_FUNCTION__, {name, key, static_cast <uint16_t> (type)}, log::flag_t::CRITICAL);
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						log::print("Signature key import failed", log::flag_t::CRITICAL);
					#endif
					// Выходим из метода
					return outcome;
				}
			} break;
			// Если ключ является ключом ECDSA
			case static_cast <uint8_t> (signature_t::ECDSA): {
				/**
				 * @brief Заводим кривую и модуль подписи ECDSA
				 *
				 */
				record.ecdsa = make_unique <nts::sign::ecdsa_t> ();
				record.curve = make_unique <nts::curve::curve_t> ();
				// Если ключ в модуль подписи ECDSA не установлен
				if(!parsed.load(* record.ecdsa, * record.curve)){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						log::debug("Signature key import failed", __PRETTY_FUNCTION__, {name, key, static_cast <uint16_t> (type)}, log::flag_t::CRITICAL);
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						log::print("Signature key import failed", log::flag_t::CRITICAL);
					#endif
					// Выходим из метода
					return outcome;
				}
			} break;
			// Если ключ является ключом Ed25519
			case static_cast <uint8_t> (signature_t::ED25519): {
				// Заводим модуль подписи Ed25519
				record.ed25519 = make_unique <nts::sign::ed25519_t> ();
				// Если ключ в модуль подписи Ed25519 не установлен
				if(!parsed.load(* record.ed25519)){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						log::debug("Signature key import failed", __PRETTY_FUNCTION__, {name, key, static_cast <uint16_t> (type)}, log::flag_t::CRITICAL);
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						log::print("Signature key import failed", log::flag_t::CRITICAL);
					#endif
					// Выходим из метода
					return outcome;
				}
			} break;
			// Если ключ является ключом ГОСТ Р 34.10-2012
			case static_cast <uint8_t> (signature_t::GOST):
			case static_cast <uint8_t> (signature_t::GOST512): {
				/**
				 * @brief Заводим кривую и модуль подписи ГОСТ
				 *
				 */
				record.gost = make_unique <nts::sign::gost_t> ();
				record.curve = make_unique <nts::curve::curve_t> ();
				// Если ключ в модуль подписи ГОСТ не установлен
				if(!parsed.load(* record.gost, * record.curve)){
					/**
					 * Если включён режим отладки
					 */
					#if defined(DEBUG_MODE)
						// Записываем ошибку в лог
						log::debug("Signature key import failed", __PRETTY_FUNCTION__, {name, key, static_cast <uint16_t> (type)}, log::flag_t::CRITICAL);
					/**
					 * Если режим отладки не включён
					 */
					#else
						// Записываем ошибку в лог
						log::print("Signature key import failed", log::flag_t::CRITICAL);
					#endif
					// Выходим из метода
					return outcome;
				}
			} break;
		}
		/**
		 * @brief Если введённый ключ является ключом RSA
		 *
		 * @details Разрядность оглашается одному лишь ключу RSA: порог её взят у RSA и прочим
		 *          схемам не отвечает вовсе. Ключ Ed25519 имеет 253 разряда, а ключ на кривой
		 *          P-256 - 256, и оба заведомо ниже порога RSA, хотя стойкость их с ним сравнима.
		 *
		 */
		if(kind == signature_t::RSA)
			// Выполняем оглашение разрядности введённого ключа
			driver::strength(record.rsa->bits(), type);
		// Выполняем снятие ключа, лежавшего под этим именем прежде
		this->removeKey(name);
		// Добавляем ключ подписи в связку
		this->_keyring->keys[name] = ::move(record);
		// Устанавливаем признак успешно выполненной работы
		outcome = true;
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		// Снимаем признак успешно выполненной работы
		outcome = false;
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {name, key, static_cast <uint16_t> (type)}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
	// Выводим признак успешно выполненной работы
	return outcome;
}
/**
 * @brief Шаблон типа выдаваемого результата
 *
 * @tparam T тип выдаваемого результата
 *
 */
template <typename T>
/**
 * @brief Метод получения отпечатка открытого ключа
 *
 * @param name   имя ключа в связке
 * @param format вид записи выдаваемого отпечатка
 * @return       отпечаток открытого ключа, либо пустой результат при отказе
 *
 */
T awh::Crypto::fingerprint(const string & name, const format_t format) const noexcept {
	// Переменная результата
	T result;
	// Если объект собран не был
	if(!this->ready())
		// Выходим из метода
		return result;
	// Если вид записи отпечатка разбору не знаком
	if((format != format_t::HEX) && (format != format_t::RAW)){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Fingerprint format is unsupported", __PRETTY_FUNCTION__, {name, static_cast <uint16_t> (format)}, log::flag_t::WARNING);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Fingerprint format is unsupported", log::flag_t::WARNING);
		#endif
		// Выходим из метода
		return result;
	}
	/**
	 * Выполняем отлов ошибок
	 */
	try {
		// Выполняем поиск ключа в связке
		auto i = this->_keyring->keys.find(name);
		// Если ключа под таким именем в связке нет либо ключ не подготовлен
		if((i == this->_keyring->keys.end()) || !i->second.ready())
			// Выходим из метода
			return result;
		// Каноническая запись открытого ключа
		vector <uint8_t> record;
		// Если каноническая запись открытого ключа не выработана
		if(nts::keys::encodeSubjectPublicKeyInfo(i->second.key, record) != nts::keys::error_t::NONE){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Public key canonical form export failed", __PRETTY_FUNCTION__, {name, static_cast <uint16_t> (format)}, log::flag_t::CRITICAL);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Public key canonical form export failed", log::flag_t::CRITICAL);
			#endif
			// Выходим из метода
			return result;
		}
		// Буфер вырабатываемого отпечатка
		uint8_t digest[32];
		// Вырабатываем отпечаток открытого ключа
		if(!nts::digest::hash(nts::digest::hash_t::SHA256, nts::view_t(record.data(), record.size()), digest, sizeof(digest))){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Public key canonical form export failed", __PRETTY_FUNCTION__, {name, static_cast <uint16_t> (format)}, log::flag_t::CRITICAL);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Public key canonical form export failed", log::flag_t::CRITICAL);
			#endif
			// Выходим из метода
			return result;
		}
		// Размечаем буфер под запись отпечатка требуемого вида
		result.resize(driver::width(sizeof(digest), format));
		// Выполняем запись отпечатка в требуемом виде
		driver::emit(digest, sizeof(digest), format, result);
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		// Выполняем очистку буфера результата
		driver::wipe(result);
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {name, static_cast <uint16_t> (format)}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
	// Выводим полученный отпечаток открытого ключа
	return result;
}
/**
 * @brief Метод получения отпечатка открытого ключа
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ string awh::Crypto::fingerprint(const string &, const format_t) const noexcept;
/**
 * @brief Метод получения отпечатка открытого ключа
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ vector <char> awh::Crypto::fingerprint(const string &, const format_t) const noexcept;
/**
 * @brief Метод получения отпечатка открытого ключа
 *
 */
template __AWH_SHARED_TEMPLATE_EXPORT__ vector <uint8_t> awh::Crypto::fingerprint(const string &, const format_t) const noexcept;
/**
 * @brief Метод подписания данных ключом из связки
 *
 * @param name   имя ключа в связке
 * @param buffer буфер данных для подписи
 * @param size   размер данных для подписи
 * @param hash   тип хэш-суммы, NONE для схемы Ed25519
 * @param result буфер куда следует положить результат
 * @return       признак успешно выполненной работы
 *
 */
bool awh::Crypto::sign(const string & name, const uint8_t * buffer, const size_t size, const hash_t hash, vector <uint8_t> & result) const noexcept {
	// Если объект собран не был
	if(!this->ready())
		// Выходим из метода
		return false;
	// Затираем и очищаем буфер результата
	driver::wipe(result);
	// Признак успешно выполненной работы
	bool outcome = false;
	/**
	 * Выполняем отлов ошибок
	 */
	try {
		// Если буфер данных не передан, а размер его заявлен
		if((buffer == nullptr) && (size > 0)){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Data buffer for the signature is not passed", __PRETTY_FUNCTION__, {name, size, static_cast <uint16_t> (hash)}, log::flag_t::WARNING);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Data buffer for the signature is not passed", log::flag_t::WARNING);
			#endif
			// Выходим из метода
			return outcome;
		}
		// Выполняем поиск ключа в связке
		auto i = this->_keyring->keys.find(name);
		// Если ключа под таким именем в связке нет либо ключ не подготовлен
		if((i == this->_keyring->keys.end()) || !i->second.ready()){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Signature key is not found in the keyring", __PRETTY_FUNCTION__,  {name, size, static_cast <uint16_t> (hash)}, log::flag_t::WARNING);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Signature key is not found in the keyring", log::flag_t::WARNING);
			#endif
			// Выходим из метода
			return outcome;
		}
		// Получаем вид подписи ключа
		const signature_t type = i->second.type;
		// Если ключ подписи является ключом ГОСТ Р 34.10-2012
		if((type == signature_t::GOST) || (type == signature_t::GOST512)){
			// Если тип хэш-суммы всё же задан
			if(hash != hash_t::NONE){
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					log::debug("Hash type is inapplicable to the GOST signature", __PRETTY_FUNCTION__,  {name, size, static_cast <uint16_t> (hash)}, log::flag_t::WARNING);
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог
					log::print("Hash type is inapplicable to the GOST signature", log::flag_t::WARNING);
				#endif
				// Выходим из метода
				return outcome;
			}
			// Хэш-функция схемы ГОСТ
			const nts::digest::hash_t algorithm = ((type == signature_t::GOST512) ? nts::digest::hash_t::STREEBOG512 : nts::digest::hash_t::STREEBOG256);
			// Длина хэш-суммы
			const size_t dlen = nts::digest::length(algorithm);
			// Буфер хэш-суммы данных
			vector <uint8_t> digest(dlen, 0);
			// Вырабатываем хэш-сумму данных
			if(!nts::digest::hash(algorithm, nts::view_t(reinterpret_cast <const uint8_t *> (buffer), size), digest.data(), dlen)){
				// Затираем и очищаем буфер результата
				driver::wipe(result);
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					log::debug("Signature is not produced", __PRETTY_FUNCTION__,  {name, size, static_cast <uint16_t> (hash)}, log::flag_t::WARNING);
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог
					log::print("Signature is not produced", log::flag_t::WARNING);
				#endif
				// Выходим из метода
				return outcome;
			}
			// Развёрнутая хэш-сумма числом уравнения схемы ГОСТ
			uint8_t alpha[64];
			// Отводим место под подпись
			result.resize(i->second.gost->size(), 0);
			// Приводим хэш-сумму к числу уравнения схемы ГОСТ (раздел 6.1 ГОСТ Р 34.10-2012)
			const size_t width = driver::alphaOf(digest, alpha);
			// Вырабатываем подпись по хэш-сумме
			if(!i->second.gost->make(nts::view_t(alpha, width), result.data())){
				// Затираем и очищаем буфер результата
				driver::wipe(result);
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					log::debug("Signature is not produced", __PRETTY_FUNCTION__,  {name, size, static_cast <uint16_t> (hash)}, log::flag_t::WARNING);
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог
					log::print("Signature is not produced", log::flag_t::WARNING);
				#endif
				// Выходим из метода
				return outcome;
			}
			// Обмениваем половины подписи порядком провода схемы (раздел 5.3 RFC 7091)
			driver::swapHalves(result);
			// Запоминаем признак успешно выполненной работы
			outcome = true;
			// Выходим из метода
			return outcome;
		}
		// Признак схемы, подписывающей сообщение само
		const bool pure = (type == signature_t::ED25519);
		// Если тип хэш-суммы схеме подписи не отвечает
		if(pure ? (hash != hash_t::NONE) : (hash == hash_t::NONE)){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug(pure ? "Hash type is inapplicable to the Ed25519 signature" : "Hash type is required for the signature kind", __PRETTY_FUNCTION__,  {name, size, static_cast <uint16_t> (hash)}, log::flag_t::WARNING);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print(pure ? "Hash type is inapplicable to the Ed25519 signature" : "Hash type is required for the signature kind", log::flag_t::WARNING);
			#endif
			// Выходим из метода
			return outcome;
		}
		// Если подпись вырабатывается схемой, подписывающей сообщение само
		if(pure){
			// Отводим место под подпись
			result.resize(i->second.ed25519->limit(), 0);
			// Вырабатываем подпись сообщения одним вызовом
			if(!i->second.ed25519->make(nts::view_t(reinterpret_cast <const uint8_t *> (buffer), size), result.data())){
				// Затираем и очищаем буфер результата
				driver::wipe(result);
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					log::debug("Data signing failed", __PRETTY_FUNCTION__,  {name, size, static_cast <uint16_t> (hash)}, log::flag_t::WARNING);
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог
					log::print("Data signing failed", log::flag_t::WARNING);
				#endif
				// Выходим из метода
				return outcome;
			}
			// Запоминаем признак успешно выполненной работы
			outcome = true;
			// Выходим из метода
			return outcome;
		}
		/**
		 * @brief Если хэш-функция ГОСТ запрошена схеме подписи не ГОСТ
		 *
		 * @details Хэш-функция ГОСТ подписям не своей схемы не положена: сочетание не описано
		 *          сводами, а подмена запрошенной хэш-функции иной выдавала бы подпись
		 *          за запрошенную.
		 *
		 */
		if((hash == hash_t::STREEBOG256) || (hash == hash_t::STREEBOG512)){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Hash type is inapplicable to the signature kind", __PRETTY_FUNCTION__,  {name, size, static_cast <uint16_t> (hash)}, log::flag_t::WARNING);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Hash type is inapplicable to the signature kind", log::flag_t::WARNING);
			#endif
			// Выходим из метода
			return outcome;
		}
		// Длина хэш-суммы по её виду
		const size_t dlen = nts::digest::length(static_cast <nts::digest::hash_t> (hash));
		// Если вид хэш-суммы библиотеке не знаком
		if(dlen == 0){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Unsupported hash type", __PRETTY_FUNCTION__,  {name, size, static_cast <uint16_t> (hash)}, log::flag_t::WARNING);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Unsupported hash type", log::flag_t::WARNING);
			#endif
			// Выходим из метода
			return outcome;
		}
		// Буфер хэш-суммы данных
		vector <uint8_t> digest(dlen, 0);
		// Вырабатываем хэш-сумму данных
		if(!nts::digest::hash(static_cast <nts::digest::hash_t> (hash), nts::view_t(reinterpret_cast <const uint8_t *> (buffer), size), digest.data(), dlen)){
			// Затираем и очищаем буфер результата
			driver::wipe(result);
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Data signing failed", __PRETTY_FUNCTION__,  {name, size, static_cast <uint16_t> (hash)}, log::flag_t::WARNING);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Data signing failed", log::flag_t::WARNING);
			#endif
			// Выходим из метода
			return outcome;
		}
		// Если подпись вырабатывается ключом RSA
		if(type == signature_t::RSA){
			// Схема дополнения подписи RSA
			nts::sign::scheme_t scheme;
			// Если схема дополнения подписи вероятностная
			if(this->_params.padding == crypto_t::padding_t::PSS)
				// Устанавливаем вероятностную схему PSS
				scheme = nts::sign::scheme_t::PSS;
			// Если схема дополнения подписи PKCS#1
			else if(this->_params.padding == crypto_t::padding_t::PKCS1)
				// Устанавливаем схему PKCS#1
				scheme = nts::sign::scheme_t::PKCS1;
			// Если схема дополнения подписи не задана либо разбору не знакома
			else {
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					log::debug("Signature padding scheme is not set or is unsupported", __PRETTY_FUNCTION__,  {name, size, static_cast <uint16_t> (hash)}, log::flag_t::CRITICAL);
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог
					log::print("Signature padding scheme is not set or is unsupported", log::flag_t::CRITICAL);
				#endif
				// Выходим из метода
				return outcome;
			}
			// Отводим место под подпись
			result.resize(i->second.rsa->size(), 0);
			// Вырабатываем подпись по хэш-сумме
			if(!i->second.rsa->make(scheme, static_cast <nts::digest::hash_t> (hash), nts::view_t(digest.data(), dlen), result.data())){
				// Затираем и очищаем буфер результата
				driver::wipe(result);
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					log::debug("Data signing failed", __PRETTY_FUNCTION__,  {name, size, static_cast <uint16_t> (hash)}, log::flag_t::WARNING);
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог
					log::print("Data signing failed", log::flag_t::WARNING);
				#endif
				// Выходим из метода
				return outcome;
			}
			// Запоминаем признак успешно выполненной работы
			outcome = true;
			// Выходим из метода
			return outcome;
		}
		// Если подпись вырабатывается ключом ECDSA
		if(type == signature_t::ECDSA){
			// Буфер сырой подписи
			vector <uint8_t> raw(i->second.ecdsa->size(), 0);
			// Вырабатываем сырую подпись по хэш-сумме
			if(!i->second.ecdsa->make(static_cast <nts::digest::hash_t> (hash), nts::view_t(digest.data(), dlen), raw.data())){
				// Затираем и очищаем буфер результата
				driver::wipe(result);
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					log::debug("Data signing failed", __PRETTY_FUNCTION__,  {name, size, static_cast <uint16_t> (hash)}, log::flag_t::WARNING);
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог
					log::print("Data signing failed", log::flag_t::WARNING);
				#endif
				// Выходим из метода
				return outcome;
			}
			// Буфер записи DER подписи
			vector <uint8_t> der;
			// Если подпись в запись DER не сложена
			if(!nts::sign::encode(nts::view_t(raw.data(), raw.size()), der)){
				// Затираем и очищаем буфер результата
				driver::wipe(result);
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					log::debug("Data signing failed", __PRETTY_FUNCTION__,  {name, size, static_cast <uint16_t> (hash)}, log::flag_t::WARNING);
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог
					log::print("Data signing failed", log::flag_t::WARNING);
				#endif
				// Выходим из метода
				return outcome;
			}
			// Переносим запись DER в результат
			result = ::move(der);
			// Запоминаем признак успешно выполненной работы
			outcome = true;
			// Выходим из метода
			return outcome;
		}
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Signature kind is unsupported", __PRETTY_FUNCTION__,  {name, size, static_cast <uint16_t> (hash)}, log::flag_t::WARNING);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Signature kind is unsupported", log::flag_t::WARNING);
		#endif
		// Выходим из метода
		return outcome;
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		// Снимаем признак успешно выполненной работы
		outcome = false;
		// Затираем и очищаем буфер результата
		driver::wipe(result);
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {name, size, static_cast <uint16_t> (hash)}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
	// Выводим признак успешно выполненной работы
	return outcome;
}
/**
 * @brief Метод проверки подписи данных ключом из связки
 *
 * @param name      имя ключа в связке
 * @param buffer    буфер данных для проверки
 * @param size      размер данных для проверки
 * @param signature буфер с подписью данных
 * @param hash      тип хэш-суммы, NONE для схемы Ed25519
 * @return          результат проверки подписи
 *
 */
bool awh::Crypto::verify(const string & name, const uint8_t * buffer, const size_t size, const vector <uint8_t> & signature, const hash_t hash) const noexcept {
	// Если объект собран не был
	if(!this->ready())
		// Выходим из метода
		return false;
	// Признак успешно выполненной работы
	bool outcome = false;
	/**
	 * Выполняем отлов ошибок
	 */
	try {
		// Если буфер данных не передан, а размер его заявлен
		if((buffer == nullptr) && (size > 0)){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Data buffer for the verification is not passed", __PRETTY_FUNCTION__, {name, size, signature.size(), static_cast <uint16_t> (hash)}, log::flag_t::WARNING);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Data buffer for the verification is not passed", log::flag_t::WARNING);
			#endif
			// Выходим из метода
			return outcome;
		}
		// Если подпись данных не передана
		if(signature.empty())
			// Выходим из метода
			return outcome;
		// Выполняем поиск ключа в связке
		auto i = this->_keyring->keys.find(name);
		// Если ключа под таким именем в связке нет либо ключ не подготовлен
		if((i == this->_keyring->keys.end()) || !i->second.ready()){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Signature key is not found in the keyring", __PRETTY_FUNCTION__, {name, size, signature.size(), static_cast <uint16_t> (hash)}, log::flag_t::WARNING);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Signature key is not found in the keyring", log::flag_t::WARNING);
			#endif
			// Выходим из метода
			return outcome;
		}
		// Получаем вид подписи ключа
		const signature_t type = i->second.type;
		// Если ключ подписи является ключом ГОСТ Р 34.10-2012
		if((type == signature_t::GOST) || (type == signature_t::GOST512)){
			// Если тип хэш-суммы всё же задан
			if(hash != hash_t::NONE){
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					log::debug("Hash type is inapplicable to the GOST signature", __PRETTY_FUNCTION__, {name, size, signature.size(), static_cast <uint16_t> (hash)}, log::flag_t::WARNING);
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог
					log::print("Hash type is inapplicable to the GOST signature", log::flag_t::WARNING);
				#endif
				// Выходим из метода
				return outcome;
			}
			// Если размер подписи разрядности схемы не отвечает
			if(signature.size() != i->second.gost->size()){
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					log::debug("Signature size does not match the GOST signature kind", __PRETTY_FUNCTION__, {name, size, signature.size(), static_cast <uint16_t> (hash)}, log::flag_t::WARNING);
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог
					log::print("Signature size does not match the GOST signature kind", log::flag_t::WARNING);
				#endif
				// Выходим из метода
				return outcome;
			}
			// Хэш-функция схемы ГОСТ
			const nts::digest::hash_t algorithm = ((type == signature_t::GOST512) ? nts::digest::hash_t::STREEBOG512 : nts::digest::hash_t::STREEBOG256);
			// Длина хэш-суммы
			const size_t dlen = nts::digest::length(algorithm);
			// Буфер хэш-суммы данных
			vector <uint8_t> digest(dlen, 0);
			// Вырабатываем хэш-сумму данных
			if(!nts::digest::hash(algorithm, nts::view_t(reinterpret_cast <const uint8_t *> (buffer), size), digest.data(), dlen))
				// Выходим из метода
				return outcome;
			// Развёрнутая хэш-сумма числом уравнения схемы ГОСТ
			uint8_t alpha[64];
			// Подпись с половинами, развёрнутыми порядком байт библиотеки криптографии
			vector <uint8_t> foreign(signature);
			// Обмениваем половины подписи из порядка провода схемы (раздел 5.3 RFC 7091)
			driver::swapHalves(foreign);
			// Приводим хэш-сумму к числу уравнения схемы ГОСТ (раздел 6.1 ГОСТ Р 34.10-2012)
			const size_t width = driver::alphaOf(digest, alpha);
			// Выполняем проверку подписи по хэш-сумме
			return i->second.gost->check(nts::view_t(alpha, width), nts::view_t(foreign.data(), foreign.size()));
		}
		// Признак схемы, подписывающей сообщение само
		const bool pure = (type == signature_t::ED25519);
		// Если тип хэш-суммы схеме подписи не отвечает
		if(pure ? (hash != hash_t::NONE) : (hash == hash_t::NONE)){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug(pure ? "Hash type is inapplicable to the Ed25519 signature" : "Hash type is required for the signature kind", __PRETTY_FUNCTION__, {name, size, signature.size(), static_cast <uint16_t> (hash)}, log::flag_t::WARNING);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print(pure ? "Hash type is inapplicable to the Ed25519 signature" : "Hash type is required for the signature kind", log::flag_t::WARNING);
			#endif
			// Выходим из метода
			return outcome;
		}
		// Если подпись проверяется схемой, подписывающей сообщение само
		if(pure)
			// Выполняем проверку подписи одним вызовом
			return i->second.ed25519->check(nts::view_t(reinterpret_cast <const uint8_t *> (buffer), size), nts::view_t(signature.data(), signature.size()));
		/**
		 * @brief Если хэш-функция ГОСТ запрошена схеме подписи не ГОСТ
		 *
		 * @details Хэш-функция ГОСТ подписям не своей схемы не положена: сочетание не описано
		 *          сводами, а подмена запрошенной хэш-функции иной выдавала бы подпись
		 *          за запрошенную.
		 *
		 */
		if((hash == hash_t::STREEBOG256) || (hash == hash_t::STREEBOG512)){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Hash type is inapplicable to the signature kind", __PRETTY_FUNCTION__, {name, size, signature.size(), static_cast <uint16_t> (hash)}, log::flag_t::WARNING);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Hash type is inapplicable to the signature kind", log::flag_t::WARNING);
			#endif
			// Выходим из метода
			return outcome;
		}
		// Длина хэш-суммы по её виду
		const size_t dlen = nts::digest::length(static_cast <nts::digest::hash_t> (hash));
		// Если вид хэш-суммы библиотеке не знаком
		if(dlen == 0)
			// Выходим из метода
			return outcome;
		// Буфер хэш-суммы данных
		vector <uint8_t> digest(dlen, 0);
		// Вырабатываем хэш-сумму данных
		if(!nts::digest::hash(static_cast <nts::digest::hash_t> (hash), nts::view_t(reinterpret_cast <const uint8_t *> (buffer), size), digest.data(), dlen))
			// Выходим из метода
			return outcome;
		// Если подпись проверяется ключом RSA
		if(type == signature_t::RSA){
			// Схема дополнения подписи RSA
			nts::sign::scheme_t scheme;
			// Если схема дополнения подписи вероятностная
			if(this->_params.padding == crypto_t::padding_t::PSS)
				// Устанавливаем вероятностную схему PSS
				scheme = nts::sign::scheme_t::PSS;
			// Если схема дополнения подписи PKCS#1
			else if(this->_params.padding == crypto_t::padding_t::PKCS1)
				// Устанавливаем схему PKCS#1
				scheme = nts::sign::scheme_t::PKCS1;
			// Если схема дополнения подписи не задана либо разбору не знакома
			else {
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					log::debug("Signature padding scheme is not set or is unsupported", __PRETTY_FUNCTION__, {name, size, signature.size(), static_cast <uint16_t> (hash)}, log::flag_t::CRITICAL);
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог
					log::print("Signature padding scheme is not set or is unsupported", log::flag_t::CRITICAL);
				#endif
				// Выходим из метода
				return outcome;
			}
			// Выполняем проверку подписи по хэш-сумме
			return i->second.rsa->check(scheme, static_cast <nts::digest::hash_t> (hash), nts::view_t(digest.data(), dlen), nts::view_t(signature.data(), signature.size()));
		}
		// Если подпись проверяется ключом ECDSA
		if(type == signature_t::ECDSA){
			// Буфер сырой подписи
			vector <uint8_t> raw(i->second.ecdsa->size(), 0);
			// Если запись DER подписи в сырой вид не разобрана
			if(!nts::sign::decode(nts::view_t(signature.data(), signature.size()), raw.data(), raw.size()))
				// Выходим из метода
				return outcome;
			// Выполняем проверку подписи по хэш-сумме
			return i->second.ecdsa->check(nts::view_t(digest.data(), dlen), nts::view_t(raw.data(), raw.size()));
		}
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		// Снимаем признак успешно выполненной работы
		outcome = false;
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {name, size, signature.size(), static_cast <uint16_t> (hash)}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
	// Выводим результат проверки подписи
	return outcome;
}
/**
 * @brief Метод чтения ключа подписи из файла
 *
 * @param name     имя ключа в связке
 * @param filename адрес файла ключа
 * @param type     тип читаемого ключа
 * @return         признак успешно выполненной работы
 *
 */
bool awh::Crypto::loadKey(const string & name, const string & filename, const key_type_t type) noexcept {
	// Если объект собран не был
	if(!this->ready())
		// Выходим из метода
		return false;
	// Запись прочитанного ключа
	string key = "";
	// Признак успешно выполненной работы
	bool outcome = false;
	/**
	 * Выполняем отлов ошибок
	 */
	try {
		/**
		 * @brief Выполняем открытие файла ключа
		 *
		 * @details Файл читается целиком в память и вводится тем же разбором, каким вводится
		 *          поданная запись: разбор ключа один на оба пути, и второй его список
		 *          разошёлся бы с первым при всякой правке.
		 *
		 */
		ifstream file(filename, ios::binary);
		// Если файл ключа открыт
		if(file.is_open()){
			// Выполняем чтение записи ключа целиком
			key.assign(std::istreambuf_iterator <char> (file), std::istreambuf_iterator <char> ());
			// Выполняем закрытие файла ключа
			file.close();
			// Выполняем ввод прочитанной записи ключа
			outcome = this->setKey(name, key, type);
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			} else log::debug("Signature key file is not found", __PRETTY_FUNCTION__, {name, filename, static_cast <uint16_t> (type)}, log::flag_t::CRITICAL);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			} else log::print("Signature key file is not found", log::flag_t::CRITICAL);
		#endif
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		// Снимаем признак успешно выполненной работы
		outcome = false;
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {name, filename, static_cast <uint16_t> (type)}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
	/**
	 * @brief Выполняем затирание записи прочитанного ключа
	 *
	 * @details Запись прочитанного ключа гасится: в ней лежит закрытый ключ, а освобождение
	 *          строки содержимого её не гасит (3.9).
	 *
	 */
	secret::erase(key);
	// Выводим признак успешно выполненной работы
	return outcome;
}
/**
 * @brief Метод записи ключа подписи в файл
 *
 * @param name     имя ключа в связке
 * @param filename адрес файла ключа
 * @param type     тип записываемого ключа
 * @return         признак успешно выполненной работы
 *
 */
bool awh::Crypto::saveKey(const string & name, const string & filename, const key_type_t type) const noexcept {
	// Если объект собран не был
	if(!this->ready())
		// Выходим из метода
		return false;
	// Признак успешно выполненной работы
	bool outcome = false;
	// Получаем запись выписываемого ключа
	string key = this->getKey(name, type);
	// Если запись ключа получить не удалось
	if(key.empty())
		// Выходим из метода
		return outcome;
	/**
	 * Выполняем отлов ошибок
	 */
	try {
		/**
		 * @brief Имя отдельного файла, в который ключ выписывается
		 *
		 * @details Ключ выписывается в отдельный файл и ставится на место переименованием
		 *         (5.29a): запись прямо в конечный файл усекает прежний ключ первым же
		 *         открытием, и отказ выписки оставлял бы вызывающего вовсе без ключа.
		 *
		 */
		const string temporary(filename + ".tmp");
		/**
		 * Для операционной системы MS Windows
		 */
		#if defined(_WIN32) || defined(_WIN64)
			// Выполняем заведение файла, доступного одному лишь заводящему
			FILE * file = ((type == key_type_t::PRIVATE) ? ::__awh_open_private_file__(fmk::convert(temporary)) : ::_wfopen(fmk::convert(temporary).c_str(), L"wb"));
		/**
		 * Для операционных систем семейства POSIX
		 */
		#else
			// Дескриптор заводимого файла ключа
			const int32_t fd = ::open(temporary.c_str(), O_WRONLY | O_CREAT | O_TRUNC, ((type == key_type_t::PRIVATE) ? (S_IRUSR | S_IWUSR) : (S_IRUSR | S_IWUSR | S_IRGRP | S_IROTH)));
			// Выполняем заведение потока записи файла ключа
			FILE * file = ((fd >= 0) ? ::fdopen(fd, "wb") : nullptr);
			/**
			 * @brief Если поток записи файла ключа завести не удалось
			 *
			 * @details Дескриптор закрывается при отказе заведения потока записи: поток им
			 *          тогда не владеет, и дескриптор оставался бы висеть до конца работы.
			 *
			 */
			if((fd >= 0) && (file == nullptr))
				// Выполняем закрытие дескриптора файла ключа
				::close(fd);
			/**
			 * @brief Если файл закрытого ключа заведён
			 *
			 * @details Права ставятся ещё и заведённому файлу: маска процесса разряды прав
			 *          при заведении снимает, и файл закрытого ключа мог выйти доступным
			 *          прочим в системе (5.29).
			 *
			 */
			if((file != nullptr) && (type == key_type_t::PRIVATE))
				// Выполняем установку прав одного лишь владельца
				outcome = (::fchmod(::fileno(file), S_IRUSR | S_IWUSR) == 0);
			// Если файл открытого ключа заведён
			else outcome = (file != nullptr);
		#endif
		/**
		 * Для операционной системы MS Windows
		 */
		#if defined(_WIN32) || defined(_WIN64)
			// Устанавливаем признак заведения файла ключа
			outcome = (file != nullptr);
		#endif
		// Если файл ключа заведён
		if(outcome && (file != nullptr)){
			// Выполняем запись ключа в файл
			outcome = (::fwrite(key.data(), sizeof(char), key.size(), file) == key.size());
			/**
			 * @brief Если довести запись файла до носителя не удалось
			 *
			 * @details Запись доводится до носителя прежде переименования (5.33): переименование
			 *          ставит на место запись, но не обещает, что запись эта на носителе есть.
			 *
			 */
			if(outcome){
				/**
				 * Для операционной системы MS Windows
				 */
				#if defined(_WIN32) || defined(_WIN64)
					/**
					 * @brief Выполняем доведение записи файла до носителя
					 *
					 * @details Доведение записи до носителя у MS Windows зовётся иначе: работы
					 *          «fsync» там нет вовсе, и её место занимает «_commit».
					 *
					 */
					outcome = ((::fflush(file) == 0) && (::_commit(::_fileno(file)) == 0));
				/**
				 * Для операционных систем семейства POSIX
				 */
				#else
					// Выполняем доведение записи файла до носителя
					outcome = ((::fflush(file) == 0) && (::fsync(::fileno(file)) == 0));
				#endif
			}
			// Выполняем закрытие файла ключа
			::fclose(file);
			// Если запись ключа удалась
			if(outcome){
				/**
				 * Для операционной системы MS Windows
				 */
				#if defined(_WIN32) || defined(_WIN64)
					/**
					 * @brief Выполняем постановку записанного ключа на место
					 *
					 * @details Переименование поверх существующего файла у MS Windows отказывает,
					 *          и постановка ключа на место идёт своим средством системы: оно и
					 *          заменяет существующий файл, и доводит замену до носителя.
					 *
					 */
					outcome = (::MoveFileExW(fmk::convert(temporary).c_str(), fmk::convert(filename).c_str(), (MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) != 0);
				/**
				 * Для операционных систем семейства POSIX
				 */
				#else
					// Выполняем постановку записанного ключа на место
					outcome = (::rename(temporary.c_str(), filename.c_str()) == 0);
				#endif
			}
			/**
			 * @brief Если запись ключа не удалась
			 *
			 * @details Отдельный файл снимается на всяком отказе: он несёт закрытый ключ, и
			 *          оставленный на диске давал бы его тому, кто до каталога дотянулся.
			 *
			 */
			if(!outcome)
				// Выполняем снятие отдельного файла
				::remove(temporary.c_str());
			/**
			 * Каталог доводится до носителя одним лишь POSIX: у MS Windows постановка на
			 * место выполнена сквозной записью, и доводить там нечего
			 */
			#if !defined(_WIN32) && !defined(_WIN64)
				// Если запись ключа удалась
				else outcome = driver::settled(filename);
			#endif
		}
		// Если записать ключ не удалось
		if(!outcome){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Signature key saving failed", __PRETTY_FUNCTION__, {name, filename, static_cast <uint16_t> (type)}, log::flag_t::CRITICAL);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Signature key saving failed", log::flag_t::CRITICAL);
			#endif
		}
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		// Снимаем признак успешно выполненной работы
		outcome = false;
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {name, filename, static_cast <uint16_t> (type)}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
	/**
	 * @brief Выполняем затирание записи выписанного ключа
	 *
	 * @details Запись выписанного ключа гасится: в ней лежит закрытый ключ.
	 *
	 */ 
	secret::erase(key);
	// Выводим признак успешно выполненной работы
	return outcome;
}
/**
 * @brief Метод заведения потока подписи
 *
 * @param name имя ключа в связке
 * @param hash тип хэш-суммы
 * @return     признак успешно выполненной работы
 *
 */
bool awh::Crypto::signInitialize(const string & name, const hash_t hash) noexcept {
	// Если объект собран не был
	if(!this->ready())
		// Выходим из метода
		return false;
	// Если поток, заведённый прежде, ещё не завершён
	if(this->_keyring->live()){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Unfinished stream is discarded by the new initialization", __PRETTY_FUNCTION__, {name, static_cast <uint16_t> (hash)}, log::flag_t::WARNING);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Unfinished stream is discarded by the new initialization", log::flag_t::WARNING);
		#endif
	}
	// Признак успешно выполненной работы
	bool outcome = false;
	// Выполняем сброс потока, заведённого прежде
	this->_keyring->reset();
	/**
	 * Выполняем отлов ошибок
	 */
	try {
		// Выполняем поиск ключа в связке
		auto i = this->_keyring->keys.find(name);
		// Если ключа под таким именем в связке нет либо ключ не подготовлен
		if((i == this->_keyring->keys.end()) || !i->second.ready()){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Signature key is not found in the keyring", __PRETTY_FUNCTION__, {name, static_cast <uint16_t> (hash)}, log::flag_t::WARNING);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Signature key is not found in the keyring", log::flag_t::WARNING);
			#endif
			// Выходим из метода
			return outcome;
		}
		// Если вид подписи ключа поточным не бывает
		if(!this->streamable(i->second.type)){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Signature kind has no streaming mode", __PRETTY_FUNCTION__, {name, static_cast <uint16_t> (hash)}, log::flag_t::WARNING);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Signature kind has no streaming mode", log::flag_t::WARNING);
			#endif
			// Выходим из метода
			return outcome;
		}
		// Если поток заводится под схему ГОСТ Р 34.10-2012
		if((i->second.type == signature_t::GOST) || (i->second.type == signature_t::GOST512)){
			// Если тип хэш-суммы всё же задан
			if(hash != hash_t::NONE){
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					log::debug("Hash type is inapplicable to the GOST signature", __PRETTY_FUNCTION__, {name, static_cast <uint16_t> (hash)}, log::flag_t::WARNING);
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог
					log::print("Hash type is inapplicable to the GOST signature", log::flag_t::WARNING);
				#endif
				// Выходим из метода
				return outcome;
			}
			// Устанавливаем хэш-функцию схемы ГОСТ
			this->_keyring->stream.reset(((i->second.type == signature_t::GOST512) ? nts::digest::hash_t::STREEBOG512 : nts::digest::hash_t::STREEBOG256));
			// Запоминаем имя ключа потока подписи
			this->_keyring->name = name;
			// Устанавливаем признак потока проверки подписи
			this->_keyring->checking = false;
			// Выводим признак успешно выполненной работы
			return true;
		}
		/**
		 * @brief Если хэш-функция ГОСТ запрошена схеме подписи не ГОСТ
		 *
		 * @details Хэш-функция ГОСТ подписям не своей схемы не положена: сочетание не описано
		 *          сводами, а подмена запрошенной хэш-функции иной выдавала бы подпись
		 *          за запрошенную.
		 *
		 */
		if((hash == hash_t::STREEBOG256) || (hash == hash_t::STREEBOG512)){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Hash type is inapplicable to the signature kind", __PRETTY_FUNCTION__, {name, static_cast <uint16_t> (hash)}, log::flag_t::WARNING);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Hash type is inapplicable to the signature kind", log::flag_t::WARNING);
			#endif
			// Выходим из метода
			return outcome;
		}
		// Если тип хэш-суммы не задан либо библиотеке не знаком
		if((hash == hash_t::NONE) || (nts::digest::length(static_cast <nts::digest::hash_t> (hash)) == 0)){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Hash type is required for the signature kind", __PRETTY_FUNCTION__, {name, static_cast <uint16_t> (hash)}, log::flag_t::WARNING);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Hash type is required for the signature kind", log::flag_t::WARNING);
			#endif
			// Выходим из метода
			return outcome;
		}
		// Устанавливаем хэш-функцию потока подписи
		this->_keyring->stream.reset(static_cast <nts::digest::hash_t> (hash));
		// Запоминаем имя ключа потока подписи
		this->_keyring->name = name;
		// Устанавливаем признак потока проверки подписи
		this->_keyring->checking = false;
		// Запоминаем признак успешно выполненной работы
		outcome = true;
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		// Снимаем признак успешно выполненной работы
		outcome = false;
		// Выполняем сброс потока подписи
		this->_keyring->reset();
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {name, static_cast <uint16_t> (hash)}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
	// Выводим признак успешно выполненной работы
	return outcome;
}
/**
 * @brief Метод подачи порции данных в поток подписи
 *
 * @param buffer буфер порции данных
 * @param size   размер порции данных
 * @return       признак успешно выполненной работы
 *
 */
bool awh::Crypto::signUpdate(const uint8_t * buffer, const size_t size) noexcept {
	// Если объект собран не был
	if(!this->ready())
		// Выходим из метода
		return false;
	// Если поток подписи не заведён либо заведён проверкой
	if(!this->_keyring->live() || this->_keyring->checking){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug(this->_keyring->checking ? "Stream is initialized for the verification, not for the signing" : "Signature stream is not initialized", __PRETTY_FUNCTION__, {size}, log::flag_t::WARNING);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print(this->_keyring->checking ? "Stream is initialized for the verification, not for the signing" : "Signature stream is not initialized", log::flag_t::WARNING);
		#endif
		// Выходим из метода
		return false;
	}
	// Если буфер данных не передан, а размер его заявлен
	if((buffer == nullptr) && (size > 0))
		// Выходим из метода
		return false;
	// Если порция данных пуста
	if(size == 0)
		// Выводим признак успешно выполненной работы
		return true;
	// Выполняем подачу порции данных в поток подписи
	this->_keyring->stream.update(nts::view_t(reinterpret_cast <const uint8_t *> (buffer), size));
	// Выводим признак успешно выполненной работы
	return true;
}
/**
 * @brief Метод завершения потока подписи
 *
 * @param result буфер куда следует положить результат
 * @return       признак успешно выполненной работы
 *
 */
bool awh::Crypto::signFinalize(vector <uint8_t> & result) noexcept {
	// Если объект собран не был
	if(!this->ready())
		// Выходим из метода
		return false;
	// Затираем и очищаем буфер результата
	driver::wipe(result);
	// Если поток подписи не заведён либо заведён проверкой
	if(!this->_keyring->live() || this->_keyring->checking){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug(this->_keyring->checking ? "Stream is initialized for the verification, not for the signing" : "Signature stream is not initialized", __PRETTY_FUNCTION__, {result.size()}, log::flag_t::WARNING);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print(this->_keyring->checking ? "Stream is initialized for the verification, not for the signing" : "Signature stream is not initialized", log::flag_t::WARNING);
		#endif
		// Выходим из метода
		return false;
	}
	// Признак успешно выполненной работы
	bool outcome = false;
	/**
	 * Выполняем отлов ошибок
	 */
	try {
		// Выполняем поиск ключа потока в связке
		auto i = this->_keyring->keys.find(this->_keyring->name);
		// Если ключ потока из связки исчез
		if(i == this->_keyring->keys.end()){
			// Выполняем сброс потока подписи
			this->_keyring->reset();
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Signature key is not found in the keyring", __PRETTY_FUNCTION__, {result.size()}, log::flag_t::WARNING);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Signature key is not found in the keyring", log::flag_t::WARNING);
			#endif
			// Выходим из метода
			return outcome;
		}
		// Вид подписи ключа
		const signature_t type = i->second.type;
		// Алгоритм хэширования потока
		const nts::digest::hash_t algorithm = this->_keyring->stream.type();
		// Длина хэш-суммы
		const size_t dlen = nts::digest::length(algorithm);
		// Буфер хэш-суммы подписываемых данных
		vector <uint8_t> digest(dlen, 0);
		// Если завершение счёта хэш-суммы не удалось
		if(!this->_keyring->stream.finish(digest.data(), dlen)){
			// Затираем и очищаем буфер результата
			driver::wipe(result);
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Signature stream finalization failed", __PRETTY_FUNCTION__, {result.size()}, log::flag_t::CRITICAL);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Signature stream finalization failed", log::flag_t::CRITICAL);
			#endif
			// Выходим из метода
			return outcome;
		}
		// Если подпись вырабатывается ключом ГОСТ Р 34.10-2012
		if((type == signature_t::GOST) || (type == signature_t::GOST512)){
			// Отводим место под подпись
			result.resize(i->second.gost->size(), 0);
			// Развёрнутая хэш-сумма числом уравнения схемы ГОСТ
			uint8_t alpha[64];
			// Приводим хэш-сумму к числу уравнения схемы ГОСТ (раздел 6.1 ГОСТ Р 34.10-2012)
			const size_t width = driver::alphaOf(digest, alpha);
			// Вырабатываем подпись по хэш-сумме
			if(!i->second.gost->make(nts::view_t(alpha, width), result.data()))
				// Затираем и очищаем буфер результата
				driver::wipe(result);
			// Иначе подпись выработана: половины её обмениваются порядком провода схемы (раздел 5.3 RFC 7091)
			else {
				// Обмениваем половины подписи порядком провода схемы
				driver::swapHalves(result);
				// Запоминаем признак успешно выполненной работы
				outcome = true;
			}
		// Если подпись вырабатывается ключом RSA
		} else if(type == signature_t::RSA) {
			// Схема дополнения подписи RSA
			nts::sign::scheme_t scheme;
			// Если схема дополнения подписи вероятностная
			if(this->_params.padding == crypto_t::padding_t::PSS)
				// Устанавливаем вероятностную схему PSS
				scheme = nts::sign::scheme_t::PSS;
			// Если схема дополнения подписи PKCS#1
			else if(this->_params.padding == crypto_t::padding_t::PKCS1)
				// Устанавливаем схему PKCS#1
				scheme = nts::sign::scheme_t::PKCS1;
			// Если схема дополнения подписи не задана либо разбору не знакома
			else {
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					log::debug("Signature padding scheme is not set or is unsupported", __PRETTY_FUNCTION__, {result.size()}, log::flag_t::CRITICAL);
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог
					log::print("Signature padding scheme is not set or is unsupported", log::flag_t::CRITICAL);
				#endif
				// Выходим из метода
				return outcome;
			}
			// Отводим место под подпись
			result.resize(i->second.rsa->size(), 0);
			// Вырабатываем подпись по хэш-сумме
			if(!i->second.rsa->make(scheme, algorithm, nts::view_t(digest.data(), dlen), result.data()))
				// Затираем и очищаем буфер результата
				driver::wipe(result);
			// Запоминаем признак успешно выполненной работы
			else outcome = true;
		// Если подпись вырабатывается ключом ECDSA
		} else if(type == signature_t::ECDSA) {
			// Буфер сырой подписи
			vector <uint8_t> raw(i->second.ecdsa->size(), 0);
			// Вырабатываем сырую подпись по хэш-сумме
			if(!i->second.ecdsa->make(algorithm, nts::view_t(digest.data(), dlen), raw.data()))
				// Затираем и очищаем буфер результата
				driver::wipe(result);
			// Если подпись в запись DER не сложена
			else {
				// Буфер записи DER подписи
				vector <uint8_t> der;
				// Если подпись в запись DER не сложена
				if(!nts::sign::encode(nts::view_t(raw.data(), raw.size()), der))
					// Затираем и очищаем буфер результата
					driver::wipe(result);
				// Запоминаем признак успешно выполненной работы
				else {
					// Переносим запись DER в результат
					result = ::move(der);
					// Запоминаем признак успешно выполненной работы
					outcome = true;
				}
			}
		}
		// Если подпись потока выработать не удалось
		if(!outcome){
			// Затираем и очищаем буфер результата
			driver::wipe(result);
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Signature stream finalization failed", __PRETTY_FUNCTION__, {result.size()}, log::flag_t::CRITICAL);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Signature stream finalization failed", log::flag_t::CRITICAL);
			#endif
		}
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		// Снимаем признак успешно выполненной работы
		outcome = false;
		// Затираем и очищаем буфер результата
		driver::wipe(result);
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {result.size()}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
	// Выполняем сброс потока подписи
	this->_keyring->reset();
	// Выводим признак успешно выполненной работы
	return outcome;
}
/**
 * @brief Метод заведения потока проверки подписи
 *
 * @param name имя ключа в связке
 * @param hash тип хэш-суммы, NONE для схем Ed25519 и ГОСТ Р 34.10-2012
 * @return     признак успешно выполненной работы
 *
 */
bool awh::Crypto::verifyInitialize(const string & name, const hash_t hash) noexcept {
	// Если объект собран не был
	if(!this->ready())
		// Выходим из метода
		return false;
	// Если поток, заведённый прежде, ещё не завершён
	if(this->_keyring->live()){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("Unfinished stream is discarded by the new initialization", __PRETTY_FUNCTION__, {name, static_cast <uint16_t> (hash)}, log::flag_t::WARNING);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("Unfinished stream is discarded by the new initialization", log::flag_t::WARNING);
		#endif
	}
	// Признак успешно выполненной работы
	bool outcome = false;
	// Выполняем сброс потока, заведённого прежде
	this->_keyring->reset();
	/**
	 * Выполняем отлов ошибок
	 */
	try {
		// Выполняем поиск ключа в связке
		auto i = this->_keyring->keys.find(name);
		// Если ключа под таким именем в связке нет либо ключ не подготовлен
		if((i == this->_keyring->keys.end()) || !i->second.ready()){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Signature key is not found in the keyring", __PRETTY_FUNCTION__, {name, static_cast <uint16_t> (hash)}, log::flag_t::WARNING);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Signature key is not found in the keyring", log::flag_t::WARNING);
			#endif
			// Выходим из метода
			return outcome;
		}
		// Если вид подписи ключа поточным не бывает
		if(!this->streamable(i->second.type)){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Signature kind has no streaming mode", __PRETTY_FUNCTION__, {name, static_cast <uint16_t> (hash)}, log::flag_t::WARNING);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Signature kind has no streaming mode", log::flag_t::WARNING);
			#endif
			// Выходим из метода
			return outcome;
		}
		// Если поток заводится под схему ГОСТ Р 34.10-2012
		if((i->second.type == signature_t::GOST) || (i->second.type == signature_t::GOST512)){
			// Если тип хэш-суммы всё же задан
			if(hash != hash_t::NONE){
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					log::debug("Hash type is inapplicable to the GOST signature", __PRETTY_FUNCTION__, {name, static_cast <uint16_t> (hash)}, log::flag_t::WARNING);
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог
					log::print("Hash type is inapplicable to the GOST signature", log::flag_t::WARNING);
				#endif
				// Выходим из метода
				return outcome;
			}
			// Устанавливаем хэш-функцию схемы ГОСТ
			this->_keyring->stream.reset(((i->second.type == signature_t::GOST512) ? nts::digest::hash_t::STREEBOG512 : nts::digest::hash_t::STREEBOG256));
			// Запоминаем имя ключа потока проверки подписи
			this->_keyring->name = name;
			// Устанавливаем признак потока проверки подписи
			this->_keyring->checking = true;
			// Выводим признак успешно выполненной работы
			return true;
		}
		/**
		 * @brief Если хэш-функция ГОСТ запрошена схеме подписи не ГОСТ
		 *
		 * @details Хэш-функция ГОСТ подписям не своей схемы не положена: сочетание не описано
		 *          сводами, а подмена запрошенной хэш-функции иной выдавала бы подпись
		 *          за запрошенную.
		 *
		 */
		if((hash == hash_t::STREEBOG256) || (hash == hash_t::STREEBOG512)){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Hash type is inapplicable to the signature kind", __PRETTY_FUNCTION__, {name, static_cast <uint16_t> (hash)}, log::flag_t::WARNING);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Hash type is inapplicable to the signature kind", log::flag_t::WARNING);
			#endif
			// Выходим из метода
			return outcome;
		}
		// Если тип хэш-суммы не задан либо библиотеке не знаком
		if((hash == hash_t::NONE) || (nts::digest::length(static_cast <nts::digest::hash_t> (hash)) == 0)){
			/**
			 * Если включён режим отладки
			 */
			#if defined(DEBUG_MODE)
				// Записываем ошибку в лог
				log::debug("Hash type is required for the signature kind", __PRETTY_FUNCTION__, {name, static_cast <uint16_t> (hash)}, log::flag_t::WARNING);
			/**
			 * Если режим отладки не включён
			 */
			#else
				// Записываем ошибку в лог
				log::print("Hash type is required for the signature kind", log::flag_t::WARNING);
			#endif
			// Выходим из метода
			return outcome;
		}
		// Устанавливаем хэш-функцию потока проверки подписи
		this->_keyring->stream.reset(static_cast <nts::digest::hash_t> (hash));
		// Запоминаем имя ключа потока проверки подписи
		this->_keyring->name = name;
		// Устанавливаем признак потока проверки подписи
		this->_keyring->checking = true;
		// Запоминаем признак успешно выполненной работы
		outcome = true;
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		// Снимаем признак успешно выполненной работы
		outcome = false;
		// Выполняем сброс потока проверки подписи
		this->_keyring->reset();
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {name, static_cast <uint16_t> (hash)}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
	// Выводим признак успешно выполненной работы
	return outcome;
}
/**
 * @brief Метод подачи порции данных в поток проверки подписи
 *
 * @param buffer буфер порции данных
 * @param size   размер порции данных
 * @return       признак успешно выполненной работы
 *
 */
bool awh::Crypto::verifyUpdate(const uint8_t * buffer, const size_t size) noexcept {
	// Если объект собран не был
	if(!this->ready())
		// Выходим из метода
		return false;
	// Если поток проверки не заведён либо заведён выработкой подписи
	if(!this->_keyring->live() || !this->_keyring->checking){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug(this->_keyring->live() ? "Stream is initialized for the signing, not for the verification" : "Verification stream is not initialized", __PRETTY_FUNCTION__, {size}, log::flag_t::WARNING);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print(this->_keyring->live() ? "Stream is initialized for the signing, not for the verification" : "Verification stream is not initialized", log::flag_t::WARNING);
		#endif
		// Выходим из метода
		return false;
	}
	// Если буфер данных не передан, а размер его заявлен
	if((buffer == nullptr) && (size > 0))
		// Выходим из метода
		return false;
	// Если порция данных пуста
	if(size == 0)
		// Выводим признак успешно выполненной работы
		return true;
	// Выполняем подачу порции данных в поток проверки подписи
	this->_keyring->stream.update(nts::view_t(reinterpret_cast <const uint8_t *> (buffer), size));
	// Выводим признак успешно выполненной работы
	return true;
}
/**
 * @brief Метод завершения потока проверки подписи
 *
 * @param signature буфер с подписью данных
 * @return          результат проверки подписи
 *
 */
bool awh::Crypto::verifyFinalize(const vector <uint8_t> & signature) noexcept {
	// Если объект собран не был
	if(!this->ready())
		// Выходим из метода
		return false;
	// Если поток проверки не заведён либо заведён выработкой подписи
	if(!this->_keyring->live() || !this->_keyring->checking){
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug(this->_keyring->live() ? "Stream is initialized for the signing, not for the verification" : "Verification stream is not initialized", __PRETTY_FUNCTION__, {signature.size()}, log::flag_t::WARNING);
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print(this->_keyring->live() ? "Stream is initialized for the signing, not for the verification" : "Verification stream is not initialized", log::flag_t::WARNING);
		#endif
		// Выходим из метода
		return false;
	}
	// Признак успешно выполненной работы
	bool outcome = false;
	/**
	 * Выполняем отлов ошибок
	 */
	try {
		// Если подпись данных не передана
		if(signature.empty()){
			// Выполняем сброс потока проверки подписи
			this->_keyring->reset();
			// Выходим из метода
			return outcome;
		}
		// Выполняем поиск ключа потока в связке
		auto i = this->_keyring->keys.find(this->_keyring->name);
		// Если ключ потока из связки исчез
		if(i == this->_keyring->keys.end()){
			// Выполняем сброс потока проверки подписи
			this->_keyring->reset();
			// Выходим из метода
			return outcome;
		}
		// Вид подписи ключа
		const signature_t type = i->second.type;
		// Алгоритм хэширования потока
		const nts::digest::hash_t algorithm = this->_keyring->stream.type();
		// Длина хэш-суммы
		const size_t dlen = nts::digest::length(algorithm);
		// Буфер хэш-суммы проверяемых данных
		vector <uint8_t> digest(dlen, 0);
		// Если завершение счёта хэш-суммы не удалось
		if(!this->_keyring->stream.finish(digest.data(), dlen)){
			// Выполняем сброс потока проверки подписи
			this->_keyring->reset();
			// Выходим из метода
			return outcome;
		}
		// Если подпись проверяется ключом ГОСТ Р 34.10-2012
		if((type == signature_t::GOST) || (type == signature_t::GOST512)){
			// Если размер подписи разрядности схемы не отвечает
			if(signature.size() == i->second.gost->size()){
				// Подпись с половинами, развёрнутыми порядком байт библиотеки криптографии
				vector <uint8_t> foreign(signature);
				// Обмениваем половины подписи из порядка провода схемы (раздел 5.3 RFC 7091)
				driver::swapHalves(foreign);
				// Развёрнутая хэш-сумма числом уравнения схемы ГОСТ
				uint8_t alpha[64];
				// Приводим хэш-сумму к числу уравнения схемы ГОСТ (раздел 6.1 ГОСТ Р 34.10-2012)
				const size_t width = driver::alphaOf(digest, alpha);
				// Выполняем проверку подписи по хэш-сумме
				outcome = i->second.gost->check(nts::view_t(alpha, width), nts::view_t(foreign.data(), foreign.size()));
			}
		// Если подпись проверяется ключом RSA
		} else if(type == signature_t::RSA) {
			// Схема дополнения подписи RSA
			nts::sign::scheme_t scheme;
			// Если схема дополнения подписи вероятностная
			if(this->_params.padding == crypto_t::padding_t::PSS)
				// Устанавливаем вероятностную схему PSS
				scheme = nts::sign::scheme_t::PSS;
			// Если схема дополнения подписи PKCS#1
			else if(this->_params.padding == crypto_t::padding_t::PKCS1)
				// Устанавливаем схему PKCS#1
				scheme = nts::sign::scheme_t::PKCS1;
			// Если схема дополнения подписи не задана либо разбору не знакома
			else {
				/**
				 * Если включён режим отладки
				 */
				#if defined(DEBUG_MODE)
					// Записываем ошибку в лог
					log::debug("Signature padding scheme is not set or is unsupported", __PRETTY_FUNCTION__, {signature.size()}, log::flag_t::CRITICAL);
				/**
				 * Если режим отладки не включён
				 */
				#else
					// Записываем ошибку в лог
					log::print("Signature padding scheme is not set or is unsupported", log::flag_t::CRITICAL);
				#endif
				// Выходим из метода
				return outcome;
			}
			// Выполняем проверку подписи по хэш-сумме
			outcome = i->second.rsa->check(scheme, algorithm, nts::view_t(digest.data(), dlen), nts::view_t(signature.data(), signature.size()));
		// Если подпись проверяется ключом ECDSA
		} else if(type == signature_t::ECDSA) {
			// Буфер сырой подписи
			vector <uint8_t> raw(i->second.ecdsa->size(), 0);
			// Если запись DER подписи в сырой вид разобрана
			if(nts::sign::decode(nts::view_t(signature.data(), signature.size()), raw.data(), raw.size()))
				// Выполняем проверку подписи по хэш-сумме
				outcome = i->second.ecdsa->check(nts::view_t(digest.data(), dlen), nts::view_t(raw.data(), raw.size()));
		}
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		// Снимаем признак успешно выполненной работы
		outcome = false;
		/**
		 * Если включён режим отладки
		 */
		#if defined(DEBUG_MODE)
			// Записываем ошибку в лог
			log::debug("%s", __PRETTY_FUNCTION__, {signature.size()}, log::flag_t::CRITICAL, error.what());
		/**
		 * Если режим отладки не включён
		 */
		#else
			// Записываем ошибку в лог
			log::print("%s", log::flag_t::CRITICAL, error.what());
		#endif
	}
	// Выполняем сброс потока проверки подписи
	this->_keyring->reset();
	// Выводим результат проверки подписи
	return outcome;
}
/**
 * @brief Конструктор класса "Crypto"
 *
 */
awh::Crypto::Crypto() noexcept : _keyring(nullptr) {
	/**
	 * Выполняем отлов ошибок
	 */
	try {
		// Выделяем память под стейт шифрования
		this->_params.state = new state_t();
		// Выделяем память под ключевые данные
		this->_params.key = new key_rsa_t();
		// Выделяем память под связку ключей подписи
		this->_keyring = new keyring_t();
	/**
	 * Если возникает ошибка
	 */
	} catch(const exception & error) {
		/**
		 * @brief Если стейт шифрования отведён
		 *
		 * @details Отведённое до сбоя освобождается: второе отведение, отказав, уносило
		 *          работу мимо деструктора - объект собран не был, а первое отведение
		 *          оставалось висеть.
		 *
		 */
		if(this->_params.state != nullptr){
			// Освобождаем память контекста стейта AES-шифрования
			delete this->_params.state;
			// Снимаем указатель освобождённого стейта
			this->_params.state = nullptr;
		}
		// Если ключевые данные отведены
		if(this->_params.key != nullptr){
			// Освобождаем память контекста ключа RSA
			delete this->_params.key;
			// Снимаем указатель освобождённых ключевых данных
			this->_params.key = nullptr;
		}
		// Если связка ключей подписи отведена
		if(this->_keyring != nullptr){
			// Освобождаем память связки ключей подписи
			delete this->_keyring;
			// Снимаем указатель освобождённой связки ключей
			this->_keyring = nullptr;
		}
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
	}
}
/**
 * @brief Деструктор класса "Crypto"
 *
 */
awh::Crypto::~Crypto() noexcept {
	/**
	 * @brief Выполняем затирание соли вывода ключа
	 *
	 * @details Соль затирается наравне с паролями: сама по себе она тайной не является,
	 *          но вместе с паролем она составляет всё, из чего выводится ключ.
	 *
	 */
	secret::erase(this->_params.salt);
	/**
	 * @brief Выполняем затирание пароля шифрования
	 *
	 * @details Затирание идёт по ёмкости строки, а не по её длине: короткое значение,
	 *          записанное поверх длинного, длину укорачивает, а хвост прежнего оставляет
	 *          лежать за ней. Ёмкость же строке принадлежит целиком - тем же порядком
	 *          гасится и собранное значение в установках (3.9).
	 *
	 */ 
	secret::erase(this->_params.password);
	// Выполняем затирание пароля защиты приватного ключа RSA
	secret::erase(this->_params.passwordRSA);
	/**
	 * @brief Освобождаем память связки ключей подписи
	 *
	 * @details Связка ключей подписи освобождает свои ключи собственным деструктором,
	 *          поэтому делать это здесь не требуется.
	 *
	 */
	delete this->_keyring;
	/**
	 * @brief Освобождаем память контекста ключа RSA
	 *
	 * @details Ключевые данные освобождают свой ключ RSA собственным деструктором, поэтому
	 *          делать это здесь не требуется. Проверка указателя не нужна: сбой отведения
	 *          памяти в конструкторе оставляет его пустым, а разрушение пустого указателя
	 *          законно и ничего не делает.
	 *
	 */
	delete this->_params.key;
	/**
	 * @brief Освобождаем память контекста стейта AES-шифрования
	 *
	 * @details Стейт AES-шифрования освобождает свой контекст и затирает ключ
	 *          собственным деструктором, поэтому делать это здесь не требуется.
	 *
	 */
	delete this->_params.state;
}

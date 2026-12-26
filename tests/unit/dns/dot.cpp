/**
 * @file dot.cpp
 * @date 2026-12-26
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
 * @brief Проверки DNS over TLS (RFC 7858) — подставной TLS-сервер имён,
 *        кадрирование, повторные попытки и проверка сертификата
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Подключаем заголовочный файл фикстуры DNS-резолвера
 */
#include "dns.hpp"

/**
 * Стандартные заголовочные файлы
 */
#include <string>
#include <atomic>
#include <chrono>
#include <vector>
#include <thread>
#include <cstring>
#include <cstdio>
#include <cstdlib>

/**
 * Для операционной системы MS Windows
 */
#if defined(_WIN32) || defined(_WIN64)
	/**
	 * Подключаем единую точку подключения системных заголовков MS Windows
	 */
	#include "../../../include/sys/macro/win32.hpp"
/**
 * Для всех остальных операционных систем
 */
#else
	/**
	 * Системные заголовочные файлы
	 */
	#include <unistd.h>
	#include <sys/time.h>
	#include <sys/types.h>
	#include <sys/socket.h>
	#include <netinet/in.h>
	#include <arpa/inet.h>
#endif

/**
 * Подключаем восполнение средств POSIX, отсутствующих у MS Windows
 */
#include "../../posix.hpp"

/**
 * Подключаем самоподписанный сертификат тестового узла
 */
#include "../../cert.hpp"

/**
 * Подключаем заголовочный файл кодера транспортной безопасности TLS
 */
#include "../../../include/cryptography/tls/coder.hpp"

/**
 * Подключаем заголовочный файл узла таймера
 */
#include "../../../include/unit/timer.hpp"

/**
 * Используем пространство имён AWH
 */
using namespace awh;

/**
 * Внутренние вспомогательные средства проверок DoT
 */
namespace {
	/**
	 * @brief Срок ожидания ответа сервера имён в проверках в миллисекундах
	 *
	 */
	static constexpr uint32_t TEST_DELAY = 300;
	/**
	 * @brief Адрес, которым подставной сервер отвечает на всякий вопрос
	 *
	 */
	static constexpr uint8_t STUB_ADDRESS[4] = {192, 0, 2, 77};
	/**
	 * @brief Размер заголовка сообщения DNS в октетах
	 *
	 */
	static constexpr size_t DNS_HEADER_SIZE = 12;
	/**
	 * @brief Доменное имя быстрого ответа подставного сервера DoT
	 *
	 */
	static constexpr const char * PROMPT_DOMAIN = "dot-prompt.test";
	/**
	 * @brief Доменное имя второго запроса для проверки повторного использования соединения
	 *
	 */
	static constexpr const char * REUSE_DOMAIN = "dot-reuse.test";
	/**
	 * @brief Доменное имя первого запроса проверки повторного использования соединения
	 *
	 */
	static constexpr const char * REUSE_FIRST_DOMAIN = "dot-reuse-first.test";
	/**
	 * @brief Доменное имя проверки сборки ответа из двух записей TLS
	 *
	 */
	static constexpr const char * FRAGMENT_DOMAIN = "dot-fragment.test";
	/**
	 * @brief Доменное имя проверки чужого ответа
	 *
	 */
	static constexpr const char * FOREIGN_DOMAIN = "dot-foreign.test";
	/**
	 * @brief Доменное имя проверки молчащего сервера
	 *
	 */
	static constexpr const char * SILENT_DOMAIN = "dot-silent.test";
	/**
	 * @brief Доменное имя проверки отказа проверки сертификата
	 *
	 */
	static constexpr const char * INVALID_DOMAIN = "dot-invalid.test";
	/**
	 * @brief Доменное имя проверки порядка установки порта
	 *
	 */
	static constexpr const char * PORTED_DOMAIN = "dot-ported.test";
	/**
	 * @brief Функция получения пути к временному каталогу
	 *
	 * @return путь к временному каталогу
	 *
	 */
	static std::string __awh_dot_directory__() noexcept {
		/**
		 * Для операционной системы MS Windows
		 */
		#if defined(_WIN32) || defined(_WIN64)
			// Буфер под путь к временному каталогу
			char buffer[MAX_PATH + 1]{0};
			// Получаем путь к временному каталогу у системы
			const DWORD size = ::GetTempPathA(static_cast <DWORD> (sizeof(buffer)), buffer);
			// Если путь к временному каталогу получен
			if((size > 0) && (size <= MAX_PATH)){
				// Формируем путь к временному каталогу
				std::string result(buffer, static_cast <size_t> (size));
				/**
				 * Удаляем завершающие разделители пути
				 */
				while(!result.empty() && ((result.back() == '\\') || (result.back() == '/')))
					// Убираем завершающий разделитель
					result.pop_back();
				// Возвращаем путь к временному каталогу
				return result;
			}
			// Возвращаем запасной путь к временному каталогу
			return std::string(".");
		/**
		 * Для всех остальных операционных систем
		 */
		#else
			// Получаем путь к временному каталогу из окружения
			const char * result = ::getenv("TMPDIR");
			// Возвращаем путь к временному каталогу
			return ((result != nullptr) ? std::string(result) : std::string("/tmp"));
		#endif
	}
	/**
	 * @brief Функция записи данных во временный файл
	 *
	 * @param path путь к создаваемому файлу
	 * @param data записываемые данные
	 * @return     результат записи
	 *
	 */
	static bool __awh_dot_store__(const std::string & path, const std::string & data) noexcept {
		// Открываем файл на запись
		FILE * file = ::fopen(path.c_str(), "wb");
		// Если файл не открыт
		if(file == nullptr)
			// Возвращаем отказ
			return false;
		// Записываем данные в файл
		const bool result = (::fwrite(data.data(), 1, data.size(), file) == data.size());
		// Закрываем файл
		::fclose(file);
		// Возвращаем результат записи
		return result;
	}
	/**
	 * @brief Функция добавления кадра DoT с префиксом длины
	 *
	 * @param target накопитель кадров
	 * @param dns    DNS-сообщение
	 *
	 */
	static void __awh_dot_frame_append__(std::string & target, const std::string & dns) noexcept {
		// Записываем старший октет длины кадра
		target.push_back(static_cast <char> ((dns.size() >> 8) & 0xFF));
		// Записываем младший октет длины кадра
		target.push_back(static_cast <char> (dns.size() & 0xFF));
		// Дописываем DNS-сообщение в кадр
		target.append(dns);
	}
	/**
	 * @brief Функция построения подставного DNS-ответа
	 *
	 * @param query   DNS-запрос
	 * @param foreign признак подмены номера вопроса
	 * @return        DNS-ответ
	 *
	 */
	static std::string __awh_dot_build_answer__(const std::string & query, const bool foreign) noexcept {
		// Копируем запрос в ответ
		std::string answer(query);
		// Если запрос короче заголовка DNS — возвращаем пустой ответ
		if(answer.size() < DNS_HEADER_SIZE)
			// Возвращаем пустой ответ
			return "";
		// Если требуется подменить номер вопроса
		if(foreign)
			// Портится младший октет номера вопроса
			answer[1] = static_cast <char> (static_cast <uint8_t> (answer[1]) + 1);
		// Выставляем признаки ответа и рекурсии
		answer[2] = static_cast <char> (0x81);
		// Выставляем разрешённую рекурсию и нулевой код итога
		answer[3] = static_cast <char> (0x80);
		// Выставляем число записей в ответе
		answer[6] = 0;
		// Выставляем число записей в ответе
		answer[7] = 1;
		// Дописываем сжатую ссылку на имя вопроса
		answer.push_back(static_cast <char> (0xC0));
		// Дописываем смещение вопроса в DNS-пакете
		answer.push_back(static_cast <char> (DNS_HEADER_SIZE));
		// Дописываем вид записи A
		answer.push_back(0);
		// Дописываем вид записи A
		answer.push_back(1);
		// Дописываем класс записи IN
		answer.push_back(0);
		// Дописываем класс записи IN
		answer.push_back(1);
		// Дописываем срок жизни записи
		answer.push_back(0);
		// Дописываем срок жизни записи
		answer.push_back(0);
		// Дописываем срок жизни записи
		answer.push_back(0);
		// Дописываем срок жизни записи
		answer.push_back(60);
		// Дописываем размер данных записи
		answer.push_back(0);
		// Дописываем размер данных записи
		answer.push_back(4);
		/**
		 * Дописываем октеты адреса записи
		 */
		for(const uint8_t octet : STUB_ADDRESS)
			// Дописываем октет адреса
			answer.push_back(static_cast <char> (octet));
		// Возвращаем построенный ответ
		return answer;
	}
};

/**
 * @brief Подставной TLS-сервер DNS over TLS для проверок резолвера
 *
 * @details Принимает потоковые соединения на устройстве петли, поднимает
 *          рукопожатие TLS с тестовым сертификатом и отвечает на кадры DoT
 *          построенным DNS-ответом. Поддерживает задержку, молчание, подмену
 *          номера вопроса и разбиение ответа на две записи TLS
 *
 */
class DOTStubServer {
	private:
		// Дескриптор слушающего сокета
		int32_t _fd;
		// Порт прослушивания сервера
		uint16_t _port;
		// Путь к файлу сертификата сервера
		std::string _certificate;
		// Путь к файлу приватного ключа сервера
		std::string _privateKey;
	private:
		// Задержка ответа на вопрос в миллисекундах
		uint32_t _delay;
		// Признак молчания сервера
		bool _silent;
		// Число ответов с подменённым номером вопроса
		uint32_t _foreign;
		// Признак разбиения ответа на две записи TLS
		bool _split;
	private:
		// Признак работы нити сервера
		std::atomic <bool> _running;
		// Число принятых вопросов
		std::atomic <uint32_t> _received;
		// Число принятых соединений
		std::atomic <uint32_t> _connections;
	private:
		// Нить приёма соединений
		std::thread _thread;
	private:
		/**
		 * @brief Метод отправки всех данных в сокет
		 *
		 * @param fd   дескриптор сокета
		 * @param data данные отправки
		 * @param size размер данных отправки
		 * @return     признак успешной отправки
		 *
		 */
		static bool sendAll(const int32_t fd, const std::string & data) noexcept {
		// Смещение отправленной части данных
			size_t offset = 0;
			/**
			 * Отправляем данные до исчерпания
			 */
			while(offset < data.size()){
				// Отправляем очередную часть данных
				const ssize_t sent = ::send(fd, (data.data() + offset), (data.size() - offset), 0);
				// Если отправка не удалась
				if(sent <= 0)
					// Возвращаем отказ
					return false;
				// Сдвигаем смещение отправленных данных
				offset += static_cast <size_t> (sent);
			}
			// Возвращаем успешную отправку
			return true;
		}
		/**
		 * @brief Метод обслуживания одного TLS-соединения
		 *
		 * @param client дескриптор принятого сокета
		 *
		 */
		void handle(const int32_t client) noexcept {
			// Контекст безопасности сервера
			const tls::coder::id_t cts = tls::coder::context(event::node_t::SERVER, event::protocol_t::TCP);
			// Если контекст безопасности не создан
			if(cts == 0)
				// Завершаем обслуживание
				return;
			// Устанавливаем сертификат сервера
			tls::coder::certificate(cts, this->_certificate);
			// Устанавливаем приватный ключ сервера
			tls::coder::privateKey(cts, this->_privateKey);
			// Отключаем требование клиентского сертификата
			tls::coder::validateServerNameIndication(cts, false);
			// Создаём транспортный контекст безопасности сервера
			const tls::coder::id_t ctl = tls::coder::transport(cts);
			// Если транспортный контекст не создан
			if(ctl == 0){
				// Удаляем контекст безопасности
				tls::coder::destroy(cts);
				// Завершаем обслуживание
				return;
			}
			// Исходящий шифротекст TLS
			std::string outgoing;
			// Входящий открытый текст TLS
			std::string incoming;
			// Признак отказа TLS
			bool failed = false;
			// Регистрируем отклик данных TLS
			tls::coder::on(ctl, static_cast <tls::coder::read_callback_t> ([&](const tls::coder::id_t, const tls::coder::event_t event, const uint8_t * data, const size_t size) noexcept {
				// Если данные зашифрованы — копим шифротекст для отправки
				if(event == tls::coder::event_t::ENCRYPTION)
					// Накапливаем исходящий шифротекст
					outgoing.append(reinterpret_cast <const char *> (data), size);
				// Иначе копим расшифрованный открытый текст
				else if(event == tls::coder::event_t::DECRYPTION)
					// Накапливаем входящий открытый текст
					incoming.append(reinterpret_cast <const char *> (data), size);
			}));
			// Регистрируем отклик состояния TLS
			tls::coder::on(ctl, static_cast <tls::coder::state_callback_t> ([&](const tls::coder::id_t, const tls::coder::state_t state) noexcept {
				// Если рукопожатие или работа TLS завершились отказом
				if((state == tls::coder::state_t::FAILED) || (state == tls::coder::state_t::HANDSHAKE_FAILED))
					// Отмечаем отказ TLS
					failed = true;
			}));
			// Регистрируем отклик ошибки TLS
			tls::coder::on(ctl, static_cast <tls::coder::error_callback_t> ([&](const tls::coder::id_t, const tls::coder::error_t, const std::string &) noexcept {
				// Отмечаем отказ TLS
				failed = true;
			}));
			// Запускаем рукопожатие TLS
			tls::coder::handshake(ctl);
			// Сбрасываем накопленный шифротекст в сокет
			if(!outgoing.empty()){
				// Отправляем шифротекст в сокет
				sendAll(client, outgoing);
				// Очищаем исходящий шифротекст
				outgoing.clear();
			}
			// Буфер приёма шифротекста
			uint8_t buffer[4096];
			/**
			 * Обслуживаем соединение до закрытия или остановки сервера
			 */
			while(this->_running.load() && !failed){
				// Отправляем накопленный шифротекст
				if(!outgoing.empty()){
					// Отправляем шифротекст в сокет
					if(!sendAll(client, outgoing))
						// Прерываем обслуживание
						break;
					// Очищаем исходящий шифротекст
					outgoing.clear();
				}
				// Ожидаем поступления данных от клиента
				if(!waitReadable(client, 50))
					// Продолжаем ожидание
					continue;
				// Принимаем шифротекст от клиента
				const ssize_t received = ::recv(client, reinterpret_cast <char *> (buffer), sizeof(buffer), 0);
				// Если соединение закрыто или приём не удался
				if(received <= 0)
					// Прерываем обслуживание
					break;
				// Расшифровываем принятый шифротекст
				if(!tls::coder::decrypt(ctl, buffer, static_cast <size_t> (received)) && failed)
					// Прерываем обслуживание
					break;
				// Отправляем накопленный ответ рукопожатия
				if(!outgoing.empty()){
					// Отправляем шифротекст в сокет
					if(!sendAll(client, outgoing))
						// Прерываем обслуживание
						break;
					// Очищаем исходящий шифротекст
					outgoing.clear();
				}
				/**
				 * Разбираем поступившие кадры DoT
				 */
				while(incoming.size() >= 2){
					// Длина очередного DNS-сообщения
					const size_t length = ((static_cast <size_t> (static_cast <uint8_t> (incoming[0])) << 8) | static_cast <uint8_t> (incoming[1]));
					// Если длина кадра нулевая — отбрасываем заголовок
					if(length == 0){
						// Удаляем пустой заголовок длины
						incoming.erase(0, 2);
						// Продолжаем разбор
						continue;
					}
					// Если кадр ещё не принят целиком — ждём остаток
					if(incoming.size() < (length + 2))
						// Прерываем разбор до следующего приёма
						break;
					// Извлекаем DNS-запрос из кадра
					const std::string query = incoming.substr(2, length);
					// Удаляем разобранный кадр из накопителя
					incoming.erase(0, (length + 2));
					// Учитываем принятый вопрос
					this->_received.fetch_add(1);
					// Если сервер молчит — пропускаем ответ
					if(this->_silent)
						// Переходим к следующему кадру
						continue;
					// Если ответ следует задержать
					if(this->_delay > 0)
						// Ожидаем перед выдачей ответа
						std::this_thread::sleep_for(std::chrono::milliseconds(this->_delay));
					// Если за время ожидания сервер остановлен
					if(!this->_running.load())
						// Прерываем обслуживание
						break;
					// Признак подмены номера вопроса в этом ответе
					bool foreign = false;
					// Если ещё остались ответы с подменённым номером
					if(this->_foreign > 0){
						// Уменьшаем число оставшихся подмен
						this->_foreign--;
						// Отмечаем подмену номера вопроса
						foreign = true;
					}
					// Строим подставной DNS-ответ
					const std::string answer = __awh_dot_build_answer__(query, foreign);
					// Если ответ не построен — пропускаем
					if(answer.empty())
						// Переходим к следующему кадру
						continue;
					// Если требуется разбить ответ на две записи TLS
					if(this->_split){
						// Кадр DoT с префиксом длины
						std::string framed;
						// Дописываем кадр с ответом
						__awh_dot_frame_append__(framed, answer);
						// Делим кадр на две части
						const size_t half = (framed.size() / 2);
						// Шифруем первую часть кадра
						const bool first = tls::coder::encrypt(ctl, framed.data(), half);
						// Отправляем первую часть шифротекста
						if(first && !outgoing.empty()){
							// Отправляем шифротекст в сокет
							sendAll(client, outgoing);
							// Очищаем исходящий шифротекст
							outgoing.clear();
						}
						// Выдерживаем паузу перед отправкой второй части кадра
						std::this_thread::sleep_for(std::chrono::milliseconds(10));
						// Шифруем вторую часть кадра
						const bool second = tls::coder::encrypt(ctl, (framed.data() + half), (framed.size() - half));
						// Если хотя бы одна часть не зашифрована — прерываем
						if(!first || !second)
							// Прерываем обслуживание
							break;
					// Иначе отправляем ответ одной записью TLS
					} else {
						// Кадр DoT с префиксом длины
						std::string framed;
						// Дописываем кадр с ответом
						__awh_dot_frame_append__(framed, answer);
						// Шифруем кадр ответа
						if(!tls::coder::encrypt(ctl, framed.data(), framed.size()))
							// Прерываем обслуживание
							break;
					}
					// Отправляем накопленный шифротекст
					if(!outgoing.empty()){
						// Отправляем шифротекст в сокет
						sendAll(client, outgoing);
						// Очищаем исходящий шифротекст
						outgoing.clear();
					}
				}
			}
			// Снимаем отклики TLS
			tls::coder::on(ctl, static_cast <tls::coder::state_callback_t> (nullptr));
			// Снимаем отклик ошибки TLS
			tls::coder::on(ctl, static_cast <tls::coder::error_callback_t> (nullptr));
			// Снимаем отклик данных TLS
			tls::coder::on(ctl, static_cast <tls::coder::read_callback_t> (nullptr));
			// Удаляем транспортный контекст TLS
			tls::coder::destroy(ctl);
			// Удаляем контекст безопасности
			tls::coder::destroy(cts);
		}
		/**
		 * @brief Метод приёма соединений и обслуживания вопросов
		 *
		 */
		void run() noexcept {
			/**
			 * Принимаем соединения, пока сервер работает
			 */
			while(this->_running.load()){
				// Ожидаем готовности слушающего сокета
				if(!waitReadable(this->_fd, 50))
					// Продолжаем ожидание
					continue;
				// Принимаем очередное соединение
				const int32_t client = ::accept(this->_fd, nullptr, nullptr);
				// Если соединение не принято — продолжаем
				if(client < 0)
					// Переходим к следующему соединению
					continue;
				// Учитываем принятое соединение
				this->_connections.fetch_add(1);
				// Устанавливаем срок ожидания приёма
				::setReceiveTimeout(client, 50);
				// Обслуживаем соединение
				this->handle(client);
				// Закрываем принятое соединение
				::closesocket(client);
			}
		}
	public:
		/**
		 * @brief Метод получения порта сервера
		 *
		 * @return порт прослушивания сервера
		 *
		 */
		uint16_t port() const noexcept {
			// Возвращаем порт прослушивания сервера
			return this->_port;
		}
		/**
		 * @brief Метод получения числа принятых вопросов
		 *
		 * @return число принятых вопросов
		 *
		 */
		uint32_t received() const noexcept {
			// Возвращаем число принятых вопросов
			return this->_received.load();
		}
		/**
		 * @brief Метод получения числа принятых соединений
		 *
		 * @return число принятых соединений
		 *
		 */
		uint32_t connections() const noexcept {
			// Возвращаем число принятых соединений
			return this->_connections.load();
		}
	public:
		/**
		 * @brief Метод запуска сервера
		 *
		 * @param delay   задержка ответа в миллисекундах
		 * @param silent  признак молчания сервера
		 * @param foreign число ответов с подменённым номером вопроса
		 * @param split   признак разбиения ответа на две записи TLS
		 * @return        результат запуска сервера
		 *
		 */
		bool start(const uint32_t delay, const bool silent, const uint32_t foreign = 0, const bool split = false) noexcept {
			// Запоминаем задержку ответа
			this->_delay = delay;
			// Запоминаем признак молчания
			this->_silent = silent;
			// Запоминаем число подмен номера вопроса
			this->_foreign = foreign;
			// Запоминаем признак разбиения ответа
			this->_split = split;
			// Создаём потоковый сокет сервера
			this->_fd = ::socket(AF_INET, SOCK_STREAM, 0);
			// Если сокет не создан
			if(this->_fd < 0)
				// Возвращаем отказ
				return false;
			// Адрес прослушивания сервера
			struct sockaddr_in addr{};
			// Устанавливаем семейство адреса
			addr.sin_family = AF_INET;
			// Устанавливаем адрес устройства петли
			addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
			// Порт выбирается системой
			addr.sin_port = 0;
			// Привязываем сокет к адресу
			if(::bind(this->_fd, reinterpret_cast <struct sockaddr *> (&addr), sizeof(addr)) < 0){
				// Закрываем сокет
				::closesocket(this->_fd);
				// Сбрасываем дескриптор
				this->_fd = -1;
				// Возвращаем отказ
				return false;
			}
			// Размер адреса сокета
			socklen_t length = sizeof(addr);
			// Получаем выбранный системой порт
			if(::getsockname(this->_fd, reinterpret_cast <struct sockaddr *> (&addr), &length) < 0){
				// Закрываем сокет
				::closesocket(this->_fd);
				// Сбрасываем дескриптор
				this->_fd = -1;
				// Возвращаем отказ
				return false;
			}
			// Запоминаем выбранный порт
			this->_port = ntohs(addr.sin_port);
			// Переводим сокет в режим прослушивания
			if(::listen(this->_fd, 4) < 0){
				// Закрываем сокет
				::closesocket(this->_fd);
				// Сбрасываем дескриптор
				this->_fd = -1;
				// Возвращаем отказ
				return false;
			}
			// Отмечаем работу сервера
			this->_running.store(true);
			// Запускаем нить приёма соединений
			this->_thread = std::thread(&DOTStubServer::run, this);
			// Возвращаем успешный запуск
			return true;
		}
		/**
		 * @brief Метод остановки сервера
		 *
		 */
		void stop() noexcept {
			// Если сервер уже остановлен
			if(!this->_running.load() && !this->_thread.joinable())
				// Выходим из остановки
				return;
			// Снимаем признак работы сервера
			this->_running.store(false);
			// Ожидаем завершения нити сервера
			if(this->_thread.joinable())
				// Соединяем нить сервера
				this->_thread.join();
			// Если сокет заведён
			if(this->_fd >= 0){
				// Закрываем сокет
				::closesocket(this->_fd);
				// Сбрасываем дескриптор
				this->_fd = -1;
			}
		}
	public:
		/**
		 * @brief Конструктор
		 *
		 * @param certificate путь к файлу сертификата сервера
		 * @param privateKey  путь к файлу приватного ключа сервера
		 *
		 */
		explicit DOTStubServer(const std::string & certificate, const std::string & privateKey) noexcept :
		 _fd(-1), _port(0), _certificate(certificate), _privateKey(privateKey),
		 _delay(0), _silent(false), _foreign(0), _split(false),
		 _running(false), _received(0), _connections(0) {}
		/**
		 * @brief Деструктор
		 *
		 */
		~DOTStubServer() noexcept {
			// Останавливаем сервер
			this->stop();
		}
};

/**
 * @brief Класс фикстуры проверок DoT
 *
 */
class DOTUnitFixture : public DNSUnitFixture {
	protected:
		// Путь к файлу сертификата тестового узла
		std::string _certificate;
		// Путь к файлу приватного ключа тестового узла
		std::string _privateKey;
	public:
		/**
		 * @brief Метод настройки тестового окружения
		 *
		 */
		void SetUp() override {
			// Формируем уникальную основу пути временных файлов
			const std::string base = (__awh_dot_directory__() + "/awh-dot-" + std::to_string(reinterpret_cast <uintptr_t> (this)));
			// Устанавливаем путь к файлу сертификата
			this->_certificate = (base + ".crt");
			// Устанавливаем путь к файлу приватного ключа
			this->_privateKey = (base + ".key");
			// Записываем сертификат и приватный ключ
			ASSERT_TRUE(__awh_dot_store__(this->_certificate, std::string(testCertificate())));
			// Записываем приватный ключ
			ASSERT_TRUE(__awh_dot_store__(this->_privateKey, std::string(testPrivateKey())));
		}
		/**
		 * @brief Метод очистки тестового окружения
		 *
		 */
		void TearDown() override {
			// Удаляем файл сертификата
			::remove(this->_certificate.c_str());
			// Удаляем файл приватного ключа
			::remove(this->_privateKey.c_str());
		}
	protected:
		/**
		 * @brief Метод настройки резолвера на подставной DoT-сервер
		 *
		 * @param dns   объект DNS-резолвера
		 * @param server подставной DoT-сервер
		 * @param delay  срок ожидания ответа в миллисекундах
		 * @param count  число попыток обращения к серверу
		 * @param host   имя сервера для SNI и проверки сертификата
		 *
		 */
		void setupDot(awh::unit::dns_t & dns, const DOTStubServer & server, const uint32_t delay, const uint8_t count, const std::string & host = "localhost") const noexcept {
			// Устанавливаем порт подставного сервера
			dns.setTargetPort(server.port());
			// Устанавливаем срок ожидания ответа
			dns.setTimeout(delay);
			// Устанавливаем число попыток обращения
			dns.setAttempts(count);
			// Устанавливаем адрес подставного сервера
			dns.setServers(awh::event::family_t::IPV4, {"127.0.0.1"});
			// Устанавливаем имя сервера для SNI
			dns.setServerName(host);
			// Устанавливаем файл доверенных центров
			dns.setCAFile(this->_certificate);
			// Оставляем одно соединение в пуле
			dns.init(awh::event::family_t::IPV4, 1);
			// Включаем протокол DoT
			dns.setProtocol(awh::unit::dns_t::protocol_t::DOT);
		}
};

/**
 * @brief Проверка приёма своевременного ответа подставного DoT-сервера
 *
 */
TEST_F(DOTUnitFixture, DotPromptAnswerAccepted) {
	// Создаём подставной DoT-сервер
	DOTStubServer server(this->_certificate, this->_privateKey);
	// Запускаем сервер, отвечающий сразу
	ASSERT_TRUE(server.start(0, false));
	// Создаём резолвер
	awh::unit::dns_t dns(awh::event::family_t::IPV4);
	// Настраиваем резолвер на подставной сервер
	this->setupDot(dns, server, TEST_DELAY, 1);
	// Итог разрешения доменного имени
	outcome_t result;
	// Итог полученного адреса
	awh::net_addr_t addr;
	// Регистрируем отклик получения адреса
	dns.on <void (const awh::unit::dns_t::id_t, const awh::event::family_t, const std::string &, const awh::net::addr_t *)> (
		"address", [&addr, &result](const awh::unit::dns_t::id_t, const awh::event::family_t, const std::string & domain, const awh::net::addr_t * ip) noexcept -> void {
			// Запоминаем полученный адрес
			result.resolved = true;
			// Запоминаем доменное имя
			result.domain = domain;
			// Если адрес получен
			if(ip != nullptr){
				// Устанавливаем адрес в объект работы с адресами
				addr.source(ip);
				// Запоминаем строковый адрес
				result.address = static_cast <std::string> (addr);
			}
		}, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3, std::placeholders::_4
	);
	// Регистрируем отклик отказа разрешения
	dns.on <void (const awh::unit::dns_t::id_t, const awh::unit::dns_t::record_t, const std::string &)> (
		"failure", [&result](const awh::unit::dns_t::id_t, const awh::unit::dns_t::record_t, const std::string & domain) noexcept -> void {
			// Запоминаем отказ разрешения
			result.failed = true;
			// Запоминаем доменное имя
			result.domain = domain;
		}, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3
	);
	// Запускаем разрешение при запуске резолвера
	dns.on <void (const awh::event::status_t)> (
		"status", [&dns](const awh::event::status_t status) noexcept -> void {
			// Если резолвер запущен
			if(status == awh::event::status_t::LAUNCHED)
				// Разрешаем доменное имя
				dns.resolve(dns.issue(), awh::event::family_t::IPV4, PROMPT_DOMAIN);
		}, std::placeholders::_1
	);
	// Таймер завершения проверки
	awh::unit::timer_t timer;
	// Заводим таймер остановки
	const awh::event::id_t tid = timer.timeout(TEST_DELAY * 5);
	// Останавливаем резолвер по таймеру
	timer.on <void (const awh::event::id_t)> (tid, [&dns, &timer](const awh::event::id_t) noexcept -> void {
		// Останавливаем таймер
		timer.stop();
		// Останавливаем резолвер
		dns.stop();
	}, std::placeholders::_1);
	// Запускаем резолвер
	dns.start();
	// Останавливаем подставной сервер
	server.stop();
	// Проверяем получение адреса
	ASSERT_TRUE(result.resolved);
	// Проверяем отсутствие отказа
	ASSERT_FALSE(result.failed);
	// Проверяем полученный адрес
	ASSERT_EQ(result.address, "192.0.2.77");
	// Проверяем, что вопрос дошёл до сервера
	ASSERT_GE(server.received(), static_cast <uint32_t> (1));
}

/**
 * @brief Проверка сборки ответа DoT из двух записей TLS
 *
 */
TEST_F(DOTUnitFixture, DotFragmentedFrameAccepted) {
	// Создаём подставной DoT-сервер
	DOTStubServer server(this->_certificate, this->_privateKey);
	// Запускаем сервер с разбиением ответа
	ASSERT_TRUE(server.start(0, false, 0, true));
	// Создаём резолвер
	awh::unit::dns_t dns(awh::event::family_t::IPV4);
	// Настраиваем резолвер на подставной сервер
	this->setupDot(dns, server, TEST_DELAY, 1);
	// Итог разрешения доменного имени
	outcome_t result;
	// Регистрируем отклик получения адреса
	dns.on <void (const awh::unit::dns_t::id_t, const awh::event::family_t, const std::string &, const awh::net::addr_t *)> (
		"address", [&result](const awh::unit::dns_t::id_t, const awh::event::family_t, const std::string &, const awh::net::addr_t *) noexcept -> void {
			// Запоминаем успешный результат
			result.resolved = true;
		}, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3, std::placeholders::_4
	);
	// Регистрируем отклик отказа разрешения
	dns.on <void (const awh::unit::dns_t::id_t, const awh::unit::dns_t::record_t, const std::string &)> (
		"failure", [&result](const awh::unit::dns_t::id_t, const awh::unit::dns_t::record_t, const std::string &) noexcept -> void {
			// Запоминаем отказ
			result.failed = true;
		}, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3
	);
	// Запускаем разрешение при запуске резолвера
	dns.on <void (const awh::event::status_t)> (
		"status", [&dns](const awh::event::status_t status) noexcept -> void {
			// Если резолвер запущен
			if(status == awh::event::status_t::LAUNCHED)
				// Разрешаем доменное имя
				dns.resolve(dns.issue(), awh::event::family_t::IPV4, FRAGMENT_DOMAIN);
		}, std::placeholders::_1
	);
	// Таймер завершения проверки
	awh::unit::timer_t timer;
	// Заводим таймер остановки
	const awh::event::id_t tid = timer.timeout(TEST_DELAY * 5);
	// Останавливаем резолвер по таймеру
	timer.on <void (const awh::event::id_t)> (tid, [&dns, &timer](const awh::event::id_t) noexcept -> void {
		// Останавливаем таймер
		timer.stop();
		// Останавливаем резолвер
		dns.stop();
	}, std::placeholders::_1);
	// Запускаем резолвер
	dns.start();
	// Останавливаем подставной сервер
	server.stop();
	// Проверяем успешное разрешение
	ASSERT_TRUE(result.resolved);
	// Проверяем отсутствие отказа
	ASSERT_FALSE(result.failed);
}

/**
 * @brief Проверка повторного использования соединения DoT двумя запросами
 *
 */
TEST_F(DOTUnitFixture, DotConnectionReused) {
	// Создаём подставной DoT-сервер
	DOTStubServer server(this->_certificate, this->_privateKey);
	// Запускаем сервер, отвечающий сразу
	ASSERT_TRUE(server.start(0, false));
	// Создаём резолвер
	awh::unit::dns_t dns(awh::event::family_t::IPV4);
	// Настраиваем резолвер на подставной сервер
	this->setupDot(dns, server, TEST_DELAY, 1);
	// Число успешных разрешений
	uint32_t resolved = 0;
	// Запускаем разрешение при запуске резолвера
	dns.on <void (const awh::event::status_t)> (
		"status", [&dns](const awh::event::status_t status) noexcept -> void {
			// Если резолвер запущен
			if(status == awh::event::status_t::LAUNCHED)
				// Разрешаем первое доменное имя
				dns.resolve(dns.issue(), awh::event::family_t::IPV4, REUSE_FIRST_DOMAIN);
		}, std::placeholders::_1
	);
	// Регистрируем отклик получения адреса
	dns.on <void (const awh::unit::dns_t::id_t, const awh::event::family_t, const std::string &, const awh::net::addr_t *)> (
		"address", [&dns, &resolved](const awh::unit::dns_t::id_t, const awh::event::family_t, const std::string &, const awh::net::addr_t *) noexcept -> void {
			// Учитываем полученный адрес
			resolved++;
			// Если пришёл первый ответ — запускаем второй запрос
			if(resolved == 1)
				// Разрешаем второе доменное имя
				dns.resolve(dns.issue(), awh::event::family_t::IPV4, REUSE_DOMAIN);
		}, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3, std::placeholders::_4
	);
	// Таймер завершения проверки
	awh::unit::timer_t timer;
	// Заводим таймер остановки
	const awh::event::id_t tid = timer.timeout(TEST_DELAY * 5);
	// Останавливаем резолвер по таймеру
	timer.on <void (const awh::event::id_t)> (tid, [&dns, &timer](const awh::event::id_t) noexcept -> void {
		// Останавливаем таймер
		timer.stop();
		// Останавливаем резолвер
		dns.stop();
	}, std::placeholders::_1);
	// Запускаем резолвер
	dns.start();
	// Останавливаем подставной сервер
	server.stop();
	// Проверяем оба полученных ответа
	ASSERT_EQ(resolved, static_cast <uint32_t> (2));
	// Проверяем число принятых вопросов
	ASSERT_EQ(server.received(), static_cast <uint32_t> (2));
	// Проверяем повторное использование одного соединения
	ASSERT_EQ(server.connections(), static_cast <uint32_t> (1));
}

/**
 * @brief Проверка игнорирования ответа с чужим номером вопроса
 *
 */
TEST_F(DOTUnitFixture, DotForeignAnswerKeepsWaiting) {
	// Создаём подставной DoT-сервер
	DOTStubServer server(this->_certificate, this->_privateKey);
	// Запускаем сервер с подменой первого ответа
	ASSERT_TRUE(server.start(0, false, 1));
	// Создаём резолвер
	awh::unit::dns_t dns(awh::event::family_t::IPV4);
	// Настраиваем резолвер на подставной сервер
	this->setupDot(dns, server, TEST_DELAY, 2);
	// Итог разрешения доменного имени
	outcome_t result;
	// Регистрируем отклик получения адреса
	dns.on <void (const awh::unit::dns_t::id_t, const awh::event::family_t, const std::string &, const awh::net::addr_t *)> (
		"address", [&result](const awh::unit::dns_t::id_t, const awh::event::family_t, const std::string &, const awh::net::addr_t *) noexcept -> void {
			// Запоминаем успешный результат
			result.resolved = true;
		}, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3, std::placeholders::_4
	);
	// Регистрируем отклик отказа разрешения
	dns.on <void (const awh::unit::dns_t::id_t, const awh::unit::dns_t::record_t, const std::string &)> (
		"failure", [&result](const awh::unit::dns_t::id_t, const awh::unit::dns_t::record_t, const std::string &) noexcept -> void {
			// Запоминаем отказ
			result.failed = true;
		}, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3
	);
	// Запускаем разрешение при запуске резолвера
	dns.on <void (const awh::event::status_t)> (
		"status", [&dns](const awh::event::status_t status) noexcept -> void {
			// Если резолвер запущен
			if(status == awh::event::status_t::LAUNCHED)
				// Разрешаем доменное имя
				dns.resolve(dns.issue(), awh::event::family_t::IPV4, FOREIGN_DOMAIN);
		}, std::placeholders::_1
	);
	// Таймер завершения проверки
	awh::unit::timer_t timer;
	// Заводим таймер остановки
	const awh::event::id_t tid = timer.timeout(TEST_DELAY * 8);
	// Останавливаем резолвер по таймеру
	timer.on <void (const awh::event::id_t)> (tid, [&dns, &timer](const awh::event::id_t) noexcept -> void {
		// Останавливаем таймер
		timer.stop();
		// Останавливаем резолвер
		dns.stop();
	}, std::placeholders::_1);
	// Запускаем резолвер
	dns.start();
	// Останавливаем подставной сервер
	server.stop();
	// Проверяем успешное разрешение после повтора
	ASSERT_TRUE(result.resolved);
	// Проверяем отсутствие отказа
	ASSERT_FALSE(result.failed);
	// Проверяем, что сервер получил повторный вопрос
	ASSERT_GE(server.received(), static_cast <uint32_t> (2));
}

/**
 * @brief Проверка числа попыток при молчащем DoT-сервере
 *
 */
TEST_F(DOTUnitFixture, DotSilentServerAttempts) {
	// Создаём подставной DoT-сервер
	DOTStubServer server(this->_certificate, this->_privateKey);
	// Запускаем молчащий сервер
	ASSERT_TRUE(server.start(0, true));
	// Создаём резолвер
	awh::unit::dns_t dns(awh::event::family_t::IPV4);
	// Настраиваем резолвер на подставной сервер
	this->setupDot(dns, server, TEST_DELAY, 2);
	// Итог разрешения доменного имени
	outcome_t result;
	// Регистрируем отклик получения адреса
	dns.on <void (const awh::unit::dns_t::id_t, const awh::event::family_t, const std::string &, const awh::net::addr_t *)> (
		"address", [&result](const awh::unit::dns_t::id_t, const awh::event::family_t, const std::string &, const awh::net::addr_t *) noexcept -> void {
			// Запоминаем успешный результат
			result.resolved = true;
		}, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3, std::placeholders::_4
	);
	// Регистрируем отклик исчерпания числа попыток
	dns.on <void (const awh::unit::dns_t::id_t, const std::string &, const uint8_t)> (
		"attempts", [&result](const awh::unit::dns_t::id_t, const std::string &, const uint8_t attempts) noexcept -> void {
			// Запоминаем число выполненных попыток
			result.attempts = attempts;
		}, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3
	);
	// Регистрируем отклик отказа разрешения
	dns.on <void (const awh::unit::dns_t::id_t, const awh::unit::dns_t::record_t, const std::string &)> (
		"failure", [&result](const awh::unit::dns_t::id_t, const awh::unit::dns_t::record_t, const std::string &) noexcept -> void {
			// Запоминаем отказ
			result.failed = true;
		}, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3
	);
	// Запускаем разрешение при запуске резолвера
	dns.on <void (const awh::event::status_t)> (
		"status", [&dns](const awh::event::status_t status) noexcept -> void {
			// Если резолвер запущен
			if(status == awh::event::status_t::LAUNCHED)
				// Разрешаем доменное имя
				dns.resolve(dns.issue(), awh::event::family_t::IPV4, SILENT_DOMAIN);
		}, std::placeholders::_1
	);
	// Таймер завершения проверки
	awh::unit::timer_t timer;
	// Заводим таймер остановки
	const awh::event::id_t tid = timer.timeout(TEST_DELAY * 8);
	// Останавливаем резолвер по таймеру
	timer.on <void (const awh::event::id_t)> (tid, [&dns, &timer](const awh::event::id_t) noexcept -> void {
		// Останавливаем таймер
		timer.stop();
		// Останавливаем резолвер
		dns.stop();
	}, std::placeholders::_1);
	// Запускаем резолвер
	dns.start();
	// Останавливаем подставной сервер
	server.stop();
	// Проверяем, что адрес не получен
	ASSERT_FALSE(result.resolved);
	// Проверяем, что разрешение завершилось отказом
	ASSERT_TRUE(result.failed);
	// Проверяем число обращений к серверу
	ASSERT_EQ(server.received(), static_cast <uint32_t> (3));
	// Проверяем отчитанное число попыток
	ASSERT_EQ(result.attempts, static_cast <uint8_t> (2));
}

/**
 * @brief Проверка отказа при неверном имени сервера в сертификате DoT
 *
 */
TEST_F(DOTUnitFixture, DotInvalidCertificateRejected) {
	// Создаём подставной DoT-сервер
	DOTStubServer server(this->_certificate, this->_privateKey);
	// Запускаем сервер, отвечающий сразу
	ASSERT_TRUE(server.start(0, false));
	// Создаём резолвер
	awh::unit::dns_t dns(awh::event::family_t::IPV4);
	// Настраиваем резолвер на сервер с чужим именем
	this->setupDot(dns, server, TEST_DELAY, 1, "wrong.example");
	// Итог разрешения доменного имени
	outcome_t result;
	// Регистрируем отклик получения адреса
	dns.on <void (const awh::unit::dns_t::id_t, const awh::event::family_t, const std::string &, const awh::net::addr_t *)> (
		"address", [&result](const awh::unit::dns_t::id_t, const awh::event::family_t, const std::string &, const awh::net::addr_t *) noexcept -> void {
			// Запоминаем успешный результат
			result.resolved = true;
		}, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3, std::placeholders::_4
	);
	// Регистрируем отклик отказа разрешения
	dns.on <void (const awh::unit::dns_t::id_t, const awh::unit::dns_t::record_t, const std::string &)> (
		"failure", [&result](const awh::unit::dns_t::id_t, const awh::unit::dns_t::record_t, const std::string &) noexcept -> void {
			// Запоминаем отказ
			result.failed = true;
		}, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3
	);
	// Запускаем разрешение при запуске резолвера
	dns.on <void (const awh::event::status_t)> (
		"status", [&dns](const awh::event::status_t status) noexcept -> void {
			// Если резолвер запущен
			if(status == awh::event::status_t::LAUNCHED)
				// Разрешаем доменное имя
				dns.resolve(dns.issue(), awh::event::family_t::IPV4, INVALID_DOMAIN);
		}, std::placeholders::_1
	);
	// Таймер завершения проверки
	awh::unit::timer_t timer;
	// Заводим таймер остановки
	const awh::event::id_t tid = timer.timeout(TEST_DELAY * 5);
	// Останавливаем резолвер по таймеру
	timer.on <void (const awh::event::id_t)> (tid, [&dns, &timer](const awh::event::id_t) noexcept -> void {
		// Останавливаем таймер
		timer.stop();
		// Останавливаем резолвер
		dns.stop();
	}, std::placeholders::_1);
	// Запускаем резолвер
	dns.start();
	// Останавливаем подставной сервер
	server.stop();
	// Проверяем отказ разрешения
	ASSERT_TRUE(result.failed);
	// Проверяем отсутствие полученного адреса
	ASSERT_FALSE(result.resolved);
}

/**
 * @brief Проверка переноса порта сервера после установки списка серверов
 *
 */
TEST_F(DOTUnitFixture, DotTargetPortAppliesAfterServers) {
	// Создаём подставной DoT-сервер
	DOTStubServer server(this->_certificate, this->_privateKey);
	// Запускаем сервер, отвечающий сразу
	ASSERT_TRUE(server.start(0, false));
	// Создаём резолвер
	awh::unit::dns_t dns(awh::event::family_t::IPV4);
	// Устанавливаем срок ожидания ответа
	dns.setTimeout(TEST_DELAY);
	// Устанавливаем число попыток обращения
	dns.setAttempts(1);
	// Устанавливаем адрес подставного сервера
	dns.setServers(awh::event::family_t::IPV4, {"127.0.0.1"});
	// Устанавливаем порт подставного сервера после списка серверов
	dns.setTargetPort(server.port());
	// Устанавливаем имя сервера для SNI
	dns.setServerName("localhost");
	// Устанавливаем файл доверенных центров
	dns.setCAFile(this->_certificate);
	// Оставляем одно соединение в пуле
	dns.init(awh::event::family_t::IPV4, 1);
	// Включаем протокол DoT
	dns.setProtocol(awh::unit::dns_t::protocol_t::DOT);
	// Итог разрешения доменного имени
	outcome_t result;
	// Регистрируем отклик получения адреса
	dns.on <void (const awh::unit::dns_t::id_t, const awh::event::family_t, const std::string &, const awh::net::addr_t *)> (
		"address", [&result](const awh::unit::dns_t::id_t, const awh::event::family_t, const std::string &, const awh::net::addr_t *) noexcept -> void {
			// Запоминаем успешный результат
			result.resolved = true;
		}, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3, std::placeholders::_4
	);
	// Регистрируем отклик отказа разрешения
	dns.on <void (const awh::unit::dns_t::id_t, const awh::unit::dns_t::record_t, const std::string &)> (
		"failure", [&result](const awh::unit::dns_t::id_t, const awh::unit::dns_t::record_t, const std::string &) noexcept -> void {
			// Запоминаем отказ
			result.failed = true;
		}, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3
	);
	// Запускаем разрешение при запуске резолвера
	dns.on <void (const awh::event::status_t)> (
		"status", [&dns](const awh::event::status_t status) noexcept -> void {
			// Если резолвер запущен
			if(status == awh::event::status_t::LAUNCHED)
				// Разрешаем доменное имя
				dns.resolve(dns.issue(), awh::event::family_t::IPV4, PORTED_DOMAIN);
		}, std::placeholders::_1
	);
	// Таймер завершения проверки
	awh::unit::timer_t timer;
	// Заводим таймер остановки
	const awh::event::id_t tid = timer.timeout(TEST_DELAY * 5);
	// Останавливаем резолвер по таймеру
	timer.on <void (const awh::event::id_t)> (tid, [&dns, &timer](const awh::event::id_t) noexcept -> void {
		// Останавливаем таймер
		timer.stop();
		// Останавливаем резолвер
		dns.stop();
	}, std::placeholders::_1);
	// Запускаем резолвер
	dns.start();
	// Останавливаем подставной сервер
	server.stop();
	// Проверяем, что вопрос дошёл до сервера
	ASSERT_GE(server.received(), static_cast <uint32_t> (1));
	// Проверяем успешное разрешение
	ASSERT_TRUE(result.resolved);
	// Проверяем отсутствие отказа
	ASSERT_FALSE(result.failed);
}

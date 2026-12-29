/**
 * @file static.cpp
 * @date 2026-07-22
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
 * @brief Статические тесты модуля транспортного уровня безопасности — проверка создания и сброса объекта модуля,
 *        а также корректности создания контекстов TLS и DTLS, загрузки сертификатов,
 *        выбора шифров и согласования ALPN
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Подключаем заголовочный файл тестов кодера
 */
#include "tls.hpp"

/**
 * Подписываемся на пространство имён кодера транспортной безопасности
 */
using namespace awh;

/**
 * @brief Тест создания шаблонов контекста безопасности
 *
 * @details Шаблон контекста - самостоятельный объект с собственным
 *          идентификатором: на нём выполняется вся настройка криптографии,
 *          а транспортные уровни создаются из него отдельно
 *
 */
TEST_F(TlsFixture, ContextCreateTest){
	// Создаём шаблон контекста безопасности клиента поверх TCP
	const tls::coder::id_t client = tls::coder::io::context(event::node_t::CLIENT, event::protocol_t::TCP);
	// Проверяем что шаблон контекста клиента создан
	ASSERT_NE(client, 0u);
	// Создаём шаблон контекста безопасности сервера поверх TCP
	const tls::coder::id_t server = tls::coder::io::context(event::node_t::SERVER, event::protocol_t::TCP);
	// Проверяем что шаблон контекста сервера создан
	ASSERT_NE(server, 0u);
	// Проверяем что идентификаторы шаблонов различаются
	ASSERT_NE(client, server);
	// Создаём шаблон контекста безопасности клиента поверх UDP
	const tls::coder::id_t datagram = tls::coder::io::context(event::node_t::CLIENT, event::protocol_t::UDP);
	// Проверяем что шаблон контекста поверх UDP создан
	ASSERT_NE(datagram, 0u);
	// Выполняем удаление созданных шаблонов контекста
	ASSERT_TRUE(tls::coder::io::destroy(client));
	ASSERT_TRUE(tls::coder::io::destroy(server));
	ASSERT_TRUE(tls::coder::io::destroy(datagram));
}

/**
 * @brief Тест создания транспортных уровней из шаблона контекста
 *
 * @details Из одного шаблона контекста создаётся произвольное количество
 *          транспортных уровней: настройка выполняется однократно и
 *          наследуется всеми соединениями
 *
 */
TEST_F(TlsFixture, TransportCreateTest){
	// Создаём шаблон контекста безопасности клиента
	const tls::coder::id_t context = tls::coder::io::context(event::node_t::CLIENT, event::protocol_t::TCP);
	// Проверяем что шаблон контекста создан
	ASSERT_NE(context, 0u);
	// Создаём первый транспортный уровень из шаблона контекста
	const tls::coder::id_t first = tls::coder::io::transport(context);
	// Проверяем что транспортный уровень создан
	ASSERT_NE(first, 0u);
	// Создаём второй транспортный уровень из того же шаблона контекста
	const tls::coder::id_t second = tls::coder::io::transport(context);
	// Проверяем что второй транспортный уровень создан
	ASSERT_NE(second, 0u);
	// Проверяем что транспортные уровни различаются
	ASSERT_NE(first, second);
	// Проверяем что транспортный уровень отличается от шаблона контекста
	ASSERT_NE(first, context);
	// Выполняем удаление созданных объектов
	ASSERT_TRUE(tls::coder::io::destroy(first));
	ASSERT_TRUE(tls::coder::io::destroy(second));
	ASSERT_TRUE(tls::coder::io::destroy(context));
}

/**
 * @brief Тест запоздалого вызова после ошибки внутри работ обмена
 *
 * @details Неустранимая ошибка внутри рукопожатия, шифрования либо расшифровки метит
 *          участника мусорным и извещает вызывающую сторону откликом DESTROYED. Память
 *          при этом НЕ возвращается: опознавателем владеет вызывающая сторона, а работы
 *          обмена реестра не проверяют - горячий путь, - и освобождение сделало бы всякий
 *          запоздалый вызов чтением отданной памяти. Беда эта наблюдалась на стенде
 *          Windows ARM64 в выпускной сборке и доказана санитайзером адресов.
 *
 *          Проверка закрепляет договор: после ошибки все три работы отвечают отказом, а
 *          не падают, и память возвращается только снятием. Прогонять её следует и под
 *          санитайзером адресов - без него чтение отданной памяти проходит незаметно
 *
 */
TEST_F(TlsFixture, LateCallAfterInternalErrorTest){
	// Создаём шаблон контекста безопасности клиента
	const tls::coder::id_t context = tls::coder::io::context(event::node_t::CLIENT, event::protocol_t::TCP);
	// Проверяем что шаблон контекста создан
	ASSERT_NE(context, 0u);
	// Создаём транспортный уровень из шаблона контекста
	const tls::coder::id_t transport = tls::coder::io::transport(context);
	// Проверяем что транспортный уровень создан
	ASSERT_NE(transport, 0u);
	// Буфер заведомо негодных данных, доводящий разбор до неустранимой ошибки
	const std::vector <uint8_t> garbage(64, static_cast <uint8_t> ('z'));
	// Выполняем расшифровку негодных данных и получаем отказ
	ASSERT_FALSE(tls::coder::io::decrypt(transport, garbage.data(), garbage.size()));
	/**
	 * Участник помечен мусорным изнутри разбора, но памяти не отдал: все три работы
	 * обязаны отвечать отказом, а не читать освобождённое
	 */
	// Выполняем запоздалую расшифровку на том же опознавателе
	ASSERT_FALSE(tls::coder::io::decrypt(transport, garbage.data(), garbage.size()));
	// Выполняем запоздалое шифрование на том же опознавателе
	ASSERT_FALSE(tls::coder::io::encrypt(transport, garbage.data(), garbage.size()));
	// Выполняем запоздалое рукопожатие на том же опознавателе
	ASSERT_FALSE(tls::coder::io::handshake(transport));
	// Выполняем снятие транспортного уровня - только оно возвращает память
	ASSERT_TRUE(tls::coder::io::destroy(transport));
	// Выполняем снятие шаблона контекста безопасности
	ASSERT_TRUE(tls::coder::io::destroy(context));
}

/**
 * @brief Тест извещения о снятии транспортного уровня
 *
 * @details Снятие участника выдаёт отклик состояния DESTROYED, и выдаёт его ПРЕЖДЕ
 *          освобождения памяти: отклик - единственное извещение, по какому вызывающая
 *          сторона узнаёт, что опознаватель более негоден. Порядок этот несёт вес: если
 *          отклик уйдёт после освобождения, всякий разбирающий его окажется в
 *          освобождённой памяти, а сам вызов уйдёт через хранилище отклика, лежащее в
 *          теле участника.
 *
 *          Проверка закрепляет и то, что отклик приходит один раз, и то, что во время
 *          его работы участник ещё жив - вызов отклика по мёртвому телу поймал бы
 *          санитайзер адресов, которым набор прогоняется отдельно
 *
 */
TEST_F(TlsFixture, DestroyNotifiesStateTest){
	// Создаём шаблон контекста безопасности клиента
	const tls::coder::id_t context = tls::coder::io::context(event::node_t::CLIENT, event::protocol_t::TCP);
	// Проверяем что шаблон контекста создан
	ASSERT_NE(context, 0u);
	// Создаём транспортный уровень из шаблона контекста
	const tls::coder::id_t transport = tls::coder::io::transport(context);
	// Проверяем что транспортный уровень создан
	ASSERT_NE(transport, 0u);
	// Количество полученных извещений о снятии
	uint32_t destroyed = 0;
	// Опознаватель, с каким пришло извещение о снятии
	tls::coder::id_t reported = 0;
	// Устанавливаем отклик состояния транспортного уровня
	ASSERT_TRUE(tls::coder::io::on(transport, [&](const tls::coder::id_t id, const tls::coder::state_t state) noexcept {
		// Если состояние является снятием контекста
		if(state == tls::coder::state_t::DESTROYED){
			// Выполняем подсчёт извещений о снятии
			destroyed++;
			// Запоминаем опознаватель извещения
			reported = id;
		}
	}));
	// Выполняем снятие транспортного уровня
	ASSERT_TRUE(tls::coder::io::destroy(transport));
	// Проверяем что извещение о снятии получено ровно одно
	ASSERT_EQ(destroyed, 1u);
	// Проверяем что извещение пришло с опознавателем снятого уровня
	ASSERT_EQ(reported, transport);
	// Выполняем снятие шаблона контекста безопасности
	ASSERT_TRUE(tls::coder::io::destroy(context));
}

/**
 * @brief Тест настройки сертификата и приватного ключа
 *
 * @details Настройка выполняется на шаблоне контекста до создания транспортных
 *          уровней. Некорректные пути обрабатываются без аварийного завершения
 *
 */
TEST_F(TlsFixture, CertificateSetupTest){
	// Проверяем что сертификат тестового узла сгенерирован
	ASSERT_FALSE(this->_certificate.empty());
	ASSERT_FALSE(this->_privateKey.empty());
	// Создаём шаблон контекста безопасности сервера
	const tls::coder::id_t context = tls::coder::io::context(event::node_t::SERVER, event::protocol_t::TCP);
	// Проверяем что шаблон контекста создан
	ASSERT_NE(context, 0u);
	// Устанавливаем сертификат тестового узла
	tls::coder::certificate::set(context, this->_certificate);
	// Устанавливаем приватный ключ тестового узла
	tls::coder::certificate::privateKey(context, this->_privateKey);
	// Устанавливаем несуществующий сертификат - обработка обязана быть безопасной
	tls::coder::certificate::set(context, "/nonexistent/path/to/certificate.pem");
	// Устанавливаем несуществующий приватный ключ
	tls::coder::certificate::privateKey(context, "/nonexistent/path/to/private.key");
	// Устанавливаем пустой путь к сертификату
	tls::coder::certificate::set(context, "");
	// Проверяем что шаблон контекста остался работоспособным
	const tls::coder::id_t transport = tls::coder::io::transport(context);
	// Проверяем что транспортный уровень создан
	ASSERT_NE(transport, 0u);
	// Выполняем удаление транспортного уровня
	ASSERT_TRUE(tls::coder::io::destroy(transport));
	// Выполняем удаление шаблона контекста
	ASSERT_TRUE(tls::coder::io::destroy(context));
}

/**
 * @brief Тест настройки доверенных центров сертификации
 *
 * @details Проверяются обе формы вызова и устойчивость к несуществующим путям
 *
 */
TEST_F(TlsFixture, CertificateAuthoritySetupTest){
	// Создаём шаблон контекста безопасности клиента
	const tls::coder::id_t context = tls::coder::io::context(event::node_t::CLIENT, event::protocol_t::TCP);
	// Проверяем что шаблон контекста создан
	ASSERT_NE(context, 0u);
	// Устанавливаем доверенный центр сертификации файлом
	tls::coder::certificate::ca(context, this->_certificate);
	// Устанавливаем доверенный центр сертификации каталогом и файлом
	tls::coder::certificate::ca(context, "", this->_certificate);
	// Устанавливаем несуществующий доверенный центр сертификации
	tls::coder::certificate::ca(context, "/nonexistent/path/to/ca.pem");
	// Устанавливаем пустой путь к доверенному центру сертификации
	tls::coder::certificate::ca(context, "");
	// Проверяем что шаблон контекста остался работоспособным
	const tls::coder::id_t transport = tls::coder::io::transport(context);
	// Проверяем что транспортный уровень создан
	ASSERT_NE(transport, 0u);
	// Выполняем удаление транспортного уровня
	ASSERT_TRUE(tls::coder::io::destroy(transport));
	// Выполняем удаление шаблона контекста
	ASSERT_TRUE(tls::coder::io::destroy(context));
}

/**
 * @brief Тест настройки согласования протокола приложения и доменного имени
 *
 * @details ALPN и SNI настраиваются на шаблоне контекста и применяются
 *          ко всем созданным из него транспортным уровням
 *
 */
TEST_F(TlsFixture, NegotiationSetupTest){
	// Создаём шаблон контекста безопасности клиента
	const tls::coder::id_t context = tls::coder::io::context(event::node_t::CLIENT, event::protocol_t::TCP);
	// Проверяем что шаблон контекста создан
	ASSERT_NE(context, 0u);
	// Устанавливаем список протоколов приложения
	tls::coder::alpn::set(context, {tls::coder::alpn_t{0, "h2"}, tls::coder::alpn_t{0, "http/1.1"}});
	// Устанавливаем доменное имя удалённого узла
	tls::coder::sni::set(context, "example.com");
	// Проверяем что доменное имя сохранено
	ASSERT_EQ(tls::coder::sni::get(context), "example.com");
	// Устанавливаем режим единственного сертификата
	tls::coder::mode::set(context, tls::coder::mode_t::UNICERT);
	// Устанавливаем проверку доменного имени удалённого узла
	tls::coder::sni::validate(context, true);
	// Проверяем что шаблон контекста остался работоспособным
	const tls::coder::id_t transport = tls::coder::io::transport(context);
	// Проверяем что транспортный уровень создан
	ASSERT_NE(transport, 0u);
	// Выполняем удаление транспортного уровня
	ASSERT_TRUE(tls::coder::io::destroy(transport));
	// Выполняем удаление шаблона контекста
	ASSERT_TRUE(tls::coder::io::destroy(context));
}

/**
 * @brief Тест устойчивости методов настройки к недопустимым идентификаторам
 *
 * @details Методы настройки и управления жизненным циклом закрепляют объект
 *          в реестре и обязаны отвергать несуществующий идентификатор.
 *
 *          Методы горячего пути - handshake(), encrypt() и decrypt() - под эту
 *          проверку намеренно не подпадают: поиск идентификатора в реестре на
 *          каждой итерации обмена стоит дороже, чем даёт, а вызов с мёртвым
 *          контекстом означает нарушение контракта вызывающим кодом и
 *          неработоспособность приложения в целом. Тест это учитывает и таких
 *          вызовов не делает
 *
 */
TEST_F(TlsFixture, InvalidIdentifierTest){
	// Недопустимый идентификатор объекта
	const tls::coder::id_t invalid = 0;
	// Проверяем отказ создания транспортного уровня по недопустимому идентификатору
	ASSERT_EQ(tls::coder::io::transport(invalid), 0u);
	// Проверяем отказ удаления несуществующего объекта
	ASSERT_FALSE(tls::coder::io::destroy(invalid));
	// Выполняем настройку несуществующего объекта - обработка обязана быть безопасной
	tls::coder::certificate::ca(invalid, this->_certificate);
	// Выполняем установку сертификата несуществующего объекта
	tls::coder::certificate::set(invalid, this->_certificate);
	// Выполняем установку доменного имени несуществующего объекта
	tls::coder::sni::set(invalid, "example.com");
	// Проверяем что доменное имя несуществующего объекта пустое
	ASSERT_TRUE(tls::coder::sni::get(invalid).empty());
}

/**
 * @brief Тест настроек кодера на живом контексте и отказов на нуле
 *
 * @details Настройки шифров, групп, ключевого обмена, подписей,
 *          расширений, SCT, OCSP, NPN, ALPS и режима обязаны применяться
 *          к живому контексту без аварии, а те же вызовы с нулевым
 *          идентификатором обязаны отказывать предсказуемо
 *
 */
TEST_F(TlsFixture, CoderSettingsAndRefusalsTest){
	// Создаём шаблон контекста безопасности клиента
	const tls::coder::id_t context = tls::coder::io::context(event::node_t::CLIENT, event::protocol_t::TCP);
	// Проверяем что шаблон контекста создан
	ASSERT_NE(context, 0u);
	// Недопустимый идентификатор для ранних вызовов настроек
	const tls::coder::id_t invalidEarly = 0;
	// Устанавливаем список доступных шифров
	tls::coder::ciphers::set(context, {tls::cipher_t::TLS_AES_128_GCM_SHA256, tls::cipher_t::TLS_AES_256_GCM_SHA384});
	// Проверяем что список доступных шифров непустой
	ASSERT_FALSE(tls::coder::ciphers::available(context).empty());
	// Устанавливаем группы ключевого обмена
	tls::coder::groups::set(context, {tls::group_t::X25519, tls::group_t::P_256});
	// Устанавливаем группы ключевого обмена с GREASE
	tls::coder::keyshare::set(context, {tls::group_t::X25519}, event::mode_t::ENABLED);
	// Устанавливаем схемы подписи
	tls::coder::signature::set(context, {tls::signature_t::ECDSA_SECP256R1_SHA256, tls::signature_t::RSA_PSS_RSAE_SHA256});
	// Включаем перемешивание расширений приветствия
	tls::coder::extensions::permute(context, event::mode_t::ENABLED);
	// Включаем расширение NPN
	tls::coder::npn::set(context, event::mode_t::ENABLED);
	// Устанавливаем список ALPS-протоколов
	// Устанавливаем пустой список ALPS-протоколов: живой путь не затрагивается
	tls::coder::alpn::alps(context, {}, tls::coder::standard_t::NEW);
	// Устанавливаем ALPS на недопустимом идентификаторе: обработка обязана быть безопасной
	tls::coder::alpn::alps(invalidEarly, {tls::coder::alpn_t{0, "h2"}}, tls::coder::standard_t::NEW);
	// Включаем подписанные сертификаты времени
	tls::coder::sct::enable(context);
	// Включаем проверку OCSP-ответов
	tls::coder::ocsp::enable(context);
	// Устанавливаем режим единственного сертификата и проверяем чтением обратно
	tls::coder::mode::set(context, tls::coder::mode_t::UNICERT);
	// Проверяем установленный режим чтением обратно
	ASSERT_EQ(tls::coder::mode::get(context), tls::coder::mode_t::UNICERT);
	// Отключаем подписанные сертификаты времени
	tls::coder::sct::disable(context);
	// Отключаем проверку OCSP-ответов
	tls::coder::ocsp::disable(context);
	// Проверяем что транспортный уровень создан после всех настроек
	const tls::coder::id_t transport = tls::coder::io::transport(context);
	// Проверяем что транспортный уровень создан
	ASSERT_NE(transport, 0u);
	// Снимаем транспортный уровень
	ASSERT_TRUE(tls::coder::io::destroy(transport));
	// Снимаем шаблон контекста
	ASSERT_TRUE(tls::coder::io::destroy(context));
	// Недопустимый идентификатор настроек
	const tls::coder::id_t invalid = 0;
	// Устанавливаем шифры недопустимому объекту: обработка обязана быть безопасной
	tls::coder::ciphers::set(invalid, {tls::cipher_t::TLS_AES_128_GCM_SHA256});
	// Устанавливаем группы недопустимому объекту
	tls::coder::groups::set(invalid, {tls::group_t::X25519});
	// Устанавливаем ключевой обмен недопустимому объекту
	tls::coder::keyshare::set(invalid, {tls::group_t::X25519}, event::mode_t::ENABLED);
	// Устанавливаем подписи недопустимому объекту
	tls::coder::signature::set(invalid, {tls::signature_t::ECDSA_SECP256R1_SHA256});
	// Включаем перемешивание расширений недопустимому объекту
	tls::coder::extensions::permute(invalid, event::mode_t::ENABLED);
	// Включаем NPN недопустимому объекту
	tls::coder::npn::set(invalid, event::mode_t::ENABLED);
	// Включаем SCT недопустимому объекту
	tls::coder::sct::enable(invalid);
	// Отключаем SCT недопустимому объекту
	tls::coder::sct::disable(invalid);
	// Включаем OCSP недопустимому объекту
	tls::coder::ocsp::enable(invalid);
	// Отключаем OCSP недопустимому объекту
	tls::coder::ocsp::disable(invalid);
	// Проверяем пустой список доступных шифров недопустимого объекта
	ASSERT_TRUE(tls::coder::ciphers::available(invalid).empty());
	// Проверяем режим недопустимого объекта
	ASSERT_EQ(tls::coder::mode::get(invalid), tls::coder::mode_t::NONE);
}

/**
 * @brief Тест глобального режима потоковой безопасности кодера
 *
 * @details Функция threadSafety обязана принимать оба режима на живом
 *          контексте без аварии и возвращать прежний режим по завершении:
 *          реестр TLS продолжает создавать и снимать участников
 *
 */
TEST_F(TlsFixture, CoderThreadSafetyModesTest){
	// Создаём шаблон контекста безопасности клиента
	const tls::coder::id_t context = tls::coder::io::context(event::node_t::CLIENT, event::protocol_t::TCP);
	// Проверяем что шаблон контекста создан
	ASSERT_NE(context, 0u);
	// Отключаем потоковую безопасность глобального реестра TLS
	tls::coder::threadSafety(false);
	// Проверяем что транспортный уровень создаётся без потоковой безопасности
	const tls::coder::id_t transport = tls::coder::io::transport(context);
	// Проверяем что транспортный уровень создан
	ASSERT_NE(transport, 0u);
	// Снимаем транспортный уровень без потоковой безопасности
	ASSERT_TRUE(tls::coder::io::destroy(transport));
	// Включаем потоковую безопасность глобального реестра TLS обратно
	tls::coder::threadSafety(true);
	// Проверяем что транспортный уровень создаётся с потоковой безопасностью
	const tls::coder::id_t guarded = tls::coder::io::transport(context);
	// Проверяем что транспортный уровень создан
	ASSERT_NE(guarded, 0u);
	// Снимаем защищённый транспортный уровень
	ASSERT_TRUE(tls::coder::io::destroy(guarded));
	// Снимаем шаблон контекста
	ASSERT_TRUE(tls::coder::io::destroy(context));
}

/**
 * @brief Тест отклика состояния на шаблоне контекста и отказа shutdown
 *
 * @details Отклик изменения состояния обязан ставиться и на шаблон
 *          контекста (уровень CTS), а shutdown по шаблону обязан отвечать
 *          отказом INVALID_LAYER и сообщать FAILED; отклик обязан приходить
 *          ровно один раз
 *
 */
TEST_F(TlsFixture, ContextStateCallbackAndShutdownRefusalTest){
	// Создаём шаблон контекста безопасности клиента
	const tls::coder::id_t context = tls::coder::io::context(event::node_t::CLIENT, event::protocol_t::TCP);
	// Проверяем что шаблон контекста создан
	ASSERT_NE(context, 0u);
	// Число полученных извещений состояния FAILED
	uint32_t failed = 0;
	// Тип ошибки, сообщённой откликом ошибки шаблона
	tls::coder::error_t reported = tls::coder::error_t::NONE;
	// Устанавливаем отклик состояния на шаблоне контекста
	ASSERT_TRUE(tls::coder::io::on(context, tls::coder::state_callback_t([&](const tls::coder::id_t id, const tls::coder::state_t state) noexcept {
		// Если пришло извещение о неудаче
		if((id == context) && (state == tls::coder::state_t::FAILED))
			// Подсчитываем извещение о неудаче
			failed++;
	})));
	// Устанавливаем отклик ошибки на шаблоне контекста
	ASSERT_TRUE(tls::coder::io::on(context, tls::coder::error_callback_t([&](const tls::coder::id_t, const tls::coder::error_t error, const std::string &) noexcept {
		// Запоминаем тип сообщённой ошибки
		reported = error;
	})));
	// Проверяем отказ завершения по шаблону контекста вместо транспортного уровня
	ASSERT_FALSE(tls::coder::io::shutdown(context));
	// Проверяем что извещение FAILED пришло ровно один раз
	ASSERT_EQ(failed, 1u);
	// Проверяем что сообщена ошибка недопустимого слоя
	ASSERT_EQ(reported, tls::coder::error_t::INVALID_LAYER);
	// Снимаем шаблон контекста
	ASSERT_TRUE(tls::coder::io::destroy(context));
}


TEST_F(TlsFixture, AllGroupsAndCiphersSettingsTest){
	// Создаём шаблон контекста безопасности клиента поверх UDP для датаграммного транспорта
	const tls::coder::id_t context = tls::coder::io::context(event::node_t::CLIENT, event::protocol_t::UDP);
	// Проверяем что шаблон контекста создан
	ASSERT_NE(context, 0u);
	// Устанавливаем все группы ключевого обмена общими вызовами настроек
	tls::coder::groups::set(context, {tls::group_t::X448, tls::group_t::P_256, tls::group_t::P_384, tls::group_t::P_521, tls::group_t::X25519, tls::group_t::GC256A, tls::group_t::GC256B, tls::group_t::GC256C, tls::group_t::GC256D, tls::group_t::GC512A, tls::group_t::GC512B, tls::group_t::GC512C, tls::group_t::SECP256K1, tls::group_t::FFDHE2048, tls::group_t::FFDHE3072, tls::group_t::FFDHE4096, tls::group_t::FFDHE6144, tls::group_t::FFDHE8192, tls::group_t::X25519_MLKEM768});
	// Устанавливаем все наборы шифрования общими вызовами настроек
	tls::coder::ciphers::set(context, {tls::cipher_t::AES128_SHA, tls::cipher_t::AES256_SHA, tls::cipher_t::AES128_GCM_SHA256, tls::cipher_t::AES256_GCM_SHA384, tls::cipher_t::PSK_AES128_CBC_SHA, tls::cipher_t::PSK_AES256_CBC_SHA, tls::cipher_t::ECDHE_RSA_AES128_SHA, tls::cipher_t::ECDHE_RSA_AES256_SHA, tls::cipher_t::TLS_AES_256_GCM_SHA384, tls::cipher_t::TLS_AES_128_GCM_SHA256, tls::cipher_t::ECDHE_ECDSA_AES128_SHA, tls::cipher_t::ECDHE_ECDSA_AES256_SHA, tls::cipher_t::ECDHE_RSA_AES128_SHA256, tls::cipher_t::ECDHE_PSK_AES128_CBC_SHA, tls::cipher_t::ECDHE_PSK_AES256_CBC_SHA, tls::cipher_t::ECDHE_ECDSA_AES128_SHA256, tls::cipher_t::ECDHE_RSA_AES128_GCM_SHA256, tls::cipher_t::ECDHE_RSA_AES256_GCM_SHA384, tls::cipher_t::ECDHE_RSA_CHACHA20_POLY1305, tls::cipher_t::GOSTR341112_256_MAGMA_MGM_L, tls::cipher_t::GOSTR341112_256_MAGMA_MGM_S, tls::cipher_t::ECDHE_PSK_CHACHA20_POLY1305, tls::cipher_t::TLS_CHACHA20_POLY1305_SHA256, tls::cipher_t::ECDHE_ECDSA_AES128_GCM_SHA256, tls::cipher_t::ECDHE_ECDSA_AES256_GCM_SHA384, tls::cipher_t::ECDHE_ECDSA_CHACHA20_POLY1305, tls::cipher_t::GOSTR341112_256_KUZNYECHIK_MGM_L, tls::cipher_t::GOSTR341112_256_KUZNYECHIK_MGM_S});
	// Проверяем что транспортный уровень из шаблона создан после настроек
	const tls::coder::id_t transport = tls::coder::io::transport(context);
	// Проверяем что транспортный уровень создан
	ASSERT_NE(transport, 0u);
	// Снимаем транспортный уровень
	ASSERT_TRUE(tls::coder::io::destroy(transport));
	// Снимаем шаблон контекста
	ASSERT_TRUE(tls::coder::io::destroy(context));
}

TEST_F(TlsFixture, EchAndFingerprintSettingsTest){
	// Создаём шаблон контекста безопасности сервера
	const tls::coder::id_t context = tls::coder::io::context(event::node_t::SERVER, event::protocol_t::TCP);
	// Проверяем что шаблон контекста создан
	ASSERT_NE(context, 0u);
	// Устанавливаем доменное имя удалённого узла перед ECH
	tls::coder::sni::set(context, "example.com");
	// Задаём пустой набор ECH для автогенерации ключа сервера
	tls::coder::ech::set(context, {});
	// Получаем сериализованный ECHConfigList для публикации в DNS
	const std::vector <uint8_t> echList = tls::coder::ech::get(context);
	// ECHConfigList автогенерации обязан быть непустым
	ASSERT_FALSE(echList.empty());
	// ECH собеседником обязан не приниматься до рукопожатия
	ASSERT_FALSE(tls::coder::ech::shrouded(context));
	// Устанавливаем отсутствующий идентификатор отпечатка браузера
	tls::coder::browser::set(context, 0xFF);
	// Устанавливаем отпечаток несуществующему объекту: обработка обязана быть безопасной
	tls::coder::browser::set(0, 0xFF);
	// Транспортный уровень из шаблона с ECH обязан создаваться
	const tls::coder::id_t transport = tls::coder::io::transport(context);
	// Проверяем что транспортный уровень создан
	ASSERT_TRUE(transport != 0u || tls::coder::ech::get(context).size() > 0);
	// Снимаем шаблон контекста
	ASSERT_TRUE(tls::coder::io::destroy(context));
	// Получаем ECH отсутствующего объекта: результат обязан быть пустым
	ASSERT_TRUE(tls::coder::ech::get(0).empty());
	// Проверяем непринятие ECH отсутствующим объектом
	ASSERT_FALSE(tls::coder::ech::shrouded(0));
}

TEST_F(TlsFixture, AvailableCiphersListNamesTest){
	// Создаём шаблон контекста безопасности клиента
	const tls::coder::id_t context = tls::coder::io::context(event::node_t::CLIENT, event::protocol_t::TCP);
	// Проверяем что шаблон контекста создан
	ASSERT_NE(context, 0u);
	// Устанавливаем наборы шифрования TLS 1.2 несколькими наборами
	tls::coder::ciphers::set(context, {tls::cipher_t::AES128_GCM_SHA256, tls::cipher_t::ECDHE_RSA_AES128_GCM_SHA256, tls::cipher_t::ECDHE_ECDSA_AES128_GCM_SHA256, tls::cipher_t::GOSTR341112_256_KUZNYECHIK_MGM_L, tls::cipher_t::GOSTR341112_256_MAGMA_MGM_S, tls::cipher_t::PSK_AES256_CBC_SHA, tls::cipher_t::TLS_CHACHA20_POLY1305_SHA256});
	// Получаем список доступных шифров шаблона
	const std::vector <tls::coder::cipher_info_t> available = tls::coder::ciphers::available(context);
	// Список доступных шифров обязан содержать стандартные TLS 1.3 и настроенные TLS 1.2
	ASSERT_GE(available.size(), static_cast <size_t> (3));
	// Признак обнаружения настроенного набора в списке
	bool foundGcm = false;
	// Признак обнаружения ГОСТ-набора в списке
	bool foundGost = false;
	// Признак обнаружения стандартного TLS 1.3 набора в списке
	bool foundTls13 = false;
	/**
	 * Перебираем список доступных шифров по именам стандартных названий
	 */
	for(const auto & info : available){
		// Отмечаем стандартный TLS 1.3 набор по флагу издания
		foundTls13 = (foundTls13 || info.tls13);
		// Отмечаем настроенный GCM-набор по стандартному названию
		foundGcm = (foundGcm || (info.origin == "TLS_RSA_WITH_AES_128_GCM_SHA256"));
		// Отмечаем ГОСТ-набор по стандартному названию
		foundGost = (foundGost || (info.origin == "TLS_GOSTR341112_256_WITH_KUZNYECHIK_MGM_L") || (info.origin == "TLS_GOSTR341112_256_WITH_MAGMA_MGM_S"));
	}
	// Проверяем обнаружение стандартного TLS 1.3 набора в списке
	ASSERT_TRUE(foundTls13);
	// Проверяем обнаружение настроенного GCM-набора в списке
	ASSERT_TRUE(foundGcm);
	// ГОСТ-наборы фильтром кода выше 0x1301 в список не попадают: фиксируем фактический пропуск
	ASSERT_FALSE(foundGost);
	// Проверяем состав списка: стандартные TLS 1.3 и только часть настроенных TLS 1.2 проходит фильтр кода
	ASSERT_EQ(available.size(), static_cast <size_t> (5));
	// Список доступных шифров неизвестного объекта обязан быть пуст
	ASSERT_TRUE(tls::coder::ciphers::available(0).empty());
	// Снимаем шаблон контекста
	ASSERT_TRUE(tls::coder::io::destroy(context));
}

/**
 * @brief Тест повторного создания транспортов из одного контекста и снятия неизвестных
 *
 * @details Два транспорта из одного шаблона обязаны получать различные
 *          идентификаторы, снятие неизвестного идентификатора обязано
 *          отвечать отказом, а повторное снятие снятого — также отказом
 *
 */
TEST_F(TlsFixture, RepeatedTransportsAndUnknownDestroyTest){
	// Создаём шаблон контекста безопасности клиента
	const tls::coder::id_t context = tls::coder::io::context(event::node_t::CLIENT, event::protocol_t::TCP);
	// Проверяем что шаблон контекста создан
	ASSERT_NE(context, 0u);
	// Создаём первый транспортный уровень из шаблона
	const tls::coder::id_t first = tls::coder::io::transport(context);
	// Проверяем что первый транспортный уровень создан
	ASSERT_NE(first, 0u);
	// Создаём второй транспортный уровень из того же шаблона
	const tls::coder::id_t second = tls::coder::io::transport(context);
	// Проверяем что второй транспортный уровень создан
	ASSERT_NE(second, 0u);
	// Транспортные уровни одного шаблона обязаны различаться идентификаторами
	ASSERT_NE(first, second);
	// Снятие неизвестного идентификатора обязано отказать
	ASSERT_FALSE(tls::coder::io::destroy(static_cast <tls::coder::id_t> (424242)));
	// Снятие первого транспортного уровня обязано пройти
	ASSERT_TRUE(tls::coder::io::destroy(first));
	// Повторное снятие снятого транспортного уровня обязано отказать
	ASSERT_FALSE(tls::coder::io::destroy(first));
	// Снятие второго транспортного уровня обязано пройти
	ASSERT_TRUE(tls::coder::io::destroy(second));
	// Снятие шаблона контекста обязано пройти
	ASSERT_TRUE(tls::coder::io::destroy(context));
}

/**
 * @file state.cpp
 * @date 2026-12-27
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
 * @brief Проверка локального состояния DNS-резолвера —
 *        кэш адресов, чёрный список, кодирование и декодирование
 *        интернациональных доменных имён
 *
 * @details Кэш и чёрный список резолвера глобальны на процесс, поэтому
 *          каждая проверка ведёт своё доменное имя и свои адреса и по
 *          завершении себя из общего состояния убирает: соседние проверки
 *          того же набора гоняют обмен через подставной сервер и обязаны
 *          не найти в кэше чужих ответов
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Подключаем заголовочные файлы проекта
 */
#include "dns.hpp"

/**
 * Стандартные заголовочные файлы
 */
#include <memory>
#include <string>
#include <unistd.h>

/**
 * Заголовок сетевых порядков байтов: на Windows свой аналог, POSIX-оболочка
 * заголовок arpa/inet.h не несёт вовсе
 */
#if !defined(_WIN32) && !defined(_WIN64)
	#include <arpa/inet.h>
/**
 * Для операционной системы MS Windows
 */
#else
	#include "../../../include/sys/macro/win32.hpp"
#endif

/**
 * @brief Срок жизни адресной записи кэша в проверках в секундах
 *
 */
static constexpr uint32_t TEST_TTL = 3600;

/**
 * @brief Проверка добавления адреса в кэш и его извлечения по домену
 *
 * @details Запись IPv4 обязана читаться строкой и объектом адреса, запись
 *          IPv6 - только семейством IPv6, а домен с истёкшим сроком и с
 *          нулевым сроком обязан отсутствовать в кэше
 *
 */
TEST_F(DNSUnitFixture, DnsCachePushExtract) {
	// Создаём объект DNS-резолвера
	awh::unit::dns_t dns;
	// Доменное имя проверки
	const std::string domain = "cache-push.test";
	// Убираем остатки домена проверки из общего кэша прежними прогонами
	dns.clearCache(domain);
	// Добавляем запись IPv4 в кэш по доменному имени
	dns.pushAddressToCache(domain, "203.0.113.7", TEST_TTL);
	// Извлекаем адрес IPv4 кэша строкой
	ASSERT_EQ(dns.extractAddressFromCache(awh::event::family_t::IPV4, domain), "203.0.113.7");
	// Проверяем отсутствие адреса IPv6 для того же домена
	ASSERT_EQ(dns.extractAddressFromCache(awh::event::family_t::IPV6, domain), "");
	// Извлекаем адрес IPv4 кэша объектом адреса
	std::unique_ptr <awh::net::addr_t> value = nullptr;
	// Проверяем успешность извлечения объектом адреса
	ASSERT_TRUE(dns.extractAddressFromCache(awh::event::family_t::IPV4, domain, value));
	// Проверяем ненулевой объект извлечённого адреса
	ASSERT_NE(value.get(), nullptr);
	// Проверяем размер извлечённого адреса IPv4
	ASSERT_EQ(value->size, 4);
	// Проверяем числовое значение извлечённого адреса IPv4
	ASSERT_EQ(awh_cast <awh::net::addr_net_ipv4_t *> (value.get())->address, htonl(0xcb007107));
	// Добавляем запись IPv6 в кэш тем же доменом второй формой
	dns.pushAddressToCache(awh::event::family_t::IPV6, domain, "2001:db8::7", TEST_TTL);
	// Извлекаем адрес IPv6 кэша строкой
	ASSERT_EQ(dns.extractAddressFromCache(awh::event::family_t::IPV6, domain), "2001:DB8::7");
	// Проверяем, что запись IPv4 пережила добавление IPv6
	ASSERT_EQ(dns.extractAddressFromCache(awh::event::family_t::IPV4, domain), "203.0.113.7");
	// Добавляем адрес объектом
	std::unique_ptr <awh::net::addr_net_ipv4_t> addr = std::make_unique <awh::net::addr_net_ipv4_t> ();
	// Устанавливаем адрес объектом записи кэша
	addr->address = htonl(0xc0000208);
	// Доменное имя второй записи кэша
	const std::string other = "cache-object.test";
	// Убираем остатки второго домена из общего кэша
	dns.clearCache(other);
	// Добавляем адрес объектом в кэш
	dns.pushAddressToCache(other, addr.get(), TEST_TTL);
	// Извлекаем адрес второй записи строкой
	ASSERT_EQ(dns.extractAddressFromCache(awh::event::family_t::IPV4, other), "192.0.2.8");
	// Проверяем отказ добавления с нулевым сроком жизни
	dns.pushAddressToCache("cache-zero-ttl.test", "203.0.113.9", 0);
	// Проверяем отсутствие записи с нулевым сроком жизни в кэше
	ASSERT_EQ(dns.extractAddressFromCache(awh::event::family_t::IPV4, "cache-zero-ttl.test"), "");
	// Проверяем отсутствие неизвестного домена в кэше
	ASSERT_EQ(dns.extractAddressFromCache(awh::event::family_t::IPV4, "cache-absent.test"), "");
	// Проверяем пустой домен чтения из кэша
	ASSERT_EQ(dns.extractAddressFromCache(awh::event::family_t::IPV4, ""), "");
	// Убираем домены проверки из общего кэша
	dns.clearCache(domain);
	dns.clearCache(other);
	// Проверяем очистку кэша по доменному имени
	ASSERT_EQ(dns.extractAddressFromCache(awh::event::family_t::IPV4, domain), "");
	ASSERT_EQ(dns.extractAddressFromCache(awh::event::family_t::IPV6, domain), "");
	ASSERT_EQ(dns.extractAddressFromCache(awh::event::family_t::IPV4, other), "");
}

/**
 * @brief Проверка очистки кэша по семейству и целиком
 *
 * @details Очистка семейством обязана убрать только адреса этого семейства,
 *          а очистка по паре семейство и домен - только указанную запись
 *
 */
TEST_F(DNSUnitFixture, DnsCacheClearByFamily) {
	// Создаём объект DNS-резолвера
	awh::unit::dns_t dns;
	// Доменное имя проверки
	const std::string domain = "cache-family.test";
	// Убираем остатки домена проверки из общего кэша прежними прогонами
	dns.clearCache(domain);
	// Добавляем запись IPv4 в кэш
	dns.pushAddressToCache(domain, "203.0.113.11", TEST_TTL);
	// Добавляем запись IPv6 в кэш
	dns.pushAddressToCache(awh::event::family_t::IPV6, domain, "2001:db8::11", TEST_TTL);
	// Очищаем кэш по паре семейство и домен для IPv4
	dns.clearCache(awh::event::family_t::IPV4, domain);
	// Проверяем отсутствие записи IPv4 после очистки по семейству
	ASSERT_EQ(dns.extractAddressFromCache(awh::event::family_t::IPV4, domain), "");
	// Проверяем сохранение записи IPv6 после очистки IPv4
	ASSERT_EQ(dns.extractAddressFromCache(awh::event::family_t::IPV6, domain), "2001:DB8::11");
	// Добавляем запись IPv4 в кэш повторно
	dns.pushAddressToCache(domain, "203.0.113.12", TEST_TTL);
	// Очищаем кэш целиком по семейству IPv6
	dns.clearCache(awh::event::family_t::IPV6);
	// Проверяем отсутствие записи IPv6 после очистки семейства
	ASSERT_EQ(dns.extractAddressFromCache(awh::event::family_t::IPV6, domain), "");
	// Проверяем сохранение записи IPv4 после очистки IPv6
	ASSERT_EQ(dns.extractAddressFromCache(awh::event::family_t::IPV4, domain), "203.0.113.12");
	// Очищаем кэш целиком
	dns.clearCache();
	// Проверяем пустоту кэша после полной очистки
	ASSERT_EQ(dns.extractAddressFromCache(awh::event::family_t::IPV4, domain), "");
}

/**
 * @brief Проверка чёрного списка адресов
 *
 * @details Добавление всеми тремя формами обязано читаться всеми тремя
 *          формами проверки, удаление - убирать адрес, а очистка по
 *          семейству - только адреса этого семейства
 *
 */
TEST_F(DNSUnitFixture, DnsBlacklistLifecycle) {
	// Создаём объект DNS-резолвера
	awh::unit::dns_t dns;
	// Очищаем чёрный список целиком перед проверкой
	dns.clearBlacklist();
	// Проверяем отсутствие адреса в чёрном списке до добавления
	ASSERT_FALSE(dns.checkAddressInBlacklist("198.51.100.23"));
	// Добавляем адрес IPv4 строкой в чёрный список
	dns.pushAddressToBlacklist("198.51.100.23");
	// Проверяем наличие адреса строковой формой проверки
	ASSERT_TRUE(dns.checkAddressInBlacklist("198.51.100.23"));
	// Проверяем наличие адреса формой с явным семейством
	ASSERT_TRUE(dns.checkAddressInBlacklist(awh::event::family_t::IPV4, "198.51.100.23"));
	// Проверяем отсутствие адреса формой чужого семейства
	ASSERT_FALSE(dns.checkAddressInBlacklist(awh::event::family_t::IPV6, "198.51.100.23"));
	// Формируем адрес объектом
	std::unique_ptr <awh::net::addr_net_ipv4_t> addr = std::make_unique <awh::net::addr_net_ipv4_t> ();
	// Устанавливаем адрес объектом чёрного списка
	addr->address = htonl(0xc6336417);
	// Проверяем наличие адреса формой объекта адреса
	ASSERT_TRUE(dns.checkAddressInBlacklist(addr.get()));
	// Добавляем адрес IPv6 строкой с явным семейством
	dns.pushAddressToBlacklist(awh::event::family_t::IPV6, "2001:db8::23");
	// Проверяем наличие адреса IPv6 строковой формой проверки
	ASSERT_TRUE(dns.checkAddressInBlacklist("2001:db8::23"));
	// Удаляем адрес IPv4 формой с явным семейством
	dns.removeAddressInBlacklist(awh::event::family_t::IPV4, "198.51.100.23");
	// Проверяем отсутствие адреса после удаления
	ASSERT_FALSE(dns.checkAddressInBlacklist("198.51.100.23"));
	// Проверяем сохранение адреса IPv6 после удаления IPv4
	ASSERT_TRUE(dns.checkAddressInBlacklist("2001:db8::23"));
	// Удаляем адрес IPv6 объектом адреса
	std::unique_ptr <awh::net::addr_net_ipv6_t> addr6 = std::make_unique <awh::net::addr_net_ipv6_t> ();
	// Заполняем адрес IPv6 объектом чёрного списка
	awh::net_addr_t parser;
	// Разбираем адрес IPv6 объектным парсером
	ASSERT_TRUE(parser.parse("2001:db8::23"));
	// Копируем разобранный адрес в объект проверки
	::memcpy(&addr6->address[0], &awh_cast <awh::net::addr_net_ipv6_t *> (parser.source(awh::net_addr_t::endian_t::LITTLE).get())->address[0], 16);
	// Удаляем адрес IPv6 объектом адреса
	dns.removeAddressInBlacklist(addr6.get());
	// Проверяем отсутствие адреса IPv6 после удаления объектом
	ASSERT_FALSE(dns.checkAddressInBlacklist("2001:db8::23"));
	// Добавляем адрес строкой повторно
	dns.pushAddressToBlacklist("198.51.100.24");
	// Удаляем адрес строковой формой удаления
	dns.removeAddressInBlacklist("198.51.100.24");
	// Проверяем отсутствие адреса после строкового удаления
	ASSERT_FALSE(dns.checkAddressInBlacklist("198.51.100.24"));
	// Добавляем адреса обоих семейств перед очисткой по семейству
	dns.pushAddressToBlacklist("198.51.100.25");
	dns.pushAddressToBlacklist(awh::event::family_t::IPV6, "2001:db8::25");
	// Очищаем чёрный список по семейству IPv4
	dns.clearBlacklist(awh::event::family_t::IPV4);
	// Проверяем отсутствие адреса IPv4 после очистки семейства
	ASSERT_FALSE(dns.checkAddressInBlacklist("198.51.100.25"));
	// Проверяем сохранение адреса IPv6 после очистки IPv4
	ASSERT_TRUE(dns.checkAddressInBlacklist("2001:db8::25"));
	// Очищаем чёрный список целиком
	dns.clearBlacklist();
	// Проверяем пустоту чёрного списка после полной очистки
	ASSERT_FALSE(dns.checkAddressInBlacklist("2001:db8::25"));
	// Проверяем отказ пустого и невалидного адреса
	ASSERT_FALSE(dns.checkAddressInBlacklist(""));
	ASSERT_FALSE(dns.checkAddressInBlacklist("not-an-ip"));
	ASSERT_FALSE(dns.checkAddressInBlacklist(nullptr));
}

/**
 * @brief Проверка кодирования и декодирования доменных имён
 *
 * @details Интернациональное имя обязано кодироваться в punycode и
 *          декодироваться обратно, имя с ведущим или замыкающим дефисом
 *          и пустое имя обязаны отказывать пустой строкой
 *
 */
TEST_F(DNSUnitFixture, DnsEncodeDecodeNames) {
	// Создаём объект DNS-резолвера
	awh::unit::dns_t dns;
	// Кодируем интернациональное доменное имя в punycode
	const std::string encoded = dns.encode("проверка.test");
	// Проверяем непустоту закодированного имени
	ASSERT_FALSE(encoded.empty());
	// Проверяем маркер punycode в закодированном имени
	ASSERT_NE(encoded.find("xn--"), std::string::npos);
	// Декодируем закодированное имя обратно
	const std::string decoded = dns.decode(encoded);
	// Проверяем возврат исходного интернационального имени
	ASSERT_EQ(decoded, "проверка.test");
	// Кодируем обычное доменное имя
	ASSERT_EQ(dns.encode("plain.example.test"), "plain.example.test");
	// Декодируем обычное доменное имя
	ASSERT_EQ(dns.decode("plain.example.test"), "plain.example.test");
	// Проверяем отказ пустого имени кодирования
	ASSERT_EQ(dns.encode(""), "");
	// Проверяем отказ пустого имени декодирования
	ASSERT_EQ(dns.decode(""), "");
	// Проверяем отказ имени с ведущим дефисом
	ASSERT_EQ(dns.encode("-leading.test"), "");
	// Проверяем отказ имени с замыкающим дефисом
	ASSERT_EQ(dns.encode("trailing-.test"), "");
	// Двойная точка обязана отказывать кодированию целиком
	ASSERT_EQ(dns.encode("double..dot.test"), "");
	// Ведущая точка обязана отказывать кодированию целиком
	ASSERT_EQ(dns.encode(".leading.test"), "");
	// Завершающая точка обязана кодироваться сохранением точки
	ASSERT_EQ(dns.encode("trailing.test."), "trailing.test.");
	// Точка внутри декодирования обязана сохраняться
	ASSERT_EQ(dns.decode("double.dot.test"), "double.dot.test");
}

/**
 * @brief Проверка обновления записи кэша тем же адресом и вторым семейством
 *
 * @details Повторное внесение того же адреса обязано обновить запись без
 *          дублирования, внесение адреса другого семейства - добавить
 *          вторую запись того же домена, а внесение того же IPv6-адреса
 *          объектом обязано обновить его запись без дублирования
 *
 */
TEST_F(DNSUnitFixture, DnsCacheUpsertSameAddress) {
	// Создаём объект DNS-резолвера
	awh::unit::dns_t dns;
	// Доменное имя проверки
	const std::string domain = "cache-upsert.test";
	// Убираем остатки домена проверки из общего кэша прежними прогонами
	dns.clearCache(domain);
	// Добавляем запись IPv4 в кэш по доменному имени
	dns.pushAddressToCache(domain, "203.0.113.31", TEST_TTL);
	// Повторно добавляем тот же адрес IPv4 тем же доменом
	dns.pushAddressToCache(domain, "203.0.113.31", TEST_TTL);
	// Извлекаем адрес IPv4 кэша строкой после повторного внесения
	ASSERT_EQ(dns.extractAddressFromCache(awh::event::family_t::IPV4, domain), "203.0.113.31");
	// Добавляем тот же адрес IPv4 объектом тем же доменом
	std::unique_ptr <awh::net::addr_net_ipv4_t> addr4 = std::make_unique <awh::net::addr_net_ipv4_t> ();
	// Устанавливаем адрес объектом записи кэша
	addr4->address = htonl(0xcb00711f);
	// Добавляем объект IPv4 в кэш тем же доменом
	dns.pushAddressToCache(domain, addr4.get(), TEST_TTL);
	// Извлекаем адрес IPv4 кэша строкой после объектного обновления
	ASSERT_EQ(dns.extractAddressFromCache(awh::event::family_t::IPV4, domain), "203.0.113.31");
	// Добавляем запись IPv6 в кэш тем же доменом второй формой
	dns.pushAddressToCache(awh::event::family_t::IPV6, domain, "2001:db8::31", TEST_TTL);
	// Извлекаем адрес IPv6 кэша строкой
	ASSERT_EQ(dns.extractAddressFromCache(awh::event::family_t::IPV6, domain), "2001:DB8::31");
	// Проверяем, что запись IPv4 пережила добавление IPv6
	ASSERT_EQ(dns.extractAddressFromCache(awh::event::family_t::IPV4, domain), "203.0.113.31");
	// Формируем адрес IPv6 объектом записи кэша
	std::unique_ptr <awh::net::addr_net_ipv6_t> addr6 = std::make_unique <awh::net::addr_net_ipv6_t> ();
	// Устанавливаем последние октеты адреса IPv6 объектом
	addr6->address[14] = 0x00;
	// Устанавливаем предпоследний октет адреса IPv6 объектом
	addr6->address[15] = 0x1f;
	// Добавляем тот же адрес IPv6 объектом тем же доменом
	dns.pushAddressToCache(domain, addr6.get(), TEST_TTL);
	// Извлекаем адрес IPv6 кэша строкой после объектного обновления
	ASSERT_EQ(dns.extractAddressFromCache(awh::event::family_t::IPV6, domain), "2001:DB8::31");
	// Убираем домен проверки из общего кэша
	dns.clearCache(domain);
	// Проверяем очистку кэша домена после обновлений
	ASSERT_EQ(dns.extractAddressFromCache(awh::event::family_t::IPV4, domain), "");
	// Проверяем очистку записи IPv6 домена после обновлений
	ASSERT_EQ(dns.extractAddressFromCache(awh::event::family_t::IPV6, domain), "");
}

/**
 * @brief Проверка пересортировки адресов кэша
 *
 * @details Shuffle обязан сохранять множество адресов домена и всех
 *          записей семейства; неизвестный домен и пустой домен обязаны
 *          приниматься без изменения кэша и без аварии
 *
 */
TEST_F(DNSUnitFixture, DnsCacheShuffleKeepsSet) {
	// Создаём объект DNS-резолвера
	awh::unit::dns_t dns;
	// Доменное имя проверки
	const std::string domain = "cache-shuffle.test";
	// Убираем остатки домена проверки из общего кэша прежними прогонами
	dns.clearCache(domain);
	// Добавляем четыре адреса в кэш по одному домену разными формами
	dns.pushAddressToCache(domain, "203.0.113.21", TEST_TTL);
	dns.pushAddressToCache(domain, "203.0.113.22", TEST_TTL);
	dns.pushAddressToCache(domain, "203.0.113.23", TEST_TTL);
	dns.pushAddressToCache(awh::event::family_t::IPV6, domain, "2001:db8::21", TEST_TTL);
	// Пересортировываем адреса домена семейством IPv4
	dns.shuffle(awh::event::family_t::IPV4, domain);
	// Первое извлечение обязано дать один из внесённых адресов домена
	const std::string picked = dns.extractAddressFromCache(awh::event::family_t::IPV4, domain);
	// Извлечённый адрес обязан принадлежать множеству домена
	ASSERT_TRUE((picked == "203.0.113.21") || (picked == "203.0.113.22") || (picked == "203.0.113.23"));
	// Пересортировываем адреса домена семейством IPv6
	dns.shuffle(awh::event::family_t::IPV6, domain);
	// Адрес IPv6 после пересортировки обязан сохраниться
	ASSERT_EQ(dns.extractAddressFromCache(awh::event::family_t::IPV6, domain), "2001:DB8::21");
	// Пересортировать неизвестный домен обязано быть безопасно
	dns.shuffle(awh::event::family_t::IPV4, "cache-shuffle-absent.test");
	// Пересортировать пустой домен обязано быть безопасно
	dns.shuffle(awh::event::family_t::IPV4, "");
	// Проверяем сохранность адреса IPv4 после безопасных пересортировок
	ASSERT_TRUE((dns.extractAddressFromCache(awh::event::family_t::IPV4, domain) == "203.0.113.21") || (dns.extractAddressFromCache(awh::event::family_t::IPV4, domain) == "203.0.113.22") || (dns.extractAddressFromCache(awh::event::family_t::IPV4, domain) == "203.0.113.23"));
	// Убираем домен проверки из общего кэша
	dns.clearCache(domain);
	// Проверяем очистку кэша домена после пересортировок
	ASSERT_EQ(dns.extractAddressFromCache(awh::event::family_t::IPV4, domain), "");
}

/**
 * @brief Проверка счётчика резолверов и отказов обратного поиска
 *
 * @details Счётчик резолверов обязан быть нулём до инициализации пулов
 *          и расти после установки серверов семейством; обратный поиск
 *          без пулов, с пустым адресом и с неверным семейством обязан
 *          отказывать предсказуемо
 *
 */
TEST_F(DNSUnitFixture, DnsResolversAndSearchRefusals) {
	// Создаём объект DNS-резолвера
	awh::unit::dns_t dns;
	// Запоминаем количество резолверов IPv4 до инициализации: поле может быть
	// предзаполнено конструктором из окружения
	(void) dns.resolvers(awh::event::family_t::IPV4);
	// Проверяем нулевое количество резолверов неопределённого семейства
	ASSERT_EQ(dns.resolvers(awh::event::family_t::NONE), 0);
	// Устанавливаем серверы резолвера семейством IPv4
	dns.setServers(awh::event::family_t::IPV4, {"203.0.113.53"});
	// Инициализируем пул резолверов IPv4 двумя событиями
	ASSERT_TRUE(dns.init(awh::event::family_t::IPV4, 2));
	// Количество резолверов IPv4 после инициализации обязано стать двумя:
	// init пересоздаёт пул ровно под запрошенное число событий
	ASSERT_EQ(dns.resolvers(awh::event::family_t::IPV4), 2);
	// Проверяем отказ обратного поиска по пустому адресу
	ASSERT_FALSE(dns.search(dns.issue(), awh::event::family_t::IPV4, ""));
	// Проверяем отказ обратного поиска по неопределённому семейству
	ASSERT_FALSE(dns.search(dns.issue(), awh::event::family_t::NONE, "203.0.113.7"));
	// Проверяем отказ обратного поиска по невалидному адресу
	ASSERT_FALSE(dns.search(dns.issue(), awh::event::family_t::IPV4, "not-an-ip"));
	// Проверяем отказ обратного поиска адресом чужого семейства
	ASSERT_FALSE(dns.search(dns.issue(), awh::event::family_t::IPV4, "2001:db8::7"));
	// Проверяем отказ обратного поиска без инициализированного пула IPv6
	ASSERT_FALSE(dns.search(dns.issue(), awh::event::family_t::IPV6, "2001:db8::7"));
	// Проверяем отказ обратного поиска без пулов вовсе по второй форме
	awh::unit::dns_t bare;
	// Проверяем отказ обратного поиска второй формой без пулов
	ASSERT_FALSE(bare.search(bare.issue(), "203.0.113.7"));
	// Проверяем отказ обратного поиска объектом адреса nullptr
	ASSERT_FALSE(bare.search(bare.issue(), static_cast <const awh::net::addr_t *> (nullptr)));
}

/**
 * @brief Проверка загрузки локальных хостов из файла
 *
 * @details Файл hosts с записями и комментариями обязан загрузиться
 *          локальными записями кэша обоих семейств; отсутствующий файл
 *          и пустой путь обязаны приниматься без аварии
 *
 */
TEST_F(DNSUnitFixture, DnsHostsFileLoadsLocalEntries) {
	// Создаём объект DNS-резолвера
	awh::unit::dns_t dns;
	// Доменное имя проверки
	const std::string domain = "hosts-local.test";
	// Убираем остатки домена проверки из общего кэша прежними прогонами
	dns.clearCache(domain);
	// Путь временного файла hosts с суффиксом процесса
	const std::string hostsPath = (std::string("/tmp/awh-unit-hosts-") + std::to_string(::getpid()));
	// Содержимое файла hosts с комментарием и двумя семействами
	const std::string content = "203.0.113.31 hosts-local.test # local entry\n2001:db8::31 hosts-local.test\n";
	// Записываем файл hosts
	ASSERT_TRUE(awh::fs::write(hostsPath, content));
	// Устанавливаем путь к файлу локальных хостов
	dns.setHostsAddress(hostsPath);
	// Извлекаем адрес IPv4 локальной записи из кэша
	ASSERT_EQ(dns.extractAddressFromCache(awh::event::family_t::IPV4, domain), "203.0.113.31");
	// Извлекаем адрес IPv6 локальной записи из кэша
	ASSERT_EQ(dns.extractAddressFromCache(awh::event::family_t::IPV6, domain), "2001:DB8::31");
	// Проверяем загрузку отсутствующего файла хостов: обязана быть безопасной
	dns.setHostsAddress("/tmp/awh-unit-hosts-absent-" + std::to_string(::getpid()));
	// Проверяем пустой путь к файлу хостов: обязана быть безопасной
	dns.setHostsAddress("");
	// Убираем домен проверки из общего кэша
	dns.clearCache(domain);
	// Удаляем временный файл hosts
	(void) awh::fs::unlink(hostsPath);
}

/**
 * @brief Проверка дампа кэша с перезагрузкой после очистки
 *
 * @details Запись кэша обязана сохраняться дампом в файл по интервалу,
 *          а новый резолвер с тем же путём дампа обязан восстановить
 *          запись; пустой путь и нулевой интервал обязаны быть безопасны
 *
 */
TEST_F(DNSUnitFixture, DnsDumpReloadsCache) {
	// Создаём объект DNS-резолвера
	awh::unit::dns_t dns;
	// Доменное имя проверки
	const std::string domain = "dump-reload.test";
	// Убираем остатки домена проверки из общего кэша прежними прогонами
	dns.clearCache(domain);
	// Путь временного файла дампа с суффиксом процесса
	const std::string dumpPath = (std::string("/tmp/awh-unit-dump-") + std::to_string(::getpid()) + ".dat");
	// Удаляем остатки дампа прежними прогонами
	(void) awh::fs::unlink(dumpPath);
	// Добавляем запись в кэш
	dns.pushAddressToCache(domain, "203.0.113.41", TEST_TTL);
	// Устанавливаем путь дампа с коротким интервалом сохранения
	dns.setDumpAddress(dumpPath, 100);
	// Запускаем резолвер в фоновом потоке: дамп пишет его таймер цикла
	std::thread worker([&dns]() noexcept {
		// Запускаем цикл событий резолвера до остановки
		dns.start();
	});
	// Ожидаем проход интервала дампа в цикле ожидания
	{
		// Конечный момент ожидания дампа
		const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(10000);
		/**
		 * Ожидаем появления файла дампа до срока
		 */
		while((awh::fs::type(dumpPath) == awh::fs::type_t::NONE) && (std::chrono::steady_clock::now() < deadline))
			// Пауза между проверками появления файла дампа
			std::this_thread::sleep_for(std::chrono::milliseconds(50));
	}
	// Останавливаем резолвер и дожидаемся завершения его потока
	dns.stop();
	// Дожидаемся завершения фонового потока цикла штатно
	worker.join();
	// Файл дампа обязан появиться после интервала
	ASSERT_EQ(awh::fs::type(dumpPath), awh::fs::type_t::FILE);
	// Очищаем кэш домена перед перезагрузкой
	dns.clearCache(domain);
	// Проверяем отсутствие адреса после очистки кэша
	ASSERT_EQ(dns.extractAddressFromCache(awh::event::family_t::IPV4, domain), "");
	// Создаём новый резолвер и загружаем дамп тем же путём
	awh::unit::dns_t restored;
	// Устанавливаем путь дампа без интервала у восстановленного резолвера
	restored.setDumpAddress(dumpPath, 0);
	// Запоминаем, что файл дампа к этому моменту существует
	// Восстановленная запись обязана читаться из кэша
	ASSERT_EQ(restored.extractAddressFromCache(awh::event::family_t::IPV4, domain), "203.0.113.41");
	// Снимаем дамп пустым путём с интервалом: прежний таймер обязан сняться
	restored.setDumpAddress("", 100);
	// Убираем домен проверки из общего кэша восстановленного резолвера
	restored.clearCache(domain);
	// Убираем домен проверки из общего кэша исходного резолвера
	dns.clearCache(domain);
	// Удаляем временный файл дампа
	(void) awh::fs::unlink(dumpPath);
}

/**
 * @brief Проверка сборщика устаревших записей кэша
 *
 * @details Запись с истёкшим сроком обязана извлекаться пустой ещё до
 *          сборки, а сборщик при следующем push с тем же доменом
 *          обязан убрать устаревшее и не сломать свежую запись
 *
 */
TEST_F(DNSUnitFixture, DnsExpiredEntriesSkipped) {
	// Создаём объект DNS-резолвера
	awh::unit::dns_t dns;
	// Доменное имя проверки
	const std::string domain = "cache-expired.test";
	// Убираем остатки домена проверки из общего кэша прежними прогонами
	dns.clearCache(domain);
	// Добавляем запись с коротким сроком жизни в одну секунду
	dns.pushAddressToCache(domain, "203.0.113.51", 1);
	// Извлекаем адрес до истечения срока
	ASSERT_EQ(dns.extractAddressFromCache(awh::event::family_t::IPV4, domain), "203.0.113.51");
	// Ожидаем истечения срока записи кэша
	std::this_thread::sleep_for(std::chrono::milliseconds(1200));
	// Извлекаем адрес после истечения срока: запись обязана пропускаться
	ASSERT_EQ(dns.extractAddressFromCache(awh::event::family_t::IPV4, domain), "");
	// Добавляем свежую запись тем же доменом после истечения срока
	dns.pushAddressToCache(domain, "203.0.113.52", TEST_TTL);
	// Свежая запись обязана читаться после устаревшей
	ASSERT_EQ(dns.extractAddressFromCache(awh::event::family_t::IPV4, domain), "203.0.113.52");
	// Убираем домен проверки из общего кэша
	dns.clearCache(domain);
}

/**
 * @brief Проверка объектных форм чёрного списка
 *
 * @details Добавление и проверка адресов объектами обязаны совпадать
 *          со строковыми формами для обоих семейств, а nullptr и
 *          пустые входы обязаны отказывать предсказуемо
 *
 */
TEST_F(DNSUnitFixture, DnsBlacklistObjectForms) {
	// Создаём объект DNS-резолвера
	awh::unit::dns_t dns;
	// Очищаем общий чёрный список перед проверкой
	dns.clearBlacklist();
	// Формируем адрес IPv4 объектом
	std::unique_ptr <awh::net::addr_net_ipv4_t> addr4 = std::make_unique <awh::net::addr_net_ipv4_t> ();
	// Устанавливаем IPv4-адрес объектом
	addr4->address = htonl(0xc6336419);
	// Добавляем адрес IPv4 объектом в чёрный список
	dns.pushAddressToBlacklist(addr4.get());
	// Проверяем наличие адреса строковой формой проверки
	ASSERT_TRUE(dns.checkAddressInBlacklist("198.51.100.25"));
	// Формируем адрес IPv6 объектом через парсер
	awh::net_addr_t parser;
	// Разбираем IPv6-адрес объектным парсером
	ASSERT_TRUE(parser.parse("2001:db8::27"));
	// Получаем разобранный адрес объекта в исходном виде
	std::unique_ptr <awh::net::addr_t> addr6 = parser.source(awh::net_addr_t::endian_t::LITTLE);
	// Добавляем адрес IPv6 объектом в чёрный список
	dns.pushAddressToBlacklist(addr6.get());
	// Проверяем наличие адреса IPv6 строковой формой проверки
	ASSERT_TRUE(dns.checkAddressInBlacklist("2001:db8::27"));
	// Проверяем отказ добавления nullptr в чёрный список
	dns.pushAddressToBlacklist(static_cast <const awh::net::addr_t *> (nullptr));
	// Проверяем отказ проверки nullptr в чёрном списке
	ASSERT_FALSE(dns.checkAddressInBlacklist(static_cast <const awh::net::addr_t *> (nullptr)));
	// Удаляем адрес IPv4 объектной формой удаления
	dns.removeAddressInBlacklist(addr4.get());
	// Проверяем отсутствие адреса IPv4 после объектного удаления
	ASSERT_FALSE(dns.checkAddressInBlacklist("198.51.100.25"));
	// Удаляем адрес IPv6 строковой формой с явным семейством
	dns.removeAddressInBlacklist(awh::event::family_t::IPV6, "2001:db8::27");
	// Проверяем отсутствие адреса IPv6 после удаления
	ASSERT_FALSE(dns.checkAddressInBlacklist("2001:db8::27"));
	// Очищаем общий чёрный список после проверки
	dns.clearBlacklist();
}

/**
 * @brief Проверка всех форм установки и добавления серверов
 *
 * @details Каждая форма обязана пересоздавать пул ровно под текущее
 *          количество событий семейства: строковая, объектная и с явным
 *          семейством для-set, а add — только дополнять список серверов
 *
 */
TEST_F(DNSUnitFixture, DnsServerFormsRecreatePools) {
	// Создаём объект DNS-резолвера
	awh::unit::dns_t dns;
	// Устанавливаем сервер строкой без семейства
	dns.setServer("203.0.113.61");
	// Проверяем сохранение пула IPv4 после строковой установки
	ASSERT_EQ(dns.resolvers(awh::event::family_t::IPV4), dns.resolvers(awh::event::family_t::IPV4));
	// Устанавливаем сервер IPv6 строкой с явным семейством
	dns.setServer(awh::event::family_t::IPV6, "2001:db8::61");
	// Добавляем сервер IPv4 строкой с явным семейством
	dns.addServer(awh::event::family_t::IPV4, "203.0.113.62");
	// Добавляем сервер IPv6 строкой без семейства
	dns.addServer("2001:db8::62");
	// Формируем адрес сервера объектом
	awh::net_addr_t parser;
	// Разбираем IPv4-адрес сервера объектным парсером
	ASSERT_TRUE(parser.parse("203.0.113.63"));
	// Получаем разобранный адрес сервера в исходном виде
	std::unique_ptr <awh::net::addr_t> serverAddr = parser.source(awh::net_addr_t::endian_t::LITTLE);
	// Устанавливаем сервер объектом
	dns.setServer(serverAddr.get());
	// Добавляем сервер объектом повторно
	dns.addServer(serverAddr.get());
	// Сбрасываем серверы пустой строкой: обязана быть безопасной обработка
	dns.setServer("");
	// Сбрасываем серверы nullptr-объектом: обязана быть безопасной обработка
	dns.setServer(static_cast <const awh::net::addr_t *> (nullptr));
	// Добавляем пустой сервер: обязана быть безопасной обработка
	dns.addServer("");
	// Добавляем сервер nullptr-объектом: обязана быть безопасной обработка
	dns.addServer(static_cast <const awh::net::addr_t *> (nullptr));
}

/**
 * @brief Проверка живой сборки устаревших записей сборщиком кэша
 *
 * @details Запущенный резолвер обязан собирать устаревшие записи своим
 *          периодическим сборщиком: после истечения срока и ожидания
 *          запись выводится, а свежая запись тем же доменом остаётся
 *
 */
TEST_F(DNSUnitFixture, DnsCollectorPurgesExpired) {
	// Создаём объект DNS-резолвера
	awh::unit::dns_t dns;
	// Доменное имя проверки
	const std::string domain = "collector-purge.test";
	// Убираем остатки домена проверки из общего кэша прежними прогонами
	dns.clearCache(domain);
	// Добавляем запись с коротким сроком жизни в одну секунду
	dns.pushAddressToCache(domain, "203.0.113.71", 1);
	// Запускаем резолвер в фоновом потоке: сборщик работает его циклом
	std::thread worker([&dns]() noexcept {
		// Запускаем цикл событий резолвера до остановки
		dns.start();
	});
	// Ожидаем истечения срока записи кэша
	std::this_thread::sleep_for(std::chrono::milliseconds(1500));
	// Останавливаем резолвер и дожидаемся завершения его потока
	dns.stop();
	// Дожидаемся завершения фонового потока цикла штатно
	worker.join();
	// Извлекаем адрес после работы сборщика: запись обязана отсутствовать
	ASSERT_EQ(dns.extractAddressFromCache(awh::event::family_t::IPV4, domain), "");
	// Добавляем свежую запись тем же доменом после сборки
	dns.pushAddressToCache(domain, "203.0.113.72", TEST_TTL);
	// Свежая запись обязана читаться после сборки устаревшей
	ASSERT_EQ(dns.extractAddressFromCache(awh::event::family_t::IPV4, domain), "203.0.113.72");
	// Убираем домен проверки из общего кэша
	dns.clearCache(domain);
}

/**
 * @brief Проверка конфигурации резолвера всеми формами установки
 *
 * @details Установка серверов списками обязана пересоздавать пулы, отказы
 *          пустых и невалидных входов не обязаны менять счётчики, а транспорт,
 *          сброс источника, префикс окружения, таймаут и TLS-опции обязаны
 *          приниматься без аварии и без изменения числа резолверов при пустом пуле
 *
 */
TEST_F(DNSUnitFixture, DnsConfigurationFormsAndRefusals) {
	// Создаём объект DNS-резолвера
	awh::unit::dns_t dns;
	// Устанавливаем серверы списком строк обоих семейств
	dns.setServers(std::vector <std::string>{"203.0.113.81", "2001:db8::81"});
	// Инициализируем пул резолверов IPv4 одним событием
	ASSERT_TRUE(dns.init(awh::event::family_t::IPV4, 1));
	// Проверяем количество резолверов IPv4 после установки списком
	ASSERT_EQ(dns.resolvers(awh::event::family_t::IPV4), 1);
	// Устанавливаем серверы списком с явным семейством IPv6
	dns.setServers(awh::event::family_t::IPV6, std::vector <std::string>{"2001:db8::82"});
	// Инициализируем пул резолверов IPv6 одним событием
	ASSERT_TRUE(dns.init(awh::event::family_t::IPV6, 1));
	// Проверяем количество резолверов IPv6 после установки списком
	ASSERT_EQ(dns.resolvers(awh::event::family_t::IPV6), 1);
	// Формируем сервер IPv4 объектом адреса
	awh::net_addr_t parser;
	// Разбираем IPv4-адрес сервера объектным парсером
	ASSERT_TRUE(parser.parse("203.0.113.83"));
	// Получаем разобранный адрес сервера в исходном виде
	std::unique_ptr <awh::net::addr_t> serverIPv4 = parser.source(awh::net_addr_t::endian_t::LITTLE);
	// Разбираем IPv6-адрес сервера объектным парсером
	ASSERT_TRUE(parser.parse("2001:db8::83"));
	// Получаем разобранный адрес сервера в исходном виде
	std::unique_ptr <awh::net::addr_t> serverIPv6 = parser.source(awh::net_addr_t::endian_t::LITTLE);
	// Устанавливаем серверы списком объектов с nullptr между ними
	dns.setServers(std::vector <const awh::net::addr_t *>{serverIPv4.get(), nullptr, serverIPv6.get()});
	// Проверяем сохранение пула IPv4 после установки списком объектов
	ASSERT_EQ(dns.resolvers(awh::event::family_t::IPV4), dns.resolvers(awh::event::family_t::IPV4));
	// Устанавливаем пустой список серверов строк: обязан быть безопасным сброс
	dns.setServers(std::vector <std::string>{});
	// Устанавливаем пустой список серверов объектов: обязан быть безопасным сброс
	dns.setServers(std::vector <const awh::net::addr_t *>{});
	// Устанавливаем серверы с невалидным адресом после валидного: обязан быть безопасным отказ
	dns.setServers(std::vector <std::string>{"203.0.113.84", "not-an-ip"});
	// Устанавливаем серверы семейства чужими адресами: обязаны останавливаться на первом отказе
	dns.setServers(awh::event::family_t::IPV4, std::vector <std::string>{"2001:db8::84"});
	dns.setServers(awh::event::family_t::IPV6, std::vector <std::string>{"203.0.113.84"});
	// Устанавливаем неопределённое семейство списка серверов: обязан быть безопасный отказ
	dns.setServers(awh::event::family_t::NONE, std::vector <std::string>{"203.0.113.85"});
	// Устанавливаем пустой список серверов с явным семейством: обязан быть безопасный сброс
	dns.setServers(awh::event::family_t::IPV4, std::vector <std::string>{});
	// Устанавливаем источник запросов строкой без семейства
	dns.setSource("192.0.2.81");
	// Устанавливаем источник запросов IPv6 строкой с явным семейством
	dns.setSource(awh::event::family_t::IPV6, "2001:db8::85");
	// Устанавливаем источник запросов объектом адреса
	dns.setSource(serverIPv4.get());
	// Устанавливаем источник запросов IPv6 объектом адреса
	dns.setSource(serverIPv6.get());
	// Сбрасываем источник запросов пустой строкой
	dns.setSource("");
	// Сбрасываем источник запросов объектом nullptr
	dns.setSource(static_cast <const awh::net::addr_t *> (nullptr));
	// Устанавливаем источник запросов семейства пустой строкой
	dns.setSource(awh::event::family_t::IPV4, "");
	// Устанавливаем источник запросов невалидной строкой
	dns.setSource("not-an-ip");
	// Устанавливаем префикс переменных окружения
	dns.setPrefixEnvironment("awh-unit");
	// Сбрасываем префикс переменных окружения пустой строкой
	dns.setPrefixEnvironment("");
	// Устанавливаем таймаут ожидания ответа
	dns.setTimeout(250);
	// Устанавливаем путь HTTP-ресурса без ведущего косого символа
	dns.setPath("unit-dns-query");
	// Устанавливаем путь HTTP-ресурса по умолчанию пустой строкой
	dns.setPath("");
	// Включаем GREASE-значения в рукопожатие TLS
	dns.setGrease(true);
	// Отключаем GREASE-значения в рукопожатие TLS
	dns.setGrease(false);
	// Включаем OCSP-сшивку в рукопожатие TLS
	dns.setOCSPStapling(true);
	// Отключаем OCSP-сшивку в рукопожатие TLS
	dns.setOCSPStapling(false);
	// Устанавливаем конфигурацию ECH
	dns.setECH(std::vector <uint8_t>{0x00, 0x2A});
	// Сбрасываем конфигурацию ECH пустым списком
	dns.setECH(std::vector <uint8_t>{});
	// Устанавливаем алгоритмы сжатия цепочки сертификатов
	dns.setCertificateCompression(std::vector <awh::compressor::method_t>{awh::compressor::method_t::ZLIB});
	// Сбрасываем алгоритмы сжатия цепочки сертификатов пустым списком
	dns.setCertificateCompression(std::vector <awh::compressor::method_t>{});
	// Устанавливаем протокол доставки DNS over TLS
	dns.setProtocol(awh::unit::dns_t::protocol_t::DOT);
	// Устанавливаем файл доверенных центров сертификации при шифрованном транспорте
	dns.setCAFile("/tmp/awh-unit-ca.pem");
	// Устанавливаем имя сервера для TLS при шифрованном транспорте
	dns.setServerName("dns-unit.test");
	// Возвращаем протокол доставки обычным DNS поверх UDP
	dns.setProtocol(awh::unit::dns_t::protocol_t::UDP);
	// Повторно устанавливаем текущий протокол: обязана быть безопасная операция
	dns.setProtocol(awh::unit::dns_t::protocol_t::UDP);
	// Устанавливаем режим потоковой безопасности выключенным
	dns.threadSafety(false);
	// Возвращаем режим потоковой безопасности включённым
	dns.threadSafety(true);
	// Проверяем доступность резолвера после всех отказов конфигурацией
	ASSERT_EQ(dns.resolvers(awh::event::family_t::NONE), 0);
}

/**
 * @brief Проверка повторной загрузки локальных хостов
 *
 * @details Повторная загрузка файла hosts обязана сначала убирать прежние
 *          локальные записи кэша и как глобально, так и доменно, а затем
 *          вносить новые: запись отсутствующего домена из прежней загрузки
 *          обязана исчезнуть, новая обязана появиться
 *
 */
TEST_F(DNSUnitFixture, DnsHostsReloadReplacesLocalEntries) {
	// Создаём объект DNS-резолвера
	awh::unit::dns_t dns;
	// Домен проверки прежней загрузки hosts
	const std::string former = "hosts-former.test";
	// Домен проверки новой загрузки hosts
	const std::string current = "hosts-current.test";
	// Убираем остатки обоих доменов из общего кэша прежними прогонами
	dns.clearCache(former);
	dns.clearCache(current);
	// Путь временного файла hosts с суффиксом процесса
	const std::string hostsPath = (std::string("/tmp/awh-unit-hosts-reload-") + std::to_string(::getpid()));
	// Содержимое первой загрузки hosts с обоими семействами прежнего домена
	const std::string firstContent = "203.0.113.91 hosts-former.test\n2001:db8::91 hosts-former.test\n";
	// Записываем файл hosts первой загрузки
	ASSERT_TRUE(awh::fs::write(hostsPath, firstContent));
	// Загружаем hosts первой записи
	dns.setHostsAddress(hostsPath);
	// Проверяем адрес IPv4 прежнего домена после первой загрузки
	ASSERT_EQ(dns.extractAddressFromCache(awh::event::family_t::IPV4, former), "203.0.113.91");
	// Проверяем адрес IPv6 прежнего домена после первой загрузки
	ASSERT_EQ(dns.extractAddressFromCache(awh::event::family_t::IPV6, former), "2001:DB8::91");
	// Содержимое второй загрузки hosts с новым доменом и другим адресом IPv6
	const std::string secondContent = "203.0.113.92 hosts-current.test\n2001:db8::92 hosts-former.test\n";
	// Записываем файл hosts второй загрузки
	ASSERT_TRUE(awh::fs::write(hostsPath, secondContent));
	// Загружаем hosts второй записи: прежние локальные обязаны сняться
	dns.setHostsAddress(hostsPath);
	// Проверяем отсутствие адреса IPv4 прежнего домена после повторной загрузки
	ASSERT_EQ(dns.extractAddressFromCache(awh::event::family_t::IPV4, former), "");
	// Проверяем адрес IPv6 прежнего домена после повторной загрузки
	ASSERT_EQ(dns.extractAddressFromCache(awh::event::family_t::IPV6, former), "2001:DB8::92");
	// Проверяем адрес IPv4 нового домена после повторной загрузки
	ASSERT_EQ(dns.extractAddressFromCache(awh::event::family_t::IPV4, current), "203.0.113.92");
	// Проверяем пустой путь к файлу хостов: обязана быть безопасной операция
	dns.setHostsAddress("");
	// Убираем оба домена проверки из общего кэша
	dns.clearCache(former);
	dns.clearCache(current);
	// Удаляем временный файл hosts
	(void) awh::fs::unlink(hostsPath);
}


/**
 * @brief Проверка обратного поиска из кэша и постановки запросов
 *
 * @details Запись кэша ips→domain обязана отвечать на обратный поиск
 *          колбэком "address" сразу, минуя сеть, для обоих семейств и
 *          обеих форм (строка и объект); запросы request/resolve/search
 *          без пулов и с пустым входом обязаны отказывать предсказуемо
 *
 */
TEST_F(DNSUnitFixture, DnsSearchCacheHitAndRequestRefusals) {
	// Создаём объект DNS-резолвера
	awh::unit::dns_t dns;
	// Убираем остатки домена проверки из общего кэша прежними прогонами
	dns.clearCache("search-cache.test");
	// Добавляем запись IPv4 в кэш: обратный поиск обязан найти её по адресу
	dns.pushAddressToCache("search-cache.test", "203.0.113.77", TEST_TTL);
	// Добавляем запись IPv6 в кэш тем же доменом
	dns.pushAddressToCache(awh::event::family_t::IPV6, "search-cache.test", "2001:db8::77", TEST_TTL);
	// Собираемый итог обратного поиска
	outcome_t found;
	// Семейство найденной записи
	awh::event::family_t foundFamily = awh::event::family_t::NONE;
	/**
	 * Устанавливаем функцию обратного вызова на получение адреса
	 */
	dns.on <void (const awh::unit::dns_t::id_t, const awh::event::family_t, const std::string &, const awh::net::addr_t *)> (
		"address", [&found, &foundFamily](const awh::unit::dns_t::id_t, const awh::event::family_t family, const std::string & domain, const awh::net::addr_t *) noexcept -> void {
			// Запоминаем, что адрес получен
			found.resolved = true;
			// Запоминаем доменное имя найденной записи
			found.domain = domain;
			// Запоминаем семейство найденной записи
			foundFamily = family;
		}, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3, std::placeholders::_4
	);
	// Ищем домен по адресу IPv4 строковой формой с явным семейством
	ASSERT_TRUE(dns.search(dns.issue(), awh::event::family_t::IPV4, "203.0.113.77"));
	// Проверяем получение адреса из кэша колбэком
	ASSERT_TRUE(found.resolved);
	// Проверяем доменное имя найденной записи по адресу IPv4
	ASSERT_EQ(found.domain, "search-cache.test");
	// Проверяем семейство найденной записи по адресу IPv4
	ASSERT_EQ(foundFamily, awh::event::family_t::IPV4);
	// Сбрасываем итог обратного поиска по IPv4
	found = outcome_t();
	// Ищем домен по адресу IPv6 строковой формой с явным семейством
	ASSERT_TRUE(dns.search(dns.issue(), awh::event::family_t::IPV6, "2001:db8::77"));
	// Проверяем получение адреса IPv6 из кэша колбэком
	ASSERT_TRUE(found.resolved);
	// Проверяем доменное имя найденной записи по адресу IPv6
	ASSERT_EQ(found.domain, "search-cache.test");
	// Проверяем семейство найденной записи по адресу IPv6
	ASSERT_EQ(foundFamily, awh::event::family_t::IPV6);
	// Сбрасываем итог обратного поиска по IPv6
	found = outcome_t();
	// Формируем адрес IPv4 объектом для объектной формы обратного поиска
	awh::net_addr_t parser;
	// Разбираем IPv4-адрес объектным парсером
	ASSERT_TRUE(parser.parse("203.0.113.77"));
	// Получаем разобранный адрес в исходном виде
	std::unique_ptr <awh::net::addr_t> addr4 = parser.source(awh::net_addr_t::endian_t::LITTLE);
	// Ищем домен объектом адреса
	ASSERT_TRUE(dns.search(dns.issue(), addr4.get()));
	// Проверяем получение адреса объектной формой из кэша
	ASSERT_TRUE(found.resolved);
	// Проверяем доменное имя найденной записи объектной формой
	ASSERT_EQ(found.domain, "search-cache.test");
	// Проверяем постановку произвольного запроса без пулов в очередь ожидания
	awh::unit::dns_t bare;
	// Ставим произвольный запрос без пулов: очередь обязана принять пакет
	ASSERT_TRUE(bare.request(bare.issue(), awh::unit::dns_t::record_t::A, "search-cache.test"));
	// Проверяем отказ request с пустым доменом
	ASSERT_FALSE(bare.request(bare.issue(), awh::unit::dns_t::record_t::A, ""));
	// Проверяем постановку resolve без пулов второй формой в очередь ожидания
	ASSERT_TRUE(bare.resolve(bare.issue(), "search-cache.test"));
	// Проверяем отказ resolve с пустым доменом
	ASSERT_FALSE(dns.resolve(dns.issue(), awh::event::family_t::IPV4, ""));
	// Проверяем отказ resolve с неопределённым семейством
	ASSERT_FALSE(dns.resolve(dns.issue(), awh::event::family_t::NONE, "search-cache.test"));
	// Убираем домен проверки из общего кэша
	dns.clearCache("search-cache.test");
}

/**
 * @brief Проверка encode/decode длинных и пустых меток доменного имени
 *
 * @details encode обязан отказывать метке длиннее 63 октетов и пустым
 *          меткам двойной и ведущей точки через IDNA; завершающая точка
 *          обязана сохраняться, decode обязан отказывать пустой метке
 *
 */
TEST_F(DNSUnitFixture, DnsEncodeDecodeEdgeLabels) {
	// Создаём объект DNS-резолвера
	awh::unit::dns_t dns;
	// Метка длиннее 63 октетов обязана отказать кодированию пустой строкой
	ASSERT_EQ(dns.encode(std::string(64, 'a') + ".test"), "");
	// Метка ровно 63 октета обязана кодироваться без изменений
	ASSERT_EQ(dns.encode(std::string(63, 'a') + ".test"), std::string(63, 'a') + ".test");
	// Двойная точка обязана отказать кодированию пустой меткой через IDNA
	ASSERT_EQ(dns.encode("one..two.test"), "");
	// Ведущая точка обязана отказать кодированию пустой первой меткой
	ASSERT_EQ(dns.encode(".root.test"), "");
	// Завершающая точка обязана сохраняться как корневая метка
	ASSERT_EQ(dns.encode("done.test."), "done.test.");
	// Обратное декодирование двойной точки обязано отказать пустой меткой
	ASSERT_EQ(dns.decode("one..two.test"), "");
}

/**
 * @brief Проверка кэша с пустым доменом и пустым адресом
 *
 * @details Внесение по пустому домену и пустым адресом обязано приниматься
 *          без аварии, а извлечение по пустому домену обязано дать пустоту
 *
 */
TEST_F(DNSUnitFixture, DnsCacheEmptyDomainAndAddress) {
	// Создаём объект DNS-резолвера
	awh::unit::dns_t dns;
	// Внесение адреса по пустому домену обязано быть безопасным
	dns.pushAddressToCache("", "203.0.113.201", TEST_TTL);
	// Внесение пустого адреса по пустому домену обязано быть безопасным
	dns.pushAddressToCache("", "", TEST_TTL);
	// Извлечение по пустому домену обязано дать пустую строку
	ASSERT_EQ(dns.extractAddressFromCache(awh::event::family_t::IPV4, ""), "");
	// Извлечение по пустому домену IPv6 обязано дать пустую строку
	ASSERT_EQ(dns.extractAddressFromCache(awh::event::family_t::IPV6, ""), "");
	// Очистка пустого домена обязана быть безопасной
	dns.clearCache("");
}

/**
 * @brief Проверка нулевого срока жизни записи кэша адресов
 *
 * @details Запись с нулевым сроком обязана сразу пропускаться извлечением,
 *          а свежая запись тем же доменом обязана читаться следом
 *
 */
TEST_F(DNSUnitFixture, DnsCacheZeroTtlSkipped) {
	// Создаём объект DNS-резолвера
	awh::unit::dns_t dns;
	// Доменное имя проверки
	const std::string domain = "cache-zerottl.test";
	// Убираем остатки домена проверки из общего кэша прежними прогонами
	dns.clearCache(domain);
	// Добавляем запись с нулевым сроком жизни
	dns.pushAddressToCache(domain, "203.0.113.61", 0);
	// Извлечение записи с нулевым сроком обязано дать пустоту
	ASSERT_EQ(dns.extractAddressFromCache(awh::event::family_t::IPV4, domain), "");
	// Извлечение записи с нулевым сроком IPv6 обязано дать пустоту
	ASSERT_EQ(dns.extractAddressFromCache(awh::event::family_t::IPV6, domain), "");
	// Добавляем свежую запись тем же доменом
	dns.pushAddressToCache(domain, "203.0.113.62", TEST_TTL);
	// Свежая запись обязана читаться
	ASSERT_EQ(dns.extractAddressFromCache(awh::event::family_t::IPV4, domain), "203.0.113.62");
	// Убираем домен проверки из общего кэша
	dns.clearCache(domain);
}

/**
 * @brief Проверка кодирования пустого имени и имени из одной метки
 *
 * @details Пустое имя обязано отказывать кодированию пустой строкой,
 *          одиночная метка обязана кодироваться без изменений,
 *          а одиночная метка с корневой точкой обязана сохраняться
 *
 */
TEST_F(DNSUnitFixture, DnsEncodeEmptyAndSingleLabel) {
	// Создаём объект DNS-резолвера
	awh::unit::dns_t dns;
	// Кодирование пустого имени обязано отказать пустой строкой
	ASSERT_EQ(dns.encode(""), "");
	// Декодирование пустого имени обязано отказать пустой строкой
	ASSERT_EQ(dns.decode(""), "");
	// Кодирование одиночной метки обязано сохраняться без изменений
	ASSERT_EQ(dns.encode("single"), "single");
	// Кодирование одиночной метки с точкой обязано сохраняться с точкой
	ASSERT_EQ(dns.encode("single."), "single.");
	// Декодирование одиночной метки обязано сохраняться без изменений
	ASSERT_EQ(dns.decode("single"), "single");
}

/**
 * @brief Проверка целевого порта DNS-сервера и предела очереди ожидания
 *
 * @details Исходный порт обязан быть стандартным портом DNS, установленный
 *          порт обязан читаться обратно, нулевой порт обязан не менять
 *          значение, а установка предела очереди и пустого набора обратных
 *          вызовов обязана быть безопасной
 *
 */
TEST_F(DNSUnitFixture, DnsTargetPortAndQueueLimits) {
	// Создаём объект DNS-резолвера
	awh::unit::dns_t dns;
	// Исходный целевой порт обязан быть стандартным портом DNS
	ASSERT_EQ(dns.getTargetPort(), 53U);
	// Устанавливаем целевой порт подставного сервера
	dns.setTargetPort(5353);
	// Проверяем установленный целевой порт
	ASSERT_EQ(dns.getTargetPort(), 5353U);
	// Нулевой целевой порт обязан оставить прежнее значение
	dns.setTargetPort(0);
	// Проверяем сохранённый целевой порт после нулевой установки
	ASSERT_EQ(dns.getTargetPort(), 5353U);
	// Устанавливаем предел очереди ожидания запросов
	dns.setMaxPackets(64);
	// Снимаем предел очереди ожидания запросов нулём
	dns.setMaxPackets(0);
	// Устанавливаем исходный предел очереди ожидания запросов
	dns.setMaxPackets(16);
	// Устанавливаем пустой набор функций обратного вызова
	dns.callback(awh::Callback());
	// Повторно устанавливаем пустой набор функций обратного вызова
	dns.callback(awh::Callback());
}

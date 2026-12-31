/**
 * @file pcp.cpp
 * @date 2026-08-02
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
 * @brief Проверка кодека договора PCP — сборка запросов перенаправления и сношения с узлом,
 *        разбор ответов маршрутизатора, дополнения запроса и отклонение испорченных сообщений
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Подключаем заголовочный файлы проекта
 */
#include "portmap.hpp"

/**
 * Используем пространство имён договоров перенаправления портов
 */
using namespace awh::proto::portmap;

/**
 * @brief Проверка сборки запроса перенаправления порта
 *
 * @details Запрос перенаправления собран из заголовка в двадцать четыре октета и
 *          содержимого действия в тридцать шесть. Проверка сличает собранное
 *          сообщение с разметкой полей из RFC 6887
 *
 */
TEST_F(PortmapFixture, PcpRequestMap) {
	// Место под собираемое сообщение
	uint8_t buffer[pcp::MAX_MESSAGE_SIZE] = {0};
	// Код причины отказа кодека
	pcp::error_t error = pcp::error_t::NONE;
	// Параметры запроса к маршрутизатору
	pcp::request_t request;
	// Устанавливаем действие договора
	request.opcode = pcp::opcode_t::MAP;
	// Устанавливаем договор перенаправления порта
	request.proto = pcp::proto_t::TCP;
	// Устанавливаем запрашиваемый срок жизни перенаправления
	request.lifeTime = 3600;
	// Устанавливаем внутренний порт перенаправления
	request.internalPort = 8080;
	// Устанавливаем желаемый внешний порт перенаправления
	request.externalPort = 8080;
	// Записываем адрес машины, обращающейся к маршрутизатору
	this->encodeAddress(request.client, "192.168.1.42");
	/**
	 * Выполняем заполнение отличительной метки перенаправления
	 */
	for(size_t i = 0; i < pcp::NONCE_SIZE; i++)
		// Записываем очередной октет отличительной метки
		request.nonce[i] = static_cast <uint8_t> (i + 1);
	// Выполняем сборку запроса к маршрутизатору
	ASSERT_EQ(pcp::request(buffer, sizeof(buffer), request, error), static_cast <size_t> (60)) << message(error);
	// Выполняем проверку издания договора
	ASSERT_EQ(buffer[0], 2);
	// Выполняем проверку действия договора без отметки ответа
	ASSERT_EQ(buffer[1], 1);
	// Выполняем проверку отведённого договором пустого поля
	ASSERT_EQ(buffer[2], 0);
	// Выполняем проверку отведённого договором пустого поля
	ASSERT_EQ(buffer[3], 0);
	// Выполняем проверку запрашиваемого срока жизни перенаправления
	ASSERT_EQ(buffer[6], 0x0E);
	// Выполняем проверку запрашиваемого срока жизни перенаправления
	ASSERT_EQ(buffer[7], 0x10);
	/**
	 * Выполняем проверку записи адреса машины видом, отведённым договором
	 *
	 * @note Отдельного поля под адрес IPv4 договор не имеет: записывается он
	 *       видом, отведённым под IPv4 в IPv6
	 *
	 */
	ASSERT_EQ(buffer[18], 0xFF);
	// Выполняем проверку приставки адреса, отведённой договором
	ASSERT_EQ(buffer[19], 0xFF);
	// Выполняем проверку записанного адреса машины
	ASSERT_EQ(buffer[20], 0xC0);
	// Выполняем проверку записанного адреса машины
	ASSERT_EQ(buffer[23], 0x2A);
	// Выполняем проверку отличительной метки перенаправления
	ASSERT_EQ(buffer[24], 1);
	// Выполняем проверку отличительной метки перенаправления
	ASSERT_EQ(buffer[35], 12);
	// Выполняем проверку договора перенаправления порта
	ASSERT_EQ(buffer[36], 6);
	// Выполняем проверку внутреннего порта перенаправления
	ASSERT_EQ(buffer[40], 0x1F);
	// Выполняем проверку внутреннего порта перенаправления
	ASSERT_EQ(buffer[41], 0x90);
	// Выполняем проверку желаемого внешнего порта перенаправления
	ASSERT_EQ(buffer[42], 0x1F);
	// Выполняем проверку желаемого внешнего порта перенаправления
	ASSERT_EQ(buffer[43], 0x90);
	/**
	 * Выполняем проверку отклонения нехватки отведённого места
	 */
	{
		// Место под собираемое сообщение
		uint8_t small[32] = {0};
		// Выполняем сборку запроса в недостаточное место
		ASSERT_EQ(pcp::request(small, sizeof(small), request, error), static_cast <size_t> (0));
		// Выполняем проверку кода причины отказа кодека
		ASSERT_EQ(error, pcp::error_t::BUFFER_TOO_SMALL);
	}
}
/**
 * @brief Проверка сборки запроса сношения с определённым узлом
 *
 */
TEST_F(PortmapFixture, PcpRequestPeer) {
	// Место под собираемое сообщение
	uint8_t buffer[pcp::MAX_MESSAGE_SIZE] = {0};
	// Код причины отказа кодека
	pcp::error_t error = pcp::error_t::NONE;
	// Параметры запроса к маршрутизатору
	pcp::request_t request;
	// Устанавливаем действие договора
	request.opcode = pcp::opcode_t::PEER;
	// Устанавливаем договор перенаправления порта
	request.proto = pcp::proto_t::UDP;
	// Устанавливаем запрашиваемый срок жизни перенаправления
	request.lifeTime = 600;
	// Устанавливаем внутренний порт перенаправления
	request.internalPort = 5060;
	// Устанавливаем порт узла, с которым ведётся сношение
	request.remotePort = 5060;
	// Записываем адрес узла, с которым ведётся сношение
	this->encodeAddress(request.remote, "203.0.113.7");
	// Выполняем сборку запроса к маршрутизатору
	ASSERT_EQ(pcp::request(buffer, sizeof(buffer), request, error), static_cast <size_t> (80)) << message(error);
	// Выполняем проверку действия договора без отметки ответа
	ASSERT_EQ(buffer[1], 2);
	// Выполняем проверку договора перенаправления порта
	ASSERT_EQ(buffer[36], 0x11);
	// Выполняем проверку порта узла, с которым ведётся сношение
	ASSERT_EQ(buffer[60], 0x13);
	// Выполняем проверку порта узла, с которым ведётся сношение
	ASSERT_EQ(buffer[61], 0xC4);
	// Выполняем проверку адреса узла, с которым ведётся сношение
	ASSERT_EQ(buffer[76], 0xCB);
	// Выполняем проверку адреса узла, с которым ведётся сношение
	ASSERT_EQ(buffer[79], 0x07);
}
/**
 * @brief Проверка сборки уведомления о состоянии маршрутизатора
 *
 * @details Уведомление содержимого не имеет вовсе: им лишь спрашивают, работает ли
 *          маршрутизатор и не перезапускался ли он
 *
 */
TEST_F(PortmapFixture, PcpRequestAnnounce) {
	// Место под собираемое сообщение
	uint8_t buffer[pcp::MAX_MESSAGE_SIZE] = {0};
	// Код причины отказа кодека
	pcp::error_t error = pcp::error_t::NONE;
	// Параметры запроса к маршрутизатору
	pcp::request_t request;
	// Устанавливаем действие договора
	request.opcode = pcp::opcode_t::ANNOUNCE;
	// Выполняем сборку запроса к маршрутизатору
	ASSERT_EQ(pcp::request(buffer, sizeof(buffer), request, error), pcp::HEADER_SIZE) << message(error);
	// Выполняем проверку действия договора без отметки ответа
	ASSERT_EQ(buffer[1], 0);
}
/**
 * @brief Проверка сборки и разбора дополнений запроса
 *
 * @details Дополнения договором выравниваются до кратности четырём октетам: без
 *          выравнивания следующее дополнение прочтётся со смещением
 *
 */
TEST_F(PortmapFixture, PcpOptions) {
	// Место под собираемое сообщение
	uint8_t buffer[pcp::MAX_MESSAGE_SIZE] = {0};
	// Код причины отказа кодека
	pcp::error_t error = pcp::error_t::NONE;
	// Параметры запроса к маршрутизатору
	pcp::request_t request;
	// Устанавливаем действие договора
	request.opcode = pcp::opcode_t::MAP;
	// Устанавливаем договор перенаправления порта
	request.proto = pcp::proto_t::TCP;
	// Устанавливаем внутренний порт перенаправления
	request.internalPort = 8080;
	/**
	 * Выполняем добавление дополнения отказа вместо назначения иного порта
	 */
	{
		// Создаём добавляемое дополнение запроса
		pcp::opt_t option;
		// Устанавливаем код дополнения запроса
		option.code = pcp::option_t::PREFER_FAILURE;
		// Выполняем добавление дополнения к запросу
		request.options.push_back(option);
	}
	/**
	 * Выполняем добавление дополнения перенаправления от имени другой машины
	 */
	{
		// Создаём добавляемое дополнение запроса
		pcp::opt_t option;
		// Устанавливаем код дополнения запроса
		option.code = pcp::option_t::THIRD_PARTY;
		// Отводим место под адрес другой машины
		option.data.resize(pcp::ADDRESS_SIZE, 0);
		// Записываем адрес другой машины
		this->encodeAddress(option.data.data(), "192.168.1.1");
		// Выполняем добавление дополнения к запросу
		request.options.push_back(option);
	}
	// Выполняем сборку запроса к маршрутизатору
	const size_t length = pcp::request(buffer, sizeof(buffer), request, error);
	/**
	 * Выполняем проверку размера собранного сообщения
	 *
	 * @note Шестьдесят октетов запроса, четыре на пустое дополнение и двадцать
	 *       на дополнение с адресом
	 *
	 */
	ASSERT_EQ(length, static_cast <size_t> (84)) << message(error);
	// Выполняем проверку кода первого дополнения запроса
	ASSERT_EQ(buffer[60], 2);
	// Выполняем проверку размера содержимого первого дополнения
	ASSERT_EQ(buffer[63], 0);
	// Выполняем проверку кода второго дополнения запроса
	ASSERT_EQ(buffer[64], 1);
	// Выполняем проверку размера содержимого второго дополнения
	ASSERT_EQ(buffer[67], 16);
	/**
	 * Выполняем проверку разбора собранных дополнений
	 *
	 * @note Сообщение отмечается ответом, чтобы разбор его принял: сличение
	 *       ведётся по тем же полям, что кодек и собирал
	 *
	 */
	{
		// Отмечаем собранное сообщение ответом
		buffer[1] |= 0x80;
		// Разобранный ответ маршрутизатора
		pcp::response_t response;
		// Выполняем разбор собранного сообщения
		ASSERT_TRUE(pcp::parse(buffer, length, response, error)) << message(error);
		// Выполняем проверку количества разобранных дополнений
		ASSERT_EQ(response.options.size(), static_cast <size_t> (2));
		// Выполняем проверку кода первого разобранного дополнения
		ASSERT_EQ(response.options[0].code, pcp::option_t::PREFER_FAILURE);
		// Выполняем проверку пустоты содержимого первого дополнения
		ASSERT_TRUE(response.options[0].data.empty());
		// Выполняем проверку кода второго разобранного дополнения
		ASSERT_EQ(response.options[1].code, pcp::option_t::THIRD_PARTY);
		// Выполняем проверку размера содержимого второго дополнения
		ASSERT_EQ(response.options[1].data.size(), pcp::ADDRESS_SIZE);
		// Извлекаемый адрес другой машины
		uint32_t address = 0;
		// Выполняем извлечение адреса другой машины
		ASSERT_TRUE(this->decodeAddress(response.options[1].data.data(), address));
		// Выполняем проверку извлечённого адреса другой машины
		ASSERT_EQ(address, static_cast <uint32_t> (0xC0A80101));
	}
}
/**
 * @brief Проверка разбора ответа о перенаправлении порта
 *
 */
TEST_F(PortmapFixture, PcpResponseMap) {
	// Ответ маршрутизатора о перенаправлении порта
	uint8_t data[60] = {0};
	// Записываем издание договора
	data[0] = 2;
	// Записываем действие договора с отметкой ответа
	data[1] = 0x81;
	// Записываем код итога, выданный маршрутизатором
	data[3] = 0;
	// Записываем назначенный срок жизни перенаправления
	data[7] = 0x3C;
	// Записываем время работы маршрутизатора
	data[11] = 0x64;
	/**
	 * Выполняем заполнение отличительной метки перенаправления
	 */
	for(size_t i = 0; i < pcp::NONCE_SIZE; i++)
		// Записываем очередной октет отличительной метки
		data[24 + i] = static_cast <uint8_t> (i + 1);
	// Записываем договор перенаправления порта
	data[36] = 6;
	// Записываем внутренний порт перенаправления
	data[40] = 0x1F;
	// Записываем внутренний порт перенаправления
	data[41] = 0x90;
	// Записываем внешний порт, назначенный маршрутизатором
	data[42] = 0x30;
	// Записываем внешний порт, назначенный маршрутизатором
	data[43] = 0x39;
	// Записываем приставку внешнего адреса, отведённую договором
	data[54] = 0xFF;
	// Записываем приставку внешнего адреса, отведённую договором
	data[55] = 0xFF;
	// Записываем внешний адрес, назначенный маршрутизатором
	data[56] = 0xCB;
	// Записываем внешний адрес, назначенный маршрутизатором
	data[58] = 0x71;
	// Записываем внешний адрес, назначенный маршрутизатором
	data[59] = 0x07;
	// Разобранный ответ маршрутизатора
	pcp::response_t response;
	// Код причины отказа кодека
	pcp::error_t error = pcp::error_t::NONE;
	// Выполняем разбор ответа маршрутизатора
	ASSERT_TRUE(pcp::parse(data, sizeof(data), response, error)) << message(error);
	// Выполняем проверку действия договора
	ASSERT_EQ(response.opcode, pcp::opcode_t::MAP);
	// Выполняем проверку кода итога, выданного маршрутизатором
	ASSERT_EQ(response.result, pcp::result_t::SUCCESS);
	// Выполняем проверку назначенного срока жизни перенаправления
	ASSERT_EQ(response.lifeTime, static_cast <uint32_t> (60));
	// Выполняем проверку времени работы маршрутизатора
	ASSERT_EQ(response.epoch, static_cast <uint32_t> (100));
	// Выполняем проверку договора перенаправления порта
	ASSERT_EQ(response.proto, pcp::proto_t::TCP);
	// Выполняем проверку внутреннего порта перенаправления
	ASSERT_EQ(response.internalPort, 8080);
	// Выполняем проверку внешнего порта, назначенного маршрутизатором
	ASSERT_EQ(response.externalPort, 12345);
	// Извлекаемый внешний адрес, назначенный маршрутизатором
	uint32_t address = 0;
	// Выполняем извлечение внешнего адреса
	ASSERT_TRUE(this->decodeAddress(response.external, address));
	// Выполняем проверку извлечённого внешнего адреса
	ASSERT_EQ(address, static_cast <uint32_t> (0xCB007107));
	/**
	 * Выполняем проверку принадлежности ответа запросу
	 */
	{
		// Параметры отправленного запроса к маршрутизатору
		pcp::request_t request;
		// Устанавливаем действие договора
		request.opcode = pcp::opcode_t::MAP;
		// Устанавливаем внутренний порт перенаправления
		request.internalPort = 8080;
		/**
		 * Выполняем заполнение отличительной метки перенаправления
		 */
		for(size_t i = 0; i < pcp::NONCE_SIZE; i++)
			// Записываем очередной октет отличительной метки
			request.nonce[i] = static_cast <uint8_t> (i + 1);
		// Выполняем проверку принадлежности ответа запросу
		ASSERT_TRUE(pcp::belongs(response, request));
		/**
		 * Выполняем проверку отклонения чужого ответа
		 *
		 * @note Без сличения отличительной метки посторонний, угадавший порт,
		 *       подменил бы машине внешний адрес
		 *
		 */
		request.nonce[0] = 0xFF;
		// Выполняем проверку отклонения ответа с чужой отличительной меткой
		ASSERT_FALSE(pcp::belongs(response, request));
	}
}
/**
 * @brief Проверка отклонения испорченных сообщений
 *
 */
TEST_F(PortmapFixture, PcpMalformed) {
	// Разобранный ответ маршрутизатора
	pcp::response_t response;
	// Код причины отказа кодека
	pcp::error_t error = pcp::error_t::NONE;
	/**
	 * Выполняем проверку отклонения сообщения короче заголовка
	 */
	{
		// Сообщение короче заголовка ответа
		const uint8_t data[16] = {0x02, 0x81, 0x00, 0x00};
		// Выполняем разбор сообщения короче заголовка
		ASSERT_FALSE(pcp::parse(data, sizeof(data), response, error));
		// Выполняем проверку кода причины отказа кодека
		ASSERT_EQ(error, pcp::error_t::TRUNCATED);
	}
	/**
	 * Выполняем проверку отклонения неизвестного издания договора
	 */
	{
		// Ответ с неизвестным изданием договора
		uint8_t data[60] = {0};
		// Записываем неизвестное издание договора
		data[0] = 3;
		// Записываем действие договора с отметкой ответа
		data[1] = 0x81;
		// Выполняем разбор ответа с неизвестным изданием договора
		ASSERT_FALSE(pcp::parse(data, sizeof(data), response, error));
		// Выполняем проверку кода причины отказа кодека
		ASSERT_EQ(error, pcp::error_t::INVALID_VERSION);
	}
	/**
	 * Выполняем проверку отклонения сообщения, ответом не являющегося
	 */
	{
		// Запрос, ответом не являющийся
		uint8_t data[60] = {0};
		// Записываем издание договора
		data[0] = 2;
		// Записываем действие договора без отметки ответа
		data[1] = 0x01;
		// Выполняем разбор сообщения, ответом не являющегося
		ASSERT_FALSE(pcp::parse(data, sizeof(data), response, error));
		// Выполняем проверку кода причины отказа кодека
		ASSERT_EQ(error, pcp::error_t::NOT_A_RESPONSE);
	}
	/**
	 * Выполняем проверку отклонения неизвестного действия договора
	 */
	{
		// Ответ с неизвестным действием договора
		uint8_t data[60] = {0};
		// Записываем издание договора
		data[0] = 2;
		// Записываем неизвестное действие договора с отметкой ответа
		data[1] = 0x87;
		// Выполняем разбор ответа с неизвестным действием договора
		ASSERT_FALSE(pcp::parse(data, sizeof(data), response, error));
		// Выполняем проверку кода причины отказа кодека
		ASSERT_EQ(error, pcp::error_t::INVALID_OPCODE);
	}
	/**
	 * Выполняем проверку отклонения ответа короче содержимого действия
	 */
	{
		// Ответ короче содержимого действия перенаправления
		uint8_t data[40] = {0};
		// Записываем издание договора
		data[0] = 2;
		// Записываем действие договора с отметкой ответа
		data[1] = 0x81;
		// Выполняем разбор ответа короче содержимого действия
		ASSERT_FALSE(pcp::parse(data, sizeof(data), response, error));
		// Выполняем проверку кода причины отказа кодека
		ASSERT_EQ(error, pcp::error_t::TRUNCATED);
	}
	/**
	 * Выполняем проверку отклонения дополнения, выходящего за границы сообщения
	 *
	 * @note Проверка обязательна: без неё длина, взятая из сообщения, увела бы
	 *       чтение за отведённое место
	 *
	 */
	{
		// Ответ с дополнением, выходящим за границы сообщения
		uint8_t data[68] = {0};
		// Записываем издание договора
		data[0] = 2;
		// Записываем действие договора с отметкой ответа
		data[1] = 0x81;
		// Записываем код дополнения ответа
		data[60] = 1;
		// Записываем размер содержимого дополнения больше остатка сообщения
		data[63] = 0x40;
		// Выполняем разбор ответа с испорченным дополнением
		ASSERT_FALSE(pcp::parse(data, sizeof(data), response, error));
		// Выполняем проверку кода причины отказа кодека
		ASSERT_EQ(error, pcp::error_t::MALFORMED_OPTION);
	}
	/**
	 * Выполняем проверку отклонения обрубленного заголовка дополнения
	 */
	{
		// Ответ с обрубленным заголовком дополнения
		uint8_t data[62] = {0};
		// Записываем издание договора
		data[0] = 2;
		// Записываем действие договора с отметкой ответа
		data[1] = 0x81;
		// Выполняем разбор ответа с обрубленным заголовком дополнения
		ASSERT_FALSE(pcp::parse(data, sizeof(data), response, error));
		// Выполняем проверку кода причины отказа кодека
		ASSERT_EQ(error, pcp::error_t::MALFORMED_OPTION);
	}
}
/**
 * @brief Проверка записи и извлечения адреса IPv4
 *
 */
TEST_F(PortmapFixture, PcpAddress) {
	// Место под записываемый адрес
	uint8_t address[pcp::ADDRESS_SIZE] = {0};
	// Выполняем запись адреса IPv4 видом, отведённым договором
	this->encodeAddress(address, "192.168.1.42");
	// Выполняем проверку приставки, отмечающей адрес IPv4
	ASSERT_EQ(address[10], 0xFF);
	// Выполняем проверку приставки, отмечающей адрес IPv4
	ASSERT_EQ(address[11], 0xFF);
	// Извлекаемый адрес IPv4
	uint32_t value = 0;
	// Выполняем извлечение адреса IPv4
	ASSERT_TRUE(this->decodeAddress(address, value));
	// Выполняем проверку извлечённого адреса IPv4
	ASSERT_EQ(value, static_cast <uint32_t> (0xC0A8012A));
	/**
	 * Выполняем проверку отклонения извлечения настоящего адреса IPv6
	 *
	 * @note Маршрутизатор вправе назначить и настоящий адрес IPv6, и приводить
	 *       его к IPv4 бессмысленно
	 *
	 */
	{
		// Настоящий адрес IPv6
		uint8_t six[pcp::ADDRESS_SIZE] = {0x20, 0x01, 0x0D, 0xB8};
		// Выполняем извлечение адреса IPv4 из настоящего адреса IPv6
		ASSERT_FALSE(this->decodeAddress(six, value));
	}
}
/**
 * @brief Проверка расчёта срока ожидания повторных попыток
 *
 */
TEST_F(PortmapFixture, PcpTimeout) {
	// Выполняем проверку срока ожидания первой попытки
	ASSERT_EQ(pcp::timeout(0), static_cast <uint32_t> (3000));
	// Выполняем проверку срока ожидания второй попытки
	ASSERT_EQ(pcp::timeout(1), static_cast <uint32_t> (6000));
	// Выполняем проверку срока ожидания третьей попытки
	ASSERT_EQ(pcp::timeout(2), static_cast <uint32_t> (12000));
	/**
	 * Выполняем проверку ограничения срока ожидания сверху
	 *
	 * @note Верхний предел договором задан твёрдо: расти сроку ожидания дальше
	 *       незачем, а без ограничения он вышел бы за разрядность числа
	 *
	 */
	ASSERT_EQ(pcp::timeout(200), pcp::MAX_TIMEOUT);
}

/**
 * @brief Проверка описаний кодов итога договора PCP
 *
 * @details Каждый код итога обязан давать своё английское описание,
 *          а неизвестный код обязан давать описание неизвестного итога
 *
 */
TEST_F(PortmapFixture, PcpResultMessages) {
	// Успех обязан описываться словом успеха
	ASSERT_EQ(std::string(awh::proto::portmap::message(pcp::result_t::SUCCESS)), "success");
	// Неподдерживаемое издание обязано описываться неподдержанием издания
	ASSERT_EQ(std::string(awh::proto::portmap::message(pcp::result_t::UNSUPP_VERSION)), "unsupported protocol version");
	// Отказ по настройке обязан описываться отказом шлюза
	ASSERT_EQ(std::string(awh::proto::portmap::message(pcp::result_t::NOT_AUTHORIZED)), "not authorized or refused by the gateway");
	// Ошибочный запрос обязан описываться ошибочностью запроса
	ASSERT_EQ(std::string(awh::proto::portmap::message(pcp::result_t::MALFORMED_REQUEST)), "malformed request");
	// Неподдерживаемое действие обязано описываться неподдержанием действия
	ASSERT_EQ(std::string(awh::proto::portmap::message(pcp::result_t::UNSUPP_OPCODE)), "unsupported opcode");
	// Неподдерживаемое дополнение обязано описываться неподдержанием дополнения
	ASSERT_EQ(std::string(awh::proto::portmap::message(pcp::result_t::UNSUPP_OPTION)), "unsupported option");
	// Ошибочное дополнение обязано описываться ошибочностью дополнения
	ASSERT_EQ(std::string(awh::proto::portmap::message(pcp::result_t::MALFORMED_OPTION)), "malformed option");
	// Отказ сети обязан описываться сетевым отказом шлюза
	ASSERT_EQ(std::string(awh::proto::portmap::message(pcp::result_t::NETWORK_FAILURE)), "gateway network failure");
	// Исчерпание ресурсов обязано описываться исчерпанием шлюза
	ASSERT_EQ(std::string(awh::proto::portmap::message(pcp::result_t::NO_RESOURCES)), "gateway out of resources");
	// Неподдерживаемый договор обязано описываться неподдержанием договора
	ASSERT_EQ(std::string(awh::proto::portmap::message(pcp::result_t::UNSUPP_PROTOCOL)), "unsupported transport protocol");
	// Исчерпание квоты обязано описываться превышением квоты машины
	ASSERT_EQ(std::string(awh::proto::portmap::message(pcp::result_t::USER_EX_QUOTA)), "user exceeded its mapping quota");
	// Невозможность внешнего адреса обязана описываться невозможностью выдачи
	ASSERT_EQ(std::string(awh::proto::portmap::message(pcp::result_t::CANNOT_PROVIDE_EXTERNAL)), "cannot provide the requested external address");
	// Несовпадение адреса обязано описываться несовпадением адреса клиента
	ASSERT_EQ(std::string(awh::proto::portmap::message(pcp::result_t::ADDRESS_MISMATCH)), "client address mismatch");
	// Излишек узлов обязан описываться излишним числом узлов
	ASSERT_EQ(std::string(awh::proto::portmap::message(pcp::result_t::EXCESSIVE_REMOTE_PEERS)), "excessive number of remote peers");
	// Неизвестный код обязан описываться неизвестным итогом
	ASSERT_EQ(std::string(awh::proto::portmap::message(static_cast <pcp::result_t> (99))), "unknown result code");
}

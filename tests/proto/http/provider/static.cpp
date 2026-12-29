/**
 * @file static.cpp
 * @date 2026-07-12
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
 * @brief Статические тесты провайдеров HTTP-сообщений — проверка создания и сброса объекта модуля,
 *        а также корректности формирования и сериализации структуры HTTP-запроса клиента и HTTP-ответа сервера
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартные заголовочные файлы
 */
#include <string>
#include <memory>
#include <utility>
#include <cstdint>

/**
 * Подключаем заголовочный файлы проекта
 */
#include "provider.hpp"

/**
 * Подписываемся на пространство имён HTTP-протокола
 */
using namespace awh::proto::http;

/**
 * @brief Метод проверки всех конструкторов объекта запроса клиента
 *
 */
TEST_F(ProviderFixture, RequestConstructorsTest){
	// Проверяем конструктор по умолчанию
	request_t request1;
	// Проверяем направление трафика по умолчанию
	ASSERT_EQ(request1.direct, direct_t::REQUEST);
	// Проверяем метод запроса по умолчанию
	ASSERT_EQ(request1.method, method_t::NONE);
	// Проверяем версию протокола по умолчанию
	ASSERT_EQ(request1.version, version_t::HTTP1_1);
	// Проверяем URI-адрес по умолчанию
	ASSERT_TRUE(request1.uri.empty());
	// Проверяем конструктор с указанием метода запроса
	request_t request2(method_t::POST);
	// Проверяем что метод запроса установлен
	ASSERT_EQ(request2.method, method_t::POST);
	// Проверяем конструктор с указанием версии протокола
	request_t request3(version_t::HTTP2);
	// Проверяем что версия протокола установлена
	ASSERT_EQ(request3.version, version_t::HTTP2);
	// Проверяем конструктор с указанием URI-адреса
	request_t request4(std::string("/index.html"));
	// Проверяем что URI-адрес установлен
	ASSERT_EQ(request4.uri, "/index.html");
	// Проверяем конструктор с указанием метода запроса и URI-адреса
	request_t request5(method_t::GET, "/search");
	// Проверяем что метод запроса установлен
	ASSERT_EQ(request5.method, method_t::GET);
	// Проверяем что URI-адрес установлен
	ASSERT_EQ(request5.uri, "/search");
	// Проверяем конструктор с указанием версии протокола и URI-адреса
	request_t request6(version_t::HTTP1_1, "/only-uri");
	// Проверяем что URI-адрес установлен
	ASSERT_EQ(request6.uri, "/only-uri");
	// Проверяем конструктор с указанием версии протокола и метода запроса
	request_t request7(version_t::HTTP2, method_t::HEAD);
	// Проверяем что метод запроса установлен
	ASSERT_EQ(request7.method, method_t::HEAD);
	// Проверяем что версия протокола установлена
	ASSERT_EQ(request7.version, version_t::HTTP2);
	// Проверяем конструктор с указанием версии протокола, метода запроса и URI-адреса
	request_t request8(version_t::HTTP1_1, method_t::PUT, "/upload");
	// Проверяем что версия протокола установлена
	ASSERT_EQ(request8.version, version_t::HTTP1_1);
	// Проверяем что метод запроса установлен
	ASSERT_EQ(request8.method, method_t::PUT);
	// Проверяем что URI-адрес установлен
	ASSERT_EQ(request8.uri, "/upload");
}

/**
 * @brief Метод проверки всех конструкторов объекта ответа сервера
 *
 */
TEST_F(ProviderFixture, ResponseConstructorsTest){
	// Проверяем конструктор по умолчанию
	response_t response1;
	// Проверяем направление трафика по умолчанию
	ASSERT_EQ(response1.direct, direct_t::RESPONSE);
	// Проверяем код ответа по умолчанию
	ASSERT_EQ(response1.code, 0u);
	// Проверяем версию протокола по умолчанию
	ASSERT_EQ(response1.version, version_t::HTTP1_1);
	// Проверяем что сообщение сервера по умолчанию пустое
	ASSERT_TRUE(response1.message.empty());
	// Проверяем конструктор с указанием кода ответа
	response_t response2(static_cast <uint16_t> (200));
	// Проверяем что код ответа установлен
	ASSERT_EQ(response2.code, 200u);
	// Проверяем конструктор с указанием версии протокола
	response_t response3(version_t::HTTP2);
	// Проверяем что версия протокола установлена
	ASSERT_EQ(response3.version, version_t::HTTP2);
	// Проверяем конструктор с указанием сообщения сервера
	response_t response4(std::string("Custom"));
	// Проверяем что сообщение сервера установлено
	ASSERT_EQ(response4.message, "Custom");
	// Проверяем конструктор с указанием версии протокола и кода ответа
	response_t response5(version_t::HTTP2, static_cast <uint16_t> (204));
	// Проверяем что версия протокола установлена
	ASSERT_EQ(response5.version, version_t::HTTP2);
	// Проверяем что код ответа установлен
	ASSERT_EQ(response5.code, 204u);
	// Проверяем конструктор с указанием кода ответа и сообщения сервера
	response_t response6(static_cast <uint16_t> (404), "Not Found");
	// Проверяем что код ответа установлен
	ASSERT_EQ(response6.code, 404u);
	// Проверяем что сообщение сервера установлено
	ASSERT_EQ(response6.message, "Not Found");
	// Проверяем конструктор с указанием версии протокола и сообщения сервера
	response_t response7(version_t::HTTP1_1, std::string("Only Message"));
	// Проверяем что сообщение сервера установлено
	ASSERT_EQ(response7.message, "Only Message");
	// Проверяем конструктор с указанием версии протокола, кода ответа и сообщения сервера
	response_t response8(version_t::HTTP1_1, static_cast <uint16_t> (500), "Internal Server Error");
	// Проверяем что версия протокола установлена
	ASSERT_EQ(response8.version, version_t::HTTP1_1);
	// Проверяем что код ответа установлен
	ASSERT_EQ(response8.code, 500u);
	// Проверяем что сообщение сервера установлено
	ASSERT_EQ(response8.message, "Internal Server Error");
}

/**
 * @brief Метод проверки копирования и перемещения объекта запроса клиента
 *
 */
TEST_F(ProviderFixture, RequestCopyMoveTest){
	// Создаём исходный объект запроса клиента
	request_t source(version_t::HTTP1_1, method_t::POST, "/submit");
	// Проверяем конструктор копирования
	request_t copy(source);
	// Проверяем что скопированный объект равен исходному
	ASSERT_TRUE(copy == source);
	// Проверяем оператор копирования
	request_t assigned;
	// Выполняем присваивание копированием
	assigned = source;
	// Проверяем что присвоенный объект равен исходному
	ASSERT_TRUE(assigned == source);
	// Проверяем конструктор перемещения
	request_t moved(std::move(copy));
	// Проверяем что перемещённый объект содержит корректные данные
	ASSERT_EQ(moved.method, method_t::POST);
	// Проверяем что URI-адрес перемещён корректно
	ASSERT_EQ(moved.uri, "/submit");
	// Проверяем что исходный объект сброшен на значения по умолчанию
	ASSERT_EQ(copy.method, method_t::NONE);
	// Проверяем оператор перемещения
	request_t movedAssigned;
	// Выполняем присваивание перемещением
	movedAssigned = std::move(assigned);
	// Проверяем что перемещённый объект содержит корректные данные
	ASSERT_EQ(movedAssigned.uri, "/submit");
	// Проверяем что исходный объект сброшен на значения по умолчанию
	ASSERT_EQ(assigned.method, method_t::NONE);
}

/**
 * @brief Метод проверки копирования и перемещения объекта ответа сервера
 *
 */
TEST_F(ProviderFixture, ResponseCopyMoveTest){
	// Создаём исходный объект ответа сервера
	response_t source(version_t::HTTP1_1, static_cast <uint16_t> (201), "Created");
	// Проверяем конструктор копирования
	response_t copy(source);
	// Проверяем что скопированный объект равен исходному
	ASSERT_TRUE(copy == source);
	// Проверяем оператор копирования
	response_t assigned;
	// Выполняем присваивание копированием
	assigned = source;
	// Проверяем что присвоенный объект равен исходному
	ASSERT_TRUE(assigned == source);
	// Проверяем конструктор перемещения
	response_t moved(std::move(copy));
	// Проверяем что перемещённый объект содержит корректные данные
	ASSERT_EQ(moved.code, 201u);
	// Проверяем что сообщение сервера перемещено корректно
	ASSERT_EQ(moved.message, "Created");
	// Проверяем что код исходного объекта сброшен на значение по умолчанию
	ASSERT_EQ(copy.code, 0u);
	// Проверяем оператор перемещения
	response_t movedAssigned;
	// Выполняем присваивание перемещением
	movedAssigned = std::move(assigned);
	// Проверяем что перемещённый объект содержит корректные данные
	ASSERT_EQ(movedAssigned.code, 201u);
	// Проверяем что код исходного объекта сброшен на значение по умолчанию
	ASSERT_EQ(assigned.code, 0u);
}

/**
 * @brief Метод проверки операторов сравнения объектов запроса и ответа
 *
 */
TEST_F(ProviderFixture, ProviderEqualityTest){
	// Создаём два одинаковых объекта запроса
	request_t request1(version_t::HTTP1_1, method_t::GET, "/a"), request2(version_t::HTTP1_1, method_t::GET, "/a");
	// Проверяем что одинаковые запросы равны
	ASSERT_TRUE(request1 == request2);
	// Проверяем что оператор неравенства работает корректно
	ASSERT_FALSE(request1 != request2);
	// Изменяем метод второго запроса
	request2.method = method_t::POST;
	// Проверяем что запросы с разными методами не равны
	ASSERT_TRUE(request1 != request2);
	// Создаём два одинаковых объекта ответа
	response_t response1(version_t::HTTP1_1, static_cast <uint16_t> (200), "OK"), response2(version_t::HTTP1_1, static_cast <uint16_t> (200), "OK");
	// Проверяем что одинаковые ответы равны
	ASSERT_TRUE(response1 == response2);
	// Изменяем код второго ответа
	response2.code = 500;
	// Проверяем что ответы с разными кодами не равны
	ASSERT_TRUE(response1 != response2);
}

/**
 * @brief Метод проверки клонирования провайдеров без срезки производного класса
 *
 */
TEST_F(ProviderFixture, ProviderCloneTest){
	// Создаём исходный объект запроса клиента
	request_t request(version_t::HTTP2, method_t::PATCH, "/resource");
	// Клонируем объект запроса через базовый интерфейс провайдера
	std::unique_ptr <provider_t> clonedRequest = request.clone();
	// Проверяем что клон создан
	ASSERT_TRUE(clonedRequest != nullptr);
	// Проверяем что направление трафика клона соответствует запросу
	ASSERT_EQ(clonedRequest->direct, direct_t::REQUEST);
	// Безопасно приводим клон к типу запроса (тип подтверждён флагом direct)
	const request_t * clonedRequestPtr = static_cast <const request_t *> (clonedRequest.get());
	// Проверяем что производная часть склонирована без срезки
	ASSERT_EQ(clonedRequestPtr->method, method_t::PATCH);
	// Проверяем что URI-адрес склонирован корректно
	ASSERT_EQ(clonedRequestPtr->uri, "/resource");
	// Создаём исходный объект ответа сервера
	response_t response(version_t::HTTP1_1, static_cast <uint16_t> (403), "Forbidden");
	// Клонируем объект ответа через базовый интерфейс провайдера
	std::unique_ptr <provider_t> clonedResponse = response.clone();
	// Проверяем что клон создан
	ASSERT_TRUE(clonedResponse != nullptr);
	// Проверяем что направление трафика клона соответствует ответу
	ASSERT_EQ(clonedResponse->direct, direct_t::RESPONSE);
	// Безопасно приводим клон к типу ответа (тип подтверждён флагом direct)
	const response_t * clonedResponsePtr = static_cast <const response_t *> (clonedResponse.get());
	// Проверяем что производная часть склонирована без срезки
	ASSERT_EQ(clonedResponsePtr->code, 403u);
	// Проверяем что сообщение сервера склонировано корректно
	ASSERT_EQ(clonedResponsePtr->message, "Forbidden");
}

/**
 * @brief Проверка названий редких методов запроса провайдера
 *
 * @details WebDAV-граничные методы обязаны называться каноническими
 *          именами своими, а неустановленный метод обязан давать пустое
 *          имя, а не имя соседа по перечислению
 *
 */
TEST_F(ProviderFixture, RareMethodNamesTest){
	/**
	 * Перебираем пары редких методов и их канонических имён
	 */
	for(const auto & pair : std::vector <std::pair <method_t, const char *>> {
		{method_t::ACL, "ACL"},
		{method_t::COPY, "COPY"},
		{method_t::LOCK, "LOCK"},
		{method_t::MOVE, "MOVE"},
		{method_t::BIND, "BIND"},
		{method_t::MKCOL, "MKCOL"},
		{method_t::MERGE, "MERGE"},
		{method_t::REPORT, "REPORT"},
		{method_t::SEARCH, "SEARCH"},
		{method_t::UNLOCK, "UNLOCK"},
		{method_t::REBIND, "REBIND"},
		{method_t::UNBIND, "UNBIND"},
		{method_t::CHECKOUT, "CHECKOUT"},
		{method_t::PROPFIND, "PROPFIND"},
		{method_t::PROPPATCH, "PROPPATCH"}
	}){
		// Запрос с редким методом проверяемого вида
		const request_t request(version_t::HTTP2, pair.first, "/resource");
		// Название метода обязано совпасть с каноническим именем вида
		ASSERT_EQ(methodName(&request), pair.second) << "метод " << static_cast <uint16_t> (pair.first);
	}
	// Запрос без установленного метода
	const request_t unset(version_t::HTTP2, method_t::NONE, "/resource");
	// Название неустановленного метода обязано быть пустым
	ASSERT_EQ(methodName(&unset), "");
	// Запрос с UNKNOWN-методом обязан дать исходное написание метода
	request_t unknown(version_t::HTTP2, method_t::UNKNOWN, "/resource");
	// Задаём исходное написание нераспознанного метода полю указания
	unknown.methodName = "PURGE";
	// Название неизвестного метода обязано читаться из поля указания метода
	ASSERT_EQ(methodName(&unknown), "PURGE");
}

/**
 * @brief Проверка пустого провайдера запроса и ответа
 *
 * @details Свежие провайдеры обязаны нести пустые поля: неустановленный
 *          метод, пустой URI и пустой адресат
 *
 */
TEST_F(ProviderFixture, EmptyProvidersHaveEmptyFieldsTest){
	// Свежий запрос без установки метода
	const request_t request;
	// Метод свежего запроса обязан быть неустановленным
	ASSERT_EQ(request.method, method_t::NONE);
	// Исходное написание метода свежего запроса обязано быть пустым
	ASSERT_TRUE(request.methodName.empty());
	// URI свежего запроса обязан быть пустым
	ASSERT_TRUE(request.uri.empty());
	// Свежий ответ без установки кода
	const response_t response;
	// Код свежего ответа обязан быть нулевым
	ASSERT_EQ(response.code, 0u);
	// Сообщение свежего ответа обязано быть пустым
	ASSERT_TRUE(response.message.empty());
}

/**
 * @brief Проверка провайдера с пустым URI и пустым именем метода
 *
 * @details Запрос с пустым URI обязан нести пустые поля, а название
 *          неустановленного метода обязано читаться пустым
 *
 */
TEST_F(ProviderFixture, EmptyUriAndMethodNameTest){
	// Запрос с пустым URI и неустановленным методом
	const request_t request(version_t::HTTP1_1, method_t::NONE, "");
	// URI запроса с пустым адресом обязан быть пуст
	ASSERT_TRUE(request.uri.empty());
	// Название неустановленного метода обязано быть пустым
	ASSERT_EQ(methodName(&request), "");
	// Запрос с UNKNOWN-методом и пустым исходным написанием
	const request_t unknown(version_t::HTTP1_1, method_t::UNKNOWN, "");
	// Название UNKNOWN-метода без исходного написания обязано быть пустым
	ASSERT_EQ(methodName(&unknown), "");
}

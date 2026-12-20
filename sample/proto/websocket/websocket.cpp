/**
 * @file websocket.cpp
 * @date 2026-12-08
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
 * @brief Пример работы с протоколом WebSocket — демонстрация рукопожатия и обмена кадрами
 *        между клиентской и серверной сторонами протокола поверх потокового и сообщенного кадрирования
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартные модули
 */
#include <string>
#include <vector>
#include <cstdint>
#include <iomanip>
#include <iostream>

/**
 * Подключаем заголовочные файлы проекта
 */
#include "../../../include/proto/websocket/client.hpp"
#include "../../../include/proto/websocket/server.hpp"

/**
 * Используем пространство имён AWH
 */
using namespace awh;
/**
 * Используем пространство имён протоколов
 */
using namespace awh::proto;

/**
 * @brief Функция вывода бинарного кадра в консоль
 *
 * @param title название выводимого кадра
 * @param data  бинарный буфер данных кадра
 * @param size  размер бинарного буфера данных кадра
 *
 */
static void printFrame(const string & title, const uint8_t * data, const size_t size) noexcept {
	// Выводим название и размер кадра
	cout << title << " (" << size << " bytes):";
	/**
	 * Переходим по всем байтам кадра
	 */
	for(size_t index = 0; index < size; index++)
		// Выводим очередной байт кадра в шестнадцатеричном виде
		cout << " " << hex << uppercase << setw(2) << setfill('0') << static_cast <uint16_t> (data[index]);
	// Восстанавливаем параметры потока вывода
	cout << dec << nouppercase << setfill(' ') << endl;
}
/**
 * @brief Функция демонстрации рукопожатия WebSocket между клиентом и сервером
 *
 */
static void sampleHandshake() noexcept {
	// Печатаем заголовок демонстрации
	cout << " ======== HANDSHAKE ======== " << endl;
	// Создаём объект криптографии для выработки ключей
	crypto_t crypto;
	// Создаём объект клиента WebSocket
	websocket::client_t client;
	// Создаём объект сервера WebSocket
	websocket::server_t server;
	// Устанавливаем объект криптографии клиенту
	client.crypto(&crypto);
	// Устанавливаем объект криптографии серверу
	server.crypto(&crypto);
	// Устанавливаем поддерживаемый подпротокол сервера
	server.subprotocols({"chat"});
	// Формируем параметры запроса рукопожатия клиента
	websocket_t::handshake_t request = client.request({"chat"}, {});
	// Выводим ключ запроса клиента
	cout << "Sec-WebSocket-Key: " << request.key << endl;
	// Проверяем запрос клиента на сервере
	if(server.validate(request)){
		// Формируем параметры ответа сервера
		websocket_t::handshake_t answer = server.response(request);
		// Выводим ключ ответа сервера
		cout << "Sec-WebSocket-Accept: " << answer.accept << endl;
		// Выводим выбранный подпротокол
		cout << "Sec-WebSocket-Protocol: " << answer.protocol << endl;
		// Проверяем ответ сервера на клиенте
		cout << "Client validates answer: " << (client.validate(answer) ? "OK" : "FAIL") << endl;
	}
}
/**
 * @brief Функция демонстрации обмена кадрами поверх потокового кадрирования
 *
 */
static void sampleStream() noexcept {
	// Печатаем заголовок демонстрации
	cout << " ======== STREAM FRAMING ======== " << endl;
	// Создаём объект клиента WebSocket
	websocket::client_t client;
	// Создаём объект сервера WebSocket
	websocket::server_t server;
	// Создаём контекст сборки клиента
	websocket_t::ctx_t out;
	// Устанавливаем завершающий кадр
	out.frame.fin = true;
	// Устанавливаем текстовый код операции
	out.frame.opcode = websocket_t::opcode_t::TEXT;
	// Задаём полезную нагрузку сообщения
	out.frame.payload = {'H', 'e', 'l', 'l', 'o'};
	// Буфер и размер собранного кадра
	// Буфер собранного кадра
	uint8_t * data = nullptr;
	// Размер собранного кадра
	size_t size = 0;
	// Собираем маскированный кадр клиента
	if(client.buffer(&data, size, out)){
		// Выводим собранный кадр клиента
		printFrame("Client frame", data, size);
		// Создаём контекст разбора сервера
		websocket_t::ctx_t in;
		// Устанавливаем потоковое кадрирование
		in.framing = websocket_t::framing_t::STREAM;
		// Разбираем кадр на сервере
		if(server.parse(data, size, in)){
			// Собираем текст сообщения из накопителя
			const string message(in.message.begin(), in.message.end());
			// Выводим доставленное сообщение
			cout << "Server received: " << message << endl;
		}
	}
}
/**
 * @brief Функция демонстрации обмена кадрами поверх кадрирования по границе сообщения
 *
 */
static void sampleMessage() noexcept {
	// Печатаем заголовок демонстрации
	cout << " ======== MESSAGE FRAMING (SCTP SEQPACKET) ======== " << endl;
	// Создаём контекст сборки сервера
	websocket_t::ctx_t out;
	// Создаём объект сервера WebSocket
	websocket::server_t server;
	// Создаём объект клиента WebSocket
	websocket::client_t client;
	// Устанавливаем завершающий кадр
	out.frame.fin = true;
	// Устанавливаем двоичный код операции
	out.frame.opcode = websocket_t::opcode_t::BINARY;
	// Задаём полезную нагрузку сообщения
	out.frame.payload = {0x01, 0x02, 0x03};
	// Буфер и размер собранного кадра
	// Буфер собранного кадра
	uint8_t * data = nullptr;
	// Размер собранного кадра
	size_t size = 0;
	// Собираем немаскированный кадр сервера
	if(server.buffer(&data, size, out)){
		// Выводим собранный кадр сервера
		printFrame("Server frame", data, size);
		// Создаём контекст разбора клиента
		websocket_t::ctx_t in;
		// Устанавливаем кадрирование по границе сообщения
		in.framing = websocket_t::framing_t::MESSAGE;
		// Разбираем сообщение, равное кадру, на клиенте
		if(client.parse(data, size, in)){
			// Выводим размер доставленной полезной нагрузки
			cout << "Client received bytes: " << in.message.size() << endl;
		}
	}
}
/**
 * @brief Точка входа набора демонстраций протокола WebSocket
 *
 * @return код завершения работы
 *
 */
int32_t main(){
	// Демонстрируем рукопожатие WebSocket
	sampleHandshake();
	// Демонстрируем обмен поверх потокового кадрирования
	sampleStream();
	// Демонстрируем обмен поверх кадрирования по границе сообщения
	sampleMessage();
	// Возвращаем код успешного завершения
	return EXIT_SUCCESS;
}

/**
 * @file honey.cpp
 * @date 2026-12-05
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
 * @brief Пример работы с honey-контейнером — сбор корпуса обманки, обучение модели, запись
 *        контейнера, чтение на верном и неверном пароле, отказ по пределу размера, подпись
 *        и упаковка контейнера в каркас файла
 *
 * @copyright Copyright © 2026
 *
 */

/**
 * Стандартные модули
 */
#include <iomanip>
#include <iostream>
#include <string_view>

/**
 * Подключаем заголовочный файл A-NTS
 */
#include <nts/sign/ed25519.hpp>

/**
 * Подключаем заголовочные файлы проекта
 */
#include "../../include/sys/fmk.hpp"
#include "../../include/cryptography/honey.hpp"

/**
 * Используем пространство имён AWH
 */
using namespace awh;

/**
 * Используем стандартное пространство имён
 */
using namespace std;

/**
 * @brief Функция вывода двоичного буфера шестнадцатеричной записью
 *
 * @param title название выводимого буфера
 * @param data  выводимый буфер
 *
 */
static void print(const string & title, const vector <uint8_t> & data) noexcept {
	// Выводим название буфера
	cout << title << " (" << data.size() << " octets): ";
	/**
	 * Перебираем октеты буфера
	 */
	for(size_t i = 0; i < data.size(); i++){
		// Выводим первые двенадцать октетов буфера
		if(i < 12)
			// Выводим очередной октет шестнадцатеричной записью
			cout << hex << setw(2) << setfill('0') << static_cast <uint32_t> (data.at(i));
		// Обрываем вывод длинного буфера многоточием
		else {
			// Выводим признак обрыва вывода
			cout << "...";
			// Выходим из цикла вывода
			break;
		}
	}
	// Возвращаем запись вывода к десятичной
	cout << dec << endl;
}
/**
 * @brief Функция получения вида пароля из строки
 *
 * @param text строка пароля
 * @return      вид пароля
 *
 */
static string_view viewOf(const string & text) noexcept {
	// Вид пароля
	return string_view(text.data(), text.size());
}
/**
 * @brief Точка входа приложения
 *
 * @param argc длина массива параметров
 * @param argv массив параметров
 * @return     код выхода из приложения
 *
 */
int32_t main(int32_t argc, char * argv[]){
	/**
	 * Заводим модуль ядра первым делом
	 *
	 * @note Заведение захватывает выдачу памяти процесса и обязательно идти
	 *       ДО всякой выдачи и ДО порождения потоков
	 *
	 */
	fmk::initialize();
	// Путь к корпусу обманки: без параметра корпус генерируется автоматически
	const string path = ((argc > 1) ? argv[1] : "");
	// Создаём объект honey-контейнера
	Honey honey;
	// Печатаем заголовок вывода подготовки модели
	cout << " ======== DUMMY HOUSING AND MODEL ======== " << endl;
	// Собираем корпус обманки
	if(!honey.corpus(path)){
		// Выводим сообщение об отказе сбора корпуса
		cout << "It was not possible to assemble the decoy housing." << endl;
		// Возвращаем код отказа
		return EXIT_FAILURE;
	}
	// Выводим объём собранного корпуса обманки
	cout << "Dummy housing: " << honey.volume() << " octets" << endl;
	// Выводим хэш привязки модели к корпусу
	cout << "Attaching the model to the body: " << hex << honey.binding() << dec << endl;
	// Обучаем модель на корпусе обманки
	if(!honey.train()){
		// Выводим сообщение об отказе обучения модели
		cout << "It was not possible to train the model on the dummy enclosure." << endl;
		// Возвращаем код отказа
		return EXIT_FAILURE;
	}
	// Выводим размер квантованной статистики модели
	cout << "Model statistics: " << honey.model().size() << " nodes" << endl;
	// Возвращаем пустую строку
	cout << endl;
	// Печатаем заголовок вывода записи и чтения
	cout << " ======== WRITING AND READING A CONTAINER ======== " << endl;
	// Строка груза
	const string text = "Honey-container payload: length is openly declared, key is derived from a password";
	// Буфер груза
	const vector <uint8_t> payload(text.begin(), text.end());
	// Строка верного пароля
	const string right = "password";
	// Строка неверного пароля
	const string wrong = "someone else's password";
	// Контейнер записи
	vector <uint8_t> container;
	// Записываем контейнер
	if(!honey.write(payload.data(), payload.size(), viewOf(right), container)){
		// Выводим сообщение об отказе записи контейнера
		cout << "Failed to write the container" << endl;
		// Возвращаем код отказа
		return EXIT_FAILURE;
	}
	// Выводим размер записанного контейнера
	cout << "Container: " << container.size() << " octets, seed field: " << honey::field(payload.size()) << " octets" << endl;
	// Груз чтения на верном пароле
	vector <uint8_t> back;
	// Читаем контейнер на верном пароле
	if(!honey.read(container.data(), container.size(), viewOf(right), back)){
		// Выводим сообщение об отказе чтения контейнера
		cout << "Could not read the container" << endl;
		// Возвращаем код отказа
		return EXIT_FAILURE;
	}
	// Выводим груз, прочитанный на верном пароле
	print("Load on the correct password", back);
	// Выводим результат сравнения груза с исходным
	cout << "The shipment matched the original: " << ((back == payload) ? "Yes" : "No") << endl;
	// Вывод чтения на неверном пароле
	vector <uint8_t> decoy;
	// Читаем контейнер на неверном пароле
	if(!honey.read(container.data(), container.size(), viewOf(wrong), decoy)){
		// Выводим сообщение об отказе чтения контейнера
		cout << "Could not read the container due to an incorrect password" << endl;
		// Возвращаем код отказа
		return EXIT_FAILURE;
	}
	// Выводим вывод, полученный на неверном пароле
	print("Withdrawal with an incorrect password", decoy);
	/**
	 * Неверный пароль отказа не даёт: вывод той же длины, что и груз, а содержание
	 * определяется статистикой корпуса обманки
	 */
	// Выводим длину вывода на неверном пароле
	cout << "Length of output for an incorrect password: " << decoy.size() << " octets, payload length: " << payload.size() << " octets" << endl;
	// Возвращаем пустую строку
	cout << endl;
	// Печатаем заголовок вывода соли и предела
	cout << " ======== SALT AND THE SIZE LIMIT ======== " << endl;
	// Второй контейнер того же груза
	vector <uint8_t> again;
	// Записываем тот же груз ещё раз
	if(honey.write(payload.data(), payload.size(), viewOf(right), again)){
		// Выводим размер второго контейнера
		cout << "Second container of the same cargo: " << again.size() << " octets" << endl;
		// Выводим результат сравнения контейнеров одного груза
		cout << "The containers for a single shipment matched: " << ((again == container) ? "Yes" : "No") << endl;
	}
	// Контейнер записи сверх предела
	vector <uint8_t> refused;
	// Записываем контейнер в предел, которого не хватает
	if(!honey.write(payload.data(), payload.size(), viewOf(right), refused, 64)){
		// Выводим сообщение об отказе записи сверх предела
		cout << "Write beyond limit: rejection, no truncation" << endl;
		// Выводим размер контейнера после отказа
		cout << "Container size after failure: " << refused.size() << " octets" << endl;
	}
	// Возвращаем пустую строку
	cout << endl;
	// Печатаем заголовок вывода подписи
	cout << " ======== CONTAINER SIGNATURE ======== " << endl;
	// Модуль подписи
	nts::sign::ed25519_t signer;
	// Зерно ключа подписи
	uint8_t secret[32];
	// Открытый ключ проверки подписи
	uint8_t key[32];
	// Вырабатываем ключ подписи
	if(signer.generate(secret, sizeof(secret)) && signer.key(key, sizeof(key))){
		// Подписанный контейнер
		vector <uint8_t> signed_;
		// Записываем подписанный контейнер
		if(honey.write(payload.data(), payload.size(), viewOf(right), signed_, honey::CONTAINER_LIMIT, 0, honey::params_t(), string_view(reinterpret_cast <const char *> (secret), sizeof(secret)))){
			// Выводим размер подписанного контейнера
			cout << "Signed container: " << signed_.size() << " octets" << endl;
			// Груз чтения подписанного контейнера
			vector <uint8_t> verified;
			// Читаем подписанный контейнер на открытом ключе проверки
			if(honey.read(signed_.data(), signed_.size(), viewOf(right), verified, string_view(reinterpret_cast <const char *> (key), sizeof(key))))
				// Выводим результат проверки подписи
				cout << "Signature accepted, shipment matches the original: " << ((verified == payload) ? "Yes" : "No") << endl;
			// Читаем подписанный контейнер без ключа проверки
			if(!honey.read(signed_.data(), signed_.size(), viewOf(right), verified))
				// Выводим сообщение об отказе чтения без ключа проверки
				cout << "Reading a signed container without a verification key: denied" << endl;
		}
	}
	// Возвращаем пустую строку
	cout << endl;
	// Печатаем заголовок вывода каркаса файла
	cout << " ======== FILE FRAME ======== " << endl;
	// Контейнер, упакованный в каркас файла JPEG
	vector <uint8_t> framed;
	// Записываем контейнер в каркасе файла JPEG
	if(!honey.write(payload.data(), payload.size(), viewOf(right), framed, honey::CONTAINER_LIMIT, 0, honey::params_t(), string_view(), honey::frame_t::JPEG)){
		// Выводим сообщение об отказе записи контейнера в каркасе
		cout << "Failed to write the container in the file frame" << endl;
		// Возвращаем код отказа
		return EXIT_FAILURE;
	}
	// Выводим размер файла с каркасом и размер контейнера внутри него
	cout << "JPEG file with a container inside: " << framed.size() << " octets, container: " << container.size() << " octets" << endl;
	// Груз чтения из каркаса на верном пароле
	vector <uint8_t> framedBack;
	// Читаем контейнер из каркаса на верном пароле
	if(!honey.read(framed.data(), framed.size(), viewOf(right), framedBack)){
		// Выводим сообщение об отказе чтения контейнера из каркаса
		cout << "Could not read the container from the file frame" << endl;
		// Возвращаем код отказа
		return EXIT_FAILURE;
	}
	// Выводим результат сравнения груза из каркаса с исходным
	cout << "The shipment from the file frame matched the original: " << ((framedBack == payload) ? "Yes" : "No") << endl;
	// Вывод чтения из каркаса на неверном пароле
	vector <uint8_t> framedDecoy;
	// Читаем контейнер из каркаса на неверном пароле
	if(honey.read(framed.data(), framed.size(), viewOf(wrong), framedDecoy))
		// Выводим длину вывода на неверном пароле
		cout << "Output length for an incorrect password: " << framedDecoy.size() << " octets" << endl;
	// Возвращаем пустую строку
	cout << endl;
	// Возвращаем результат
	return EXIT_SUCCESS;
}

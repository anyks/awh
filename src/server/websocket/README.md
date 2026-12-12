# Серверный фасад WebSocket (RFC 6455)

`awh::server::Websocket` (`websocket_t`) — серверная сторона WebSocket поверх кодека
`proto/websocket`: принимает соединения, выполняет рукопожатие и отдаёт потребителю
собранные сообщения. Транспорт выбирается версией HTTP и протоколом слушателя:

| транспорт | как задаётся | рукопожатие |
|---|---|---|
| HTTP/1.1 поверх TCP | `version(proto::http::version_t::HTTP1_1)` — по умолчанию | Upgrade, ответ `101 Switching Protocols` |
| HTTP/2 поверх TCP | `version(proto::http::version_t::HTTP2)` | расширенный CONNECT (RFC 8441), ответ `200` |
| HTTP/3 поверх QUIC | `version(proto::http::version_t::HTTP3)` + TLS-конструктор | расширенный CONNECT (RFC 9220), ответ `200` |
| SCTP SOCK_STREAM | слушатель SCTP, сокет `STREAM` | нет: кадры сразу после принятия |
| SCTP SOCK_SEQPACKET | слушатель SCTP, сокет `SEQPACKET` | нет: кадры сразу после принятия |

Для HTTP-транспортов версия задаётся методом `version(...)`. Для SCTP версия значения
не имеет: кадрирование выбирается по типу сокета принятого соединения
(`STREAM` разбирает поток байтов, `SEQPACKET` сохраняет границы сообщений).

## Состав

| файл | роль |
|---|---|
| `include/server/websocket.hpp` | публичный API фасада; приватные фронты только объявлены |
| `src/server/websocket.cpp` | ядро: диспетчеризация событий в текущий фронт, публичные `send`/`sendMessage`/`close` |
| `src/server/websocket/front.cpp` | базовый фронт: состояние сессий, разбор/диспетчеризация кадров, рукопожатие; без наследника обслуживает SCTP |
| `src/server/websocket/http1.cpp` | HTTP/1.1: запрос Upgrade парсером, ответ 101 |
| `src/server/websocket/http2.cpp` | HTTP/2: преамбула и SETTINGS, поток расширенного CONNECT |
| `src/server/websocket/http3.cpp` | HTTP/3: SETTINGS, поток QUIC, проводной буфер с отложенным FIN |
| `src/server/websocket/internal/front.hpp` | определения приватных вложенных фронтов (в поставку SDK не входит) |

Фронт выбирается при принятии соединения (HTTP/3 — по открытию соединения QUIC) и хранится
по идентификатору события. Одно соединение HTTP/1.1 и SCTP несёт одну сессию WebSocket
(поток `sid = 0`); каждый поток HTTP/2 и HTTP/3 — отдельную сессию со своим контекстом кодека.

## Публичный API

```cpp
server::websocket_t server;                       // HTTP/1.1 по умолчанию
server.version(proto::http::version_t::HTTP2);    // либо HTTP3
server.subprotocols({"chat", "superchat"});       // поддерживаемые подпротоколы
server.callback(callbacks);                       // message/ping/pong/close, см. ниже

server.init(event::family_t::IPV4, event::type_t::STREAM, event::protocol_t::TCP);
server.setHost("127.0.0.1");
server.setPort(24800);
server.on<void (const event::status_t)>("status", &Demo::serverStatus, this, _1);
server.start();                                   // блокирующий цикл событий
```

Для HTTP/3 фасад создаётся с TLS-контекстом:
`server::websocket_t server(tls::coder::id_t)` и инициализируется как
`init(IPV4, DATAGRAM, QUIC)` с параметрами QUIC (`params(...)` — метод базового фасада).

Отправка и закрытие:

```cpp
bool ok = server.sendMessage(cid, data, size, true);          // соединение: TCP/SCTP или HTTP/1.1
bool ok2 = server.sendMessage(cid, sid, data, size, false);   // поток: HTTP/2 и HTTP/3
server.close(cid, 1000, "bye");                               // закрыть всё соединение
server.close(cid, sid, 1001, "");                             // закрыть один поток
```

Обе перегрузки `sendMessage` собирают завершающий кадр (`TEXT` при `text=true`, иначе `BINARY`)
и возвращают успех сборки/постановки в транспорт. Частично принятые кадры досылаются
по готовности потока (`writable`), порядок кадров не нарушается.

## permessage-deflate (RFC 7692)

Расширение включается методом `permessageDeflate(true)`. Параметры направлений задаются
одним методом с указанием направления — `compressor::event_t::ENCODE` (собственное
кодирование фасада) либо `compressor::event_t::DECODE` (декодирование):

```cpp
client.permessageDeflate(true);
client.takeover(compressor::event_t::ENCODE, true);   // контекст сжатия между сообщениями
client.takeover(compressor::event_t::DECODE, false);  // декодирование без переиспользования
client.windowBits(compressor::event_t::ENCODE, 12);   // предел окна собственного сжатия
client.windowBits(compressor::event_t::DECODE, 10);   // предел окна декодирования
client.offerWindow(compressor::event_t::ENCODE, true); // поддержка client_max_window_bits
```

У клиента направление `ENCODE` отвечает параметрам `client_*`, `DECODE` — `server_*`;
у сервера наоборот: `ENCODE` — `server_*`, `DECODE` — `client_*`. Направления
независимы: сервер вправе запретить takeover клиенту, сохранив свой.

## Обратные вызовы потребителя

Регистрация — методом `callback(const callback_t &)`. Сигнатуры едины для всех транспортов;
для HTTP/1.1 и SCTP идентификатор потока всегда `0`.

| имя | сигнатура | когда |
|---|---|---|
| `message` | `void(cid, sid, data, size, text)` | собрано полное сообщение (только по завершающему кадру) |
| `ping` | `void(cid, sid, data, size)` | принят PING; фасад сам отвечает PONG той же нагрузкой |
| `pong` | `void(cid, sid, data, size)` | принят PONG |
| `close` | `void(cid, sid, code)` | принят CLOSE; фасад отвечает встречным CLOSE |

События слушателя и соединения идут обычным путём базового `server_t`:
`init(...)`, `setHost`, `setPort`, `listen(...)`, `start()`, `stop()`, а сообщения — через
именованные коллбэки выше (`on<...>("status"/"message", ...)` — регистрация обработчиков
методами-членами с `this` и заполнителями; захватывающие лямбды в `.on(...)` фасада не работают,
лямбды допустимы только у парсеров HTTP).

## Рукопожатие и подпротоколы

Ключ запроса и версия берутся кодеком из заголовков (`Sec-WebSocket-Key`,
`Sec-WebSocket-Version`); корректный запрос получает ключ ответа и, если предложенные
клиентом подпротоколы пересекаются с `subprotocols(...)`, — первый по серверному списку
выбранный подпротокол. Некорректное рукопожатие отклоняется до переключения протокола:
HTTP/1.1 — ответ `400`, HTTP/2 и HTTP/3 — ответ `400` с завершением потока.

## Намеренные решения

- **В публичном заголовке нет парсеров.** Типы `parser_http_t`/`parser_http2_t`/`parser_http3_t`
  живут только в приватном `internal/front.hpp`, поэтому подключение заголовка фасада не тянет
  три реализации HTTP. Обратная сторона: потребитель, пользовавшийся транзитивными включениями
  парсеров через этот заголовок, должен подключить их явно.
- **Отправка — `sendMessage`, а не `send`.** Базовый `server_t` объявляет виртуальный
  `send(cid, sid, buffer, size, fin) -> size_t`; одноимённый метод фасада с возвратом `bool`
  скрывал бы базовые перегрузки (`-Woverloaded-virtual`). Поэтому отправка сообщения — две
  перегрузки `sendMessage`: соединению и потоку.
- **HTTP/3: две очереди, а не одна.** `write_callback_t` парсера возвращает `void`, поэтому
  парсер не знает, сколько принял транспорт QUIC. Фасад держит проводной буфер `wire` на
  уровне транспорта с отложенным FIN (`wirefin`) отдельно от очереди `outbox` на уровне
  парсера; досылка идёт сначала проводным буфером, затем — парсеру. Для HTTP/2 это не нужно:
  `written_callback_t` возвращает `size_t`, остаток удерживает сам парсер.
- **HTTP/3: `open_callback_t` обязателен.** Без него парсер не открывает свои однонаправленные
  служебные потоки (control и QPACK), `prepare()` отказывает, и `sendSettings`/`sendHeaders`
  молча ничего не отправляют: рукопожатие выглядит валидным, но ответ никогда не уходит.

## Примеры

`sample/server/websocket.cpp` — автономная демонстрация: серверный фасад принимает
клиентский фасад того же модуля на петле и отвечает эхом на всех транспортах
(HTTP/1.1, HTTP/3, HTTP/2 и, где доступен SCTP, STREAM и SEQPACKET).
Запуск — из каталога `build/` (для HTTP/3 нужны сертификаты `../sh/certificates/`).

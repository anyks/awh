# Единый клиент AWH

`awh::client::Awh` (`awh_t`) — одна точка входа для HTTP- и WebSocket-клиента.
Протокол выбирается по `uri_t` и режиму:

| схема URL | `mode_t::AUTO` | явный режим |
|---|---|---|
| `http`, `https` | HTTP | `mode_t::HTTP` |
| `ws`, `wss` | WebSocket | `mode_t::WEBSOCKET` |

Адрес задаётся через `uri_t`: его можно заполнить `parse(...)` или присваиванием
строки, порт нормализуется по схеме, а `print(...)` отдаёт готовые части адреса.
Тот же тип принимает `proxy(...)`: схемы `http`/`https` создают HTTP-прокси,
`socks5` — SOCKS5, логин и пароль берутся из userinfo.

## Асинхронный HTTP и WebSocket

```cpp
client::awh_t client;
client.mode(client::Awh::mode_t::HTTP);      // или AUTO / WEBSOCKET
client.on <void (const uint64_t)> ("open", ...);
client.on <void (const uint64_t, const uint16_t, const string &)> ("response", ...);
client.on <void (const uint64_t, const uint8_t *, const size_t, const bool)> ("body", ...);
client.on <void (const uint64_t)> ("complete", ...);
uri_t url;
url = "https://example.com/api";
client.open(url); // для TLS нужен ctl
client.start();                                        // запускает цикл событий
```

В обработчике `open` HTTP-клиента запрос отправляется методом
`send(method, url, headers, buffer, size)`. Поточная отправка: `sendHeaders(...)`,
`sendData(rid, ...)`, `sendEnd(rid)`, `sendTrailers(rid, trailers)`. Для
WebSocket используются `sendMessage(...)`, `ping(...)`, `close(...)`; отклики —
`open`, `message`, `ping`, `pong`, `close`, `error`. Для HTTP/2 и HTTP/3
идентификатор сессии запоминается из `open` и подставляется в методы без `sid`.

Общие настройки клиента: `redirects(limit)`, `compressors(...)`, `codec(...)`,
`proxy(...)` и, при необходимости, отдельные транспорты прокси
`proxyExchange(type, protocol)` и `proxyTarget(type, protocol)`. Для WebSocket
доступны `origin(value)` и `subprotocols(list)`, а также `permessageDeflate(true)`. Направления сжатия включаются отдельно: `permessageDeflate(compressor::event_t::ENCODE, enabled)` для исходящих сообщений и `permessageDeflate(compressor::event_t::DECODE, enabled)` для приёма сжатых.

## Синхронный HTTP

```cpp
client::awh_t client;
client.timeout(5000); // миллисекунды; 0 отключает таймаут
uri_t url;
url = "https://example.com/api";
const auto response = client.get(url);
if(response.ok())
    use(response.body, response.headers, response.url);
```

Доступны `request`, `get`, `post`, `put`, `patch`, `del`, `head`, `options`.
Ответ содержит код, сообщение, заголовки, тело, итоговый URL после
перенаправлений и `error`: `0` — успех, `1` — сбой обмена, `2` — цикл занят,
`3` — таймаут. Таймаут по умолчанию — 30000 мс.

Если цикл AWH не запущен, вызов поднимает собственный цикл до завершения
запроса. Если цикл уже работает в другом потоке, запрос ставится в него и
вызывающий поток ждёт завершения. Вызов из обработчика того же цикла не
блокирует его и сразу возвращает `response.error == 2`.

## Ограничения текущей реализации

- Защищённые схемы `https`/`wss` и HTTP/3 требуют переданного в конструктор
  транспортного контекста TLS (`ctl`).
- Версия HTTP задаётся `version(...)`; для HTTP/3 транспорт выбирается QUIC
  автоматически, для остальных версий — TCP. Явный транспорт задаётся
  `transport(...)`, транспортные параметры QUIC — `params(...)`.
- В одном экземпляре активно одно соединение; после `close`/`stop` можно
  открыть другой адрес.
- Для WebSocket сжатие сообщений включается `permessageDeflate(true)` до `open()`; `permessageDeflate(compressor::event_t::ENCODE/DECODE, enabled)` управляет направлениями отдельно.

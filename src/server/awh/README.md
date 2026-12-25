# Единый сервер AWH

`awh::server::Awh` (`awh_t`) обслуживает HTTP и WebSocket на одном слушателе.
URI слушателя задаётся `bind(uri_t)` (`http`/`https`/`ws`/`wss`, хост и порт);
для TLS используется конструктор с контекстом безопасности `cts`.

```cpp
server::awh_t server;                         // или server::awh_t server(cts)
uri_t url;
url = "http://127.0.0.1:8080";
server.bind(url);
server.on <void (const event::status_t)> ("status", ...);
server.start();                               // в LAUNCHED вызывается listen(100)
```

## Выбор протокола

- HTTP/1.1: запрос с `Upgrade: websocket` и корректным ключом проходит
  рукопожатие, получает `101 Switching Protocols`, после чего поток соединения
  переходит на кадры WebSocket.
- HTTP/2 и HTTP/3: поток с расширенным `CONNECT` и `:protocol: websocket`
  получает `200`, остальные потоки соединения продолжают обслуживаться как
  HTTP. Расширенный CONNECT включён в HTTP-фронтах сервера.
- Обычные HTTP-запросы обслуживаются существующими HTTP-фронтами `server::Web`
  без изменения поведения.
- Прямой WebSocket поверх SCTP без HTTP-рукопожатия включается `direct(true)`:
  сервер перехватывает SCTP-соединение на `accept` и сразу разбирает кадры
  (`MESSAGE` для `SOCK_SEQPACKET`, `STREAM` для `SOCK_STREAM`).

## Отклики и отправка

HTTP-отклики остаются прежними: `request`, `headers`, `body`, `complete`,
`send`, `sendHeaders`, `sendData`. WebSocket-события: `open(cid, sid)`,
`message(cid, sid, data, size, text)`, `ping`, `pong`, `close(cid, sid, code)`.
Отправка сообщений — `sendMessage(cid, sid, data, size, text)`,
`ping(cid, sid, ...)`, `close(cid, sid, code, reason)`.

## Настройки WebSocket

- `subprotocols(list)` — поддерживаемые подпротоколы, выбираются из
  `Sec-WebSocket-Protocol` запроса.
- `origins(list)` — разрешённые значения `Origin`; пустой список отключает
  проверку, чужой источник получает `403`.
- `maxMessage(size)` — предельный размер сообщения; при превышении сервер
  закрывает сессию кодом `1009`.
- `permessageDeflate(true)` — согласование сжатия по `Sec-WebSocket-Extensions`; `permessageDeflate(compressor::event_t::ENCODE/DECODE, enabled)` включает направления сжатия отдельно.
- `direct(true)` — прямой WebSocket поверх SCTP без HTTP-рукопожатия.

Некорректное рукопожатие WebSocket перехватывается единым сервером и получает
HTTP-ответ `400`/`403` вместо передачи обычному HTTP-обработчику. Разбор
рукопожатия, кадров, сжатия и сборка ответа вынесены в общий внутренний
компонент `src/server/internal/websocket.*`, используемый также
`server::Websocket`.

## Ограничения текущей реализации

- `bind(uri_t)` настраивает TCP-слушатель, а при `version(HTTP3)` — QUIC с
  переданным в конструктор контекстом TLS и параметрами `params(...)`. Для SCTP
  используются унаследованные методы инициализации транспорта.
- Сжатие WebSocket включается `permessageDeflate(true)` и согласуется с клиентом
  по `Sec-WebSocket-Extensions`; направления (`ENCODE`/`DECODE`) настраиваются отдельно; авторизация выполняется HTTP-фронтом до
  переключения протокола.

# PatPat для Endstone

**[English version](README.md)**

Серверная часть PatPat для Bedrock: делит паты между игроками, у которых стоит мод PatPat
(клиентский мод для LeviLamina). Без плагина каждый видит только свои паты; с ним игроки с модом видят,
как гладят другие, а тот, кого гладят, видит руку у себя перед глазами.

Порт серверной части [PatPat](https://github.com/LopyMine/PatPat) (LopyMine), лицензия LGPL-3.0.

## Установка

Нужен сервер [Endstone](https://github.com/EndstoneMC/endstone) 0.11 той же версии игры, что у игроков.

```bash
pip install endstone_patpat-1.0.3-py3-none-any.whl
```

Или положите `.whl` в папку `plugins/` сервера Endstone. Конфиг появится в `plugins/patpat/config.toml`.

## Как это работает

Мод и плагин обмениваются сообщениями `patpat:*` в пакете `ScriptMessagePacket`:

1. Войдя в мир, мод отправляет `patpat:hello`, плагин отвечает тем же: теперь он знает, у кого стоит мод.
2. Игрок гладит моба: мод сразу показывает пат у себя и отправляет `patpat:pat` с runtime ID цели.
3. Плагин проверяет расстояние до цели, список игроков и лимит частоты и рассылает `patpat:patted`
   игрокам с модом рядом с целью. Их моды показывают тот же пат.

Ванильные клиенты и серверы такие сообщения игнорируют.

## Команды

Нужно право `patpat.command` (по умолчанию у операторов).

| Команда | Что делает |
| --- | --- |
| `/patpat info` | версия, игроки с модом, лимит и режим списка |
| `/patpat reload` | перечитать `config.toml` |
| `/patpat ratelimit on/off` | включить или выключить лимит частоты |
| `/patpat list` | показать режим и список игроков |
| `/patpat list mode disabled/whitelist/blacklist` | кто может гладить: все, только из списка, все кроме списка |
| `/patpat list add/remove <игрок>` | изменить список |
| `/patpat debug on/off` | писать в консоль все `ScriptMessagePacket` от игроков (диагностика) |
| `/patpat test` | отправить себе тестовый пат: проверка, что мод получает паты от сервера |

Право `patpat.bypass` снимает лимит частоты.

## Сборка

```bash
pip install build
```

```bash
python -m build --wheel
```

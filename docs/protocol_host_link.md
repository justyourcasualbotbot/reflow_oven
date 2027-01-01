# protocol_host_link.md — Serial Protocol between the Oven and a Computer

**Status:** version 1 (`P3.S3.T1`, 2027-01-01) · **Code:** `src/protocol/reflow_proto/` (plain C17, used unchanged by the STM32, the ESP32 and the C++23 server) · **Oven side:** `src/systems/host_link/`

The computer watches the oven and sends it commands. It has no safety authority: the link can only put commands on the oven's bus, where the owning system accepts or refuses them. It cannot reach the heater output, the safety limits of the build, or the faults in any other way.

## 1. Line

- USB serial port of the ST-Link (`USART3` on `NUCLEO-F767ZI`, `USART1` on `STM32F746G-DISCO`), 115200 baud, 8N1. The ESP32 link uses the same frames (`P5`).
- Console text and frames share the line. A frame stands between two zero bytes, and neither text nor the inside of a frame contains one. Whatever lies between two zeros and is not a valid frame is text or damage.
- The oven sends frames only while a computer is connected. Otherwise it prints its 1 Hz text line, so `scripts/monitor.sh` keeps working.

## 2. Frame

```text
0x00 | COBS( header, payload, CRC-16 ) | 0x00
```

Numbers are little-endian. The CRC is CRC-16/CCITT-FALSE (polynomial `0x1021`, start `0xFFFF`) over header and payload.

| Offset | Size | Header field | Meaning |
|---|---|---|---|
| 0 | 1 | version | `1`. A receiver drops any other version |
| 1 | 1 | type | message number, §3 |
| 2 | 1 | source | 0 unknown, 1 host, 2 `temp_sampling`, 3 `safety_monitor`, 4 `oven_control`, 5 `host_link` |
| 3 | 1 | target | same numbers; 0 = everyone |
| 4 | 1 | flags | bit 0: the sender expects a response |
| 5 | 1 | length | payload bytes, at most 128 |
| 6 | 2 | sequence | counts the sender's frames; a gap shows a lost one |
| 8 | 4 | correlation id | chosen by the sender of a command, repeated in every answer; 0 = none |
| 12 | 4 | time | the oven's clock in ms. From the oven: when it happened. In a command: the time in the newest `Telemetry` the computer has seen |

Message numbers, endpoint numbers and field orders are never reused or changed. A change to an existing message raises the version. The exact bytes of one frame are fixed in `tests/reflow_proto_test.c`.

## 3. Messages

`reflow_proto.c` holds the table of every field in wire order; `reflow_messages.h` and `reflow_proto.h` describe what the fields mean.

| Number | Messages |
|---|---|
| `0x01`–`0x07` (link) | `KeepAlive`, `Ack`, `GetStatus`, `DeviceInfo`, `Telemetry`, `Settings`, `Profile` |
| `0x20`–`0x29` (commands) | `StartRun`, `AbortRun`, `SelectProfile`, `SaveProfile`, `OverrideSetpoint`, `ClearFault`, `ResetFault`, `SetControlSettings`, `SetSafetyLimits`, `SetTempCalOffset` |
| `0x40`–`0x4E` (events) | `RunStarted`, `PhaseChanged`, `RunCompleted`, `RunAborted`, `SetpointOverridden`, `ProfileSelected`, `ProfileSaved`, `FaultRaised`, `FaultCleared`, `CommandRejected`, `ControlSettingsChanged`, `SafetyLimitsChanged`, `TempCalChanged`, `HealthChanged`, `LinkStatusChanged` |

Commands and events are the bus messages of the same name. `TemperatureSampled` and `HeaterWindowUpdated` are not sent, because telemetry holds their values.

## 4. How it works

- **Connecting:** any valid frame from a host opens the link. Send `KeepAlive` once a second, then `GetStatus`. The oven answers `GetStatus` with `DeviceInfo`, `Settings` and every stored `Profile`.
- **Live values:** `Telemetry` ten times a second, `Settings` once a second. Both are complete, so a lost one does not matter.
- **Commands:** give each one a new correlation id, different from 0. The answer is `Ack` when the command reached its system's queue, or `CommandRejected` from `host_link` when it did not (`FRAME_MALFORMED`, `UNKNOWN_COMMAND`, `BUSY`, `BAD_ACTOR`, `STALE_COMMAND`). The owning system then answers with an event, or with its own `CommandRejected`. `ClearFault` and `ResetFault` are the exception: a refusal shows only as a fault that stays in the telemetry.
- **No `Ack` within about 0.5 s:** send the command again with the same id and the newest time. The oven acknowledges a repeated id without running the command twice, also after a break in the connection. This covers only the last id, so wait for the answer before sending the next command. `Ack` does not mean that the owning system accepts the command, so wait for its event before sending one that builds on it.
- **Late commands:** a command whose time is more than 1 s old, or ahead of the oven's clock because the oven restarted, gets `STALE_COMMAND`. So a `StartRun` that was stuck on the way cannot start the heater by surprise. Until the oven has sent its first `Telemetry` after a start, it refuses every such command. So wait for that before you call the line connected.
- **Too many commands:** the oven takes four per 100 ms and answers the rest with `BUSY`. Without this limit, a flood would leave no room in the queues for `B1` and for the messages `safety_monitor` needs.
- **`AbortRun`** is exempt: its time does not matter, its id may be 0 or used before, and one is always taken in addition to the four. Only a wrong actor, or damage, can stop it.
- **Actor:** every command names a role (guest, operator, admin) and an account. The oven trusts it until sign-in exists (`P6`), so until then whoever has the cable can act as admin. The role `SYSTEM` is refused.
- **Silence:** after 3 s without a frame the link is `DOWN`. During a run it is `LOST` instead: the run continues, `LD3` blinks, and `B1` still aborts. `LOST` ends when the computer is back or the run is over. A fault lights `LD3` steadily, which wins over blinking. `LD2` is lit while a computer is connected.
- **After a break:** the last 16 events wait in the oven and are sent first on reconnect, so the computer learns how a run ended.
- **Full line:** the oven never waits. Telemetry is skipped, and the oldest events are dropped.
- **Restart of the oven:** the sequence number starts at 0 again, and the time in `Telemetry` jumps back. Check both: soon after a start the time may not show it, and the sequence number wraps after about 100 minutes. The time wraps as well, after 49.7 days, so compare differences. Then ask for the status again.

## 5. Tools

| Command | Use |
|---|---|
| `scripts/test.sh --link [--view] [device]` | watch and command the board from a terminal |
| `scripts/test.sh --sim-ui --board --control` | the same in the browser |
| `build/host-debug/reflow_board_sim [speed]` | the real application on a simulated oven behind a virtual serial port; prints its name |

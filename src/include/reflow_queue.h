/**
 * @file reflow_queue.h
 * @brief Attach a system's inbound queue to the bus, safely across restarts.
 *
 * The bus keeps a pointer to every attached queue. A system may be initialized again on the same
 * bus, or on one that ws_bus_init() has emptied, so these ask the bus instead of remembering.
 */
#ifndef WS_REFLOW_QUEUE_H
#define WS_REFLOW_QUEUE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <ws/bus/bus.h>

static inline bool ws_queue_is_attached(const ws_bus_t *bus, const ws_queue_t *queue)
{
    for (uint16_t i = 0u; bus != NULL && i < bus->subscriber_count; ++i) {
        if (bus->subscribers[i] == queue) {
            return true;
        }
    }
    return false;
}

static inline bool ws_queue_handles(const ws_bus_t *bus, const ws_queue_t *queue, const char *cmd)
{
    for (uint16_t i = 0u; i < bus->command_count; ++i) {
        if (bus->commands[i].handler == queue && strcmp(bus->commands[i].command_type, cmd) == 0) {
            return true;
        }
    }
    return false;
}

/**
 * @brief Throw away everything waiting in @p queue.
 *
 * Call when a system starts: messages from before a stop say nothing about now.
 */
static inline void ws_queue_flush(ws_queue_t *queue)
{
    const uint32_t key = (queue->lock != NULL) ? queue->lock() : 0u;
    queue->head = 0u;
    queue->count = 0u;
    queue->pending_work = false;
    if (queue->unlock != NULL) {
        queue->unlock(key);
    }
}

/** @brief Subscribe @p queue and register its @p commands, skipping whatever is already done. */
static inline bool ws_queue_attach(ws_bus_t *bus, const ws_queue_cfg_t *qcfg, ws_queue_t *queue,
                                   const char *const *commands, size_t command_count)
{
    if (!ws_queue_is_attached(bus, queue)) {
        *queue = (ws_queue_t){ 0 };
        if (WS_FAILED(ws_bus_subscribe(bus, qcfg, queue))) {
            return false;
        }
    } else if (!queue->attached) {
        return false; /* wiped while the bus still pointed at it: only ws_bus_init() can fix that */
    }
    for (size_t i = 0u; i < command_count; ++i) {
        if (!ws_queue_handles(bus, queue, commands[i]) &&
            WS_FAILED(ws_bus_register_command(bus, commands[i], queue))) {
            return false;
        }
    }
    return true;
}

#endif /* WS_REFLOW_QUEUE_H */

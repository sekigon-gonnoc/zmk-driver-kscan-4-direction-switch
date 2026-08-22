/*
 * Copyright (c) 2026
 *
 * SPDX-License-Identifier: MIT
 */

#define DT_DRV_COMPAT zmk_kscan_4_direction_switch

#include <zmk/debounce.h>

#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/kscan.h>
#include <zephyr/dt-bindings/gpio/gpio.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/pm/device.h>
#include <zephyr/sys/util.h>

#include <stdlib.h>

LOG_MODULE_DECLARE(zmk, CONFIG_ZMK_LOG_LEVEL);

#ifndef CONFIG_ZMK_KSCAN_DEBOUNCE_PRESS_MS
#define CONFIG_ZMK_KSCAN_DEBOUNCE_PRESS_MS -1
#endif

#ifndef CONFIG_ZMK_KSCAN_DEBOUNCE_RELEASE_MS
#define CONFIG_ZMK_KSCAN_DEBOUNCE_RELEASE_MS -1
#endif

struct kscan_gpio {
  struct gpio_dt_spec spec;
  size_t index;
};

#define KSCAN_GPIO_GET_BY_IDX(node_id, prop, idx)                              \
  ((struct kscan_gpio){.spec = GPIO_DT_SPEC_GET_BY_IDX(node_id, prop, idx),    \
                       .index = idx})

struct kscan_gpio_list {
  struct kscan_gpio *gpios;
  size_t len;
};

#define KSCAN_GPIO_LIST(gpio_array)                                            \
  ((struct kscan_gpio_list){.gpios = gpio_array, .len = ARRAY_SIZE(gpio_array)})

struct kscan_gpio_port_state {
  const struct device *port;
  gpio_port_value_t value;
};

static int kscan_4way_compare_ports(const void *a, const void *b) {
  const struct kscan_gpio *gpio_a = a;
  const struct kscan_gpio *gpio_b = b;

  if (gpio_a->spec.port < gpio_b->spec.port) {
    return -1;
  }

  if (gpio_a->spec.port > gpio_b->spec.port) {
    return 1;
  }

  return 0;
}

static void kscan_4way_gpio_list_sort_by_port(struct kscan_gpio_list *list) {
  qsort(list->gpios, list->len, sizeof(list->gpios[0]),
        kscan_4way_compare_ports);
}

static int kscan_4way_gpio_pin_get(const struct kscan_gpio *gpio,
                                   struct kscan_gpio_port_state *state) {
  if (gpio->spec.port != state->port) {
    state->port = gpio->spec.port;

    const int err = gpio_port_get(state->port, &state->value);
    if (err) {
      return err;
    }
  }

  return (state->value & BIT(gpio->spec.pin)) != 0;
}

enum kscan_4way_logical_index {
  KSCAN_4WAY_UP = 0,
  KSCAN_4WAY_DOWN,
  KSCAN_4WAY_LEFT,
  KSCAN_4WAY_RIGHT,
  KSCAN_4WAY_PUSH,
  KSCAN_4WAY_LOGICAL_COUNT,
};

enum kscan_4way_direction {
  KSCAN_4WAY_DIRECTION_NONE = -1,
  KSCAN_4WAY_DIRECTION_UP = KSCAN_4WAY_UP,
  KSCAN_4WAY_DIRECTION_DOWN = KSCAN_4WAY_DOWN,
  KSCAN_4WAY_DIRECTION_LEFT = KSCAN_4WAY_LEFT,
  KSCAN_4WAY_DIRECTION_RIGHT = KSCAN_4WAY_RIGHT,
};

#define KSCAN_4WAY_ROW 0
#define KSCAN_4WAY_PUSH_COL 4

#if CONFIG_ZMK_KSCAN_DEBOUNCE_PRESS_MS >= 0
#define INST_DEBOUNCE_PRESS_MS(n) CONFIG_ZMK_KSCAN_DEBOUNCE_PRESS_MS
#else
#define INST_DEBOUNCE_PRESS_MS(n)                                              \
  DT_INST_PROP_OR(n, debounce_period, DT_INST_PROP(n, debounce_press_ms))
#endif

#if CONFIG_ZMK_KSCAN_DEBOUNCE_RELEASE_MS >= 0
#define INST_DEBOUNCE_RELEASE_MS(n) CONFIG_ZMK_KSCAN_DEBOUNCE_RELEASE_MS
#else
#define INST_DEBOUNCE_RELEASE_MS(n)                                            \
  DT_INST_PROP_OR(n, debounce_period, DT_INST_PROP(n, debounce_release_ms))
#endif

#define INST_UP_INPUTS_LEN(n) DT_INST_PROP_LEN(n, up_gpios)
#define INST_DOWN_INPUTS_LEN(n) DT_INST_PROP_LEN(n, down_gpios)
#define INST_LEFT_INPUTS_LEN(n) DT_INST_PROP_LEN(n, left_gpios)
#define INST_RIGHT_INPUTS_LEN(n) DT_INST_PROP_LEN(n, right_gpios)
#define INST_PUSH_INPUTS_LEN(n) DT_INST_PROP_LEN(n, push_gpios)

#define INST_TOTAL_INPUTS_LEN(n)                                               \
  (INST_UP_INPUTS_LEN(n) + INST_DOWN_INPUTS_LEN(n) + INST_LEFT_INPUTS_LEN(n) + \
   INST_RIGHT_INPUTS_LEN(n) + INST_PUSH_INPUTS_LEN(n))

#define KSCAN_4WAY_UP_INPUT_CFG_INIT(idx, inst_idx)                            \
  KSCAN_GPIO_GET_BY_IDX(DT_DRV_INST(inst_idx), up_gpios, idx)
#define KSCAN_4WAY_DOWN_INPUT_CFG_INIT(idx, inst_idx)                          \
  KSCAN_GPIO_GET_BY_IDX(DT_DRV_INST(inst_idx), down_gpios, idx)
#define KSCAN_4WAY_LEFT_INPUT_CFG_INIT(idx, inst_idx)                          \
  KSCAN_GPIO_GET_BY_IDX(DT_DRV_INST(inst_idx), left_gpios, idx)
#define KSCAN_4WAY_RIGHT_INPUT_CFG_INIT(idx, inst_idx)                         \
  KSCAN_GPIO_GET_BY_IDX(DT_DRV_INST(inst_idx), right_gpios, idx)
#define KSCAN_4WAY_PUSH_INPUT_CFG_INIT(idx, inst_idx)                          \
  KSCAN_GPIO_GET_BY_IDX(DT_DRV_INST(inst_idx), push_gpios, idx)

struct kscan_4way_irq_callback {
  const struct device *dev;
  struct gpio_callback callback;
};

struct kscan_4way_data {
  const struct device *dev;
  struct kscan_gpio_list inputs;
  kscan_callback_t callback;
  struct k_work_delayable work;
  struct kscan_4way_irq_callback *irqs;
  int64_t scan_time;
  struct zmk_debounce_state *pin_state;

  int direction_active;
  bool direction_pending;
  int64_t direction_pending_until;
  bool push_active;
  // LEVEL interrupts need to wait for the opposite level while a key is held.
  bool interrupt_waiting_for_release;
  uint32_t last_raw_mask;
  uint32_t last_debounced_mask;
};

struct kscan_4way_config {
  struct kscan_gpio_list logical_inputs[KSCAN_4WAY_LOGICAL_COUNT];
  struct zmk_debounce_config debounce_config;
  int32_t debounce_scan_period_ms;
  int32_t simultaneous_press_ms;
};

static int kscan_4way_find_input_index(const struct kscan_4way_data *data,
                                       const struct gpio_dt_spec *gpio) {
  for (int i = 0; i < data->inputs.len; i++) {
    const struct gpio_dt_spec *existing = &data->inputs.gpios[i].spec;
    if (existing->port == gpio->port && existing->pin == gpio->pin) {
      return data->inputs.gpios[i].index;
    }
  }

  return -ENOENT;
}

static bool
kscan_4way_logical_is_pressed(const struct device *dev,
                              enum kscan_4way_logical_index logical) {
  const struct kscan_4way_config *config = dev->config;
  const struct kscan_4way_data *data = dev->data;
  const struct kscan_gpio_list *list = &config->logical_inputs[logical];

  for (int i = 0; i < list->len; i++) {
    const int index = kscan_4way_find_input_index(data, &list->gpios[i].spec);
    if (index < 0 || !zmk_debounce_is_pressed(&data->pin_state[index])) {
      return false;
    }
  }

  return true;
}

static int kscan_4way_pick_direction(const struct device *dev) {
  const struct kscan_4way_config *config = dev->config;

  int winner = KSCAN_4WAY_DIRECTION_NONE;
  size_t winner_len = 0;

  for (int direction = KSCAN_4WAY_DIRECTION_UP;
       direction <= KSCAN_4WAY_DIRECTION_RIGHT; direction++) {
    if (!kscan_4way_logical_is_pressed(dev, direction)) {
      continue;
    }

    const size_t direction_len = config->logical_inputs[direction].len;
    if (winner == KSCAN_4WAY_DIRECTION_NONE || direction_len > winner_len) {
      winner = direction;
      winner_len = direction_len;
    }
  }

  return winner;
}

static void kscan_4way_emit_direction(const struct device *dev, int direction,
                                      bool pressed) {
  struct kscan_4way_data *data = dev->data;
  data->callback(dev, KSCAN_4WAY_ROW, direction, pressed);
  LOG_INF("4way event direction=%d state=%s", direction,
          pressed ? "pressed" : "released");
}

static void kscan_4way_emit_push(const struct device *dev, bool pressed) {
  struct kscan_4way_data *data = dev->data;
  data->callback(dev, KSCAN_4WAY_ROW, KSCAN_4WAY_PUSH_COL, pressed);
  LOG_INF("4way event push state=%s", pressed ? "pressed" : "released");
}

static void kscan_4way_update_direction(const struct device *dev) {
  const struct kscan_4way_config *config = dev->config;
  struct kscan_4way_data *data = dev->data;

  const int direction_now = kscan_4way_pick_direction(dev);
  const int64_t now = k_uptime_get();

  if (data->direction_active != KSCAN_4WAY_DIRECTION_NONE) {
    if (direction_now == data->direction_active) {
      data->direction_pending = false;
      return;
    }

    kscan_4way_emit_direction(dev, data->direction_active, false);
    data->direction_active = KSCAN_4WAY_DIRECTION_NONE;

    if (direction_now == KSCAN_4WAY_DIRECTION_NONE) {
      data->direction_pending = false;
      return;
    }
  }

  if (direction_now == KSCAN_4WAY_DIRECTION_NONE) {
    data->direction_pending = false;
    return;
  }

  if (config->simultaneous_press_ms <= 0) {
    kscan_4way_emit_direction(dev, direction_now, true);
    data->direction_active = direction_now;
    data->direction_pending = false;
    return;
  }

  if (!data->direction_pending) {
    data->direction_pending = true;
    data->direction_pending_until = now + config->simultaneous_press_ms;
    return;
  }

  if (now >= data->direction_pending_until) {
    kscan_4way_emit_direction(dev, direction_now, true);
    data->direction_active = direction_now;
    data->direction_pending = false;
  }
}

static int kscan_4way_interrupt_configure(const struct device *dev,
                                          const gpio_flags_t flags) {
  const struct kscan_4way_data *data = dev->data;

  for (int i = 0; i < data->inputs.len; i++) {
    const struct gpio_dt_spec *gpio = &data->inputs.gpios[i].spec;
    int err = gpio_pin_interrupt_configure_dt(gpio, flags);
    if (err) {
      LOG_ERR("Unable to configure interrupt for pin %u on %s", gpio->pin,
              gpio->port->name);
      return err;
    }
  }

  return 0;
}
static int kscan_4way_interrupt_enable(const struct device *dev) {
  const struct kscan_4way_data *data = dev->data;

  return kscan_4way_interrupt_configure(
      dev, data->interrupt_waiting_for_release ? GPIO_INT_LEVEL_INACTIVE
                                               : GPIO_INT_LEVEL_ACTIVE);
}

static int kscan_4way_interrupt_disable(const struct device *dev) {
  return kscan_4way_interrupt_configure(dev, GPIO_INT_DISABLE);
}

static void kscan_4way_irq_callback_handler(const struct device *port,
                                            struct gpio_callback *cb,
                                            const gpio_port_pins_t pin) {
  struct kscan_4way_irq_callback *irq_data =
      CONTAINER_OF(cb, struct kscan_4way_irq_callback, callback);
  struct kscan_4way_data *data = irq_data->dev->data;

  ARG_UNUSED(port);
  ARG_UNUSED(pin);

  kscan_4way_interrupt_disable(data->dev);

  data->scan_time = k_uptime_get();
  k_work_reschedule(&data->work, K_NO_WAIT);
}

static void kscan_4way_read_continue(const struct device *dev) {
  const struct kscan_4way_config *config = dev->config;
  struct kscan_4way_data *data = dev->data;

  data->scan_time += config->debounce_scan_period_ms;
  k_work_reschedule(&data->work, K_TIMEOUT_ABS_MS(data->scan_time));
}

static void kscan_4way_read_end(const struct device *dev) {
  struct kscan_4way_data *data = dev->data;

  // Keep the interrupt enabled while waiting for the current logical state
  // to change. Re-enabling LEVEL_ACTIVE while a key is still held would
  // immediately invoke the callback again and keep the device busy.
  data->interrupt_waiting_for_release = data->last_debounced_mask != 0;
  kscan_4way_interrupt_enable(dev);
}

static int kscan_4way_read(const struct device *dev) {
  struct kscan_4way_data *data = dev->data;
  const struct kscan_4way_config *config = dev->config;

  struct kscan_gpio_port_state port_state = {0};
  uint32_t raw_mask = 0;

  for (int i = 0; i < data->inputs.len; i++) {
    const struct kscan_gpio *gpio = &data->inputs.gpios[i];
    const int active = kscan_4way_gpio_pin_get(gpio, &port_state);
    if (active < 0) {
      LOG_ERR("Failed to read port %s: %d", gpio->spec.port->name, active);
      return active;
    }

    WRITE_BIT(raw_mask, gpio->index, active);
    zmk_debounce_update(&data->pin_state[gpio->index], active,
                        config->debounce_scan_period_ms,
                        &config->debounce_config);
  }

  uint32_t debounced_mask = 0;
  for (int i = 0; i < data->inputs.len; i++) {
    const size_t index = data->inputs.gpios[i].index;
    WRITE_BIT(debounced_mask, index,
              zmk_debounce_is_pressed(&data->pin_state[index]));
  }

  if (raw_mask != data->last_raw_mask ||
      debounced_mask != data->last_debounced_mask) {
    LOG_INF("4way state raw=0x%02x debounced=0x%02x", raw_mask, debounced_mask);
    data->last_raw_mask = raw_mask;
    data->last_debounced_mask = debounced_mask;
  }

  const bool push_pressed = kscan_4way_logical_is_pressed(dev, KSCAN_4WAY_PUSH);
  if (push_pressed != data->push_active) {
    kscan_4way_emit_push(dev, push_pressed);
    data->push_active = push_pressed;
  }

  kscan_4way_update_direction(dev);

  bool continue_scan = data->direction_pending;

  for (int i = 0; i < data->inputs.len; i++) {
    continue_scan = continue_scan ||
                    data->pin_state[data->inputs.gpios[i].index].counter > 0;
  }

  if (continue_scan) {
    kscan_4way_read_continue(dev);
  } else {
    kscan_4way_read_end(dev);
  }

  return 0;
}

static void kscan_4way_work_handler(struct k_work *work) {
  struct k_work_delayable *dwork =
      CONTAINER_OF(work, struct k_work_delayable, work);
  struct kscan_4way_data *data =
      CONTAINER_OF(dwork, struct kscan_4way_data, work);
  kscan_4way_read(data->dev);
}

static int kscan_4way_configure(const struct device *dev,
                                kscan_callback_t callback) {
  struct kscan_4way_data *data = dev->data;

  if (!callback) {
    return -EINVAL;
  }

  data->callback = callback;
  return 0;
}

static int kscan_4way_enable(const struct device *dev) {
  struct kscan_4way_data *data = dev->data;

  data->scan_time = k_uptime_get();
  return kscan_4way_read(dev);
}

static int kscan_4way_disable(const struct device *dev) {
  struct kscan_4way_data *data = dev->data;

  k_work_cancel_delayable(&data->work);

  return kscan_4way_interrupt_disable(dev);
}

static int kscan_4way_init_input_inst(const struct device *dev,
                                      const struct kscan_gpio *gpio,
                                      const int index) {
  ARG_UNUSED(index);

  if (!device_is_ready(gpio->spec.port)) {
    LOG_ERR("GPIO is not ready: %s", gpio->spec.port->name);
    return -ENODEV;
  }

  int err = gpio_pin_configure_dt(&gpio->spec, GPIO_INPUT);
  if (err) {
    LOG_ERR("Unable to configure pin %u on %s for input", gpio->spec.pin,
            gpio->spec.port->name);
    return err;
  }

  struct kscan_4way_data *data = dev->data;
  struct kscan_4way_irq_callback *irq = &data->irqs[index];

  irq->dev = dev;
  gpio_init_callback(&irq->callback, kscan_4way_irq_callback_handler,
                     BIT(gpio->spec.pin));
  err = gpio_add_callback(gpio->spec.port, &irq->callback);
  if (err) {
    LOG_ERR("Error adding callback to %s: %d", gpio->spec.port->name, err);
    return err;
  }
  return 0;
}

#if IS_ENABLED(CONFIG_PM_DEVICE)
static int kscan_4way_disconnect_inputs(const struct device *dev) {
  const struct kscan_4way_data *data = dev->data;

  for (int i = 0; i < data->inputs.len; i++) {
    int err =
        gpio_pin_configure_dt(&data->inputs.gpios[i].spec, GPIO_DISCONNECTED);
    if (err) {
      return err;
    }
  }

  return 0;
}
#endif

static int kscan_4way_collect_unique_inputs(const struct device *dev) {
  const struct kscan_4way_config *config = dev->config;
  struct kscan_4way_data *data = dev->data;

  data->inputs.len = 0;

  for (int logical = 0; logical < KSCAN_4WAY_LOGICAL_COUNT; logical++) {
    const struct kscan_gpio_list *list = &config->logical_inputs[logical];

    for (int i = 0; i < list->len; i++) {
      const struct gpio_dt_spec *gpio = &list->gpios[i].spec;

      if (kscan_4way_find_input_index(data, gpio) >= 0) {
        continue;
      }

      data->inputs.gpios[data->inputs.len].spec = *gpio;
      data->inputs.gpios[data->inputs.len].index = data->inputs.len;
      data->inputs.len++;
    }
  }

  kscan_4way_gpio_list_sort_by_port(&data->inputs);

  return 0;
}

static int kscan_4way_init_inputs(const struct device *dev) {
  const struct kscan_4way_data *data = dev->data;

  for (int i = 0; i < data->inputs.len; i++) {
    int err = kscan_4way_init_input_inst(dev, &data->inputs.gpios[i], i);
    if (err) {
      return err;
    }
  }

  return 0;
}

static int kscan_4way_init(const struct device *dev) {
  struct kscan_4way_data *data = dev->data;

  data->dev = dev;
  data->direction_active = KSCAN_4WAY_DIRECTION_NONE;
  data->direction_pending = false;
  data->push_active = false;
  data->interrupt_waiting_for_release = false;
  data->last_raw_mask = UINT32_MAX;
  data->last_debounced_mask = UINT32_MAX;

  int err = kscan_4way_collect_unique_inputs(dev);
  if (err) {
    return err;
  }

  for (int i = 0; i < data->inputs.len; i++) {
    const struct kscan_gpio *gpio = &data->inputs.gpios[i];
    LOG_INF("4way input bit=%u gpio=%s.%u active_%s", gpio->index,
            gpio->spec.port->name, gpio->spec.pin,
            (gpio->spec.dt_flags & GPIO_ACTIVE_LOW) ? "low" : "high");
  }

  k_work_init_delayable(&data->work, kscan_4way_work_handler);

#if IS_ENABLED(CONFIG_PM_DEVICE)
  pm_device_init_suspended(dev);

#if IS_ENABLED(CONFIG_PM_DEVICE_RUNTIME)
  pm_device_runtime_enable(dev);
#endif

#else

  return kscan_4way_init_inputs(dev);

#endif

  return 0;
}

#if IS_ENABLED(CONFIG_PM_DEVICE)
static int kscan_4way_pm_action(const struct device *dev,
                                enum pm_device_action action) {
  switch (action) {
  case PM_DEVICE_ACTION_SUSPEND:
    kscan_4way_disconnect_inputs(dev);
    return kscan_4way_disable(dev);
  case PM_DEVICE_ACTION_RESUME:
    kscan_4way_init_inputs(dev);
    return kscan_4way_enable(dev);
  default:
    return -ENOTSUP;
  }
}
#endif

static const struct kscan_driver_api kscan_4way_api = {
    .config = kscan_4way_configure,
    .enable_callback = kscan_4way_enable,
    .disable_callback = kscan_4way_disable,
};

#define KSCAN_4WAY_SWITCH_INIT(n)                                              \
  BUILD_ASSERT(                                                                \
      INST_DEBOUNCE_PRESS_MS(n) <= DEBOUNCE_COUNTER_MAX,                       \
      "ZMK_KSCAN_DEBOUNCE_PRESS_MS or debounce-press-ms is too large");        \
  BUILD_ASSERT(                                                                \
      INST_DEBOUNCE_RELEASE_MS(n) <= DEBOUNCE_COUNTER_MAX,                     \
      "ZMK_KSCAN_DEBOUNCE_RELEASE_MS or debounce-release-ms is too large");    \
  BUILD_ASSERT(DT_INST_PROP(n, simultaneous_press_ms) >= 0,                    \
               "simultaneous-press-ms must be >= 0");                          \
                                                                               \
  static struct kscan_gpio kscan_4way_up_inputs_##n[] = {                      \
      LISTIFY(INST_UP_INPUTS_LEN(n), KSCAN_4WAY_UP_INPUT_CFG_INIT, (, ), n)};  \
  static struct kscan_gpio kscan_4way_down_inputs_##n[] = {LISTIFY(            \
      INST_DOWN_INPUTS_LEN(n), KSCAN_4WAY_DOWN_INPUT_CFG_INIT, (, ), n)};      \
  static struct kscan_gpio kscan_4way_left_inputs_##n[] = {LISTIFY(            \
      INST_LEFT_INPUTS_LEN(n), KSCAN_4WAY_LEFT_INPUT_CFG_INIT, (, ), n)};      \
  static struct kscan_gpio kscan_4way_right_inputs_##n[] = {LISTIFY(           \
      INST_RIGHT_INPUTS_LEN(n), KSCAN_4WAY_RIGHT_INPUT_CFG_INIT, (, ), n)};    \
  static struct kscan_gpio kscan_4way_push_inputs_##n[] = {LISTIFY(            \
      INST_PUSH_INPUTS_LEN(n), KSCAN_4WAY_PUSH_INPUT_CFG_INIT, (, ), n)};      \
                                                                               \
  static struct kscan_gpio                                                     \
      kscan_4way_all_inputs_##n[INST_TOTAL_INPUTS_LEN(n)];                     \
  static struct zmk_debounce_state                                             \
      kscan_4way_state_##n[INST_TOTAL_INPUTS_LEN(n)];                          \
                                                                               \
  static struct kscan_4way_irq_callback                                        \
      kscan_4way_irqs_##n[INST_TOTAL_INPUTS_LEN(n)];                           \
                                                                               \
  static struct kscan_4way_data kscan_4way_data_##n = {                        \
      .inputs = {.gpios = kscan_4way_all_inputs_##n, .len = 0},                \
      .pin_state = kscan_4way_state_##n,                                       \
      .irqs = kscan_4way_irqs_##n};                                            \
                                                                               \
  static const struct kscan_4way_config kscan_4way_config_##n = {              \
      .logical_inputs =                                                        \
          {[KSCAN_4WAY_UP] = KSCAN_GPIO_LIST(kscan_4way_up_inputs_##n),        \
           [KSCAN_4WAY_DOWN] = KSCAN_GPIO_LIST(kscan_4way_down_inputs_##n),    \
           [KSCAN_4WAY_LEFT] = KSCAN_GPIO_LIST(kscan_4way_left_inputs_##n),    \
           [KSCAN_4WAY_RIGHT] = KSCAN_GPIO_LIST(kscan_4way_right_inputs_##n),  \
           [KSCAN_4WAY_PUSH] = KSCAN_GPIO_LIST(kscan_4way_push_inputs_##n)},   \
      .debounce_config =                                                       \
          {                                                                    \
              .debounce_press_ms = INST_DEBOUNCE_PRESS_MS(n),                  \
              .debounce_release_ms = INST_DEBOUNCE_RELEASE_MS(n),              \
          },                                                                   \
      .debounce_scan_period_ms = DT_INST_PROP(n, debounce_scan_period_ms),     \
      .simultaneous_press_ms = DT_INST_PROP(n, simultaneous_press_ms),         \
  };                                                                           \
                                                                               \
  PM_DEVICE_DT_INST_DEFINE(n, kscan_4way_pm_action);                           \
                                                                               \
  DEVICE_DT_INST_DEFINE(n, &kscan_4way_init, PM_DEVICE_DT_INST_GET(n),         \
                        &kscan_4way_data_##n, &kscan_4way_config_##n,          \
                        POST_KERNEL, CONFIG_KSCAN_INIT_PRIORITY,               \
                        &kscan_4way_api);

DT_INST_FOREACH_STATUS_OKAY(KSCAN_4WAY_SWITCH_INIT)

import esphome.codegen as cg
from esphome.components import switch
import esphome.config_validation as cv
from esphome.const import CONF_TIMEOUT, ENTITY_CATEGORY_CONFIG

DEPENDENCIES = ["api", "openthread", "wifi"]

CONF_BUSY = "busy"

ns = cg.esphome_ns.namespace("thread_wifi_switch")
ThreadWifiSwitch = ns.class_("ThreadWifiSwitch", switch.Switch, cg.Component)

CONFIG_SCHEMA = (
    switch.switch_schema(
        ThreadWifiSwitch,
        entity_category=ENTITY_CATEGORY_CONFIG,
        icon="mdi:swap-horizontal",
        # The component stores the mode itself
        default_restore_mode="DISABLED",
    )
    .extend(
        {
            # Without a Home Assistant connection for this long, a new mode is undone. Home Assistant can
            # need about 5 minutes when it misses the first announcement of the new address.
            cv.Optional(
                CONF_TIMEOUT, default="8min"
            ): cv.positive_time_period_milliseconds,
            # True while a reboot would do harm, e.g. a moving blind
            cv.Optional(CONF_BUSY): cv.returning_lambda,
        }
    )
    .extend(cv.COMPONENT_SCHEMA)
)


async def to_code(config):
    var = await switch.new_switch(config)
    await cg.register_component(var, config)
    cg.add(var.set_timeout_ms(config[CONF_TIMEOUT]))
    if CONF_BUSY in config:
        cg.add(
            var.set_busy(
                await cg.process_lambda(config[CONF_BUSY], [], return_type=cg.bool_)
            )
        )

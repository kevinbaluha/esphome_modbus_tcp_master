import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.const import CONF_ID

# Configuration constants
CONF_HOST = "host"
CONF_PORT = "port"
CONF_UNIT_ID = "unit_id"
CONF_WATCHDOG_REGISTER = "watchdog_register"
CONF_WATCHDOG_INTERVAL = "watchdog_interval"
CONF_SAFE_MODE_REGISTERS = "safe_mode_registers"
CONF_BLOCKS = "blocks"
CONF_CONNECTED_CHECK_INTERVAL = "connected_check_interval"
CONF_DISCONNECTED_CHECK_INTERVAL = "disconnected_check_interval"
CONF_RATE_LIMIT_INTERVAL = "rate_limit_interval"

# Namespace
modbus_tcp_ns = cg.esphome_ns.namespace("modbus_tcp")
ModbusTCPManager = modbus_tcp_ns.class_("ModbusTCPManager", cg.Component)

# Dependencies
DEPENDENCIES = ["network"]
CODEOWNERS = ["@Gucioo"]

# Safe mode register schema
SAFE_MODE_REGISTER_SCHEMA = cv.Schema({
    cv.Required("register"): cv.positive_int,
    cv.Required("value"): cv.int_range(min=-32768, max=32767),
})

# Block schema
BLOCK_SCHEMA = cv.Schema({
    cv.Required("start_address"): cv.int_range(min=0, max=65535),
    cv.Required("count"): cv.int_range(min=1, max=125),
    cv.Required("update_interval"): cv.positive_time_period_milliseconds,
})

# Configuration schema
CONFIG_SCHEMA = cv.Schema({
    cv.GenerateID(): cv.declare_id(ModbusTCPManager),
    cv.Required(CONF_HOST): cv.string,
    cv.Optional(CONF_PORT, default=502): cv.port,
    cv.Optional(CONF_UNIT_ID, default=1): cv.int_range(min=1, max=255),
    cv.Optional(CONF_WATCHDOG_REGISTER): cv.positive_int,
    cv.Optional(CONF_WATCHDOG_INTERVAL, default="10s"): cv.positive_time_period_milliseconds,
    cv.Optional(CONF_SAFE_MODE_REGISTERS, default=[]): cv.All(cv.ensure_list(SAFE_MODE_REGISTER_SCHEMA)),
    cv.Optional(CONF_BLOCKS, default=[]): cv.ensure_list(BLOCK_SCHEMA),
    cv.Optional(CONF_CONNECTED_CHECK_INTERVAL, default="5s"): cv.positive_time_period_milliseconds,
    cv.Optional(CONF_DISCONNECTED_CHECK_INTERVAL, default="1s"): cv.positive_time_period_milliseconds,
    cv.Optional(CONF_RATE_LIMIT_INTERVAL, default="200ms"): cv.positive_time_period_milliseconds,
}).extend(cv.COMPONENT_SCHEMA)

async def to_code(config):
    var = cg.new_Pvariable(
        config[CONF_ID],
        config[CONF_HOST],
        config[CONF_PORT],
        config[CONF_UNIT_ID]
    )
    
    # Add watchdog configuration if specified
    if CONF_WATCHDOG_REGISTER in config:
        cg.add(var.set_watchdog_register(config[CONF_WATCHDOG_REGISTER]))
        cg.add(var.set_watchdog_interval(config[CONF_WATCHDOG_INTERVAL]))
    
    # Add safe mode registers if specified
    for safe_reg in config[CONF_SAFE_MODE_REGISTERS]:
        cg.add(var.add_safe_mode_register(safe_reg["register"], safe_reg["value"]))
    
    # Add blocks if specified
    for block in config[CONF_BLOCKS]:
        cg.add(var.add_block(block["start_address"], block["count"], block["update_interval"]))

    # Set check intervals
    cg.add(var.set_connected_check_interval(config[CONF_CONNECTED_CHECK_INTERVAL]))
    cg.add(var.set_disconnected_check_interval(config[CONF_DISCONNECTED_CHECK_INTERVAL]))
    cg.add(var.set_rate_limit_interval(config[CONF_RATE_LIMIT_INTERVAL]))

    await cg.register_component(var, config)

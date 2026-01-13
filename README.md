# ESPHome Modbus TCP Manager <a href="https://buymeacoffee.com/gucioo" target="_blank"><img src="https://www.buymeacoffee.com/assets/img/custom_images/orange_img.png" alt="Buy Me A Coffee" style="height: 41px !important;width: 174px !important;box-shadow: 0px 3px 2px 0px rgba(190, 190, 190, 0.5) !important;-webkit-box-shadow: 0px 3px 2px 0px rgba(190, 190, 190, 0.5) !important;" ></a>

A robust external component for ESPHome that provides Modbus TCP client functionality with advanced connection management, multiple register support, and optional safety features.

## Features

- 🌐 **Modbus TCP Client** - Connect to any Modbus TCP server/device
- 📊 **Multiple Data Types** - Read 16-bit signed/unsigned integers with scaling
- 🔄 **Read & Write Support** - Single register and multiple register operations
- 🛡️ **Robust Error Handling** - ESP32 stays responsive even when Modbus device is offline
- 📡 **Connection Monitoring** - Real-time connection status with configurable check intervals
- ⚡ **High-Frequency Polling** - Support for 1-second update intervals
- 🧵 **Advanced Caching** - Dual-level caching (block + single register) with queuing for offline resilience
- ⚙️ **Rate Limiting** - Configurable rate limiting to prevent device overload
- 🔧 **On-Demand Writes** - Automatic writes triggered by sensor value changes

## Changes since fork ✨

This fork introduces a number of improvements and API additions to make Modbus writes and connection management more reliable and easier to use.

Highlights
- ✅ **Write verification**: writes (`write_register`, `write_registers`) are now verified by reading back affected register(s). Methods return `true` only when verification succeeds (device reports the written value).
- ✅ **Retry policy for verification**: configurable retries and retry delays so slow devices have more opportunity to confirm writes.
- ✅ **Configurable confirmation delay**: small initial delay before the first verification read (default 50 ms) to accommodate device update latency.
- ✅ **Cache update semantics**: caches are updated only when a verification read confirms the write; failed verifications do not invalidate or change caches.
- ✅ **Connection check improvements**: non-blocking connection checks with faster timeouts and clear restoration/loss logging.
- ✅ **Watchdog & Safe Mode**: optional watchdog register with automatic safe-mode writes when the device is unresponsive.
- ✅ **API setters for runtime configuration**: convenience setters to tune write verification and retry behavior from user code.

Default verification parameters
- Initial confirmation delay: **50 ms**
- Verification retries: **1** (total attempts = retries + 1)
- Retry delay: **50 ms**

Runtime configuration examples (call from a lambda in `esphome:` `on_boot`):

```yaml
esphome:
  on_boot:
    then:
      - lambda: |-
          // Set the initial confirmation delay (ms)
          id(modbus_device).set_write_confirmation_delay(200);
          // Number of additional retries (total attempts = retries + 1)
          id(modbus_device).set_write_confirmation_retries(2);
          // Delay between retries (ms)
          id(modbus_device).set_write_confirmation_retry_delay(100);
```

Usage notes
- Increase the confirmation delay for slow devices (200–500 ms) to reduce false negatives.
- Retries improve robustness at the cost of larger write latency and extra read traffic.
- If you prefer immediate write behavior (no verification), ask and I can add a non-verifying `write_register_no_verify` / `write_registers_no_verify` variant.

## Supported Modbus Functions

| Function Code | Description | Usage |
|---------------|-------------|-------|
| 3 | Read Holding Registers | Read/write data registers |
| 4 | Read Input Registers | Read-only input data |
| 6 | Write Single Register | Write individual values |
| 16 | Write Multiple Registers | Bulk write operations |

## Works with ESP32

Tested on ESP32-S2-mini, esp-idf framework:

```yaml
esp32:
  board: lolin_s2_mini
  framework:
    type: esp-idf
```

## Installation

Add this to your ESPHome configuration:

```yaml
external_components:
  - source: github://Gucioo/esphome_modbus_tcp_master
    components: [modbus_tcp_manager]
    refresh: 0s  # Always use latest version during development
```

## Basic Configuration

### Minimal Setup

```yaml
# Single connection manager for the Modbus device
modbus_tcp_manager:
  id: modbus_device
  host: "192.168.1.100"  # IP address of your Modbus TCP server
  port: 502              # Default Modbus TCP port
  rate_limit_interval: 10ms    # Rate limit between requests
  connected_check_interval: 10s    # Check connection every 10s when connected
  disconnected_check_interval: 500ms  # Check connection every 500ms when disconnected
  blocks:                # Define blocks for optimized batched reads
    - start_address: 10
      count: 5
      update_interval: 1s
    - start_address: 20
      count: 10
      update_interval: 5s

# Connection status monitoring
binary_sensor:
  - platform: modbus_tcp_manager
    modbus_tcp_id: modbus_device
    name: "Modbus Connection Status"
    device_class: connectivity

## Batched Reads with Caching

Define blocks of registers to read in batches and cache locally. Sensors reading from cached blocks will use the cached values for faster response and reduced network traffic.

```yaml
modbus_tcp_manager:
  id: modbus_device
  host: "192.168.1.100"
  port: 502
  unit_id: 1
  blocks:
    - start_address: 10    # Read registers 10-14 every 1 second
      count: 5
      update_interval: 1s
    - start_address: 20    # Read registers 20-29 every 5 seconds
      count: 10
      update_interval: 5s
```

Sensors can read from cached blocks without additional Modbus requests:

```yaml
# Read temperature from cached register 10
sensor:
  - platform: modbus_tcp_manager
    modbus_tcp_id: modbus_device
    name: "Temperature"
    register_address: 10
    function_code: 3
    update_interval: 1s  # Can be faster since using cache

# Combine adjacent blocks for optimal performance
modbus_tcp_manager:
  id: modbus_device
  host: "192.168.1.100"
  port: 502
  blocks:
    - start_address: 10    # Combined block: 10-29 (20 registers)
      count: 20
      update_interval: 5s
```

# Read temperature from input register 0
sensor:
  - platform: modbus_tcp_manager
    modbus_tcp_id: modbus_device
    name: "Temperature Sensor"
    register_address: 0
    function_code: 4      # Read Input Registers
    scale: 0.1           # Multiply raw value by 0.1
    update_interval: 5s
    unit_of_measurement: "°C"
    device_class: "temperature"
    accuracy_decimals: 1
```

## Advanced Configuration

### Connection Management

```yaml
modbus_tcp_manager:
  id: modbus_device
  host: "192.168.1.100"
  port: 502
  rate_limit_interval: 5ms     # Minimum time between requests (default: 10ms)
  connected_check_interval: 30s    # How often to check connection when connected
  disconnected_check_interval: 1s # How often to check connection when disconnected
  blocks:
    - start_address: 10
      count: 10
      update_interval: 5s
```

### Multiple Sensors with Different Types

```yaml
sensor:
  # Temperature from input register (read-only)
  - platform: modbus_tcp_manager
    modbus_tcp_id: modbus_device
    name: "Inlet Temperature"
    register_address: 0
    function_code: 4      # Input register
    scale: 0.1
    update_interval: 2s
    unit_of_measurement: "°C"
    device_class: "temperature"

  # Pressure from holding register (read/write)  
  - platform: modbus_tcp_manager
    modbus_tcp_id: modbus_device
    name: "System Pressure"
    register_address: 10
    function_code: 3      # Holding register
    scale: 0.01           # Different scaling
    update_interval: 5s
    unit_of_measurement: "bar"
    device_class: "pressure"

  # Flow rate with offset
  - platform: modbus_tcp_manager
    modbus_tcp_id: modbus_device
    name: "Flow Rate"
    register_address: 20
    function_code: 4
    scale: 0.1
    offset: -10.0         # Subtract 10 from scaled value
    update_interval: 3s
    unit_of_measurement: "L/min"
```

## Writing to Modbus Registers

### Manual Control

```yaml
number:
  - platform: template
    name: "Temperature Setpoint"
    id: temp_setpoint
    min_value: 15
    max_value: 25
    step: 0.5
    optimistic: true
    unit_of_measurement: "°C"
    set_action:
      - lambda: |-
          id(modbus_device).write_register(100, static_cast<uint16_t>(round(x * 10.0)));

switch:
  - platform: template
    name: "System Enable"
    optimistic: true
    turn_on_action:
      - lambda: |-
          id(modbus_device).write_register(101, 1);
    turn_off_action:
      - lambda: |-
          id(modbus_device).write_register(101, 0);
```

### Automatic Writes (On-Demand)

```yaml
sensor:
  - platform: dallas
    name: "Local Temperature"
    id: local_temp
    update_interval: 2s
    # Automatically write to Modbus when sensor updates
    on_value:
      - lambda: |-
          if (!isnan(x)) {
            id(modbus_device).write_register(102, static_cast<uint16_t>(round(x * 10.0)));
          }
                    modbus->write_register(200, scaled);
                  }
```

### Bulk Operations

```yaml
button:
  - platform: template
    name: "Send All Settings"
    on_press:
      then:
        - lambda: |-
            auto *modbus = id(modbus_device);
            if (modbus != nullptr) {
              // Write multiple registers in one operation
              std::vector<int16_t> values = {
                (int16_t)(id(temp_setpoint).state * 10),  // Setpoint
                (int16_t)(id(local_temp).state * 10),     // Current temp
                id(system_enable).state ? 1 : 0           // Enable status
              };
              bool success = modbus->write_registers(300, values);
              if (success) {
                ESP_LOGI("main", "Bulk write completed - 3 registers");
              }
            }
```

### Write confirmation & retry policy 🔁

- Writes are now verified by reading back the affected register(s) after a successful write. The write methods (`write_register`, `write_registers`) return `true` only when the device reports the written value on verification; otherwise they return `false`.

- Defaults:
  - **Initial confirmation delay**: 50 ms
  - **Verification retries**: 1 (so up to 2 read attempts total)
  - **Retry delay**: 50 ms

- Runtime configuration (call from a lambda):

```yaml
# Example: configure verification policy at boot
esphome:
  on_boot:
    then:
      - lambda: |-
          // Set the initial confirmation delay (ms)
          id(modbus_device).set_write_confirmation_delay(200);
          // Number of additional retries (total attempts = retries + 1)
          id(modbus_device).set_write_confirmation_retries(2);
          // Delay between retries (ms)
          id(modbus_device).set_write_confirmation_retry_delay(100);
```

- Example usage of verification-aware writes:

```yaml
# Write a single register and check verification
- lambda: |-
    bool ok = id(modbus_device).write_register(100, 123);
    if (ok) ESP_LOGI("main", "Write confirmed: register 100 == 123");
    else ESP_LOGW("main", "Write failed or not verified for register 100");

# Bulk write also returns whether verification succeeded
- lambda: |-
    std::vector<int16_t> vals = {10, 20, 30};
    bool ok = id(modbus_device).write_registers(300, vals);
    if (ok) ESP_LOGI("main", "Bulk write verified");
```

- Notes & recommendations:
  - The confirmation delay helps avoid false negatives caused by device update latency or NVM persistence; increase it (e.g., 200 - 500 ms) for slow targets.
  - Additional retries improve robustness but increase latency and generate extra read traffic.
  - Caches are **only** updated when a write is successfully verified; failed verifications do not modify caches (so cached values remain consistent with last successful reads).
  - If you prefer immediate returns without verification, I can add a non-verifying variant (e.g., `write_register_no_verify`) — tell me if you want that behavior.

## Configuration Options

### ModbusTCP Manager

| Parameter | Type | Default | Description |
|-----------|------|---------|-------------|
| `host` | string | Required | IP address or hostname of Modbus TCP server |
| `port` | int | 502 | Modbus TCP port |
| `unit_id` | int | 1 | Modbus unit/slave ID (1-255) |
| `watchdog_register` | int | Optional | Register for watchdog counter |
| `watchdog_interval` | time | 10s | How often to check watchdog |
| `safe_mode_registers` | list | Optional | Registers to write when connection fails |

### Sensor Platform

| Parameter | Type | Default | Description |
|-----------|------|---------|-------------|
| `modbus_tcp_id` | id | Required | Reference to modbus_tcp_manager |
| `register_address` | int | Required | Modbus register address (0-based) |
| `function_code` | int | 3 | 3=Holding registers, 4=Input registers |
| `scale` | float | 0.1 | Multiply raw value by this factor |
| `offset` | float | 0.0 | Add this value after scaling |
| `update_interval` | time | 30s | How often to poll the register |

## Troubleshooting

### Connection Issues

1. **Check network connectivity:**
   ```bash
   ping 192.168.1.100
   telnet 192.168.1.100 502
   ```

2. **Enable debug logging:**
   ```yaml
   logger:
     level: DEBUG
     logs:
       modbus_tcp_manager: DEBUG
   ```

3. **Monitor connection status:**
   - Add the `binary_sensor` for connection monitoring
   - Check Home Assistant for "Modbus Connection Status"

### Common Problems

| Problem | Solution |
|---------|----------|
| Sensor shows "NA" | Check register address, function code, or device availability |
| Values are wrong | Verify `scale` factor and `byte_order` |
| ESP32 crashes when device disconnected | Update to latest component version with improved error handling |
| OpenTherm timing warnings | Increase `update_interval` to 5s or more |
| Slow connection detection | Enable more frequent polling or check network |

### Debug Logs

**Successful operation:**
```
[D][modbus_tcp_manager]: Reading register 0
[D][modbus_tcp_manager]: Register 0: raw=251, scaled=25.10
[I][modbus_tcp_manager]: Successfully wrote value 200 to register 100
```

**Connection problems:**
```
[W][modbus_tcp_manager]: Connection failed to 192.168.1.100:502
[W][modbus_tcp_manager]: Failed to read register 0: Connection failed
```

## Performance Notes

- **Network operations** take 200-400ms - this is normal for TCP
- **Use staggered update intervals** to reduce system load
- **OpenTherm users** should use 5s+ intervals to avoid timing conflicts
- **Memory usage** is minimal (~3KB heap per connection)

## Safety Features

### Connection Monitoring
- Real-time connection status via binary sensor
- Automatic reconnection attempts
- Graceful handling of network failures

### Watchdog System
- Optional register-based device health monitoring
- Configurable check intervals
- Automatic safe mode activation

### Safe Mode
- Automatic activation when connection/watchdog fails
- Configurable register values for safe operation
- Manual recovery when connection restored

## Device Implementations

This component has been successfully implemented with various Modbus TCP devices. Below are documented implementations with complete configurations:

### Midnite Solar Classic 150 MPPT Charge Controller

A comprehensive implementation providing complete monitoring and control of the Midnite Solar Classic 150 MPPT Charge Controller via Modbus TCP. The Classic 150 exposes over 400 registers with comprehensive solar charging data, battery management, and grid-tie functionality.

**Features:**
- **Complete Register Map**: All 400+ registers documented with scaling factors and units
- **Batched Reading**: Optimized block configuration for efficient data collection
- **Full Control**: Write access to all configurable parameters (voltage setpoints, timing, battery settings, grid-tie parameters)
- **Real-time Monitoring**: Live battery voltage, current, PV input, power output, and temperatures
- **Home Assistant Integration**: All entities properly configured with device classes, units, and icons

**Register Coverage:**
| Register Range | Description | Access |
|----------------|-------------|--------|
| 4000-4109 | Device identification and PV input data | Read-only |
| 4110-4139 | Battery and system voltages/currents | Read-only |
| 4140-4150 | Voltage setpoints (Absorb, Float, Equalize) | Read/Write |
| 4151-4162 | Battery configuration and protection settings | Read/Write |
| 4163-4175 | Grid-tie and AC power parameters | Read-only |
| 4176-4181 | Battery protection thresholds | Read/Write |
| 4182-4999 | Status codes, diagnostics, and custom data | Read-only |

**Available Sensors:**
- Battery Voltage, Current, Temperature
- PV Input Voltage, Current, Power
- Daily/Total Energy Production
- Charge State (Resting, Bulk, Absorb, Float, Equalize)
- Heat Sink, FET, PCB Temperatures
- Battery SOC (State of Charge)
- Shunt Current and Power

**Control Capabilities:**
- Voltage Setpoints (Absorb, Float, Equalize)
- Timing Controls (Absorb/Equalize Time)
- Battery Configuration (Type, Capacity, Temperature Compensation)
- Protection Settings (High/Low Voltage Disconnect/Reconnect)
- Grid-Tie Controls (Mode, Sell Voltage/Current, Offsets)

**Example Configuration:**
See [`charge.yaml`](charge.yaml) for a complete working configuration that provides 25+ sensor entities for monitoring and 18 number entities for full device control.

**Usage Notes:**
- Many registers use 0.1 scaling (divide by 10 for display), SOC uses 0.01 scaling
- Current sensors use signed 16-bit integers
- Optimized block configuration for efficient batched reading
- All controls include reasonable min/max limits

## Examples

See the [examples](examples/) directory for complete configuration examples:
- Basic temperature monitoring
- Boiler control system  
- Multi-zone HVAC control
- Industrial sensor monitoring

## Contributing

Issues and pull requests are welcome! Please ensure:
- Test with real Modbus TCP devices
- Include debug logs for any issues
- Follow ESPHome coding standards

## License

This project is licensed under the MIT License - see the [LICENSE](LICENSE.txt) file for details.

## Acknowledgments

- Based on original work by [GiuseppeP96](https://github.com/GiuseppeP96)
- Inspired by [creepystefan/esphome_modbus_tcp](https://github.com/creepystefan/esphome_modbus_tcp)
- Built for the ESPHome and Home Assistant community

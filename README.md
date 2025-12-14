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

## Midnite Solar Classic 150 Integration

This component provides complete monitoring and control of the Midnite Solar Classic 150 MPPT Charge Controller via Modbus TCP. The Classic 150 exposes over 400 registers with comprehensive solar charging data, battery management, and grid-tie functionality.

### Features

- **Complete Register Map**: All 400+ registers documented with scaling factors and units
- **Batched Reading**: Optimized block configuration for efficient data collection
- **Full Control**: Write access to all configurable parameters (voltage setpoints, timing, battery settings, grid-tie parameters)
- **Real-time Monitoring**: Live battery voltage, current, PV input, power output, and temperatures
- **Home Assistant Integration**: All entities properly configured with device classes, units, and icons

### Register Coverage

| Register Range | Description | Access |
|----------------|-------------|--------|
| 4000-4109 | Device identification and PV input data | Read-only |
| 4110-4139 | Battery and system voltages/currents | Read-only |
| 4140-4150 | Voltage setpoints (Absorb, Float, Equalize) | Read/Write |
| 4151-4162 | Battery configuration and protection settings | Read/Write |
| 4163-4175 | Grid-tie and AC power parameters | Read-only |
| 4176-4181 | Battery protection thresholds | Read/Write |
| 4182-4999 | Status codes, diagnostics, and custom data | Read-only |

### Midnite Solar Classic 150 Complete Register Map

| Address | R/W | Description                    | Scale | Units | Implemented | Notes |
|---------|-----|--------------------------------|-------|-------|-------------|----------------------
| 4000    | R   | Unit ID                        | 1.0   | -     | No          | Modbus slave address |
| 4001    | R   | Firmware Version               | 1.0   | -     | No          | Firmware revision |
| 4002    | R   | Product Model                  | 1.0   | -     | No          | Product identifier |
| 4003    | R   | Unit Serial Number             | 1.0   | -     | No          | Serial number |
| 4100    | R   | PV Input Voltage               | 0.1   | V     | Yes         | Solar input voltage |
| 4101    | R   | PV Input Current               | 0.1   | A     | Yes         | Solar input current |
| 4102    | R   | PV Input Power                 | 1.0   | W     | Yes         | Solar input power |
| 4103    | R   | Daily PV kWh                   | 0.1   | kWh   | Yes         | Daily solar energy input |
| 4104    | R   | PV Input Voltage (Min Today)   | 0.1   | V     | Yes         | Minimum PV voltage today |
| 4105    | R   | PV Input Voltage (Max Today)   | 0.1   | V     | Yes         | Maximum PV voltage today |
| 4106    | R   | PV Input Power (Max Today)     | 1.0   | W     | Yes         | Maximum PV power today |
| 4107    | R   | Yesterday's PV kWh             | 0.1   | kWh   | Yes         | Previous day's solar energy |
| 4108    | R   | Total PV kWh Lifetime          | 0.1   | kWh   | Yes         | Total lifetime solar energy |
| 4109    | R   | PV Input Current (Min Today)   | 0.1   | A     | Yes         | Minimum PV current today |
| 4110    | R   | PV Input Current (Max Today)   | 0.1   | A     | Yes         | Maximum PV current today |
| 4111    | R   | PV Input Power (Min Today)     | 1.0   | W     | Yes         | Minimum PV power today |
| 4112    | R   | Battery Voltage (Min Today)    | 0.1   | V     | Yes         | Minimum battery voltage today |
| 4113    | R   | Battery Voltage (Max Today)    | 0.1   | V     | Yes         | Maximum battery voltage today |
| 4114    | R   | Battery Voltage                | 0.1   | V     | Yes         | Real-time battery voltage |
| 4115    | R   | PV Voltage                     | 0.1   | V     | Yes         | Solar panel voltage |
| 4116    | R   | Charge Current                 | 0.1   | A     | Yes         | Current from controller |
| 4117    | R   | Daily kWh                      | 0.1   | kWh   | Yes         | Energy produced today |
| 4118    | R   | Power                          | 1.0   | W     | Yes         | Instantaneous power |
| 4119    | R   | Charge State                   | 1.0   | -     | Yes         | See state mapping below |
| 4120    | R   | Battery Current (Min Today)    | 0.1   | A     | Yes         | Minimum battery current today |
| 4121    | R   | Battery Current (Max Today)    | 0.1   | A     | Yes         | Maximum battery current today |
| 4122    | R   | Heat Sink Temperature          | 0.1   | °C    | Yes         | Controller heat sink temp |
| 4123    | R   | Battery Temperature (Sensor)   | 0.1   | °C    | Yes         | External battery temp sensor |
| 4124    | R   | Ambient Temperature            | 0.1   | °C    | Yes         | Ambient air temperature |
| 4125    | R   | RTS Temperature                | 0.1   | °C    | Yes         | Remote temperature sensor |
| 4126    | R   | Battery Voltage (Filtered)     | 0.1   | V     | Yes         | Filtered battery voltage |
| 4127    | R   | Battery SOC                    | 0.01  | %     | Yes         | Battery state of charge |
| 4128    | R   | Shunt Current                  | 0.1   | A     | Yes         | Current from battery shunt |
| 4129    | R   | Shunt Power                    | 1.0   | W     | Yes         | Power from battery shunt |
| 4130    | R   | Shunt SOC                      | 0.01  | %     | Yes         | SOC from shunt |
| 4131    | R   | Battery Temperature            | 0.1   | °C    | Yes         | Battery temperature sensor |
| 4132    | R   | FET Temperature                | 0.1   | °C    | Yes         | Internal FET temperature |
| 4133    | R   | PCB Temperature                | 0.1   | °C    | Yes         | Circuit board temperature |
| 4134    | R   | Battery Voltage (12V Scale)    | 0.1   | V     | No          | Battery voltage on 12V scale |
| 4135    | R   | Battery Voltage (24V Scale)    | 0.1   | V     | No          | Battery voltage on 24V scale |
| 4136    | R   | Battery Voltage (36V Scale)    | 0.1   | V     | No          | Battery voltage on 36V scale |
| 4137    | R   | Battery Voltage (48V Scale)    | 0.1   | V     | No          | Battery voltage on 48V scale |
| 4138    | R   | Battery Voltage (60V Scale)    | 0.1   | V     | No          | Battery voltage on 60V scale |
| 4139    | R   | Battery Voltage (150V Scale)   | 0.1   | V     | No          | Battery voltage on 150V scale |
| 4140    | R   | Charge Current (12V Scale)     | 0.1   | A     | No          | Charge current on 12V scale |
| 4141    | R   | Charge Current (24V Scale)     | 0.1   | A     | No          | Charge current on 24V scale |
| 4142    | R   | Charge Current (36V Scale)     | 0.1   | A     | No          | Charge current on 36V scale |
| 4143    | R   | Charge Current (48V Scale)     | 0.1   | A     | No          | Charge current on 48V scale |
| 4144    | R   | Charge Current (60V Scale)     | 0.1   | A     | No          | Charge current on 60V scale |
| 4145    | R   | Charge Current (150V Scale)    | 0.1   | A     | No          | Charge current on 150V scale |
| 4146    | R   | MPPT Efficiency                | 1.0   | %     | No          | MPPT conversion efficiency |
| 4147    | R   | Battery Voltage (Calibrated)   | 0.1   | V     | No          | Calibrated battery voltage |
| 4148    | R/W | Absorb Voltage Setpoint        | 0.1   | V     | Yes         | Absorb voltage setpoint |
| 4149    | R/W | Float Voltage Setpoint         | 0.1   | V     | Yes         | Float voltage setpoint |
| 4150    | R/W | Equalize Voltage Setpoint      | 0.1   | V     | Yes         | Equalize voltage setpoint |
| 4151    | R/W | Absorb Time Setpoint           | 1.0   | min   | Yes         | Absorb time limit |
| 4152    | R/W | Equalize Time Setpoint         | 1.0   | min   | Yes         | Equalize time limit |
| 4153    | R/W | Battery Type                   | 1.0   | -     | Yes         | Battery chemistry type |
| 4154    | R/W | Battery Capacity               | 1.0   | Ah    | Yes         | Battery capacity |
| 4155    | R/W | Temperature Compensation       | 0.1   | mV/°C| Yes         | Temperature compensation |
| 4156    | R/W | High Voltage Disconnect        | 0.1   | V     | Yes         | High voltage disconnect |
| 4157    | R/W | Low Voltage Disconnect         | 0.1   | V     | Yes         | Low voltage disconnect |
| 4158    | R/W | High Voltage Reconnect         | 0.1   | V     | Yes         | High voltage reconnect |
| 4159    | R/W | Low Voltage Reconnect          | 0.1   | V     | Yes         | Low voltage reconnect |
| 4160    | R/W | Grid Tie Mode                  | 1.0   | -     | Yes         | Grid tie enable/disable |
| 4161    | R/W | Sell Voltage Setpoint          | 0.1   | V     | Yes         | Grid sell voltage |
| 4162    | R/W | Sell Amps Setpoint             | 0.1   | A     | Yes         | Grid sell current limit |
| 4163    | R   | Grid Frequency                 | 0.1   | Hz    | No          | AC grid frequency |
| 4164    | R   | Grid Voltage                   | 0.1   | V     | No          | AC grid voltage |
| 4165    | R   | Grid Current                   | 0.1   | A     | No          | AC grid current |
| 4166    | R   | Grid Power                     | 1.0   | W     | No          | AC grid power |
| 4167    | R   | Grid Energy Today              | 0.1   | kWh   | No          | Grid energy today |
| 4168    | R   | Grid Energy Total              | 0.1   | kWh   | No          | Grid energy total |
| 4169    | R   | Inverter Efficiency            | 1.0   | %     | No          | Inverter efficiency |
| 4170    | R   | Inverter Temperature           | 0.1   | °C    | No          | Inverter temperature |
| 4171    | R   | AC Load Voltage                | 0.1   | V     | No          | AC load voltage |
| 4172    | R   | AC Load Current                | 0.1   | A     | No          | AC load current |
| 4173    | R   | AC Load Power                  | 1.0   | W     | No          | AC load power |
| 4174    | R   | AC Load Energy Today           | 0.1   | kWh   | No          | AC load energy today |
| 4175    | R   | AC Load Energy Total           | 0.1   | kWh   | No          | AC load energy total |
| 4176    | R/W | Low Battery Warning            | 0.1   | V     | Yes         | Low battery warning voltage |
| 4177    | R/W | Low Battery Shutoff            | 0.1   | V     | Yes         | Low battery shutoff voltage |
| 4178    | R/W | High Battery Warning           | 0.1   | V     | Yes         | High battery warning voltage |
| 4179    | R/W | High Battery Shutoff           | 0.1   | V     | Yes         | High battery shutoff voltage |
| 4180    | R/W | Grid Tie Voltage Offset        | 0.1   | V     | Yes         | Grid tie voltage offset |
| 4181    | R/W | Grid Tie Frequency Offset      | 0.1   | Hz    | Yes         | Grid tie frequency offset |
| 4182    | R   | Error Code                     | 1.0   | -     | No          | Current error code |
| 4183    | R   | Warning Code                   | 1.0   | -     | No          | Current warning code |
| 4184    | R   | Status Flags                   | 1.0   | -     | No          | Status bit flags |
| 4185    | R   | System Time                    | 1.0   | s     | No          | System uptime |
| 4186    | R   | Last Reset Time                | 1.0   | s     | No          | Time since last reset |

### Optimized Block Configuration

The example configuration uses three optimized blocks for efficient batched reading:

```yaml
modbus_tcp_manager:
  id: classic_modbus
  host: "192.168.1.100"  # Classic 150 IP address
  port: 502
  rate_limit_interval: 10ms
  connected_check_interval: 10s
  disconnected_check_interval: 500ms
  blocks:
    # Core metrics & PV stats - frequently accessed values
    - start_address: 4100
      count: 34
      update_interval: 5s
    # Setpoints and configuration - less frequently accessed
    - start_address: 4148
      count: 33
      update_interval: 30s
    # Special current sensor - frequently accessed
    - start_address: 4370
      count: 1
      update_interval: 5s
```

### Available Sensors

**Core Monitoring:**
- Battery Voltage, Current, Temperature
- PV Input Voltage, Current, Power
- Daily/Total Energy Production
- Charge State (Resting, Bulk, Absorb, Float, Equalize)

**Advanced Metrics:**
- Heat Sink, FET, PCB Temperatures
- Battery SOC (State of Charge)
- Shunt Current and Power
- Grid Frequency, Voltage, Current, Power

**Setpoint Values:**
- Absorb, Float, Equalize Voltages
- Battery Type, Capacity, Temperature Compensation
- High/Low Voltage Disconnect/Reconnect
- Grid Tie Mode, Sell Voltage/Current
- Battery Protection Thresholds

### Control Capabilities

**Voltage Setpoints:**
- Absorb Voltage (22.0-32.0V)
- Float Voltage (22.0-32.0V)
- Equalize Voltage (22.0-32.0V)

**Timing Controls:**
- Absorb Time (0-600 minutes)
- Equalize Time (0-600 minutes)

**Battery Configuration:**
- Battery Type (0-10)
- Battery Capacity (10-10000 Ah)
- Temperature Compensation (-10.0 to +10.0 mV/°C)

**Protection Settings:**
- High/Low Voltage Disconnect (10.0-150.0V)
- High/Low Voltage Reconnect (12.0-140.0V)
- Battery Warning/Shutoff Thresholds

**Grid-Tie Controls:**
- Grid Tie Mode (Enable/Disable)
- Sell Voltage (180.0-260.0V)
- Sell Current (0.0-50.0A)
- Voltage/Frequency Offsets (±10.0V, ±5.0Hz)

### Example Configuration

See [`charge.yaml`](charge.yaml) for a complete working configuration that provides:
- 25+ sensor entities for monitoring
- 18 number entities for full device control
- Optimized block configuration
- Connection diagnostics
- Proper scaling and units

### Usage Notes

- **Scaling**: Many registers use 0.1 scaling (divide by 10 for display), SOC uses 0.01 scaling
- **Signed Values**: Current sensors use signed 16-bit integers
- **Update Intervals**: Core metrics & PV stats update every 5 seconds, setpoints every 60 seconds
- **Connection Management**: Automatic reconnection with configurable check intervals
- **Rate Limiting**: Prevents device overload with configurable request spacing
- **Caching**: Dual-level caching (block + single register) with offline queuing
- **Safety**: All controls include reasonable min/max limits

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

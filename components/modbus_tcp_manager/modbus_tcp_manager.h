#pragma once

#include "esphome/core/component.h"
#include "esphome/components/sensor/sensor.h"
#include "esphome/components/binary_sensor/binary_sensor.h"
#include "esphome/core/log.h"
#include "esphome/core/helpers.h"
#include <string>
#include <vector>
#include <memory>
#include <algorithm>
#include <map>

#ifdef USE_ESP32
#include "lwip/sockets.h"
#include "lwip/netdb.h"
#include "lwip/inet.h"
#include <errno.h>
#include <fcntl.h>
#include <sys/select.h>
#endif

namespace esphome {
namespace modbus_tcp {

static const char *const TAG = "modbus_tcp_manager";

enum class ModbusFunction : uint8_t {
    READ_COILS = 0x01,
    READ_DISCRETE_INPUTS = 0x02,  
    READ_HOLDING_REGISTERS = 0x03,
    READ_INPUT_REGISTERS = 0x04,
    WRITE_SINGLE_COIL = 0x05,
    WRITE_SINGLE_REGISTER = 0x06,
    WRITE_MULTIPLE_COILS = 0x0F,
    WRITE_MULTIPLE_REGISTERS = 0x10
};

struct ModbusResponse {
    bool success;
    std::vector<uint16_t> data;
    std::string error_message;
};

struct Block {
    uint16_t start_address;
    uint16_t count;
    uint32_t update_interval_ms;
    uint32_t last_update_ms = 0;
    std::vector<uint16_t> cache;
    bool cache_valid = false;
};

struct PendingBlock {
    uint16_t start_address;
    uint16_t count;
    ModbusFunction function;
    bool is_defined_block;
    size_t block_index; // -1 if not defined block
};

class ModbusTCPManager : public Component {
public:
    ModbusTCPManager(const std::string &host, uint16_t port, uint8_t unit_id) 
        : host_(host), port_(port), unit_id_(unit_id), 
          is_connected_(false), last_connection_attempt_(0),
          watchdog_register_(0), watchdog_enabled_(false), 
          watchdog_interval_(10000), last_watchdog_time_(0),
          watchdog_counter_(0), safe_mode_active_(false),
          connection_check_state_(ConnectionCheckState::IDLE),
          connection_check_sock_(-1), connection_check_start_time_(0),
          connection_check_success_(false) {}

    void setup() override {
        ESP_LOGD(TAG, "Setting up Modbus TCP Manager for %s:%d", host_.c_str(), port_);
    }

    // Configuration methods
    void set_watchdog_register(uint16_t reg) { 
        watchdog_register_ = reg; 
        watchdog_enabled_ = true;
        ESP_LOGD(TAG, "Watchdog enabled on register %d", reg);
    }
    
    void set_watchdog_interval(uint32_t interval) {
        watchdog_interval_ = interval;
    }

    void set_connected_check_interval(uint32_t interval) {
        connected_check_interval_ms_ = interval;
    }

    void set_disconnected_check_interval(uint32_t interval) {
        disconnected_check_interval_ms_ = interval;
    }

    void set_rate_limit_interval(uint32_t interval) {
        rate_limit_interval_ms_ = interval;
    }

    uint32_t get_rate_limit_interval() const {
        return rate_limit_interval_ms_;
    }

    // Configure write confirmation delay (ms) - small default for quick confirmation after writes
    void set_write_confirmation_delay(uint32_t ms) {
        write_confirmation_delay_ms_ = ms;
    }

    // Configure how many additional retry attempts to perform for write verification
    void set_write_confirmation_retries(uint8_t retries) {
        write_confirmation_retries_ = retries;
    }

    // Configure delay between verification retries (ms)
    void set_write_confirmation_retry_delay(uint32_t ms) {
        write_confirmation_retry_delay_ms_ = ms;
    }
    
    void add_safe_mode_register(uint16_t reg, int16_t value) {
        safe_mode_registers_.push_back({reg, value});
        ESP_LOGD(TAG, "Added safe mode: register %d = %d", reg, value);
    }

    void add_block(uint16_t start_address, uint16_t count, uint32_t update_interval_ms) {
        blocks_.push_back({start_address, count, update_interval_ms});
        ESP_LOGD(TAG, "Added block: start %d, count %d, interval %d ms", start_address, count, update_interval_ms);
    }

    void loop() override {
        uint32_t now = millis();
        
        // Non-blocking connection health check - configurable intervals
        uint32_t check_interval = is_connected_ ? connected_check_interval_ms_ : disconnected_check_interval_ms_;
        if (now - last_connection_attempt_ > check_interval) {
            last_connection_attempt_ = now;
            start_connection_check();  // Start non-blocking check
        }
        
        // Process connection check state machine (non-blocking, max 5ms per call)
        process_connection_check();

        // Update cached blocks
        for (size_t i = 0; i < blocks_.size(); ++i) {
            auto& block = blocks_[i];
            if (now - block.last_update_ms > block.update_interval_ms) {
                if (is_connected_) {
                    ESP_LOGD(TAG, "Reading block: start %d, count %d", block.start_address, block.count);
                    ModbusResponse response = read_registers(block.start_address, block.count, ModbusFunction::READ_HOLDING_REGISTERS);
                    if (response.success && response.data.size() == block.count) {
                        block.cache = response.data;
                        block.cache_valid = true;
                        block.last_update_ms = now;
                        ESP_LOGI(TAG, "Block updated: start %d, count %d", block.start_address, block.count);
                    } else {
                        block.cache_valid = false;
                        ESP_LOGW(TAG, "Failed to read block starting at %d", block.start_address);
                    }
                } else {
                    // Queue block for later if not already queued
                    bool already_queued = false;
                    for (auto& pb : pending_blocks_) {
                        if (pb.is_defined_block && pb.block_index == i) {
                            already_queued = true;
                            break;
                        }
                    }
                    if (!already_queued) {
                        pending_blocks_.push_back({block.start_address, block.count, ModbusFunction::READ_HOLDING_REGISTERS, true, i});
                        ESP_LOGD(TAG, "Queued block update for start %d", block.start_address);
                    }
                }
            }
        }

        // Process pending blocks/reads when connected
        if (is_connected_ && !pending_blocks_.empty()) {
            for (auto it = pending_blocks_.begin(); it != pending_blocks_.end(); ) {
                ESP_LOGD(TAG, "Processing queued %s: start %d, count %d", it->is_defined_block ? "block" : "read", it->start_address, it->count);
                ModbusResponse response = read_registers(it->start_address, it->count, it->function);
                if (response.success && response.data.size() == it->count) {
                    if (it->is_defined_block && it->block_index < blocks_.size()) {
                        auto& block = blocks_[it->block_index];
                        block.cache = response.data;
                        block.cache_valid = true;
                        block.last_update_ms = now;
                        ESP_LOGI(TAG, "Queued block updated: start %d, count %d", block.start_address, block.count);
                    } else {
                        // Update single cache
                        single_cache_[it->start_address] = response.data[0];
                        ESP_LOGD(TAG, "Queued individual read succeeded for register %d", it->start_address);
                    }
                } else {
                    if (it->is_defined_block && it->block_index < blocks_.size()) {
                        blocks_[it->block_index].cache_valid = false;
                        ESP_LOGW(TAG, "Failed to read queued block starting at %d", it->start_address);
                    } else {
                        ESP_LOGW(TAG, "Failed to read queued register %d", it->start_address);
                    }
                }
                it = pending_blocks_.erase(it);
            }
        }
        
        // Watchdog handling
        if (watchdog_enabled_ && now - last_watchdog_time_ > watchdog_interval_) {
            handle_watchdog();
        }
        
        // Yield regularly for responsiveness
        if (now % 10 == 0) {
            yield();
        }
    }

    float get_setup_priority() const override { return setup_priority::AFTER_WIFI; }

    // Connection status
    bool is_connected() const { return is_connected_; }
    
    // Force connection status update (used by sensors)
    void mark_connection_failed() { 
        is_connected_ = false; 
    }

    // Public connection check method (now also non-blocking)
    void check_connection() {
        // If already checking, don't start another
        if (connection_check_state_ != ConnectionCheckState::IDLE) {
            return;
        }
        start_connection_check();
    }

    // Read single register
    ModbusResponse read_register(uint16_t address, ModbusFunction function = ModbusFunction::READ_HOLDING_REGISTERS) {
        // Check if register is in a cached block first
        for (auto& block : blocks_) {
            if (block.cache_valid && address >= block.start_address &&
                address < block.start_address + block.count) {
                uint16_t index = address - block.start_address;
                if (index < block.cache.size()) {
                    ModbusResponse response;
                    response.success = true;
                    response.data = {block.cache[index]};
                    ESP_LOGD(TAG, "Retrieved register %d from cache (block starting at %d)", address, block.start_address);
                    return response;
                }
            }
        }

        // Check single register cache
        auto it = single_cache_.find(address);
        if (it != single_cache_.end()) {
            ModbusResponse response;
            response.success = true;
            response.data = {it->second};
            ESP_LOGD(TAG, "Retrieved register %d from single cache", address);
            return response;
        }

        // If not connected, queue the read as a single-item block
        if (!is_connected_) {
            pending_blocks_.push_back({address, 1, function, false, (size_t)-1});
            ESP_LOGD(TAG, "Queued individual read for register %d", address);
            ModbusResponse response;
            response.success = false;
            response.error_message = "Queued (not connected)";
            return response;
        }

        // Connected, read from device
        return read_registers(address, 1, function);
    }

    // Read multiple registers  
    ModbusResponse read_registers(uint16_t start_address, uint16_t count, ModbusFunction function = ModbusFunction::READ_HOLDING_REGISTERS) {
        ModbusResponse response;
        response.success = false;

        int sock = create_connection();
        if (sock < 0) {
            response.error_message = "Connection failed";
            is_connected_ = false;
            return response;
        }

        std::vector<uint8_t> request = build_read_request(start_address, count, function);
        
        if (!send_data(sock, request)) {
            ::close(sock);
            response.error_message = "Send failed";
            is_connected_ = false;
            return response;
        }

        std::vector<uint8_t> resp_data = receive_data(sock);
        ::close(sock);

        if (resp_data.empty()) {
            response.error_message = "Receive failed";
            is_connected_ = false;
            return response;
        }

        if (!parse_read_response(resp_data, response, function)) {
            is_connected_ = false;
            return response;
        }

        is_connected_ = true;
        response.success = true;
        return response;
    }

    // Write single register with cache invalidation and fast read-back verification
    bool write_register(uint16_t address, int16_t value) {
        ESP_LOGD(TAG, "Writing value %d to register %d", value, address);
        
        int sock = create_connection();
        if (sock < 0) {
            is_connected_ = false;
            return false;
        }

        std::vector<uint8_t> request = build_write_request(address, value);
        
        bool success = send_data(sock, request);
        if (success) {
            std::vector<uint8_t> response = receive_data(sock);
            success = !response.empty() && response.size() >= 8;
        }
        
        ::close(sock);
        is_connected_ = success;
        
        if (!success) {
            ESP_LOGW(TAG, "Failed to write to register %d", address);
            return false;
        }

        ESP_LOGD(TAG, "Successfully wrote value %d to register %d, verifying...", value, address);

        // Initial delay to allow remote device to apply the write
        if (write_confirmation_delay_ms_ > 0) delay(write_confirmation_delay_ms_);

        uint8_t attempts = static_cast<uint8_t>(write_confirmation_retries_ + 1);
        for (uint8_t attempt = 0; attempt < attempts; ++attempt) {
            ModbusResponse resp = read_registers(address, 1, ModbusFunction::READ_HOLDING_REGISTERS);
            if (resp.success && resp.data.size() == 1) {
                uint16_t read_value = resp.data[0];
                if (read_value == static_cast<uint16_t>(value)) {
                    // Update caches with the freshly read value
                    bool updated = false;
                    for (auto &block : blocks_) {
                        if (address >= block.start_address && address < block.start_address + block.count) {
                            uint16_t idx = address - block.start_address;
                            if (idx < block.cache.size()) {
                                block.cache[idx] = read_value;
                            } else if (block.cache.size() != block.count) {
                                block.cache.resize(block.count);
                                block.cache[idx] = read_value;
                            }
                            block.cache_valid = true;
                            block.last_update_ms = millis();
                            updated = true;
                            break;
                        }
                    }
                    if (!updated) {
                        single_cache_[address] = read_value;
                    }

                    ESP_LOGD(TAG, "Write verified on attempt %d: register %d == %d", attempt + 1, address, read_value);
                    return true;
                } else {
                    ESP_LOGW(TAG, "Write mismatch on attempt %d: wrote %d but read back %d at register %d", attempt + 1, value, read_value, address);
                }
            } else {
                ESP_LOGW(TAG, "Verification read failed on attempt %d for register %d: %s", attempt + 1, address, resp.error_message.c_str());
            }

            // If more attempts remain, wait before retrying
            if (attempt + 1 < attempts && write_confirmation_retry_delay_ms_ > 0) {
                delay(write_confirmation_retry_delay_ms_);
            }
        }

        ESP_LOGW(TAG, "Write verification failed after %d attempts for register %d", attempts, address);
        return false;
    }

    // Write multiple registers with cache invalidation and read-back verification
    bool write_registers(uint16_t start_address, const std::vector<int16_t>& values) {
        ESP_LOGD(TAG, "Writing %d values starting at register %d", values.size(), start_address);
        
        if (values.empty() || values.size() > 123) {
            ESP_LOGE(TAG, "Invalid value count: %d", values.size());
            return false;
        }

        int sock = create_connection();
        if (sock < 0) {
            is_connected_ = false;
            return false;
        }

        std::vector<uint8_t> request = build_write_multiple_request(start_address, values);
        
        bool success = send_data(sock, request);
        if (success) {
            std::vector<uint8_t> response = receive_data(sock);
            success = !response.empty() && response.size() >= 8;
        }
        
        ::close(sock);
        is_connected_ = success;
        
        if (!success) {
            ESP_LOGW(TAG, "Failed to write multiple registers starting at %d", start_address);
            return false;
        }

        ESP_LOGD(TAG, "Successfully wrote %d values starting at %d, verifying...", values.size(), start_address);

        // Initial delay to allow remote device to apply the writes
        if (write_confirmation_delay_ms_ > 0) delay(write_confirmation_delay_ms_);

        uint8_t attempts = static_cast<uint8_t>(write_confirmation_retries_ + 1);
        for (uint8_t attempt = 0; attempt < attempts; ++attempt) {
            ModbusResponse resp = read_registers(start_address, values.size(), ModbusFunction::READ_HOLDING_REGISTERS);
            if (resp.success && resp.data.size() == values.size()) {
                bool all_match = true;
                for (size_t i = 0; i < values.size(); ++i) {
                    if (resp.data[i] != static_cast<uint16_t>(values[i])) {
                        ESP_LOGW(TAG, "Write mismatch on attempt %d at register %d: wrote %d but read %d", attempt + 1, start_address + i, values[i], resp.data[i]);
                        all_match = false;
                    }
                }

                if (all_match) {
                    // All values match: update caches from read-back data
                    for (size_t i = 0; i < values.size(); ++i) {
                        uint16_t addr = start_address + i;
                        uint16_t read_value = resp.data[i];

                        bool updated = false;
                        for (auto &block : blocks_) {
                            if (addr >= block.start_address && addr < block.start_address + block.count) {
                                uint16_t idx = addr - block.start_address;
                                if (idx < block.cache.size()) {
                                    block.cache[idx] = read_value;
                                } else if (block.cache.size() != block.count) {
                                    block.cache.resize(block.count);
                                    block.cache[idx] = read_value;
                                }
                                block.cache_valid = true;
                                block.last_update_ms = millis();
                                updated = true;
                                break;
                            }
                        }
                        if (!updated) {
                            single_cache_[addr] = read_value;
                        }
                    }

                    ESP_LOGD(TAG, "Write verified on attempt %d for range %d..%d", attempt + 1, start_address, start_address + values.size() - 1);
                    return true;
                } else {
                    ESP_LOGW(TAG, "Not all values matched on attempt %d for range starting at %d", attempt + 1, start_address);
                }
            } else {
                ESP_LOGW(TAG, "Verification read failed on attempt %d for registers starting at %d: %s", attempt + 1, start_address, resp.error_message.c_str());
            }

            if (attempt + 1 < attempts && write_confirmation_retry_delay_ms_ > 0) {
                delay(write_confirmation_retry_delay_ms_);
            }
        }

        ESP_LOGW(TAG, "Write verification failed after %d attempts for registers starting at %d", attempts, start_address);
        return false;
    }

private:
    std::string host_;
    uint16_t port_;
    uint8_t unit_id_;
    bool is_connected_;
    uint32_t last_connection_attempt_;
    uint32_t connected_check_interval_ms_ = 5000;
    uint32_t disconnected_check_interval_ms_ = 1000;
    uint32_t rate_limit_interval_ms_ = 200;
    // Small delay (ms) to wait before verifying a write via read-back (default 50ms)
    uint32_t write_confirmation_delay_ms_ = 50;
    // Number of additional verification retries (default 1 => total attempts = retries + 1)
    uint8_t write_confirmation_retries_ = 1;
    // Delay between verification retries (ms)
    uint32_t write_confirmation_retry_delay_ms_ = 50;
    uint16_t transaction_id_ = 1;
    
    // Watchdog variables
    uint16_t watchdog_register_;
    bool watchdog_enabled_;
    uint32_t watchdog_interval_;
    uint32_t last_watchdog_time_;
    uint16_t watchdog_counter_;
    bool safe_mode_active_;
    
    // Non-blocking connection check state machine
    enum class ConnectionCheckState {
        IDLE,
        CONNECTING,
        CLEANUP
    };
    ConnectionCheckState connection_check_state_;
    int connection_check_sock_;
    uint32_t connection_check_start_time_;
    bool connection_check_success_;  // Track whether the check succeeded
    
    // Safe mode configuration
    struct SafeModeRegister {
        uint16_t register_addr;
        int16_t value;
    };
    std::vector<SafeModeRegister> safe_mode_registers_;

    // Block configuration for batched reads
    std::vector<Block> blocks_;
    std::vector<PendingBlock> pending_blocks_;
    std::map<uint16_t, uint16_t> single_cache_;




    
    void start_connection_check() {
        if (connection_check_state_ != ConnectionCheckState::IDLE) {
            return;  // Already in progress
        }
        
        ESP_LOGV(TAG, "Starting non-blocking connection check");
        connection_check_state_ = ConnectionCheckState::CONNECTING;
        connection_check_start_time_ = millis();
        connection_check_success_ = false;
        
        // Create socket
        connection_check_sock_ = ::socket(AF_INET, SOCK_STREAM, 0);
        if (connection_check_sock_ < 0) {
            ESP_LOGV(TAG, "Could not create socket for connection check");
            connection_check_state_ = ConnectionCheckState::CLEANUP;
            return;
        }
        
        // Set to non-blocking mode
        int flags = ::fcntl(connection_check_sock_, F_GETFL, 0);
        ::fcntl(connection_check_sock_, F_SETFL, flags | O_NONBLOCK);
        
        // Start connection attempt
        struct sockaddr_in server_addr;
        server_addr.sin_family = AF_INET;
        server_addr.sin_port = htons(port_);
        ::inet_aton(host_.c_str(), &server_addr.sin_addr);
        
        int result = ::connect(connection_check_sock_, (struct sockaddr*)&server_addr, sizeof(server_addr));
        if (result == 0) {
            // Immediate connection success
            connection_check_success_ = true;
            connection_check_state_ = ConnectionCheckState::CLEANUP;
        } else if (errno != EINPROGRESS) {
            // Immediate failure
            ESP_LOGV(TAG, "Connection check failed immediately");
            connection_check_state_ = ConnectionCheckState::CLEANUP;
        }
        // If errno == EINPROGRESS, we stay in CONNECTING state
    }
    
    // Process connection check state machine (max 5ms per call)
    void process_connection_check() {
        uint32_t now = millis();
        
        switch (connection_check_state_) {
            case ConnectionCheckState::IDLE:
                return;  // Nothing to do
                
            case ConnectionCheckState::CONNECTING: {
                // Check if connection completed (non-blocking)
                fd_set write_fds, error_fds;
                FD_ZERO(&write_fds);
                FD_ZERO(&error_fds);
                FD_SET(connection_check_sock_, &write_fds);
                FD_SET(connection_check_sock_, &error_fds);
                
                struct timeval timeout;
                timeout.tv_sec = 0;
                timeout.tv_usec = 1000;  // 1ms timeout - very fast check
                
                int select_result = ::select(connection_check_sock_ + 1, nullptr, &write_fds, &error_fds, &timeout);
                
                if (select_result > 0) {
                    if (FD_ISSET(connection_check_sock_, &error_fds)) {
                        // Connection failed
                        ESP_LOGV(TAG, "Connection check failed (error fd set)");
                        connection_check_success_ = false;
                        connection_check_state_ = ConnectionCheckState::CLEANUP;
                    } else if (FD_ISSET(connection_check_sock_, &write_fds)) {
                        // Check if connection actually succeeded
                        int error = 0;
                        socklen_t len = sizeof(error);
                        ::getsockopt(connection_check_sock_, SOL_SOCKET, SO_ERROR, &error, &len);
                        
                        if (error == 0) {
                            ESP_LOGV(TAG, "Connection check succeeded");
                            connection_check_success_ = true;
                        } else {
                            ESP_LOGV(TAG, "Connection check failed (socket error: %d)", error);
                            connection_check_success_ = false;
                        }
                        connection_check_state_ = ConnectionCheckState::CLEANUP;
                    }
                } else if (now - connection_check_start_time_ > 500) {
                    // Timeout after 500ms
                    ESP_LOGV(TAG, "Connection check timeout");
                    connection_check_success_ = false;
                    connection_check_state_ = ConnectionCheckState::CLEANUP;
                }
                break;
            }
            
            case ConnectionCheckState::CLEANUP: {
                // Clean up and update status based on success flag
                if (connection_check_sock_ >= 0) {
                    ::close(connection_check_sock_);
                    connection_check_sock_ = -1;
                }
                
                // Update connection status based on the check result
                if (connection_check_success_) {
                    if (!is_connected_) {
                        ESP_LOGI(TAG, "Modbus connection restored to %s:%d", host_.c_str(), port_);
                        is_connected_ = true;
                    }
                } else {
                    if (is_connected_) {
                        ESP_LOGW(TAG, "Modbus connection lost to %s:%d", host_.c_str(), port_);
                        is_connected_ = false;
                        // Invalidate all caches on connection loss
                        for (auto& block : blocks_) {
                            block.cache_valid = false;
                        }
                    }
                }
                
                connection_check_state_ = ConnectionCheckState::IDLE;
                break;
            }
        }
    }

    void handle_watchdog() {
        last_watchdog_time_ = millis();
        
        if (!is_connected_) {
            ESP_LOGW(TAG, "Watchdog: Connection lost, activating safe mode");
            activate_safe_mode();
            return;
        }
        
        // Write watchdog counter
        watchdog_counter_++;
        bool write_success = write_register(watchdog_register_, watchdog_counter_);
        
        if (write_success) {
            delay(100);
            ModbusResponse response = read_register(watchdog_register_);
            
            if (response.success && !response.data.empty()) {
                uint16_t read_value = response.data[0];
                
                if (read_value != watchdog_counter_) {
                    ESP_LOGD(TAG, "Watchdog OK: wrote %d, read %d", watchdog_counter_, read_value);
                    watchdog_counter_ = read_value;
                    
                    if (safe_mode_active_) {
                        ESP_LOGI(TAG, "Watchdog restored, deactivating safe mode");
                        safe_mode_active_ = false;
                    }
                } else {
                    ESP_LOGW(TAG, "Watchdog failed: remote device not responding");
                    activate_safe_mode();
                }
            } else {
                ESP_LOGW(TAG, "Watchdog read failed");
                activate_safe_mode();
            }
        } else {
            ESP_LOGW(TAG, "Watchdog write failed");
            activate_safe_mode();
        }
    }
    
    void activate_safe_mode() {
        if (safe_mode_active_) return;
        
        ESP_LOGW(TAG, "Activating safe mode - writing %d safe values", safe_mode_registers_.size());
        safe_mode_active_ = true;
        
        for (const auto& safe_reg : safe_mode_registers_) {
            write_register(safe_reg.register_addr, safe_reg.value);
            ESP_LOGI(TAG, "Safe mode: Set register %d = %d", safe_reg.register_addr, safe_reg.value);
        }
    }

    int create_connection() {
        int sock = ::socket(AF_INET, SOCK_STREAM, 0);
        if (sock < 0) {
            ESP_LOGV(TAG, "Could not create socket: %d", errno);
            return -1;
        }

        // Set socket to non-blocking mode FIRST
        int flags = ::fcntl(sock, F_GETFL, 0);
        ::fcntl(sock, F_SETFL, flags | O_NONBLOCK);

        // Very short timeouts for data operations
        struct timeval timeout;
        timeout.tv_sec = 0;
        timeout.tv_usec = 100000;  // 100ms timeout - even shorter
        ::setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
        ::setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));

        struct sockaddr_in server_addr;
        server_addr.sin_family = AF_INET;
        server_addr.sin_port = htons(port_);
        
        if (::inet_aton(host_.c_str(), &server_addr.sin_addr) == 0) {
            struct hostent *he = ::gethostbyname(host_.c_str());
            if (he == nullptr) {
                ESP_LOGV(TAG, "DNS resolution failed: %s", host_.c_str());
                ::close(sock);
                return -1;
            }
            memcpy(&server_addr.sin_addr, he->h_addr, sizeof(server_addr.sin_addr));
        }

        // Non-blocking connect with timeout
        int connect_result = ::connect(sock, (struct sockaddr*)&server_addr, sizeof(server_addr));
        if (connect_result < 0) {
            if (errno == EINPROGRESS) {
                // Connection in progress, wait with select()
                fd_set write_fds;
                FD_ZERO(&write_fds);
                FD_SET(sock, &write_fds);
                
                struct timeval connect_timeout;
                connect_timeout.tv_sec = 0;
                connect_timeout.tv_usec = 100000;  // 100ms max wait - very short
                
                int select_result = ::select(sock + 1, nullptr, &write_fds, nullptr, &connect_timeout);
                if (select_result <= 0) {
                    ESP_LOGV(TAG, "Connection timeout to %s:%d", host_.c_str(), port_);
                    ::close(sock);
                    return -1;
                }
                
                // Check if connection actually succeeded
                int error = 0;
                socklen_t len = sizeof(error);
                ::getsockopt(sock, SOL_SOCKET, SO_ERROR, &error, &len);
                if (error != 0) {
                    ESP_LOGV(TAG, "Connection failed to %s:%d (error: %d)", host_.c_str(), port_, error);
                    ::close(sock);
                    return -1;
                }
            } else {
                ESP_LOGV(TAG, "Immediate connection failure to %s:%d", host_.c_str(), port_);
                ::close(sock);
                return -1;
            }
        }

        // Set back to blocking mode for data transfer but with short timeouts
        ::fcntl(sock, F_SETFL, flags);

        ESP_LOGVV(TAG, "Connected to %s:%d", host_.c_str(), port_);
        return sock;
    }

    bool send_data(int sock, const std::vector<uint8_t>& data) {
        int sent = ::send(sock, data.data(), data.size(), 0);
        if (sent != (int)data.size()) {
            ESP_LOGV(TAG, "Send failed: %d/%d bytes", sent, data.size());
            return false;
        }
        return true;
    }

    std::vector<uint8_t> receive_data(int sock) {
        std::vector<uint8_t> data;
        uint8_t buffer[256];
        
        int len = ::recv(sock, buffer, sizeof(buffer), 0);
        if (len > 0) {
            data.assign(buffer, buffer + len);
        }
        
        return data;
    }

    std::vector<uint8_t> build_read_request(uint16_t address, uint16_t count, ModbusFunction function) {
        return {
            static_cast<uint8_t>((transaction_id_ >> 8) & 0xFF),
            static_cast<uint8_t>(transaction_id_++ & 0xFF),
            0x00, 0x00,
            0x00, 0x06,
            unit_id_,
            static_cast<uint8_t>(function),
            static_cast<uint8_t>((address >> 8) & 0xFF),
            static_cast<uint8_t>(address & 0xFF),
            static_cast<uint8_t>((count >> 8) & 0xFF),
            static_cast<uint8_t>(count & 0xFF)
        };
    }

    std::vector<uint8_t> build_write_request(uint16_t address, int16_t value) {
        return {
            static_cast<uint8_t>((transaction_id_ >> 8) & 0xFF),
            static_cast<uint8_t>(transaction_id_++ & 0xFF),
            0x00, 0x00,
            0x00, 0x06,
            unit_id_,
            0x06,
            static_cast<uint8_t>((address >> 8) & 0xFF),
            static_cast<uint8_t>(address & 0xFF),
            static_cast<uint8_t>((value >> 8) & 0xFF),
            static_cast<uint8_t>(value & 0xFF)
        };
    }

    std::vector<uint8_t> build_write_multiple_request(uint16_t address, const std::vector<int16_t>& values) {
        uint16_t count = values.size();
        uint8_t byte_count = count * 2;
        
        std::vector<uint8_t> request = {
            static_cast<uint8_t>((transaction_id_ >> 8) & 0xFF),
            static_cast<uint8_t>(transaction_id_++ & 0xFF),
            0x00, 0x00,
            static_cast<uint8_t>(((7 + byte_count) >> 8) & 0xFF),
            static_cast<uint8_t>((7 + byte_count) & 0xFF),
            unit_id_,
            0x10,
            static_cast<uint8_t>((address >> 8) & 0xFF),
            static_cast<uint8_t>(address & 0xFF),
            static_cast<uint8_t>((count >> 8) & 0xFF),
            static_cast<uint8_t>(count & 0xFF),
            byte_count
        };
        
        for (int16_t value : values) {
            request.push_back(static_cast<uint8_t>((value >> 8) & 0xFF));
            request.push_back(static_cast<uint8_t>(value & 0xFF));
        }
        
        return request;
    }

    bool parse_read_response(const std::vector<uint8_t>& data, ModbusResponse& response, ModbusFunction function) {
        if (data.size() < 9) {
            response.error_message = "Response too short";
            return false;
        }

        if (data[7] != static_cast<uint8_t>(function)) {
            response.error_message = "Invalid function code";
            return false;
        }

        uint8_t byte_count = data[8];
        if (data.size() < 9 + byte_count) {
            response.error_message = "Incomplete response";
            return false;
        }

        response.data.clear();
        for (int i = 0; i < byte_count; i += 2) {
            uint16_t value = (data[9 + i] << 8) | data[9 + i + 1];
            response.data.push_back(value);
        }

        return true;
    }
};

// Sensor class
class ModbusTCPSensor : public PollingComponent, public sensor::Sensor {
public:
    ModbusTCPSensor(ModbusTCPManager *parent, uint16_t register_address, 
                    uint8_t function_code, float scale, float offset, uint32_t update_interval) 
        : parent_(parent), register_address_(register_address), 
          function_code_(function_code), scale_(scale), offset_(offset) {
        this->set_update_interval(update_interval);
    }

    void setup() override {
        ESP_LOGD(TAG, "Setting up Modbus sensor for register %d", register_address_);
    }

    void update() override {
        if (!parent_->is_connected()) {
            ESP_LOGV(TAG, "Triggering connection check for register %d", register_address_);
            const_cast<ModbusTCPManager*>(parent_)->check_connection();
            
            if (!parent_->is_connected()) {
                ESP_LOGV(TAG, "Modbus still not connected, skipping update");
                return;
            }
        }

        // Rate limiting to prevent all sensors updating simultaneously (configurable)
        uint32_t rate_limit = parent_->get_rate_limit_interval();
        if (rate_limit > 0) {
            static uint32_t last_any_update = 0;
            uint32_t now = millis();

            if (now - last_any_update < rate_limit) {
                ESP_LOGD(TAG, "Rate limiting sensor %d, skipping update (interval: %dms)", register_address_, rate_limit);
                return;
            }
            ESP_LOGD(TAG, "Rate limiting check passed for sensor %d (interval: %dms)", register_address_, rate_limit);
            last_any_update = now;
        }

        ModbusFunction func = (function_code_ == 4) ? 
            ModbusFunction::READ_INPUT_REGISTERS : 
            ModbusFunction::READ_HOLDING_REGISTERS;

        ESP_LOGD(TAG, "Reading register %d", register_address_);
        ModbusResponse response = parent_->read_register(register_address_, func);
        
        if (response.success && !response.data.empty()) {
            int16_t raw_value = static_cast<int16_t>(response.data[0]);
            float scaled_value = (raw_value * scale_) + offset_;
            
            ESP_LOGD(TAG, "Register %d: raw=%d, scaled=%.2f", register_address_, raw_value, scaled_value);
            this->publish_state(scaled_value);
        } else {
            ESP_LOGW(TAG, "Failed to read register %d: %s", register_address_, response.error_message.c_str());
            const_cast<ModbusTCPManager*>(parent_)->mark_connection_failed();
        }
        
        yield();
    }

private:
    ModbusTCPManager *parent_;
    uint16_t register_address_;
    uint8_t function_code_;
    float scale_;
    float offset_;
};

// Connection status sensor
class ModbusTCPConnectionSensor : public PollingComponent, public binary_sensor::BinarySensor {
public:
    ModbusTCPConnectionSensor(ModbusTCPManager *parent) : parent_(parent) {
        this->set_update_interval(1000);  // Check every 1 second for faster response
    }

    void setup() override {
        ESP_LOGD(TAG, "Setting up Modbus connection status sensor");
    }

    void update() override {
        bool connected = parent_->is_connected();
        this->publish_state(connected);
        ESP_LOGV(TAG, "Modbus connection status: %s", connected ? "Connected" : "Disconnected");
    }

private:
    ModbusTCPManager *parent_;
};

}  // namespace modbus_tcp
}  // namespace esphome

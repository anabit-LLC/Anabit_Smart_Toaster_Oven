#pragma once
#include <Arduino.h>

#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLEUtils.h>
#include <BLE2902.h>

class bridgeBLEUART {
public:
  using RxCallback = void (*)(const uint8_t* data, size_t len);

  bridgeBLEUART(
      const char* deviceName = "IoTPrecLogger",
      const char* serviceUUID = "6E400001-B5A3-F393-E0A9-E50E24DCCA9E",
      const char* rxUUID      = "6E400002-B5A3-F393-E0A9-E50E24DCCA9E",
      const char* txUUID      = "6E400003-B5A3-F393-E0A9-E50E24DCCA9E"
  );

  bool begin();
  void task();

  bool isConnected() const;

  void onReceive(RxCallback cb);

  // Send APIs: copy into a bounded loop-owned FIFO, return queue acceptance.
  // Call task() frequently; all transmissions use <=20-byte notifications.
  // chunk/chunkSize retained for source compatibility; no blocking burst.
  bool sendBytes(const uint8_t* data, size_t len, bool chunk = false, size_t chunkSize = 20);
  bool sendString(const String& s, bool chunk = false, size_t chunkSize = 20);

  // Binary send (raw bytes)
  bool sendFloat(float v, bool chunk = false, size_t chunkSize = 20);
  bool sendDouble(double v, bool chunk = false, size_t chunkSize = 20);

  // Text send (human-readable)
  bool sendFloatText(float v, uint8_t decimals = 3, bool chunk = false, size_t chunkSize = 20);
  bool sendDoubleText(double v, uint8_t decimals = 6, bool chunk = false, size_t chunkSize = 20);

  void setTxDescription(const char* desc); // default "TXD"
  void setRxDescription(const char* desc); // default "RXD"

private:
  class _ServerCallbacks : public BLEServerCallbacks {
  public:
    explicit _ServerCallbacks(bridgeBLEUART* parent) : _p(parent) {}
    void onConnect(BLEServer* pServer) override;
    void onDisconnect(BLEServer* pServer) override;
  private:
    bridgeBLEUART* _p;
  };

  class _RxCallbacks : public BLECharacteristicCallbacks {
  public:
    explicit _RxCallbacks(bridgeBLEUART* parent) : _p(parent) {}
    void onWrite(BLECharacteristic* pCharacteristic) override;
  private:
    bridgeBLEUART* _p;
  };

  class _TxCallbacks : public BLECharacteristicCallbacks {
  public:
    explicit _TxCallbacks(bridgeBLEUART* parent) : _p(parent) {}
    void onStatus(BLECharacteristic*, Status status, uint32_t) override;
  private:
    bridgeBLEUART* _p;
  };

  bool _notifyChunked(const uint8_t* data, size_t len, size_t chunkSize);

  const char* _deviceName;
  const char* _serviceUUID;
  const char* _rxUUID;
  const char* _txUUID;

  const char* _txDesc = "TXD";
  const char* _rxDesc = "RXD";

  BLEServer* _server = nullptr;
  BLEService* _service = nullptr;
  BLECharacteristic* _txChar = nullptr;
  BLECharacteristic* _rxChar = nullptr;

  volatile bool _deviceConnected = false;
  volatile bool _restartAdvertising = false;
  volatile uint32_t _connectionEpoch = 0;
  uint32_t _txEpoch = 0;
  // Loop-owned bounded FIFO: replies never block PID/ADC acquisition.
  static constexpr size_t TX_CAPACITY = 4096;
  static constexpr uint32_t TX_INTERVAL_MS = 15;
  static constexpr uint32_t TX_STALL_MS = 1500;
  uint8_t _txBuffer[TX_CAPACITY];
  size_t _txHead = 0, _txCount = 0;
  uint32_t _lastTxAt = 0, _lastProgressAt = 0;
  bool _notifyAccepted = false;
  BLE2902* _txCCCD = nullptr;

  RxCallback _rxCallback = nullptr;
};

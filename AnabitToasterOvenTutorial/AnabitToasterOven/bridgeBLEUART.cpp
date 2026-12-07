#include "bridgeBLEUART.h"
#include <string.h> // memcpy

bridgeBLEUART::bridgeBLEUART(const char* deviceName,
                             const char* serviceUUID,
                             const char* rxUUID,
                             const char* txUUID)
: _deviceName(deviceName),
  _serviceUUID(serviceUUID),
  _rxUUID(rxUUID),
  _txUUID(txUUID) {}

bool bridgeBLEUART::begin() {
  BLEDevice::init(_deviceName);

  _server = BLEDevice::createServer();
  if (!_server) return false;
  _server->setCallbacks(new _ServerCallbacks(this));

  _service = _server->createService(_serviceUUID);
  if (!_service) return false;

  // TX (Notify)
  _txChar = _service->createCharacteristic(
      _txUUID,
      BLECharacteristic::PROPERTY_NOTIFY
  );
  if (!_txChar) return false;

  _txCCCD = new BLE2902();
  _txChar->addDescriptor(_txCCCD);
  _txChar->setCallbacks(new _TxCallbacks(this));

  // 0x2901 User Description for TX
  {
    BLEDescriptor* userTX = new BLEDescriptor(BLEUUID((uint16_t)0x2901));
    userTX->setValue(_txDesc);
    _txChar->addDescriptor(userTX);
  }

  // RX (Write)
  _rxChar = _service->createCharacteristic(
      _rxUUID,
      BLECharacteristic::PROPERTY_WRITE
  );
  if (!_rxChar) return false;

  _rxChar->setCallbacks(new _RxCallbacks(this));

  // 0x2901 User Description for RX
  {
    BLEDescriptor* userRX = new BLEDescriptor(BLEUUID((uint16_t)0x2901));
    userRX->setValue(_rxDesc);
    _rxChar->addDescriptor(userRX);
  }

  _service->start();
  _server->getAdvertising()->start();

  _deviceConnected = false;
  _restartAdvertising = false;
  return true;
}

void bridgeBLEUART::task() {
  const uint32_t epoch = _connectionEpoch;
  if (_txEpoch != epoch) {
    _txHead = _txCount = 0; _txEpoch = epoch;
  }
  if (_restartAdvertising && !_deviceConnected) {
    _restartAdvertising = false;
    _server->startAdvertising();
  }
  if (!_deviceConnected || !_txCount) return;
  const uint32_t now = millis();
  if ((uint32_t)(now - _lastProgressAt) >= TX_STALL_MS) {
    _txHead = _txCount = 0; // bounded failure; app may request a fresh reply
    return;
  }
  if ((uint32_t)(now - _lastTxAt) < TX_INTERVAL_MS) return;
  if (!_txCCCD || !_txCCCD->getNotifications()) return;
  uint8_t packet[20];
  const size_t n = _txCount < sizeof(packet) ? _txCount : sizeof(packet);
  for (size_t i = 0; i < n; ++i) packet[i] = _txBuffer[(_txHead + i) % TX_CAPACITY];
  _notifyAccepted = false; _lastTxAt = now;
  if (!_deviceConnected || epoch != _connectionEpoch) return;
  _txChar->setValue(packet, n);
  _txChar->notify(); // onStatus reports local-stack acceptance synchronously
  if (epoch != _connectionEpoch) { _txHead = _txCount = 0; return; }
  if (_notifyAccepted) {
    _txHead = (_txHead + n) % TX_CAPACITY; _txCount -= n;
    _lastProgressAt = now;
  } // rejected/congested sends retain the same bytes for the next task tick
}

bool bridgeBLEUART::isConnected() const {
  return _deviceConnected;
}

void bridgeBLEUART::onReceive(RxCallback cb) {
  _rxCallback = cb;
}

void bridgeBLEUART::setTxDescription(const char* desc) {
  _txDesc = desc ? desc : "TXD";
}

void bridgeBLEUART::setRxDescription(const char* desc) {
  _rxDesc = desc ? desc : "RXD";
}

bool bridgeBLEUART::sendBytes(const uint8_t* data, size_t len, bool chunk, size_t chunkSize) {
  (void)chunk; (void)chunkSize; // transport always uses <=20-byte packets
  const uint32_t epoch = _connectionEpoch;
  if (!_txChar || !_deviceConnected || !data || !len) return false;
  if (_txEpoch != epoch) { _txHead = _txCount = 0; _txEpoch = epoch; }
  if (len > TX_CAPACITY - _txCount) return false; // never enqueue partial reply
  if (!_txCount) _lastProgressAt = millis();
  for (size_t i = 0; i < len; ++i) _txBuffer[(_txHead + _txCount + i) % TX_CAPACITY] = data[i];
  _txCount += len;
  return true; // queued, not a claim of phone receipt
}

bool bridgeBLEUART::sendString(const String& s, bool chunk, size_t chunkSize) {
  return sendBytes((const uint8_t*)s.c_str(), s.length(), chunk, chunkSize);
}

bool bridgeBLEUART::sendFloat(float v, bool chunk, size_t chunkSize) {
  uint8_t b[sizeof(float)];
  memcpy(b, &v, sizeof(float));
  return sendBytes(b, sizeof(float), chunk, chunkSize);
}

bool bridgeBLEUART::sendDouble(double v, bool chunk, size_t chunkSize) {
  uint8_t b[sizeof(double)];
  memcpy(b, &v, sizeof(double));
  return sendBytes(b, sizeof(double), chunk, chunkSize);
}

bool bridgeBLEUART::sendFloatText(float v, uint8_t decimals, bool chunk, size_t chunkSize) {
  char buf[32];
  dtostrf(v, 0, decimals, buf);
  return sendString(String(buf), chunk, chunkSize);
}

bool bridgeBLEUART::sendDoubleText(double v, uint8_t decimals, bool chunk, size_t chunkSize) {
  char buf[48];
  dtostrf(v, 0, decimals, buf);
  return sendString(String(buf), chunk, chunkSize);
}

bool bridgeBLEUART::_notifyChunked(const uint8_t* data, size_t len, size_t chunkSize) {
  return sendBytes(data, len, true, chunkSize);
}

void bridgeBLEUART::_TxCallbacks::onStatus(BLECharacteristic*, Status status, uint32_t) {
  _p->_notifyAccepted = status == BLECharacteristicCallbacks::SUCCESS_NOTIFY;
}

// ---- Internal callbacks ----

void bridgeBLEUART::_ServerCallbacks::onConnect(BLEServer* pServer) {
  (void)pServer;
  ++_p->_connectionEpoch;
  _p->_deviceConnected = true;
}

void bridgeBLEUART::_ServerCallbacks::onDisconnect(BLEServer* pServer) {
  (void)pServer;
  _p->_deviceConnected = false;
  ++_p->_connectionEpoch;
  _p->_restartAdvertising = true;
  // Oven integration: signal a disconnect without touching controller state.
  if (_p->_rxCallback) _p->_rxCallback(nullptr, 0);
}

void bridgeBLEUART::_RxCallbacks::onWrite(BLECharacteristic* pCharacteristic) {
  // ESP32 BLE 3.3.3: getValue() is a String in your build
  String rx = pCharacteristic->getValue();
  if (rx.length() == 0) return;

  if (_p->_rxCallback) {
    _p->_rxCallback((const uint8_t*)rx.c_str(), (size_t)rx.length());
  }
}

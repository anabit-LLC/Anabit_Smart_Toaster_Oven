# Anabit_Smart_Toaster_Oven
# Anabit Wireless Toaster Oven Controller

Arduino firmware and an Android phone web app for adding thermocouple feedback, timed cooking, and wireless control to a toaster oven using the **Anabit AIoT Precision Logger with ESP32-S3** https://anabit.co/products/aiot-precision-logger

The logger controls the oven locally. The phone sets the cooking mode, temperature, timer, and heating profile, then displays live status over Bluetooth Low Energy (BLE). Temperature accuracy and overshoot depend on the probes, installation, calibration, load, and controller tuning; no universal accuracy specification is claimed.

## Features

- **Toast, Bake, and Broil** with separate top and bottom SSR outputs.
- K-type thermocouple measurement with cold-junction compensation.
- Celsius or Fahrenheit; Celsius is the startup default.
- Timers that include preheat or begin when the selected probe reaches target.
- **Precision** and **Fast preheat** heating profiles.
- Live temperature, target, peak, remaining time, heater duty, and fault information.
- RGB status indication on the logger.
- Optional external **2.048 V ADC reference**; internal **2.5 V** is the default.
- A running oven continues local control and timing if the phone disconnects.
- Control through either the included phone app or a compatible BLE UART terminal.

## Repository contents

```text
AnabitToasterOvenTutorial/
├── README.md
├── AnabitToasterOven/
│   ├── AnabitToasterOven.ino
│   ├── OvenConfig.h
│   ├── KTypeTC.cpp
│   ├── KTypeTC.h
│   ├── bridgeBLEUART.cpp
│   ├── bridgeBLEUART.h
│   └── README.txt
└── OvenRemote-SelfHosted/
    ├── index.html
    ├── app.mjs
    ├── protocol.mjs
    ├── style.css
    ├── manifest.webmanifest
    ├── sw.js
    ├── .nojekyll
    ├── README_SELF_HOSTING.txt
    └── assets/
```
## Firmware installation

1. Install Arduino IDE and the Espressif **Arduino-ESP32 3.x** board package.
2. Install the **[Molorius ADS126X library](https://github.com/Molorius/ADS126X)** and **FastLED**. BLE support comes from the ESP32 core. Use the specified ADC library, since other ADS1262 libraries have different APIs.
3. Open `AnabitToasterOven/AnabitToasterOven.ino`. Keep all accompanying `.h` and `.cpp` files in that same sketch folder.
4. Select **ESP32S3 Dev Module** and the appropriate upload port/options for your logger.
5. Review `OvenConfig.h`, the wiring, and the software limits before connecting heater power.
6. Compile and upload with the oven heating power switched off.
7. Check room-temperature readings, probe selection, SSR routing, and shutdown behavior before supervised heating tests.

Development included host checks for controller logic, reference scaling, BLE transport, and app protocol/reconnect behavior. These checks are not full hardware qualification. Native ESP32 compilation in the development environment was blocked by a Windows toolchain DLL launch error, so compile with your installed toolchain and verify the completed build on your hardware. No guaranteed temperature accuracy, overshoot, or unattended-operation rating is asserted.

- [Chrome Web Bluetooth documentation](https://developer.chrome.com/docs/capabilities/bluetooth)


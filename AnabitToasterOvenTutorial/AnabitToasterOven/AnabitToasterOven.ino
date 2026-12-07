/*
 Anabit AIoT Precision Logger toaster oven controller, ESP32-S3.
 ADC acquisition adapted from AnabitSequentialWiFi; KTypeTC files reused.
 BLE bridge reused from AIoTSenseNode_Batt_Monitoring_Example.
 Anabit source examples: Your Anabit LLC, Apache-2.0.
 See README.txt before connecting a heater. Configure both heater GPIOs first.
*/
#include <Arduino.h>
#include <SPI.h>
#include <ADS126X.h> //on github: https://github.com/Molorius/ADS126X
#include <FastLED.h>
#include <driver/gpio.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <math.h>
#include <errno.h>
#include <esp_task_wdt.h>
#include "OvenConfig.h"
#include "KTypeTC.h"
#include "bridgeBLEUART.h"

ADS126X adc;
bridgeBLEUART ble("AnabitOven");
CRGB statusPixel[1];
uint32_t ledColor = 0xFFFFFFFF;
bool ledReady = false, ledCleared = false, commandError = false;
bool fahrenheit = false, includePreheat = true;
uint8_t ovenMode = 0; // 0 Toast, 1 Bake, 2 Broil; SET M TOAST|BAKE|BROIL
bool fastPreheat = false; // SET H P (Precision, default) or SET H F (Fast)
bool preheatComplete = false, timerStarted = false;
bool precisionPIDActive = false;
bool precisionIntegralSeeded = false;
uint32_t runStartedAt = 0;
QueueHandle_t rxQueue;
struct Command { char text[64]; };
// BLE callback assembles lines; all controller state belongs to loop().
static char rxLine[64];
static size_t rxLength = 0;
static bool rxDiscard = false;
static volatile bool rxOverflow = false;
static volatile bool disconnected = false;
bool watchdogReady = false;
bool gpioReady = false, bleReady = false, running = false, heaterOn = false;
bool temperatureSet = false, timerSet = false, haveTemperature = false;
double temperatureC = NAN, setpointC = NAN, duty = 0, integral = 0;
double previousC = 0, slope = 0, tcVolts = NAN;
double projectedC = NAN, peakTemperatureC = NAN;
uint32_t timerSeconds = 0, startedAt = 0, lastSampleAt = 0;
uint32_t pidAt = 0, windowAt = 0, riseAt = 0;
double riseStartC = 0;
bool riseTracking = false;
const char* fault = nullptr;
const char* stopReason = "BOOT";

// Acquisition phases: settle, discard, accept; alternate TC and ADC die.
bool acquiringCold = false;
bool adcFaultBottom = false, adcSampleBottom = false;
uint8_t adcPhase = 0;
uint32_t adcPhaseAt = 0;
uint32_t lastADCPollAt = 0;
int32_t adcRaw = 0, adcFaultRaw = 0;
uint8_t adcStatusByte = 0, adcFaultStatus = 0;
bool adcChecksumError = false, adcFaultChecksumError = false, adcFaultCold = false, adcSampleCold = false;
const char* adcIssue = "STARTING";
const char* sensorFaultDetail = "NONE";
double coldJunctionC = NAN;
constexpr uint32_t ADC_WAIT_MS = 103; // SINC2, 20 SPS, conservative 2/rate + 3ms
uint8_t adcPos() { return acquiringCold ? ADS126X_TEMP : ovenMode == 1 ? ADS126X_AIN8 : ADS126X_AIN6; }
uint8_t adcNeg() { return acquiringCold ? ADS126X_TEMP : ovenMode == 1 ? ADS126X_AIN9 : ADS126X_AIN7; }

const char* modeName() { return ovenMode == 1 ? "BAKE" : ovenMode == 2 ? "BROIL" : "TOAST"; }
const char* sensorName() { return ovenMode == 1 ? "BOTTOM" : "TOP"; }
const char* thermocoupleStage() { return ovenMode == 1 ? "TC_AIN8_AIN9" : "TC_AIN6_AIN7"; }

double adcReferenceVoltage() {
  return USE_EXTERNAL_ADC_REFERENCE ? EXTERNAL_ADC_REFERENCE_V : INTERNAL_ADC_REFERENCE_V;
}
uint8_t adcReferenceMux() { return USE_EXTERNAL_ADC_REFERENCE ? 0x09 : 0x00; }
void configureADCReference() {
  // Required for the internal temperature sensor even with external ADC reference.
  adc.enableInternalReference();
  adc.setReference(USE_EXTERNAL_ADC_REFERENCE ? ADS126X_REF_NEG_AIN1 : ADS126X_REF_NEG_INT,
                   USE_EXTERNAL_ADC_REFERENCE ? ADS126X_REF_POS_AIN0 : ADS126X_REF_POS_INT);
}

double bounded(double v, double lo, double hi) { return fmin(hi, fmax(lo, v)); }
double displayTemperature(double c) { return fahrenheit ? c * 9.0 / 5.0 + 32.0 : c; }
double inputTemperature(double value) { return fahrenheit ? (value - 32.0) * 5.0 / 9.0 : value; }
const char* temperatureUnit() { return fahrenheit ? "F" : "C"; }
void updateStatusLED() {
  if (!ledReady) return;
  uint32_t color = (fault || commandError) ? 0xFF0000 :
    running ? (preheatComplete ? 0x00FF00 : 0xFFFF00) :
    ledCleared ? 0x000000 : 0xFFFFFF;
  if (color == ledColor) return;
  ledColor = color;
  statusPixel[0] = color;
  FastLED.show();
}
void heater(bool on) {
  heaterOn = on && gpioReady;
  if (gpioReady) {
    digitalWrite(HEATER_TOP_GPIO, heaterOn && ovenMode != 1 ? HIGH : LOW);
    digitalWrite(HEATER_BOTTOM_GPIO, heaterOn && ovenMode != 2 ? HIGH : LOW);
  }
}
void stopOven(const char* reason) {
  heater(false);
  running = false;
  timerStarted = false;
  preheatComplete = false;
  ledCleared = false;
  duty = integral = slope = 0;
  projectedC = NAN;
  riseTracking = false;
  timerSet = false; // a new timer is required for every run
  stopReason = reason;
  updateStatusLED();
}
void trip(const char* reason) {
  stopOven(reason);
  if (!fault) fault = reason; // latched; never restart automatically
  updateStatusLED();
}
bool freshTemperature() {
  return haveTemperature && (uint32_t)(millis() - lastSampleAt) < SENSOR_STALE_MS;
}
void updatePreheat() {
  // Reaching the target is latched for this run. Later temperature dips
  // neither pause nor restart the cooking timer.
  if (running && !preheatComplete && freshTemperature() && temperatureC >= setpointC) {
    preheatComplete = true;
    if (!timerStarted) { timerStarted = true; startedAt = millis(); }
    updateStatusLED();
  }
}
uint32_t remainingSeconds() {
  if (!running) return 0;
  if (!timerStarted) return timerSeconds;
  uint32_t elapsed = (uint32_t)(millis() - startedAt);
  uint32_t duration = timerSeconds * 1000UL;
  return elapsed >= duration ? 0 : (duration - elapsed + 999) / 1000;
}
void enforceSafety() {
  if (!running) { heater(false); return; }
  if (timerStarted && !remainingSeconds()) { stopOven("TIMER_DONE"); return; }
  if (!freshTemperature()) { trip("SENSOR_STALE"); return; }
  if (temperatureC >= ABSOLUTE_LIMIT_C || temperatureC > setpointC + OVERSHOOT_LIMIT_C) {
    trip("OVER_TEMPERATURE"); return;
  }
  if (!timerStarted && (uint32_t)(millis() - runStartedAt) >= MAX_PREHEAT_MS) {
    trip("PREHEAT_TIMEOUT"); return;
  }
  uint32_t phase = (uint32_t)(millis() - windowAt);
  if (phase >= SSR_WINDOW_MS) {
    windowAt += (phase / SSR_WINDOW_MS) * SSR_WINDOW_MS;
    phase = (uint32_t)(millis() - windowAt);
  }
  heater(phase < (uint32_t)(SSR_WINDOW_MS * duty / 100.0));
}
void updatePID() {
  if (!running) return;
  uint32_t now = millis();
  double dt = (uint32_t)(now - pidAt) / 1000.0;
  if (dt <= 0 || dt > SENSOR_STALE_MS / 1000.0) { trip("CONTROL_TIMING"); return; }
  double error = setpointC - temperatureC;
  double measuredSlope = (temperatureC - previousC) / dt;
  slope += dt / (SLOPE_FILTER_S + dt) * (measuredSlope - slope);
  // Ignore tiny/noisy rise rates so prediction does not hold the oven just
  // below target indefinitely and prevent an EX timer from starting.
  if (!fastPreheat && error <= PRECISION_PID_BAND_C) precisionPIDActive = true;
  bool fastWarmup = !preheatComplete && error > 0 && (fastPreheat || !precisionPIDActive);
  double lookahead = !preheatComplete && !fastPreheat ? PRECISION_PREHEAT_LOOKAHEAD_S : COAST_LOOKAHEAD_S;
  double maximumCoast = !preheatComplete && !fastPreheat ? PRECISION_MAX_COAST_PREDICTION_C : MAX_COAST_PREDICTION_C;
  if (!fastPreheat && precisionPIDActive && !precisionIntegralSeeded) {
    // Seed once, including starts inside the band. Never reseed on a dip.
    // Already-hot starts must not add stored heating demand.
    if (!preheatComplete && error > 0) integral = bounded(PRECISION_INITIAL_HOLD_PERCENT, 0, MAX_DUTY_PERCENT);
    precisionIntegralSeeded = true;
  }
  double coastRise = fastWarmup ? 0 : bounded((slope - COAST_RATE_DEADBAND_CPS) * lookahead, 0, maximumCoast);
  projectedC = temperatureC + coastRise;
  double projectedError = setpointC + COAST_ALLOWANCE_C - projectedC;
  // Do not accumulate a large holding-power term during the bulk of preheat.
  // Above target, always let negative error unwind existing integral.
  if (fastWarmup) {
    // Full configured power until the profile reaches its PID handoff.
    // Do not store integral while deliberately running an open-loop warmup.
    integral = 0;
  } else if (error <= 0) {
    integral = bounded(integral + KI * error * dt, 0, MAX_DUTY_PERCENT);
  } else if ((error <= INTEGRAL_ACTIVE_BAND_C || slope <= INTEGRAL_STALL_RATE_CPS) && projectedError > 0) {
    // When preheat stalls just below target, build a little holding power
    // instead of asymptotically waiting below the exact EX timer threshold.
    double integralError = !preheatComplete && slope <= INTEGRAL_STALL_RATE_CPS ? fmax(error, MIN_PREHEAT_INTEGRAL_ERROR_C) : error;
    double proposedI = bounded(integral + KI * integralError * dt, 0, MAX_DUTY_PERCENT);
    double proposed = KP * projectedError + proposedI - KD * slope;
    if (proposed >= 0 && proposed <= MAX_DUTY_PERCENT) integral = proposedI;
  }
  duty = fastWarmup ? MAX_DUTY_PERCENT : bounded(KP * projectedError + integral - KD * slope, 0, MAX_DUTY_PERCENT);
  // Cut input power before the measured target if the projected coast reaches
  // it. Unlike the old target+1C cutoff, measured target itself also means OFF.
  if (temperatureC >= setpointC || projectedC >= setpointC + COAST_ALLOWANCE_C) duty = 0;
  previousC = temperatureC;
  pidAt = now;
  if (duty >= 50 && error >= 10) {
    if (!riseTracking) { riseTracking = true; riseAt = now; riseStartC = temperatureC; }
    if ((uint32_t)(now - riseAt) >= HEAT_RESPONSE_MS) {
      if (temperatureC - riseStartC < MIN_HEAT_RISE_C) trip("NO_HEAT_RESPONSE");
      riseAt = now; riseStartC = temperatureC;
    }
  } else riseTracking = false;
}

void configureConversion() {
  adc.stopADC1();
  adc.setGain(acquiringCold ? ADS126X_GAIN_1 : ADS126X_GAIN_32);
  adc.readADC1(adcPos(), adcNeg()); // sets MUX while stopped; discard contents
  adcPhase = 0;
  adcPhaseAt = millis();
}
void readADCFrame() {
  adcRaw = adc.readADC1(adcPos(), adcNeg());
  adcSampleCold = acquiringCold;
  adcSampleBottom = ovenMode == 1;
  adcStatusByte = adc.lastStatus();
  adcChecksumError = adc.lastChecksum();
}
// Return 1 for a valid sample, 0 to keep waiting, -1 for a failed sample.
// A cleared ADC1 new-data flag is normal during software polling.
int readVoltage(double& volts) {
  readADCFrame();
  // Molorius lastChecksum() returns NONZERO for an error.
  if (adcChecksumError) { adcIssue = "ADC_CHECKSUM"; return -1; }
  if (!adc.lastADC1Status()) { adcIssue = "WAITING_FOR_DATA"; return 0; }
  if (adc.lastReset()) { adcIssue = "ADC_RESET"; return -1; }
  if (adc.lastADC1LowReferenceAlarm()) { adcIssue = "ADC_REFERENCE"; return -1; }
  // PGA alarm bits remain available in ADC diagnostics, but do not reject
  // measurements or inhibit heating. Other validity checks remain enabled.
  if (adcRaw >= 2147000000L || adcRaw <= -2147000000L) { adcIssue = "ADC_RAIL"; return -1; }
  volts = ((double)adcRaw / 2147483647.0) * adcReferenceVoltage() / (acquiringCold ? 1.0 : 32.0);
  if (!isfinite(volts)) { adcIssue = "ADC_NONFINITE"; return -1; }
  adcIssue = "OK";
  return 1;
}
void measurementFailed() {
  // Preserve the first failing sample until CLR, even if later reads recover.
  if (strcmp(sensorFaultDetail, "NONE") == 0) {
    sensorFaultDetail = adcIssue;
    adcFaultRaw = adcRaw;
    adcFaultStatus = adcStatusByte;
    adcFaultChecksumError = adcChecksumError;
    adcFaultCold = acquiringCold;
    adcFaultBottom = ovenMode == 1;
    Serial.print("ADC fault detail: "); Serial.println(sensorFaultDetail);
  }
  haveTemperature = false;
  temperatureC = NAN;
  trip("ADC_OR_SENSOR");
  acquiringCold = false;
  configureConversion();
}
void acquireTemperature() {
  uint32_t now = millis();
  if (adcPhase == 0) {
    if ((uint32_t)(now - adcPhaseAt) < 10) return;
    adc.startADC1(); adcPhase = 1; adcPhaseAt = now; return;
  }
  if ((uint32_t)(now - adcPhaseAt) < ADC_WAIT_MS) return;
  if ((uint32_t)(now - lastADCPollAt) < 5) return;
  lastADCPollAt = now;
  if (adcPhase == 1) {
    // This sample is deliberately discarded. Its status/alarms can describe
    // startup or the prior MUX/gain setting and must not latch a sensor fault.
    // The following accepted sample still MUST pass every validity check.
    readADCFrame();
    // Confirm a completed conversion was actually discarded. Reading an
    // old output register before new data arrives does not count.
    if (adcChecksumError || !adc.lastADC1Status()) {
      adcIssue = adcChecksumError ? "ADC_CHECKSUM" : "WAITING_FOR_DISCARD";
      if ((uint32_t)(now - adcPhaseAt) >= ADC_READY_TIMEOUT_MS) {
        if (!adcChecksumError) adcIssue = "ADC_READY_TIMEOUT";
        measurementFailed();
      }
      return;
    }
    adcIssue = "DISCARDED_FIRST";
    adcPhase = 2; adcPhaseAt = now; lastADCPollAt = now;
    return;
  }
  double volts;
  int result = readVoltage(volts);
  if (result == 0) {
    if ((uint32_t)(now - adcPhaseAt) >= ADC_READY_TIMEOUT_MS) {
      adcIssue = "ADC_READY_TIMEOUT"; measurementFailed();
    }
    return;
  }
  if (result < 0) { measurementFailed(); return; }
  adc.stopADC1();
  if (!acquiringCold) tcVolts = volts;
  else {
    coldJunctionC = ((volts * 1000000.0 - 122400.0) / 420.0) + 25.0 + COLD_JUNCTION_OFFSET_C;
    if (!isfinite(coldJunctionC) || coldJunctionC < -20 || coldJunctionC > 85) {
      adcIssue = "COLD_JUNCTION_RANGE"; measurementFailed(); return;
    }
    double hotC = KTypeTC::temperature(tcVolts * 1000.0, coldJunctionC) + TEMPERATURE_OFFSET_C;
    if (!isfinite(hotC) || hotC < -20 || hotC > 350) {
      adcIssue = "THERMOCOUPLE_RANGE"; measurementFailed(); return;
    }
    temperatureC = hotC; lastSampleAt = millis(); haveTemperature = true;
    if (running && (!isfinite(peakTemperatureC) || hotC > peakTemperatureC)) peakTemperatureC = hotC;
    if (hotC >= ABSOLUTE_LIMIT_C) trip("OVER_TEMPERATURE");
    updatePreheat();
    enforceSafety();
    updatePID();
  }
  acquiringCold = !acquiringCold;
  configureConversion();
}

void reply(const String& text) {
  // Stop/expiry/sensor checks precede potentially delayed BLE notifications.
  enforceSafety();
  if (text.startsWith("ERR")) { commandError = true; ledCleared = false; }
  updateStatusLED();
  Serial.println(text);
  // Leading newline lets the phone recover from an interrupted old reply.
  if (ble.isConnected() && !ble.sendString(String("\n") + text + "\n", true, 20))
    Serial.println("BLE reply queue full; request status again");
}
void status() {
  enforceSafety();
  String s = "STATUS temp_";
  s += temperatureUnit(); s += '=';
  s += freshTemperature() ? String(displayTemperature(temperatureC), 2) : "INVALID";
  s += " set_"; s += temperatureUnit(); s += '=';
  s += temperatureSet ? String(displayTemperature(setpointC), 2) : "UNSET";
  s += " peak_"; s += temperatureUnit(); s += '=';
  s += isfinite(peakTemperatureC) ? String(displayTemperature(peakTemperatureC), 2) : "UNSET";
  s += " projected_"; s += temperatureUnit(); s += '=';
  s += running && isfinite(projectedC) ? String(displayTemperature(projectedC), 2) : "UNSET";
  s += " rise_Cps=" + String(slope, 3);
  s += " timer_s=" + String(timerSeconds);
  s += " timer_armed=" + String(timerSet ? 1 : 0);
  s += " remaining_s=" + String(remainingSeconds());
  s += " ph="; s += includePreheat ? "IN" : "EX";
  s += " mode="; s += modeName();
  s += " sensor="; s += sensorName();
  s += " top_heater=" + String(heaterOn && ovenMode != 1 ? 1 : 0);
  s += " bottom_heater=" + String(heaterOn && ovenMode != 2 ? 1 : 0);
  s += " heat="; s += fastPreheat ? "F" : "P";
  s += " preheating=" + String(running && !preheatComplete ? 1 : 0);
  s += " timer_running=" + String(running && timerStarted ? 1 : 0);
  s += " on=" + String(running ? 1 : 0);
  s += " heater=" + String(heaterOn ? 1 : 0);
  s += " duty_pct=" + String(duty, 1);
  s += " fault="; s += fault ? fault : "NONE";
  s += " sensor_detail="; s += sensorFaultDetail;
  s += " adc_ref="; s += USE_EXTERNAL_ADC_REFERENCE ? "EXTERNAL" : "INTERNAL";
  s += " adc_ref_V=" + String(adcReferenceVoltage(), 3);
  s += " disconnect_policy=CONTINUE";
  s += " pga_checks=0";
  s += " cmd_error=" + String(commandError ? 1 : 0);
  s += " reason="; s += stopReason;
  reply(s);
}
void adcDiagnostics() {
  String s = "ADC issue=";
  s += adcIssue;
  s += " last_fault="; s += sensorFaultDetail;
  s += " fault_stage="; s += strcmp(sensorFaultDetail, "NONE") == 0 ? "NONE" : adcFaultCold ? "COLD_JUNCTION" : adcFaultBottom ? "TC_AIN8_AIN9" : "TC_AIN6_AIN7";
  s += " fault_raw=" + String(adcFaultRaw);
  s += " fault_status=0x" + String(adcFaultStatus, HEX);
  s += " fault_checksum_error=" + String(adcFaultChecksumError ? 1 : 0);
  s += " latest_raw=" + String(adcRaw);
  s += " latest_stage="; s += adcSampleCold ? "COLD_JUNCTION" : adcSampleBottom ? "TC_AIN8_AIN9" : "TC_AIN6_AIN7";
  s += " latest_status=0x" + String(adcStatusByte, HEX);
  s += " pga_checks=0";
  s += " pga_mask=0x" + String(adcStatusByte & 0x0E, HEX);
  s += " adc_ref="; s += USE_EXTERNAL_ADC_REFERENCE ? "EXTERNAL" : "INTERNAL";
  s += " adc_ref_V=" + String(adcReferenceVoltage(), 3);
  s += " tc_mV=" + String(tcVolts * 1000.0, 5);
  s += " cold_C=" + String(coldJunctionC, 2);
  reply(s);
  // Read the hardware registers, not just the library's cached settings.
  // Keep this extra diagnostic traffic out of an active heating run.
  if (!running) {
    uint8_t expectedMux = (adcPos() << 4) | adcNeg();
    uint8_t expectedMode2 = ((acquiringCold ? ADS126X_GAIN_1 : ADS126X_GAIN_32) << 4) | ADS126X_RATE_20;
    String r = "ADC_REG stage=";
    r += acquiringCold ? "COLD_JUNCTION" : thermocoupleStage();
    r += " id=0x" + String(adc.readRegister(ADS126X_ID), HEX);
    r += " power=0x" + String(adc.readRegister(ADS126X_POWER), HEX);
    r += " interface=0x" + String(adc.readRegister(ADS126X_INTERFACE), HEX);
    r += " mode0=0x" + String(adc.readRegister(ADS126X_MODE0), HEX);
    r += " mode1=0x" + String(adc.readRegister(ADS126X_MODE1), HEX);
    r += " mode2=0x" + String(adc.readRegister(ADS126X_MODE2), HEX);
    r += " expected_mode2=0x" + String(expectedMode2, HEX);
    r += " mux=0x" + String(adc.readRegister(ADS126X_INPMUX), HEX);
    r += " expected_mux=0x" + String(expectedMux, HEX);
    r += " refmux=0x" + String(adc.readRegister(ADS126X_REFMUX), HEX);
    r += " expected_refmux=0x" + String(adcReferenceMux(), HEX);
    r += " idacmag=0x" + String(adc.readRegister(ADS126X_IDACMAG), HEX);
    r += " gpiocon=0x" + String(adc.readRegister(ADS126X_GPIOCON), HEX);
    reply(r);
  }
}
bool number(const String& input, double& value) {
  if (!input.length()) return false;
  char* end;
  errno = 0;
  value = strtod(input.c_str(), &end);
  return !errno && end != input.c_str() && *end == '\0' && isfinite(value);
}
void command(String line) {
  line.trim(); line.toUpperCase();
  if (line == "OFF") { stopOven("USER_OFF"); reply("OK OFF"); return; }
  if (line == "STATUS" || line == "?") { status(); return; }
  if (line == "ADC") { adcDiagnostics(); return; }
  if (line == "HELP") { reply("TMP <temperature> | TMR <seconds> | ON | OFF | STATUS | ADC | CLR | SET (settings)"); return; }
  if (line == "SET") {
    String menu = "SET U C|F (unit=";
    menu += temperatureUnit(); menu += ") | SET PH IN|EX (preheat=";
    menu += includePreheat ? "IN" : "EX";
    menu += ") | SET H P|F (heat=";
    menu += fastPreheat ? "F" : "P";
    menu += ") | SET M TOAST|BAKE|BROIL (mode=";
    menu += modeName(); menu += "); changes require OFF";
    reply(menu); return;
  }
  if (line.startsWith("SET ")) {
    if (running) { reply("ERR OFF before changing settings"); return; }
    if (line == "SET M TOAST" || line == "SET M BAKE" || line == "SET M BROIL") {
      uint8_t nextMode = line == "SET M BAKE" ? 1 : line == "SET M BROIL" ? 2 : 0;
      if (nextMode != ovenMode) {
        heater(false); ovenMode = nextMode;
        // Never start from a reading acquired on the previous probe.
        haveTemperature = false; temperatureC = tcVolts = coldJunctionC = NAN;
        peakTemperatureC = projectedC = NAN; integral = slope = duty = 0;
        timerSet = false; acquiringCold = false; configureConversion();
      }
      reply(String("OK SET M ") + modeName()); return;
    }
    if (line == "SET U C" || line == "SET U F") {
      fahrenheit = line == "SET U F";
      reply(String("OK SET U ") + temperatureUnit()); return;
    }
    if (line == "SET PH IN" || line == "SET PH EX") {
      includePreheat = line == "SET PH IN";
      reply(String("OK SET PH ") + (includePreheat ? "IN" : "EX")); return;
    }
    if (line == "SET H P" || line == "SET H F") {
      fastPreheat = line == "SET H F";
      reply(String("OK SET H ") + (fastPreheat ? "F" : "P")); return;
    }
    reply("ERR use SET U C|F, SET PH IN|EX, SET H P|F, SET M TOAST|BAKE|BROIL"); return;
  }
  if (line == "CLR") {
    if (running || !freshTemperature() || temperatureC >= MAX_SETPOINT_C || !gpioReady) {
      reply("ERR CLR requires OFF, valid cool sensor, configured GPIO"); return;
    }
    fault = nullptr; sensorFaultDetail = "NONE"; commandError = false; ledCleared = true;
    stopReason = "CLEARED"; reply("OK CLR"); return;
  }
  if (line == "ON") {
    if (running) { reply("OK already ON; timer unchanged"); return; }
    if (!gpioReady) { reply("ERR heater GPIO not configured"); return; }
    if (fault) { reply(String("ERR latched fault=") + fault + "; STATUS / CLR"); return; }
    if (!temperatureSet) { reply("ERR set TMP first"); return; }
    if (!timerSet) { reply("ERR set TMR first"); return; }
    if (!freshTemperature()) { reply("ERR temperature missing or stale"); return; }
    if (temperatureC > setpointC + OVERSHOOT_LIMIT_C || temperatureC >= ABSOLUTE_LIMIT_C) {
      reply("ERR temperature above startup limit"); return;
    }
    startedAt = windowAt = pidAt = millis();
    runStartedAt = startedAt;
    preheatComplete = temperatureC >= setpointC;
    precisionPIDActive = setpointC - temperatureC <= PRECISION_PID_BAND_C;
    precisionIntegralSeeded = false;
    timerStarted = includePreheat || preheatComplete;
    previousC = temperatureC; integral = slope = duty = 0;
    projectedC = temperatureC; peakTemperatureC = temperatureC;
    riseTracking = false; running = true; stopReason = "RUNNING";
    commandError = false; ledCleared = false; updateStatusLED();
    reply(timerStarted ? "OK ON; timer started" : "OK ON; timer waiting for set temperature"); return;
  }
  if (line.startsWith("TMP ") || line.startsWith("TMR ")) {
    if (running) { reply("ERR OFF before changing settings"); return; }
    bool isTemp = line.startsWith("TMP ");
    String argument = line.substring(4); argument.trim();
    double v;
    if (!number(argument, v)) { reply("ERR invalid number"); return; }
    if (isTemp) {
      double c = inputTemperature(v);
      if (c < MIN_SETPOINT_C || c > MAX_SETPOINT_C) {
        reply("ERR TMP range " + String(displayTemperature(MIN_SETPOINT_C), 1) + ".." +
          String(displayTemperature(MAX_SETPOINT_C), 1) + " " + temperatureUnit()); return;
      }
      setpointC = c; temperatureSet = true;
      reply("OK TMP " + String(displayTemperature(c), 2) + " " + temperatureUnit());
    } else {
      if (v < 1 || v > MAX_TIMER_SECONDS || floor(v) != v) { reply("ERR TMR integer 1..14400 seconds"); return; }
      timerSeconds = (uint32_t)v; timerSet = true; reply("OK TMR " + String(timerSeconds) + " s");
    }
    return;
  }
  reply("ERR unknown command; HELP");
}

void receiveBLE(const uint8_t* data, size_t length) {
  if (!data) {
    rxLength = 0; rxDiscard = false;
    disconnected = true;
    return;
  }
  for (size_t i = 0; i < length; ++i) {
    char c = (char)data[i];
    if (c == '\r' || c == '\n') {
      if (!rxDiscard && rxLength) {
        Command cmd = {}; memcpy(cmd.text, rxLine, rxLength);
        if (xQueueSend(rxQueue, &cmd, 0) != pdTRUE) rxOverflow = true;
      }
      rxLength = 0; rxDiscard = false;
    } else if (!rxDiscard) {
      if ((uint8_t)c < 32 || (uint8_t)c > 126 || rxLength >= sizeof(rxLine) - 1) {
        rxDiscard = true; rxLength = 0; rxOverflow = true;
      } else rxLine[rxLength++] = c;
    }
  }
}

bool outputGPIOAllowed(int pin) {
  return pin >= 0 && pin <= 48 && GPIO_IS_VALID_OUTPUT_GPIO(pin) &&
    pin != LOGGER_CS && pin != LOGGER_SCK && pin != LOGGER_CIPO && pin != LOGGER_COPI &&
    pin != 0 && pin != STATUS_LED_PIN && pin != 3 && pin != 45 && pin != 46 &&
    !(pin >= 26 && pin <= 37);
}
void setup() {
  // External transistor base/gate pull-down is REQUIRED during reset/boot.
  bool pinsAllowed = outputGPIOAllowed(HEATER_TOP_GPIO) && outputGPIOAllowed(HEATER_BOTTOM_GPIO) &&
    HEATER_TOP_GPIO != HEATER_BOTTOM_GPIO;
  if (pinsAllowed) {
    digitalWrite(HEATER_TOP_GPIO, LOW); digitalWrite(HEATER_BOTTOM_GPIO, LOW);
    pinMode(HEATER_TOP_GPIO, OUTPUT); pinMode(HEATER_BOTTOM_GPIO, OUTPUT);
    esp_err_t topResult = gpio_set_drive_capability((gpio_num_t)HEATER_TOP_GPIO, GPIO_DRIVE_CAP_2);
    esp_err_t bottomResult = gpio_set_drive_capability((gpio_num_t)HEATER_BOTTOM_GPIO, GPIO_DRIVE_CAP_2);
    gpioReady = topResult == ESP_OK && bottomResult == ESP_OK;
  }
  heater(false);
  FastLED.addLeds<WS2813, STATUS_LED_PIN, GRB>(statusPixel, 1);
  FastLED.setBrightness(STATUS_LED_BRIGHTNESS);
  ledReady = true;
  updateStatusLED();
  Serial.begin(115200);
  if (!gpioReady) { fault = "CONFIGURE_HEATER_GPIO"; updateStatusLED(); }
  rxQueue = xQueueCreate(8, sizeof(Command));
  if (!rxQueue) { trip("QUEUE_INIT"); return; }
  SPI.begin(LOGGER_SCK, LOGGER_CIPO, LOGGER_COPI, LOGGER_CS);
  adc.begin(LOGGER_CS);
  // The library resets the ADC in begin(). Allow reset to finish, then
  // refresh its register cache before making read/modify/write settings.
  delay(5);
  adc.readRegisters(0, ADS126X_REG_NUM);
  adc.stopADC1();
  configureADCReference();
  adc.enablePGA(); adc.setContinuousMode();
  adc.setFilter(ADS126X_SINC2); adc.setRate(ADS126X_RATE_20);
  adc.setDelay(ADS126X_DELAY_0); adc.setChopMode(ADS126X_CHOP_0);
  adc.setBiasMagnitude(ADS126X_BIAS_MAG_0);
  adc.setIDAC1Mag(ADS126X_IDAC_MAG_0); adc.setIDAC2Mag(ADS126X_IDAC_MAG_0);
  adc.enableStatus(); adc.setChecksumMode();
  delay(50); adc.clearResetBit();
  configureConversion();
  ble.onReceive(receiveBLE);
  bleReady = ble.begin();
  if (!bleReady) trip("BLE_INIT");
  // Arm only after initialization; the heater has stayed OFF throughout setup.
  esp_task_wdt_config_t watchdogConfig = {};
  watchdogConfig.timeout_ms = 2000;
  watchdogConfig.idle_core_mask = 0;
  watchdogConfig.trigger_panic = true;
  esp_err_t watchdogResult = esp_task_wdt_init(&watchdogConfig);
  if (watchdogResult == ESP_ERR_INVALID_STATE) watchdogResult = esp_task_wdt_reconfigure(&watchdogConfig);
  if (watchdogResult == ESP_OK) {
    watchdogReady = esp_task_wdt_status(nullptr) == ESP_OK || esp_task_wdt_add(nullptr) == ESP_OK;
  }
  if (!watchdogReady) trip("WATCHDOG_INIT");
  Serial.println("AnabitOven ready; newline-terminated BLE commands. HELP");
}
void handleBLEDisconnect() {
  // A valid run belongs to the ESP32, not to the phone connection.
  // Preserve PID, timer, mode, faults and outputs. Discard old queued commands.
  disconnected = false;
  Command dropped;
  while (xQueueReceive(rxQueue, &dropped, 0) == pdTRUE) {}
}
void loop() {
  if (watchdogReady) esp_task_wdt_reset();
  enforceSafety();
  if (!rxQueue) { delay(1); return; }
  acquireTemperature();
  if (bleReady) ble.task();
  enforceSafety();
  if (disconnected) handleBLEDisconnect();
  if (rxOverflow) {
    rxOverflow = false; trip("COMMAND_OVERFLOW");
    Command dropped;
    while (xQueueReceive(rxQueue, &dropped, 0) == pdTRUE) {}
    reply("ERR command overflow; heater OFF; CLR required");
  }
  Command cmd;
  // One command per loop ensures sensor and safety checks cannot be starved.
  if (xQueueReceive(rxQueue, &cmd, 0) == pdTRUE) command(String(cmd.text));
  enforceSafety();
  updateStatusLED();
  delay(1);
}

#pragma once
#include <stdint.h>

// HEATING CONTROL TUNING GUIDE
// All temperature tuning is Celsius internally; changing the app to F does
// not change these units. Edit, rebuild and upload to apply config changes.
// Start with one adjustment at a time; log warmup time, peak, settling and
// steady-state duty with the same load/probe placement. Tune each cooking
// mode experimentally: one shared parameter set controls all three modes.
// Useful first adjustments: Precision PID band, initial holding estimate,
// then preheat prediction horizon; retune gains only with measured results.
// Safety thresholds are separate from performance tuning. OFF/timer expiry
// and faults stop both SSRs. BLE disconnect does NOT stop a valid run;
// the ESP32 continues PID and countdown. Reset/power loss never auto-resumes.
// The selected probe is TOP for Toast/Broil and BOTTOM for Bake; the other
// probe is not an independent high-limit monitor.

// Top SSR output, active HIGH; Broil and Toast. Both outputs use GPIO_DRIVE_CAP_2.
// Use distinct free output GPIOs. GPIO19/20 are allowed on this logger because it
// does not use native USB. Avoid SPI, flash/PSRAM, boot and LED conflicts.
// A value of -1 on either heater pin inhibits all heating.
constexpr int HEATER_TOP_GPIO = 16;

// Bottom SSR output, active HIGH; Bake and Toast. Toast applies the same PID
// duty/window to both outputs, not separate top/bottom PID loops.
constexpr int HEATER_BOTTOM_GPIO = 20;

// ADC SPI wiring. Change these four pins only to match the actual board wiring.
constexpr int LOGGER_SCK = 12;

// ADC SPI data to ESP32 (MISO).
constexpr int LOGGER_CIPO = 13;

// ADC SPI data from ESP32 (MOSI).
constexpr int LOGGER_COPI = 11;

// ADC SPI chip select.
constexpr int LOGGER_CS = 10;

// ADC reference selection (compile-time; rebuild/upload after changing).
// false = internal 2.5 V (default); true = optional external 2.048 V.
// External wiring: AIN0 = reference positive, AIN1 = reference ground.
// Fit/enable the optional reference hardware before selecting true.
// Applies to BOTH thermocouple voltage and ADC internal-temperature reads;
// conversion scaling uses the selected voltage for each measurement.
// Internal reference remains powered in both modes because the temperature
// sensor requires it. Keeping it powered does not select it as ADC reference.
// The first conversion after ADC configuration changes is still discarded.
constexpr bool USE_EXTERNAL_ADC_REFERENCE = false;
constexpr double INTERNAL_ADC_REFERENCE_V = 2.5;
constexpr double EXTERNAL_ADC_REFERENCE_V = 2.048;
static_assert(INTERNAL_ADC_REFERENCE_V > 0 && EXTERNAL_ADC_REFERENCE_V > 0,
              "ADC reference voltage must be positive");

// Onboard addressable RGB LED GPIO. This pin cannot be used for an SSR.
constexpr int STATUS_LED_PIN = 1;

// RGB brightness, 0..255. Does not affect heating control.
constexpr uint8_t STATUS_LED_BRIGHTNESS = 100;

// Lowest accepted target in Celsius. F input is converted to C before validation.
constexpr double MIN_SETPOINT_C = 30.0;

// Highest accepted target in Celsius. CLR also requires selected temperature below
// this value. Choose within the oven, probes, wiring and insulation ratings.
constexpr double MAX_SETPOINT_C = 250.0;

// Independent software temperature ceiling in C on the SELECTED probe.
// At or above this value, latch OVER_TEMPERATURE and turn both SSRs off.
// Not a replacement for a physical thermal fuse/high-limit cutoff.
constexpr double ABSOLUTE_LIMIT_C = 270.0;

// Relative shutdown limit in C: trip if selected temperature > target + this
// value (also checked at startup). This is a FAULT threshold, not a desired
// overshoot or PID tuning allowance. Do not raise it to hide poor tuning.
constexpr double OVERSHOOT_LIMIT_C = 25.0;

// Maximum user timer in seconds. App/protocol validation currently also caps at
// 14400 s; change them together if changing this limit.
constexpr uint32_t MAX_TIMER_SECONDS = 4UL * 60 * 60;

// Maximum preheat wait in milliseconds when PH EX delays the timer start.
// Default 15 minutes; faults PREHEAT_TIMEOUT if target is not reached.
// PH IN is bounded by its cooking countdown instead of this separate wait.
constexpr uint32_t MAX_PREHEAT_MS = 15UL * 60 * 1000;

// Maximum age of the selected temperature in milliseconds. Stale data stops
// heating. Also bounds PID dt; must exceed normal complete TC+CJC acquisition
// time. Do not increase this to conceal ADC failures.
constexpr uint32_t SENSOR_STALE_MS = 2000;

// Maximum wait per discarded/accepted conversion phase, milliseconds.
// Current acquisition uses SINC2 at 20 SPS and a fixed ADC_WAIT_MS=103 in the
// sketch. Changing ADC filter/rate/chop requires updating ALL timing together;
// this timeout alone does not change sampling rate. First conversion after
// configuration changes must still be discarded.
constexpr uint32_t ADC_READY_TIMEOUT_MS = 500;

// Time-proportioning period in milliseconds for a zero-cross AC SSR.
// Example: 25% duty over 2000 ms requests 500 ms ON, 1500 ms OFF.
// Shorter windows smooth delivered power; longer windows increase temperature
// ripple. Use >0. This is burst control, not high-frequency PWM.
// Changing it does not change ADC or PID update frequency.
constexpr uint32_t SSR_WINDOW_MS = 2000;

// Proportional gain, duty percentage points per degree C of PROJECTED error.
// P = KP * (target + COAST_ALLOWANCE_C - projected temperature).
// Higher gives stronger near-target heat/recovery but can increase oscillation
// or overshoot. Lower can slow the approach. This is predictive PID, not a
// plain PID driven solely by measured temperature error.
constexpr double KP = 3.0;

// Integral gain, duty percentage points per (degree C * second).
// The integral compensates heat loss; uses measured target-temperature error.
// Higher removes persistent low-temperature error faster but can overshoot.
// At 1 C error, 0.025 adds 1.5 percentage points/minute when integration is
// allowed. Integral is bounded 0..MAX_DUTY_PERCENT; conditional anti-windup
// blocks additions when predicted demand is saturated or coast cutoff reached.
constexpr double KI = 0.025;

// Derivative gain, duty percentage points per (degree C/second).
// Subtracts KD * filtered measured rise rate; rising temperature reduces
// heat, falling temperature increases demand. Higher adds damping but can
// amplify noise sensitivity and slow warmup. SLOPE_FILTER_S smooths this rate.
// Derivative acts on measurement to avoid a setpoint derivative kick.
constexpr double KD = 12.0;

// Holding-phase prediction horizon in seconds for BOTH profiles after first
// reaching target. Positive rise above the deadband is multiplied by this
// horizon and capped by MAX_COAST_PREDICTION_C. Higher backs off earlier
// (reducing overshoot but possibly slowing recovery); lower backs off later.
constexpr double COAST_LOOKAHEAD_S = 20.0;

// Precision full-power-to-PID handoff distance below target, in C regardless
// of display units. At target 175 C with 20 C band: full configured power
// until 155 C, then PID. Larger starts PID earlier; smaller starts later
// and can overshoot more. Handoff latches for the run; cooling below the band
// does not restart bulk full power. Starts inside the band enter PID directly.
// Fast profile ignores this band and stays full power until measured target.
constexpr double PRECISION_PID_BAND_C = 18.0;

static_assert(PRECISION_PID_BAND_C > 0 && PRECISION_PID_BAND_C <= MAX_SETPOINT_C,
              "PRECISION_PID_BAND_C must be positive and <= MAX_SETPOINT_C");
// Precision prediction horizon, seconds, INSIDE the handoff band until first
// target crossing. Higher is more conservative and can cause a slow final
// approach; lower heats more assertively. Holding uses COAST_LOOKAHEAD_S.
// Bulk full-power warmup does not use a coast prediction.
constexpr double PRECISION_PREHEAT_LOOKAHEAD_S = 20.0;

// Maximum predicted additional temperature rise in C during Precision approach.
// Limits (rise rate - deadband) * preheat horizon. Higher allows earlier
// power reduction under rapid heating; lower may increase overshoot.
constexpr double PRECISION_MAX_COAST_PREDICTION_C = 15.0;

// One-time initial integral contribution at Precision PID entry, percentage
// points of heater duty. Default 25 is an ESTIMATE, not measured holding power.
// Use observed steady-state duty as a tuning clue. Higher helps avoid crawling
// below target but may increase overshoot; lower approaches more gently.
// Not a minimum duty: PID and cutoffs may request zero. Never reseeded on
// temperature dips; starts already at/above target do not seed. Fast unchanged.
// The same value applies to Toast/Bake/Broil; their thermal responses differ.
constexpr double PRECISION_INITIAL_HOLD_PERCENT = 25.0;

static_assert(PRECISION_INITIAL_HOLD_PERCENT >= 0 && PRECISION_INITIAL_HOLD_PERCENT <= 100,
              "Precision initial holding power must be 0..100 percent");
// Small prediction allowance in C. Projected cutoff occurs at target + this
// value, and P uses this shifted error. Larger delays predictive cutoff and
// adds P demand; smaller cuts earlier. Actual measured target STILL forces
// output off, regardless of this allowance or stored integral.
constexpr double COAST_ALLOWANCE_C = 0.5;

// Positive rise rate ignored by prediction, degrees C/second. Prediction uses
// max(slope - deadband, 0), never projects cooling below measured temperature.
// Higher reduces nuisance early cutoff from small/noisy rises but predicts
// less residual heat; lower is more sensitive/conservative.
constexpr double COAST_RATE_DEADBAND_CPS = 0.03;

// Maximum predicted extra rise in C during holding. See COAST_LOOKAHEAD_S.
// Separate from Precision approach cap and from fault/overshoot limits.
constexpr double MAX_COAST_PREDICTION_C = 15.0;

// Measured error band in C within which positive integral can accumulate.
// Outside it, accumulation is allowed only if rise stalls. Bulk full-power
// warmup holds integral at zero. Increasing can accumulate more integral
// earlier and increase overshoot; decreasing can slow near-target recovery.
constexpr double INTEGRAL_ACTIVE_BAND_C = 20.0;

// Rise-rate threshold, degrees C/second, for plateau recovery. At/below this
// rate, positive integration can occur outside the active band if projected
// error remains positive. Raising it enables assistance sooner; lowering
// makes it harder to qualify as stalled.
constexpr double INTEGRAL_STALL_RATE_CPS = 0.02;

// Minimum positive integral error in C ONLY during preheat plateau recovery.
// Prevents an asymptotic crawl just below the exact PH EX timer threshold.
// Larger builds power faster near a plateau but risks overshoot. It does not
// move the target or timer threshold, and holding uses actual measured error.
constexpr double MIN_PREHEAT_INTEGRAL_ERROR_C = 1.0;

// Measured rise-rate low-pass time constant, seconds. Each update blends
// slope by dt/(timeConstant+dt). Larger smooths noise but delays response to
// real heating/cooling; smaller reacts faster but makes D/prediction noisier.
constexpr double SLOPE_FILTER_S = 3.0;

// Maximum requested heater duty, percent, normally 0..100. Both open-loop
// warmup and PID obey this cap. Lower limits average heat and can slow
// preheat enough to trigger timeout/no-heat faults. In Toast each element
// gets this duty; 50% is not automatically split as 25% per element.
// No-heat detection currently requires duty >=50%; a cap below 50 disables
// that particular diagnostic condition (other protections remain).
constexpr double MAX_DUTY_PERCENT = 100.0;

// Additive final selected-probe temperature calibration in C. Affects display,
// PID, timer target crossing AND software temperature limits. Use a trusted
// reference; do not use an offset to conceal spikes or poor PID tuning.
// Currently shared by top and bottom probes, not independent calibrations.
constexpr double TEMPERATURE_OFFSET_C = 0.0;

// Additive calibration in C for the ADC internal-temperature CJC estimate
// before thermocouple conversion. Shared by both probes. Board temperature
// gradients at the thermocouple terminals cannot always be fixed by an offset.
constexpr double COLD_JUNCTION_OFFSET_C = 0.0;

// No-heat-response observation interval in milliseconds. When commanded duty
// is >=50% and measured error >=10 C, require MIN_HEAT_RISE_C over this
// interval. Failure latches NO_HEAT_RESPONSE. Longer tolerates slower ovens
// but delays fault detection; shorter can falsely trip during thermal lag.
constexpr uint32_t HEAT_RESPONSE_MS = 120000;

// Minimum selected-probe rise in C during HEAT_RESPONSE_MS under the
// substantial-heat condition above. Higher is stricter; lower is more tolerant.
// This test does not detect every stuck relay, misplaced or disconnected probe.
constexpr double MIN_HEAT_RISE_C = 3.0;


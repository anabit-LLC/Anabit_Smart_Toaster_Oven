ANABIT TOASTER OVEN CONTROLLER

PGA ALARM HANDLING

PGA_LOW, PGA_HIGH and PGA_DIFFERENTIAL rejection checks have been removed.
Normal heater operation is enabled; the measurement-only lockout is removed.
STATUS and ADC report pga_checks=0. ADC retains the raw status and pga_mask
for observation; PGA alarm bits do not latch a fault or inhibit heating.
Checksum, new-data, reset, reference, ADC rail and temperature-range checks
remain enabled; the first completed conversion is still discarded.
A displayed temperature with a PGA range alarm does not establish accuracy.

Open AnabitToasterOven.ino in the Arduino IDE with every file in this folder.
Select ESP32S3 Dev Module with Espressif Arduino-ESP32 3.x (intended API).
Install Molorius/ADS126X: https://github.com/Molorius/ADS126X
Install FastLED from Arduino Library Manager for the onboard RGB LED.
Use that library, not a different ADS1262 library. BLE is supplied by the
Espressif core. KTypeTC and bridgeBLEUART are included locally.

REQUIRED CONFIGURATION AND WIRING

OvenConfig.h sets HEATER_TOP_GPIO=16 and HEATER_BOTTOM_GPIO=20.
Both require distinct valid output pins; setting either to -1 disables heating.
Both use GPIO_DRIVE_CAP_2. Check each pin against your AIoT Precision Logger revision's schematic.
GPIO19 and GPIO20 are allowed because your AIoT Precision Logger does not
use the ESP32 native USB pins.
The code rejects common SPI, boot, LED and flash/PSRAM pin conflicts;
that check cannot determine all onboard connections for your board.

Default ADC SPI pins: SCK=12, CIPO/MISO=13, COPI/MOSI=11, CS=10.
Top thermocouple: positive AIN6, negative AIN7.
Bottom thermocouple: positive AIN8, negative AIN9. These are ADC inputs,
not ESP32 GPIO pins. Match the analog bias/common-mode and DIP-switch wiring
used in your Anabit thermocouple example. The PGA requires valid input
common-mode voltage: a floating thermocouple needs an appropriate bias
return. Confirm the logger's bipolar supply and input configuration.

Both heater GPIOs are active HIGH. Use your tested direct SSR inputs or
a low-side transistor per output. Use a
base/gate pull-down so reset, bootloader and unpowered MCU states keep the
SSR OFF. For an NPN, use a calculated series base resistor and verify
saturation at the SSR input current. GPIO_DRIVE_CAP_2 selects the nominal
approximately 20mA drive-strength class. This does NOT regulate current to
20mA; the load, resistor, voltage and GPIO electrical limits determine it.
For a MOSFET, steady-state gate current is generally negligible.

Use an appropriately rated zero-cross AC SSR for the heating load, with
the manufacturer's heat sinking and input specifications. Use an isolated
DC supply for the SSR input/transistor circuit as appropriate. Do not feed
SSR load-side mains into the logger. Have mains work performed by someone
qualified. Retain an independent thermal fuse/high-limit cutoff in the
heater power path: an SSR can fail shorted and software cannot switch it
off. A GPIO watchdog/reset also cannot interrupt a failed-short SSR.

BLUETOOTH COMMANDS

Connect a BLE UART terminal (such as Serial Bluetooth Terminal or Adafruit
Bluefruit LE Connect) to device AnabitOven. Enable TX notifications.
Use newline-terminated ASCII commands; CR, LF, and CRLF are accepted.
Commands may span BLE packets. Maximum line length is 63 characters.

Service: 6E400001-B5A3-F393-E0A9-E50E24DCCA9E
RX write: 6E400002-B5A3-F393-E0A9-E50E24DCCA9E
TX notify: 6E400003-B5A3-F393-E0A9-E50E24DCCA9E

Example session, one command per line:
  SET
  SET U C
  SET PH IN
  TMP 180
  TMR 1200
  ON
  STATUS
  OFF

TMP <value>    Set temperature in the selected unit, while OFF.
               Range: 30..250 C or 86..482 F.
TMR <sec>      Set an integer duration, 1..14400 seconds, while OFF.
ON             Start only after both settings exist, with a healthy fresh
               reading, configured GPIO and no latched fault.
OFF            Stop heating immediately when the command is processed.
STATUS or ?    Report temperature, temperature setting, configured timer,
               timer-armed flag, remaining time, ON state, actual commanded
               relay state, duty cycle, fault, and last stop reason.
CLR            Clear a latched fault/command error only while OFF, GPIO configured,
               with a valid reading below 250 C. Inspect/fix its cause first.
HELP           List commands.
ADC            Report ADC diagnostics and the first sensor-fault detail.
SET            Show the settings menu and current values (also while ON).
SET U C        Select Celsius (default).
SET U F        Select Fahrenheit.
SET PH IN      Include preheat in timer duration (default); countdown starts at ON.
SET PH EX      Exclude preheat; countdown starts when measured temperature
               first reaches or exceeds the setpoint.
SET M TOAST    Both elements; top thermocouple (default).
SET M BAKE     Bottom element only; bottom thermocouple.
SET M BROIL    Top element only; top thermocouple.
SET H P        Precision (default): full power to PID band, then predictive PID.
SET H F        Fast preheat: full configured power until the first target crossing.

SET U, SET PH and SET H changes are rejected while ON, including preheat.
Commands are case-insensitive: set ph In and SET PH IN are equivalent.
TMP, TMR and CLR replace the previous TEMP, TIMER and CLEAR commands.
Changing units converts displayed values and subsequent TMP input; it
preserves the physical temperature setpoint already entered. All internal
control and safety thresholds remain in Celsius.

By default the timer starts at ON and INCLUDES PREHEATING. In EX mode,
remaining time stays at the configured duration during preheat. If already
at or above the target when ON is accepted, countdown starts immediately.
Once started, the timer does not pause or restart if temperature dips.
EX mode faults with PREHEAT_TIMEOUT if the target has not been reached
within MAX_PREHEAT_MS (default 15 minutes, configurable in OvenConfig.h).
Repeated ON while running does not extend or restart the timer.
Setting changes require OFF. OFF, expiry or a fault
disarms the timer; issue TMR again before the next ON. Temperature is
retained until reset. All settings and run state are lost on reset; there
is no automatic restart after reset/power loss. BLE disconnect does not
stop a valid active run. Local PID, selected-probe protection and countdown
continue. Reconnect and request STATUS to view the remaining time and
temperature; this does not restart the timer or change settings. Queued
commands from the previous connection are discarded. STATUS advertises
disconnect_policy=CONTINUE for compatible apps.
Unit, timer-preheat and heating-profile settings reset to C, IN and P after
a reboot; they are not
saved to flash.

Example status (illustrative):
STATUS temp_C=179.82 set_C=180.00 timer_s=1200 timer_armed=1
remaining_s=940 ph=IN preheating=0 timer_running=1 on=1 heater=0
duty_pct=24.1 fault=NONE sensor_detail=NONE cmd_error=0 reason=RUNNING
The actual response is one line. on=1 means the timed controller is active;
heater=1 means its GPIO is currently HIGH in the SSR switching window.
Neither field measures actual mains current. Temperature is the latest
accepted sample; INVALID means there is no sufficiently fresh sample.
In Fahrenheit mode the temperature fields are temp_F and set_F.
STATUS also reports peak_C (peak_F in Fahrenheit mode), projected_C/F and
rise_Cps. The peak records measured temperature during the current/last run,
is reset on each successful ON, and remains available after OFF/completion.
The projected value is the controller's short-term estimate, not a second
temperature measurement. rise_Cps is always degrees Celsius per second.
preheating=1 means the target has not yet been reached during this run.
heat=P or heat=F reports the selected Precision or Fast preheat profile.
timer_running=1 means countdown is active (including preheat in IN mode).

RGB STATUS LED (GPIO1)

The onboard WS2813 RGB pixel is controlled using FastLED, GRB order.
Brightness is configurable in OvenConfig.h (default 32/255).
  White:  powered up / idle, including after OFF or normal timer completion.
  Yellow: ON, target not yet reached (both IN and EX timer modes).
  Green:  target reached during this run and countdown is running.
  Red:    latched controller fault or a rejected command/error response.
  Off:    after a successful CLR; stays off until ON, OFF or a new error.
Red takes priority over other states. Green remains latched through normal
temperature fluctuations once preheat completes. A command error is shown
as cmd_error=1; it does not itself shut down heating. CLR requires OFF and
a valid cool reading; a successful ON also resets the command-error indicator.
Controller faults still shut down heating and must be explicitly cleared.

CONTROL AND MEASUREMENTS

PID provides time-proportional output in a 2-second SSR window. This is
slow burst control, not high-frequency PWM. Derivative acts on measured
temperature with filtering; conditional integration limits windup. The
initial gains in OvenConfig.h are starting values, not oven-specific tuning.
The output is forced off at the measured setpoint, independent of PID demand.
Once Precision enters its PID band, it is also forced off when projected temperature reaches setpoint
plus COAST_ALLOWANCE_C (0.5 C). Precision first uses full configured power
until within PRECISION_PID_BAND_C (default 20.0 C) of target. At a 175 C
setting, PID begins at 155 C. The handoff latches for the rest of the run,
so a later dip does not restart full-power warmup. Starting inside the band
uses PID immediately. This band is always in Celsius, even with Fahrenheit
display selected. Increase it for earlier PID; decrease it for later PID
and potentially greater overshoot. Edit OvenConfig.h and upload again.
Inside this band, Precision preheat projects 20 seconds
of filtered positive rise rate (minus the 0.03 C/s deadband), capped at
15 C. The previous 45-second, 30 C projection was too conservative.
For example, at 165 C rising at 0.3 C/s it projects 170.4 C. After preheat, holding uses the previous
20-second projection capped at 15 C.

Fast preheat (SET H F) instead requests MAX_DUTY_PERCENT (default 100%)
until the first measured target crossing. Integral is held at zero during
that full-power warmup. At target it switches permanently to the same
holding PID used by Precision for the rest of the run. It does not re-enter
full-power preheat after normal temperature dips. Greater overshoot is
expected; the existing overtemperature cutoff still applies.

The proportional term uses the projected temperature, with that 0.5 C
allowance, to reduce power earlier. Integral accumulation is withheld
during bulk preheat until within 20 C of target, except when the filtered
rise rate falls to 0.02 C/s or below (to recover from a warmup plateau).
It also stops accumulating while projected temperature is at/above the
coast threshold. Negative error always lets stored integral unwind.
Precision uses prediction inside its preheat PID band and during holding; Fast uses it
after the first target crossing. Profile changes require OFF.

Precision now seeds its integral once at PID entry with
PRECISION_INITIAL_HOLD_PERCENT (default 25.0 percent), instead of building
holding demand from zero. This is a configurable initial estimate, not a
measured holding-power model or a minimum heater duty. PID can reduce power
to zero; normal anti-windup and measured/projected-temperature cutoffs remain.
Starts already at/above target do not seed heating demand, and a later dip
does not reseed it. Fast preheat is unchanged. Tune this estimate from
observed holding duty if necessary; excessive values can increase overshoot. Parameters have not been identified from your oven's measured thermal
response. Residual heat can still raise temperature after the GPIO goes
LOW. Expect some increase in warmup time; actual peak/settling require a
supervised run. IN/EX timer semantics and the 15-minute EX preheat timeout
are unchanged; the EX timer still starts only at the measured target.

For the next 175 C Precision trial, use the same loading and probe placement as
before. Record peak_C from STATUS and temperature behavior over the next
few minutes. If excessive overshoot persists, a larger COAST_LOOKAHEAD_S
can cut power earlier in holding; PRECISION_PREHEAT_LOOKAHEAD_S controls
Precision's preheat anticipation. If warmup is too slow, a smaller value is less
conservative. Change one parameter at a time, using measured results.

ADS126X acquisition and KTypeTC conversion reuse AnabitSequentialWiFi's
internal 2.5V reference, gain-32 thermocouple voltage, gain-1 ADC die
temperature, and NIST Type-K cold-junction compensation. The rate is
changed from 2.5 to 20 SPS, SINC2, to shorten a full temperature cycle to
roughly 0.44 seconds. Settling, discard and accepted conversions run as a
state machine so the loop can process commands and shutoff timing while
waiting. Timing uses the original conservative filter estimate; there is
no DRDY pin assumption. The first post-start conversion after each channel
or gain change is thrown out WITHOUT applying sensor validity checks to
that discarded result. Only the subsequent sample can update temperature.
The discarded frame must have a valid checksum and its ADC1 new-data flag
set; reading an old output register does not count as throwing out a new
conversion. A bad checksum or lack of new data in this discard phase is
retried, with the same 500ms timeout. Range/PGA alarms from the discarded
conversion do not latch a fault. Invalid accepted samples still do.
If the accepted-sample poll reports no new data, the code retries every
5ms until ADC_READY_TIMEOUT_MS (500ms), rather than treating "not ready"
as an immediate fault. ADC1 new-data status and checksum are checked,
along with reset, reference/PGA alarms and rail codes. Every complete hot
junction result requires both a new TC and a new cold-junction reading.

BOOT ADC / SENSOR FAULT DIAGNOSTICS

The generic ADC_OR_SENSOR fault now has a specific sensor_detail field in
STATUS. Send ADC before CLR to inspect the preserved first failure:
  ADC
  STATUS

ADC reports last_fault, fault_stage (TC_AIN6_AIN7, TC_AIN8_AIN9 or COLD_JUNCTION), raw
ADC code, status byte in hexadecimal, and checksum-error flag. It also
reports the latest checked raw sample/stage/status, latest TC millivolts,
and cold-junction temperature. The fault stage is where a failure was
detected; THERMOCOUPLE_RANGE uses both TC and cold-junction results.

While the oven is OFF, ADC also emits an ADC_REG line containing actual
hardware register read-back (ID, POWER, INTERFACE, MODE0/1/2, INPMUX,
REFMUX, IDACMAG and GPIOCON). Expected MODE2 and MUX values are included
for the current acquisition stage. For TC_AIN6_AIN7 these are MODE2=0x54
and MUX=0x67; for COLD_JUNCTION they are MODE2=0x04 and MUX=0xBB.
Capture both ADC and ADC_REG lines before CLR. These register reads do
not change hardware configuration, and require no discarded conversion.
Register reads themselves do not have the conversion frame's checksum.
The register read-back itself does not change any hardware settings.

  ADC_CHECKSUM          SPI frame checksum failure.
  ADC_READY_TIMEOUT     No valid fresh frame within the 500ms phase timeout.
  ADC_RESET             Unexpected ADC reset indicator.
  ADC_REFERENCE         Reference-low alarm.
  PGA bits are visible in pga_mask but are no longer rejection conditions.
  ADC_RAIL              Accepted sample at/near the ADC full-scale code.
  ADC_NONFINITE         Invalid voltage calculation.
  COLD_JUNCTION_RANGE   ADC die temperature invalid or outside -20..85 C.
  THERMOCOUPLE_RANGE    Probe temperature invalid or outside -20..350 C.

ADC issue=WAITING_FOR_DATA, WAITING_FOR_DISCARD or DISCARDED_FIRST may be
normal transient acquisition states; these alone do not latch a fault.
PGA/reference alarms can indicate analog bias/common-mode or supply/reference
configuration problems even with correctly connected AIN6/AIN7 leads.
PGA alarms are reported only; they do not stop the controller.

The library reset in begin() is followed by a 5ms wait and register-cache
refresh. Configuration settles before conversions start. The old code
validated the throwaway conversion and immediately faulted on a cleared
new-data flag; this has been corrected. These were possible false-fault
paths, not a confirmed diagnosis of every startup ADC_OR_SENSOR fault.

BOOT SENSOR FAULT DIAGNOSTICS

Correct AIN6/AIN7 probe wiring alone does not rule out timing, SPI,
reference or analog common-mode problems. The first discarded conversion
is no longer allowed to latch a sensor fault. A stale ADC output is polled
until it becomes fresh or times out. Every accepted conversion still has
the checksum, reset, reference, rail and temperature-range checks.
The ADC register cache is refreshed after a short post-reset delay at boot.

If the red LED / ADC_OR_SENSOR fault persists, send ADC before CLR and
save the full response. STATUS includes sensor_detail, and ADC reports
the first failure detail and raw/status/checksum snapshot until CLR.
  ADC_CHECKSUM:           ADC data transfer checksum failed.
  ADC_READY_TIMEOUT:      No fresh accepted conversion within 500ms.
  ADC_RESET:              ADC reset flag set on a fresh conversion.
  ADC_REFERENCE:          ADC low-reference alarm.
  PGA bits:              Reported only; not used for measurement rejection.
  ADC_RAIL:               ADC code at or near its measurement rail.
  COLD_JUNCTION_RANGE:    ADC die temperature outside -20..85 C / invalid.
  THERMOCOUPLE_RANGE:     Computed hot junction outside -20..350 C / invalid.
  ADC_NONFINITE:          Invalid numeric voltage result.
issue=WAITING_FOR_DATA can be normal between conversions; last_fault
preserves the actual latched failure until CLR. fault_stage identifies
the acquisition stage at failure; a final thermocouple conversion error
can be detected during the cold-junction stage because it uses both values.
tc_mV and cold_C are always engineering units regardless of SET U.

Do not clear and start heating until the reading is plausible and stable.
CLR still requires a valid fresh cool sensor reading; fixing the wiring
does not automatically clear a previously latched fault.

IMPORTANT MEASUREMENT LIMITS

The ADC die is only a proxy for terminal cold-junction temperature. BLE
radio heating, board gradients and oven heat can introduce error. Keep
the logger outside the oven and thermocouple terminals isothermal. For
better absolute accuracy, measure temperature directly at the terminals
with a calibrated external cold-junction sensor. Calibrate against an
independent reference over the intended range; an offset alone cannot
correct every source of error. Probe position, thermal lag, radiation,
oven loading and airflow affect control. Improved accuracy is an intended
result requiring measurement and tuning; no +/- temperature accuracy is
claimed for this untested oven.

Checksums/range tests do not reliably detect an open, shorted, displaced,
or plausibly stuck thermocouple. The current analog measurement has no
validated open-wire diagnostic; disconnected inputs may produce a plausible
value. Shorted TC wires can read the local junction temperature. The
no-heat-response check is supplementary, not complete sensor protection.
Use independent overtemperature protection and validate sensor disconnection
behavior before allowing this prototype to control a heater.

SHUTDOWN BEHAVIOR

Immediate software shutdown is requested for timer expiry, OFF, invalid ADC
measurement, stale temperature (2 seconds), 280 C absolute temperature,
setpoint+25 C overshoot, command overflow, or BLE loss during a run.
No-heat-response trips after 120 seconds of continuous >=50% demand with
>=10 C error and less than 3 C measured rise. Adjust only after measuring
the oven response. Faults latch, including faults detected while idle.
A 2-second task watchdog requests a panic/reset if the loop hangs; the
external pull-down and power-path cutoff remain necessary. Actual output
latency includes loop processing and short BLE notifications. This is
prototype firmware, not a certified appliance safety controller.

COMMISSIONING

1. With heater power isolated, configure GPIO and verify polarity, OFF at
   boot/reset, and operation of the independent thermal cutoff.
2. Confirm ambient and elevated temperature against an independent probe.
   Exercise disconnected/reversed/shorted probes and ADC communication loss.
   Do not treat a plausible reading as proof that a probe is healthy.
3. Test missing TMP/TMR, repeated ON, OFF, timer expiry, BLE loss,
   reconnect/CLR, invalid commands and power-cycle behavior without heat.
   Check both units, both preheat modes, settings lock while ON, target
   crossing, and each LED state. Check that unit changes preserve setpoint.
4. Run supervised low-temperature trials. Log STATUS against a reference
   probe through preheat, steady state and load changes. Tune KP/KI/KD and
   maximum duty for your oven, reducing gain/integral if overshoot is large.
5. Verify the configured temperature and timer limits suit the actual oven.

SOURCE AND LOCAL CHANGES

KTypeTC.h/.cpp: copied from the AnabitSequentialWiFi example in the earlier
AnabitPrecisionLogger output (2026-11-02). Acquisition adapted from its
measureVoltage/measureValue functions. No WiFi credentials are included.
Original Anabit measurement example credit: Your Anabit LLC, 2025,
Apache License 2.0. https://www.apache.org/licenses/LICENSE-2.0

bridgeBLEUART.h/.cpp: copied from AIoTSenseNode_Batt_Monitoring_Example
(Your Anabit LLC, 2026, Apache License 2.0). Local changes remove the
500ms disconnect delay, make the connection flag volatile, and signal a
disconnect to the receive callback using (nullptr, 0). The sketch buffers
incoming lines in a FreeRTOS queue and executes them in loop(), not in the
BLE callback. This preserves the example's BLE UART UUIDs and interface.
As in the source bridge, BLE is unpaired/unauthenticated: a nearby client
can operate it. Pairing/access control would need a separate change.

References:
https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/api-reference/peripherals/gpio.html
https://www.ti.com/lit/ds/symlink/ads1262.pdf

VALIDATION STATUS

Forty-two source-derived host logic checks passed using a lightweight C++-to-JS
syntax adapter and simulated time/GPIO/LED/BLE. They cover unit conversion,
settings lock, IN/EX countdown behavior, already-hot startup, the 15-minute
timeout, LED/CLR transitions, stale sensor shutdown and millis rollover.
Additional acquisition cases cover the discarded first completed conversion,
stale/corrupt discard frames, readiness retry and timeout in both phases,
accepted-sample alarms/checksum/rail failures, diagnostics and cold-junction
range checking. The thermocouple conversion library is mocked in host tests.
The PGA cases verify that flagged measurements are accepted, normal ON/GPIO
operation is enabled, and checksum/reset/reference/rail failures still stop
the controller. Raw PGA bits remain visible in ADC output.
Controller checks now execute updatePID itself and cover early predictive
cutoff at 165 C, bulk-preheat anti-windup, recovery from stalled heating,
measured-target cutoff, and cooling behavior. Five illustrative thermal models at 175 C reached target before the EX
preheat timeout without faults and with less overshoot than Fast mode.
These models are not calibrated to this oven; they do not establish actual
warmup time or overshoot. Host checks also cover one-shot integral seeding,
no reseeding on dips, and no seeding for already-hot starts.
Profile-specific checks cover default/reporting, settings lock while ON,
Precision full-power warmup, exact-band PID handoff and latch/reset,
earlier Precision cutoff, Fast full-power preheat and transition to holding,
and retained overtemperature shutdown.
These checks do not compile C++, exercise ADC/BLE libraries or test hardware.

Arduino CLI compilation with installed ESP32 core 3.3.12 was attempted,
but the installed
xtensa-esp32s3-elf-g++.exe cannot launch (Windows Illegal System DLL
Relocation). No successful compilation or hardware testing is claimed.
Compile in your Arduino IDE before uploading. The heater output is set to
GPIO20 with GPIO_DRIVE_CAP_2; GPIO19/20 are no longer blocked by validation.


DUAL ELEMENT COOKING MODES
Toast is the boot default. SET M TOAST|BAKE|BROIL is allowed only while OFF.
Mode changes force both outputs off, disarm the timer and invalidate the old
sensor reading. Set TMR again and wait for a fresh selected-probe reading
before ON. A mode change restarts acquisition on the selected ADC pair,
including the required discarded first completed conversion. Faults remain
latched across mode changes. Repeating the same mode does not invalidate it.
STATUS reports mode, sensor (TOP/BOTTOM), top_heater and bottom_heater.
The displayed temperature, peak, PID, timer threshold and temperature limits
all use the selected probe only. The other probe is not sampled or used as
an independent high-limit monitor. In Toast, both SSRs follow the same duty
window; this is not independent dual-zone temperature control.
Stop, timer expiry and faults turn both outputs off. BLE disconnect alone
preserves the active run.
Existing Precision/Fast profiles and the latest PID handoff are retained.
Host checks cover mode routing, stale-reading prevention, mode lock, both
outputs off on stop/fault and original fault sensor identification.

OvenConfig.h now documents tuning units, formulas, parameter effects,
Precision handoff/seed, shared mode tuning, calibration and safety thresholds.
Disconnect checks verify continuing IN/EX timers, all modes, queued-command
discard, unchanged PID/settings, timer expiry, stale/overtemperature shutdown
and preservation of faults.

BLE RECONNECT / STATUS TRANSPORT UPDATE
The old reply path burst 20-byte notifications 1 ms apart and ignored
local send failures. This is a plausible cause of incomplete status replies,
not a hardware-confirmed diagnosis of the phone's reported failure.
Replies now queue atomically in a 4096-byte FIFO. task() transmits at most
one <=20-byte packet per 15 ms, checks subscription and local-stack send
acceptance, retries locally rejected packets and abandons a stalled queue
after 1500 ms without progress. Queued old replies are discarded when the
BLE connection epoch changes. Advertising restart is explicitly signaled
by disconnect callbacks, even for very short connections.
There is no notification burst delay blocking ADC/PID work. Notifications
are still not application-level acknowledged delivery; the app verifies a
complete status reply and can retry that read-only transaction. Every text
reply begins with a newline to recover from a partial old line.
Seven source-derived bridge tests cover pacing, disabled subscription,
rejected sends, queue limits, stall expiry and 50 simulated reconnects.
These are mock-stack host checks, not native compilation or a phone test.
The user's local 18 C Precision PID band is preserved in this package.

SELECTABLE ADC VOLTAGE REFERENCE
OvenConfig.h: USE_EXTERNAL_ADC_REFERENCE = false (default internal 2.5 V).
Set true, rebuild and upload to use the fitted external 2.048 V reference:
AIN0 = reference positive, AIN1 = reference ground. Do not select external
unless that hardware is connected and enabled. This selection applies to
both thermocouple and internal-temperature ADC measurements; ADC-code to
voltage scaling uses the selected reference. Gain and thermocouple math
are unchanged. The internal reference remains powered in external mode
because the ADC internal temperature sensor requires it to be powered.
Existing discarded-first-conversion acquisition remains unchanged.
STATUS and ADC report adc_ref=INTERNAL/EXTERNAL and adc_ref_V=2.500/2.048.
ADC_REG reports actual and expected REFMUX (internal 0x00, external 0x09).
The app needs no update. These are config/upload settings, not BLE commands.
The user's working KTypeTC.cpp and KTypeTC.h were preserved byte-for-byte.
Four additional source-derived checks cover selection, reference routing,
positive/negative voltage scaling, CJC scaling, diagnostics and reference
fault handling. Host checks do not establish hardware accuracy or compile
C++; native compilation remains unverified due to the Windows toolchain
DLL launch issue documented above. Verify against the 34972A after upload.

export const UUID = Object.freeze({
  service: '6e400001-b5a3-f393-e0a9-e50e24dcca9e',
  rx: '6e400002-b5a3-f393-e0a9-e50e24dcca9e',
  tx: '6e400003-b5a3-f393-e0a9-e50e24dcca9e',
});
export const toC = (value, unit) => unit === 'F' ? (value - 32) * 5 / 9 : value;
export const fromC = (value, unit) => unit === 'F' ? value * 9 / 5 + 32 : value;
const numeric = value => value != null && value !== '' && Number.isFinite(Number(value)) ? Number(value) : null;
export function parseStatus(line) {
  if (!line.startsWith('STATUS ')) return null;
  const fields = Object.create(null);
  for (const item of line.slice(7).trim().split(/\s+/)) {
    const at = item.indexOf('=');
    if (at > 0) fields[item.slice(0, at)] = item.slice(at + 1);
  }
  const unit = 'temp_F' in fields ? 'F' : 'temp_C' in fields ? 'C' : null;
  if (!unit || !['0', '1'].includes(fields.on) || !['0', '1'].includes(fields.heater)) return null;
  const timer = numeric(fields.timer_s), remaining = numeric(fields.remaining_s);
  if (!Number.isInteger(timer) || timer < 0 || timer > 14400 || !Number.isInteger(remaining) || remaining < 0 || remaining > 14400) return null;
  const celsius = key => { const n = numeric(fields[`${key}_${unit}`]); return n === null ? null : toC(n, unit); };
  return {
    unit, temperatureC: celsius('temp'), targetC: celsius('set'), peakC: celsius('peak'),
    projectedC: celsius('projected'), timer, remaining, armed: fields.timer_armed === '1',
    on: fields.on === '1', heater: fields.heater === '1', preheating: fields.preheating === '1',
    timerRunning: fields.timer_running === '1', preheat: fields.ph === 'EX' ? 'EX' : 'IN',
    heat: ['P','F'].includes(fields.heat) ? fields.heat : null,
    mode: ['TOAST','BAKE','BROIL'].includes(fields.mode) ? fields.mode : null,
    disconnectContinues: fields.disconnect_policy === 'CONTINUE',
    supportsCookingMode: ['TOAST','BAKE','BROIL'].includes(fields.mode),
    sensor: ['TOP','BOTTOM'].includes(fields.sensor) ? fields.sensor : null,
    topHeater: fields.top_heater === '1', bottomHeater: fields.bottom_heater === '1',
    supportsHeatProfile: ['P','F'].includes(fields.heat),
    duty: Math.max(0, Math.min(100, numeric(fields.duty_pct) ?? 0)),
    fault: fields.fault || 'NONE', commandError: fields.cmd_error === '1',
    sensorDetail: fields.sensor_detail || 'NONE', reason: fields.reason || '',
    testOnly: fields.test_only === '1', fields,
  };
}
export function setupCommands({unit, preheat, heat = 'P', mode = 'TOAST', temperature, seconds}, {supportsHeatProfile, supportsCookingMode} = {}) {
  if (!['TOAST','BAKE','BROIL'].includes(mode)) throw new Error('Choose Toast, Bake or Broil.');
  if (supportsCookingMode === false && mode !== 'TOAST') throw new Error('Update the oven sketch to enable Bake and Broil.');
  if (!['C', 'F'].includes(unit)) throw new Error('Choose Celsius or Fahrenheit.');
  if (!['IN', 'EX'].includes(preheat)) throw new Error('Choose when the timer starts.');
  if (!['P','F'].includes(heat)) throw new Error('Choose Precision or Fast preheat.');
  if (supportsHeatProfile === false && heat === 'F') throw new Error('Update the oven sketch to select Fast preheat.');
  if (typeof temperature !== 'number' || !Number.isFinite(temperature) || toC(temperature, unit) < 30 - 1e-8 || toC(temperature, unit) > 250 + 1e-8) {
    throw new Error(unit === 'C' ? 'Choose a temperature from 30 to 250°C.' : 'Choose a temperature from 86 to 482°F.');
  }
  if (!Number.isInteger(seconds) || seconds < 1 || seconds > 14400) throw new Error('Choose a timer from 1 second to 4 hours.');
  return [...(supportsCookingMode ? [`SET M ${mode}`] : []), `SET U ${unit}`, `SET PH ${preheat}`, ...(supportsHeatProfile ? [`SET H ${heat}`] : []), `TMP ${Number(temperature.toFixed(2))}`, `TMR ${seconds}`];
}
export function timeText(seconds) {
  const s = Math.max(0, Math.floor(seconds || 0));
  const h = Math.floor(s / 3600), m = Math.floor(s % 3600 / 60), rest = s % 60;
  return h ? `${h}:${String(m).padStart(2, '0')}:${String(rest).padStart(2, '0')}` : `${String(m).padStart(2, '0')}:${String(rest).padStart(2, '0')}`;
}
export class LineDecoder {
  constructor(onLine, maxLength = 8192) { this.onLine = onLine; this.maxLength = maxLength; this.reset(); }
  reset() { this.decoder = new TextDecoder(); this.buffer = ''; }
  feed(value) {
    const bytes = value instanceof ArrayBuffer ? new Uint8Array(value) : new Uint8Array(value.buffer, value.byteOffset, value.byteLength);
    this.buffer += this.decoder.decode(bytes, {stream: true});
    const lines = this.buffer.split(/[\r\n]+/);
    this.buffer = lines.pop();
    if (this.buffer.length > this.maxLength || lines.some(line => line.length > this.maxLength)) { this.reset(); throw new Error('The oven sent an unexpectedly long response. Reconnect to refresh status.'); }
    for (const line of lines) if (line.trim()) this.onLine(line.trim());
  }
}
function matches(command, line) {
  if (command === 'STATUS') return parseStatus(line) !== null;
  if (command === 'SET') return line.startsWith('SET U ');
  if (command === 'ADC') return line.startsWith('ADC ');
  if (command === 'HELP') return line.startsWith('TMP ');
  if (command === 'ON') return line.startsWith('OK ON') || line.startsWith('OK already ON');
  if (command === 'OFF') return line === 'OK OFF';
  if (command === 'CLR') return line === 'OK CLR';
  if (command.startsWith('SET ')) return line === `OK ${command}`;
  if (command.startsWith('TMP ')) return line.startsWith('OK TMP ');
  if (command.startsWith('TMR ')) return line.startsWith('OK TMR ');
  return false;
}
// Exactly one normal UART transaction at a time. OFF cancels queued work and
// interrupts the response wait, but writes themselves remain atomic/in order.
export class UARTSession {
  constructor(write, onLine = () => {}, timeoutMs = 5000) {
    this.write = write; this.onLine = onLine; this.timeoutMs = timeoutMs;
    this.queue = []; this.active = null; this.closed = false; this.writeChain = Promise.resolve();
    this.decoder = new LineDecoder(line => this.receive(line));
  }
  get busy() { return Boolean(this.active || this.queue.length); }
  feed(value) { if (!this.closed) this.decoder.feed(value); }
  receive(line) {
    this.onLine(line);
    const item = this.active;
    if (!item?.sent) return;
    // OFF is always valid in the firmware. Ignore a late ERR belonging to an
    // interrupted command; only its explicit OK OFF confirms a stop.
    if (line.startsWith('ERR') && item.command !== 'OFF') this.finish(item, new Error(line.slice(3).trim()));
    else if (matches(item.command, line)) this.finish(item, null, line);
  }
  send(command) {
    if (this.closed) return Promise.reject(new Error('Bluetooth is disconnected.'));
    if (!/^[\x20-\x7e]{1,63}$/.test(command)) return Promise.reject(new Error('Invalid oven command.'));
    return new Promise((resolve, reject) => { this.queue.push({command, resolve, reject, sent: false}); this.drain(); });
  }
  cancel(reason = 'Command cancelled.') {
    const error = new Error(reason); error.name = 'AbortError';
    for (const item of this.queue.splice(0)) item.reject(error);
    if (this.active) { const item = this.active; clearTimeout(item.timer); this.active = null; item.reject(error); }
  }
  stop() { this.cancel('Stopped by user.'); return this.send('OFF'); }
  close() { this.closed = true; this.cancel('Bluetooth disconnected.'); this.decoder.reset(); }
  finish(item, error, line) {
    if (this.active !== item) return;
    clearTimeout(item.timer); this.active = null;
    if (error) item.reject(error); else item.resolve(line);
    this.drain();
  }
  drain() {
    if (this.closed || this.active || !this.queue.length) return;
    const item = this.active = this.queue.shift();
    item.timer = setTimeout(() => {
      this.decoder.reset(); // an interrupted line must not poison the next reply
      const error = new Error(item.command === 'OFF' ? 'Stop was not confirmed. Check the oven directly.' : 'No reply from the oven. Refresh status or reconnect.');
      error.code = 'REPLY_TIMEOUT'; this.finish(item, error);
    }, this.timeoutMs);
    const bytes = new TextEncoder().encode(item.command + '\n');
    this.writeChain = this.writeChain.catch(() => {}).then(async () => {
      if (this.active !== item || this.closed) return;
      item.sent = true;
      for (let offset = 0; offset < bytes.length; offset += 20) await this.write(bytes.slice(offset, offset + 20));
    });
    this.writeChain.catch(error => this.finish(item, error));
  }
}

// Require fresh selected-probe telemetry before ON after a mode switch.
export async function waitForSelectedTemperature(send, expectedMode, attempts = 30) {
  for (let i = 0; i < attempts; i++) {
    const current = parseStatus(await send('STATUS'));
    if (!current || current.on || current.fault !== 'NONE') throw new Error('Oven not ready. Check status and faults.');
    if (current.supportsCookingMode && current.mode !== expectedMode) throw new Error('The oven did not confirm the selected cooking mode.');
    if (current.temperatureC !== null) return current;
    await new Promise(resolve => setTimeout(resolve, 100));
  }
  throw new Error('No valid temperature from the selected probe. Check the probe and diagnostics.');
}

// Handshake is read-only: never retry ON, OFF or setup commands automatically.
export async function synchronizeStatus(link, resubscribe = async()=>{}, isCurrent = ()=>true) {
  for (let attempt = 0; attempt < 3; attempt++) {
    if (!isCurrent()) throw Object.assign(new Error('Connection changed.'), {name:'AbortError'});
    try {
      const status = parseStatus(await link.send('STATUS'));
      if (!isCurrent()) throw Object.assign(new Error('Connection changed.'), {name:'AbortError'});
      if (!status) throw new Error('Invalid oven status.');
      return status;
    } catch (error) {
      if (!isCurrent() || error.name === 'AbortError') throw Object.assign(new Error('Connection changed.'), {name:'AbortError'});
      if (error.code !== 'REPLY_TIMEOUT' || attempt === 2) throw error;
      link.decoder.reset();
      await resubscribe();
    }
  }
}

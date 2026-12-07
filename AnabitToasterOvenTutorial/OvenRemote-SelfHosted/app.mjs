import {UUID, UARTSession, parseStatus, setupCommands, waitForSelectedTemperature, synchronizeStatus, toC, fromC, timeText} from './protocol.mjs?v=5';

const $ = id => document.getElementById(id);
let session = null, device = null, notifyCharacteristic = null, notifyHandler = null;
let connectionVersion = 0;
let state = null, lastStatusAt = 0, connected = false, connecting = false, busy = false;
let demo = false, demoBoard = null, operationVersion = 0, installPrompt = null, wakeLock = null;
let selectedUnit = 'C', draftDirty = false, history = [], logs = [], pollPending = false;
const now = () => performance.now();
const cleanNumber = n => Number(Number(n).toFixed(1)).toString();
const aborted = () => Object.assign(new Error('Cancelled'), {name: 'AbortError'});

function message(text, error = false) {
  $('message-text').textContent = text;
  $('message').classList.toggle('error', error);
  $('message').hidden = !text;
}
function log(line) {
  logs.push(line); logs = logs.slice(-35);
  $('diagnostic-output').textContent = logs.join('\n') || 'No diagnostics requested.';
}
function failure(error) {
  if (error?.name === 'AbortError') return;
  const text = error?.name === 'NotFoundError' ? 'No oven selected. Tap Connect when you are ready.' :
    error?.name === 'SecurityError' ? 'Bluetooth access was blocked. Open this app directly in Chrome and allow Bluetooth access.' :
    error?.message || 'The connection could not be completed. Try connecting again.';
  message(text, true);
}
function readDraft() {
  const temperature = $('set-temperature').value === '' ? NaN : Number($('set-temperature').value);
  const minText = $('minutes').value, secText = $('seconds').value;
  if (!/^\d+$/.test(minText) || !/^\d+$/.test(secText) || Number(secText) > 59) throw new Error('Use whole minutes and seconds (0–59 seconds).');
  const value = {unit: selectedUnit, preheat: document.querySelector('input[name=preheat]:checked').value,
    heat: document.querySelector('input[name=heat]:checked').value,
    mode: document.querySelector('input[name=mode]:checked').value,
    temperature, seconds: Number(minText) * 60 + Number(secText)};
  setupCommands(value);
  return value;
}
function persistDraft() {
  try { localStorage.setItem('anabit-oven-settings-v1', JSON.stringify(readDraft())); } catch { /* invalid/partial input or storage unavailable */ }
}
function fillDraft(draft) {
  selectedUnit = draft.unit;
  document.querySelector(`input[name=mode][value=${draft.mode || 'TOAST'}]`).checked = true;
  $('set-temperature').value = cleanNumber(draft.temperature);
  $('minutes').value = String(Math.floor(draft.seconds / 60));
  $('seconds').value = String(draft.seconds % 60);
  document.querySelector(`input[name=preheat][value=${draft.preheat}]`).checked = true;
  document.querySelector(`input[name=heat][value=${draft.heat || 'P'}]`).checked = true;
}
try {
  const saved = JSON.parse(localStorage.getItem('anabit-oven-settings-v1') || 'null');
  if (saved) { setupCommands(saved); fillDraft(saved); }
} catch { /* retain defaults */ }

function lineReceived(line) {
  log(line);
  const parsed = parseStatus(line);
  if (parsed) {
    if (state?.mode !== parsed.mode) history = [];
    state = parsed; lastStatusAt = now();
    if (!state.supportsCookingMode) document.querySelector('input[name=mode][value=TOAST]').checked = true;
    if (!state.supportsHeatProfile) document.querySelector('input[name=heat][value=P]').checked = true;
    if (!draftDirty || state.on) {
      fillDraft({unit: state.unit, preheat: state.preheat, heat: state.heat || 'P', mode: state.mode || 'TOAST',
        temperature: fromC(state.targetC ?? toC(Number($('set-temperature').value) || 165, selectedUnit), state.unit),
        seconds: state.timer || 1200});
    }
    if (state.temperatureC !== null) {
      history.push({at: now(), c: state.temperatureC}); history = history.filter(point => now() - point.at <= 360000).slice(-181);
    }
    render();
  }
}

function faultDescription(s) {
  const key = s.fault === 'ADC_OR_SENSOR' ? s.sensorDetail : s.fault;
  const details = {
    ADC_OR_SENSOR: 'A temperature measurement failed. Check the probe connection and read diagnostics.',
    ADC_CHECKSUM: 'The oven could not verify a temperature reading from its ADC.',
    ADC_READY_TIMEOUT: 'The temperature ADC did not provide a fresh reading in time.',
    ADC_REFERENCE: 'The temperature ADC reported a reference-voltage problem.',
    ADC_RESET: 'The temperature ADC unexpectedly reset.',
    ADC_RAIL: 'The sensor signal reached the ADC measurement limit.',
    COLD_JUNCTION_RANGE: 'The logger’s internal temperature reading is outside its valid range.',
    THERMOCOUPLE_RANGE: 'The probe temperature reading is outside its valid range.',
    CONFIGURE_HEATER_GPIO: 'The oven’s heater output pin needs to be configured in its firmware.',
    BLE_DISCONNECTED: 'The Bluetooth connection was lost. Heating stopped. Clear this fault before restarting.',
    SENSOR_STALE: 'Temperature readings stopped updating. Heating stopped.',
    OVER_TEMPERATURE: 'The oven exceeded a temperature limit. Allow it to cool and check the cause.',
    PREHEAT_TIMEOUT: 'The oven did not reach its target within the 15-minute preheat limit.',
    NO_HEAT_RESPONSE: 'The oven did not warm as expected. Check the heater and probe.',
    CONTROL_TIMING: 'The controller detected a timing problem and stopped heating.',
    COMMAND_OVERFLOW: 'The controller received too much command data. Clear this fault before restarting.',
  };
  return details[key] || `The oven reported ${key.replaceAll('_', ' ').toLowerCase()}. Check the controller before restarting.`;
}
function temperatureText(c) { return c === null || !Number.isFinite(c) ? '—' : `${fromC(c, selectedUnit).toFixed(1)}°${selectedUnit}`; }
function renderTrend() {
  if (history.length < 2) { $('trend-path').setAttribute('d', ''); $('trend-period').textContent = 'Waiting for readings'; $('trend-low').textContent='—'; $('trend-high').textContent='—'; return; }
  const values = history.map(point => fromC(point.c, selectedUnit));
  const min = Math.min(...values), max = Math.max(...values), spread = Math.max(2, max - min);
  const duration = Math.max(1, history.at(-1).at - history[0].at);
  $('trend-path').setAttribute('d', history.map((point, i) => `${i ? 'L' : 'M'}${((point.at - history[0].at) / duration * 440).toFixed(1)},${(88 - (values[i] - min + (spread - (max - min)) / 2) / spread * 76).toFixed(1)}`).join(' '));
  $('trend-low').textContent = `${min.toFixed(1)}°${selectedUnit}`;
  $('trend-high').textContent = `${max.toFixed(1)}°${selectedUnit}`;
  $('trend-period').textContent = duration < 60000 ? 'Last minute' : `Last ${Math.ceil(duration / 60000)} minutes`;
}
function render() {
  const age = lastStatusAt ? now() - lastStatusAt : Infinity;
  const fresh = connected && state && age < 7000;
  let draft = null, validation = '';
  try { draft = readDraft(); } catch (error) { validation = error.message; }
  const active = Boolean(state?.on && connected);
  const fault = fresh && state.fault !== 'NONE';
  $('connection-title').textContent = connecting ? 'Choose your oven' : demo ? 'Demo oven' : connected ? (device?.name || 'AnabitOven') : 'Your oven, connected.';
  $('connection-text').textContent = connecting ? 'Select AnabitOven in the Bluetooth list.' : demo ? 'Simulated readings and controls.' : connected ? (fresh ? 'Bluetooth connected · live readings' : 'Connected · waiting for fresh status') : 'Connect to AnabitOven over Bluetooth.';
  $('connect').textContent = connecting ? 'Connecting…' : connected && !demo ? 'Connected' : demo ? 'Connect real oven' : 'Connect';
  $('connect').disabled = connecting || (connected && !demo);
  $('connect').hidden = connected && !demo;
  $('disconnect').hidden = !connected;
  $('demo-banner').hidden = !demo;
  $('demo').disabled = connected || connecting;
  $('temperature').textContent = fresh && state.temperatureC !== null ? fromC(state.temperatureC, selectedUnit).toFixed(1) : '—';
  $('temperature-unit').textContent = `°${selectedUnit}`;
  $('target').textContent = temperatureText(state?.targetC ?? null);
  $('peak').textContent = temperatureText(state?.peakC ?? null);
  $('duty').textContent = fresh ? `${state.duty.toFixed(0)}%` : '—';
  $('power-fill').style.width = fresh ? `${state.duty}%` : '0%';
  $('heater-label').textContent = fresh && active ? (state.heater ? 'Heater powered' : 'Heater resting') : 'Heating power';
  $('reading-age').textContent = !connected ? 'Live readings appear after connecting.' : !fresh ? 'Readings are not current. Refresh or reconnect.' : state.temperatureC === null ? 'Temperature unavailable. Check the probe and diagnostics.' : demo ? 'Demo readings · no hardware connected' : `Updated ${Math.floor(age / 1000)}s ago · live oven status`;
  const phase = $('phase'); phase.className = 'phase';
  if (!fresh) phase.textContent = connected ? 'Awaiting status' : 'Not connected';
  else if (fault) { phase.textContent = 'Fault'; phase.classList.add('fault'); }
  else if (state.on && state.preheating) { phase.textContent = 'Preheating'; phase.classList.add('preheat'); }
  else if (state.on) { phase.textContent = 'At temperature'; phase.classList.add('holding'); }
  else phase.textContent = 'Standby';
  const remaining = fresh ? Math.max(0, state.remaining - (state.on && state.timerRunning ? Math.floor(age / 1000) : 0)) : null;
  $('remaining').textContent = remaining === null ? '—:—' : timeText(state.on ? remaining : state.timer || draft?.seconds || 0);
  $('timer-state').textContent = !fresh ? 'Ready when you are' : state.on ? (state.timerRunning ? 'Timer running' : 'Waiting for temperature') : state.reason === 'TIMER_DONE' ? 'Timer complete' : 'Oven is off';
  $('timer-note').textContent = !fresh ? 'Choose your temperature and timer below.' : state.on && !state.timerRunning ? `Starts at ${temperatureText(state.targetC)}.` : state.on && state.preheating ? 'Preheat is included in this countdown.' : state.on ? 'The oven will stop when time is up.' : 'Start applies your settings and arms a new timer.';
  $('fault-card').hidden = !fresh || (!fault && !state.commandError);
  $('fault-title').textContent = fault ? 'Oven stopped with a fault' : 'Controller message';
  $('fault-text').textContent = fault ? faultDescription(state) : 'A command was rejected. Clear the message while the oven is off.';
  $('clear').disabled = !fresh || busy || active || state.temperatureC === null || state.temperatureC >= 250;
  $('settings-fields').disabled = active || busy || connecting;
  const oldFirmware = Boolean(connected && state && !state.supportsHeatProfile);
  const oldModeFirmware = Boolean(connected && state && !state.supportsCookingMode);
  $('mode-fields').hidden = oldModeFirmware; $('mode-fields').disabled = oldModeFirmware;
  const modeLabels = {TOAST:'Toast · both elements · top probe', BAKE:'Bake · bottom element · bottom probe', BROIL:'Broil · top element · top probe'};
  $('mode-note').textContent = oldModeFirmware ? 'Update the oven sketch to enable Bake and Broil.' : modeLabels[draft?.mode || 'TOAST'];
  $('active-mode').textContent = fresh ? (state.supportsCookingMode ? modeLabels[state.mode] : 'Toast · legacy controller') : 'Selected probe readings appear after connecting.';
  $('profile-fields').hidden = oldFirmware;
  $('profile-fields').disabled = oldFirmware;
  $('profile-note').textContent = oldFirmware ? 'Update the oven sketch to enable heating profiles. Existing controls still work.' :
    draft?.heat === 'F' ? 'Fast preheat prioritizes warmup speed. Expect a higher temperature peak.' : 'Precision prioritizes a gentler approach. Preheat may take longer.';
  $('settings-lock').textContent = active ? 'Locked while oven is on' : busy ? 'Sending to oven…' : 'Applied when you start';
  $('unit-c').setAttribute('aria-pressed', String(selectedUnit === 'C'));
  $('unit-f').setAttribute('aria-pressed', String(selectedUnit === 'F'));
  $('input-unit').textContent = `°${selectedUnit}`;
  $('set-temperature').min = cleanNumber(fromC(30, selectedUnit)); $('set-temperature').max = cleanNumber(fromC(250, selectedUnit));
  $('range-note').textContent = validation || `${cleanNumber(fromC(30, selectedUnit))}–${cleanNumber(fromC(250, selectedUnit))}°${selectedUnit} · up to 4 hours`;
  $('start').disabled = !fresh || busy || active || fault || !draft || state.temperatureC === null || state.testOnly;
  $('start').textContent = busy ? 'Working…' : active ? 'Oven running' : '▶  Start oven';
  $('stop').disabled = !connected || connecting;
  $('refresh').disabled = !connected || busy || connecting;
  $('diagnostics').disabled = !connected || busy || connecting;
  $('disconnect').disabled = !connected || connecting;
  renderTrend();
}

async function withOperation(action) {
  if (!session || busy) return;
  const token = ++operationVersion, current = session;
  busy = true; render();
  const send = async command => { if (token !== operationVersion || current !== session) throw aborted(); return current.send(command); };
  try { await action(send, token); } catch (error) { if (token === operationVersion) failure(error); }
  finally { if (token === operationVersion) { busy = false; render(); } }
}
async function startOven() {
  let draft;
  try { draft = readDraft(); } catch (error) { failure(error); return; }
  draftDirty = true; persistDraft();
  await withOperation(async send => {
    const latest = parseStatus(await send('STATUS'));
    if (latest.on) throw new Error('The oven is already running.');
    if (latest.fault !== 'NONE') throw new Error('Clear the oven fault before starting.');
    if (latest.testOnly) throw new Error('This firmware is in measurement-only mode. Heating is disabled.');
    if (!latest.supportsCookingMode && latest.temperatureC === null) throw new Error('A valid temperature reading is required before starting.');
    for (const command of setupCommands(draft, {supportsHeatProfile:latest.supportsHeatProfile, supportsCookingMode:latest.supportsCookingMode})) await send(command);
    await waitForSelectedTemperature(send, draft.mode);
    await send('ON'); await send('STATUS');
    message(demo ? 'Demo run started. No oven is connected.' : 'Oven started.');
  });
}
async function stopOven() {
  if (!session) return;
  const token = ++operationVersion, current = session;
  busy = true; render();
  try {
    await current.stop();
    if (token !== operationVersion || current !== session) throw aborted();
    message(demo ? 'Demo oven stopped.' : 'Stop confirmed. Heating is off.');
    await current.send('STATUS');
  } catch (error) { if (token === operationVersion) failure(error); }
  finally { if (token === operationVersion) { busy = false; render(); } }
}
async function holdScreen() {
  try { if (connected && document.visibilityState === 'visible' && !wakeLock) wakeLock = await navigator.wakeLock?.request('screen');
    wakeLock?.addEventListener('release', () => { wakeLock = null; }); } catch { /* supported browsers may deny for battery/settings */ }
}
function cleanup(text = '') {
  connectionVersion++; operationVersion++; busy = false; connecting = false; connected = false; pollPending = false;
  const oldDevice = device;
  oldDevice?.removeEventListener('gattserverdisconnected', deviceDisconnected);
  if (notifyCharacteristic && notifyHandler) notifyCharacteristic.removeEventListener('characteristicvaluechanged', notifyHandler);
  session?.close(); session = null;
  device = null; notifyCharacteristic = null; notifyHandler = null;
  if (oldDevice?.gatt.connected) oldDevice.gatt.disconnect();
  demo = false; demoBoard = null; state = null; lastStatusAt = 0; history = [];
  wakeLock?.release().catch(() => {}); wakeLock = null;
  if (text) message(text, true);
  render();
}
function disconnectMessage() {
  return state?.disconnectContinues ? 'Bluetooth disconnected. Any active oven run continues with its timer and temperature control. Reconnect for live status, or stop the oven using its physical power control.' : 'Bluetooth disconnected. Reconnect to check the oven. Older firmware may stop heating on disconnect.';
}
function deviceDisconnected(event) { if (event?.target && event.target !== device) return; cleanup(disconnectMessage()); }
async function connect() {
  if (connecting || (connected && !demo)) return;
  if (!navigator.bluetooth || !window.isSecureContext) { message('Use Chrome on Android and open the HTTPS app address to connect over Bluetooth.', true); return; }
  if (demo) cleanup();
  const token = ++connectionVersion;
  const isCurrent = () => token === connectionVersion;
  const check = () => { if (!isCurrent()) throw aborted(); };
  connecting = true; message(''); render();
  try {
    const selected = await navigator.bluetooth.requestDevice({filters: [{namePrefix: 'AnabitOven'}], optionalServices: [UUID.service]});
    check(); device = selected;
    device.addEventListener('gattserverdisconnected', deviceDisconnected);
    const server = await selected.gatt.connect(); check();
    const service = await server.getPrimaryService(UUID.service); check();
    const rx = await service.getCharacteristic(UUID.rx); check();
    const tx = await service.getCharacteristic(UUID.tx); check();
    notifyCharacteristic = tx;
    const link = new UARTSession(bytes => { check(); return rx.writeValueWithResponse ? rx.writeValueWithResponse(bytes) : rx.writeValue(bytes); }, lineReceived);
    session = link;
    notifyHandler = event => {
      if (!isCurrent() || session !== link) return;
      try { link.feed(event.target.value); } catch (error) { failure(error); }
    };
    tx.addEventListener('characteristicvaluechanged', notifyHandler);
    await tx.startNotifications(); check();
    // Keep connecting=true so polling and controls cannot race the handshake.
    connected = true; history = []; logs = []; render();
    await synchronizeStatus(link, async()=>{
      check(); message('Bluetooth connected. Retrying live status…');
      try { await tx.stopNotifications(); } catch { check(); }
      check(); await tx.startNotifications(); check();
    }, isCurrent);
    check(); connecting = false; await holdScreen(); check();
    message(state?.on ? 'Reconnected to the running oven. Timer and settings are unchanged.' : 'Connected. Your oven is ready to control.');
  } catch (error) { if (isCurrent()) { cleanup(); failure(error); } }
  if (isCurrent()) render();
}

// Explicit, entirely local demo. It never scans for or controls a BLE device.
function launchDemo() {
  if (connected || connecting) return;
  demoBoard = {c:72.4, target:165, peak:72.4, unit:'C', preheat:'IN', heat:'P', mode:'TOAST', timer:1200, on:false, elapsed:0, ready:false, armed:false};
  let buffer = '';
  const link = new UARTSession(async bytes => {
    buffer += new TextDecoder().decode(bytes);
    if (!buffer.includes('\n')) return;
    const command = buffer.trim(); buffer = '';
    const b = demoBoard; if (!b) return;
    let response;
    if (command === 'STATUS') {
      const u=b.unit, t=n=>fromC(n,u).toFixed(2), remaining=b.on?Math.max(0,b.timer-Math.floor(b.elapsed)):0;
      response=`STATUS temp_${u}=${t(b.c)} set_${u}=${t(b.target)} peak_${u}=${t(b.peak)} timer_s=${b.timer} timer_armed=${b.armed?1:0} remaining_s=${remaining} disconnect_policy=CONTINUE ph=${b.preheat} heat=${b.heat} mode=${b.mode} sensor=${b.mode==='BAKE'?'BOTTOM':'TOP'} top_heater=${b.on&&b.c<b.target&&b.mode!=='BAKE'?1:0} bottom_heater=${b.on&&b.c<b.target&&b.mode!=='BROIL'?1:0} preheating=${b.on&&!b.ready?1:0} timer_running=${b.on&&(b.ready||b.preheat==='IN')?1:0} on=${b.on?1:0} heater=${b.on&&b.c<b.target?1:0} duty_pct=${b.on?(b.ready?25:(b.heat==='F'?100:65)):0} fault=NONE sensor_detail=NONE cmd_error=0 reason=${b.on?'RUNNING':'USER_OFF'}`;
    } else if (command.startsWith('SET U ')) { b.unit=command.at(-1); response=`OK ${command}`; }
    else if (command.startsWith('SET PH ')) { b.preheat=command.slice(7); response=`OK ${command}`; }
    else if (command.startsWith('SET M ')) { b.mode=command.slice(6); b.peak=b.c; response=`OK ${command}`; }
    else if (command.startsWith('SET H ')) { b.heat=command.slice(6); response=`OK ${command}`; }
    else if (command.startsWith('TMP ')) { b.target=toC(Number(command.slice(4)),b.unit); response=`OK TMP ${command.slice(4)} ${b.unit}`; }
    else if (command.startsWith('TMR ')) { b.timer=Number(command.slice(4)); b.armed=true; response=`OK TMR ${b.timer} s`; }
    else if (command==='ON') { b.on=true; b.ready=b.c>=b.target; b.elapsed=0; b.peak=b.c; response='OK ON; timer started'; }
    else if (command==='OFF') { b.on=false; b.armed=false; response='OK OFF'; }
    else if (command==='CLR') response='OK CLR';
    else if (command==='ADC') response='ADC demo=1; no hardware diagnostics available';
    else response='ERR unsupported demo command';
    setTimeout(()=>{ const text=new TextEncoder().encode(response+'\n'); for(let i=0;i<text.length;i+=20)link.feed(text.slice(i,i+20)); },60);
  },lineReceived);
  session=link; demo=true; connected=true; history=[]; logs=[];
  link.send('STATUS').catch(failure); message(''); render();
}

$('connect').addEventListener('click', connect);
$('start').addEventListener('click', startOven);
$('stop').addEventListener('click', stopOven);
$('refresh').addEventListener('click',()=>withOperation(async send=>{await send('STATUS'); message('Status refreshed.');}));
$('diagnostics').addEventListener('click',()=>withOperation(async send=>{await send('ADC');}));
$('clear').addEventListener('click',()=>withOperation(async send=>{await send('CLR'); await send('STATUS'); message('Controller fault/message cleared.');}));
$('disconnect').addEventListener('click',()=>cleanup(disconnectMessage()));
$('demo').addEventListener('click', launchDemo);
$('exit-demo').addEventListener('click',()=>{cleanup(); message('Demo closed. Connect to your oven when ready.');});
$('dismiss-message').addEventListener('click',()=>message(''));
for (const id of ['set-temperature','minutes','seconds']) $(id).addEventListener('input',()=>{draftDirty=true; persistDraft(); render();});
for (const input of document.querySelectorAll('input[name=preheat], input[name=heat], input[name=mode]')) input.addEventListener('change',()=>{draftDirty=true; persistDraft(); render();});
for (const unit of ['C','F']) $('unit-'+unit.toLowerCase()).addEventListener('click',()=>{
  if (selectedUnit===unit) return;
  const old = Number($('set-temperature').value), c=toC(old,selectedUnit);
  selectedUnit=unit; $('set-temperature').value=Number.isFinite(c)?cleanNumber(fromC(c,unit)):'';
  draftDirty=true; persistDraft(); render();
});
window.addEventListener('beforeinstallprompt',event=>{event.preventDefault(); installPrompt=event; $('install').hidden=false;});
$('install').addEventListener('click',async()=>{if(!installPrompt)return; await installPrompt.prompt(); await installPrompt.userChoice; installPrompt=null; $('install').hidden=true;});
document.addEventListener('visibilitychange',()=>{if(document.visibilityState==='visible'){holdScreen(); if(session&&!session.busy&&!busy)session.send('STATUS').catch(failure);}});
window.addEventListener('online',()=>{if('serviceWorker' in navigator)navigator.serviceWorker.register('./sw.js',{updateViaCache:'none'}).catch(()=>{});});
if ('serviceWorker' in navigator) navigator.serviceWorker.register('./sw.js',{updateViaCache:'none'}).catch(()=>{});
$('browser-note').hidden = Boolean(navigator.bluetooth && window.isSecureContext);
setInterval(()=>{
  if(demoBoard?.on){const b=demoBoard; b.c=Math.min(b.target,b.c+1.4); b.peak=Math.max(b.peak,b.c); if(b.c>=b.target)b.ready=true;
    if(b.ready||b.preheat==='IN')b.elapsed+=1; if(b.elapsed>=b.timer){b.on=false;b.armed=false;}}
  render();
},1000);
setInterval(async()=>{
  if(!session||!connected||connecting||busy||pollPending||session.busy||document.visibilityState!=='visible')return;
  pollPending=true;
  try{await session.send('STATUS');}catch(error){if(error.name!=='AbortError')failure(error);}finally{pollPending=false;render();}
},2000);
render();

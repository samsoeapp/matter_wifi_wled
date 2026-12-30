// Settings page: status of the chip, WiFi, pairing, log level and PIN

const METRICS_INTERVAL_MS = 3000;
let metricsTimer = null;

const settingsOpen = () => location.hash === '#settings';

// ---- Showing the page ----

async function showPage() {
  clearTimeout(metricsTimer);
  byId('homePage').hidden = settingsOpen();
  byId('settingsPage').hidden = true;
  if (!settingsOpen()) return stopLogRefresh();
  try {
    fillSettings(await getJson('/api/settings'));
    byId('settingsPage').hidden = false;
    window.scrollTo(0, 0);
    showPairing();
    refreshMetrics();
  } catch (e) {
    location.hash = '';
    if (!(e instanceof CancelledError)) showToast(e.message);
  }
}

function fillSettings(s) {
  byId('firmwareVersion').textContent = 'Version ' + s.version + ', built ' + s.built;
  byId('boardInfo').textContent = s.chip + ', ' + s.flashSize / 1048576 + ' MB flash, ' + s.mac;
  byId('newSSID').value = s.network;
  byId('hotspotHint').textContent = "If the bridge can't connect, it opens the hotspot " + s.hotspotName +
    ' with password ' + s.hotspotPassword + '. Join it to correct the network.';
  byId('logLevel').value = s.logLevel;
  byId('defaultPin').hidden = !s.defaultPin;
}

// ---- Metrics ----

function formatSize(bytes) {
  return bytes < 1048576 ? Math.round(bytes / 1024) + ' KB' : (bytes / 1048576).toFixed(1) + ' MB';
}

function formatDuration(seconds) {
  const days = Math.floor(seconds / 86400);
  const hours = Math.floor(seconds / 3600) % 24;
  const minutes = Math.floor(seconds / 60) % 60;
  if (days) return plural(days, 'day', 'days') + ', ' + hours + ' h';
  return hours ? hours + ' h ' + minutes + ' min' : minutes + ' min';
}

function describeSignal(rssi) {
  const quality = rssi >= -60 ? 'Strong' : rssi >= -70 ? 'Good' : rssi >= -80 ? 'Weak' : 'Very weak';
  return quality + ' (' + rssi + ' dBm)';
}

function meter(name, percent, detail, isTight) {
  return el('li', { className: isTight ? 'meter tight' : 'meter' },
    el('div', { className: 'meter-label' }, el('span', {}, name), el('span', {}, percent + '%')),
    el('div', { className: 'meter-track' }, el('div', { className: 'meter-fill', style: 'width:' + percent + '%' })),
    el('span', { className: 'detail' }, detail));
}

function usageMeter(name, used, total, detail) {
  const percent = Math.round(100 * used / total);
  return meter(name, percent, detail, percent >= 90);
}

function memoryMeter(name, m) {
  return usageMeter(name, m.total - m.free, m.total,
    formatSize(m.free) + ' free, never less than ' + formatSize(m.lowest));
}

function renderMetrics(m) {
  const meters = m.cpu.load.map((load, core) =>
    meter(m.cpu.load.length > 1 ? 'Processor core ' + (core + 1) : 'Processor', load, m.cpu.mhz + ' MHz', load >= 90));
  meters.push(memoryMeter('Memory', m.memory));
  if (m.extraMemory) meters.push(memoryMeter('Extra memory (PSRAM)', m.extraMemory));
  if (m.settings) {
    meters.push(usageMeter('Settings storage (NVS)', m.settings.used, m.settings.total,
      m.settings.used + ' of ' + m.settings.total + ' entries used'));
  }
  meters.push(usageMeter('Firmware storage', m.firmware.used, m.firmware.total,
    formatSize(m.firmware.used) + ' of ' + formatSize(m.firmware.total)));
  byId('meters').replaceChildren(...meters);

  const facts = [['Running for', formatDuration(m.uptime)], ['Last start', m.restartReason]];
  if (m.temperature !== undefined) facts.push(['Chip temperature', m.temperature + ' °C']);
  if (m.signal !== undefined) facts.push(['WiFi signal', describeSignal(m.signal)]);
  byId('facts').replaceChildren(...facts.map(([name, value]) =>
    el('div', {}, el('dt', {}, name), el('dd', {}, value))));
}

async function refreshMetrics() {
  try {
    renderMetrics(await getJson('/api/metrics'));
  } catch (e) {
    if (e instanceof CancelledError) return;  // the next visit asks for the PIN again
  }
  clearTimeout(metricsTimer);
  if (settingsOpen()) metricsTimer = setTimeout(refreshMetrics, METRICS_INTERVAL_MS);
}

// ---- WiFi ----

function connectTo(nameId, passwordId) {
  return attempt(async () => {
    const ssid = byId(nameId).value;
    const password = byId(passwordId).value;
    if (ssid && !password && !confirm('Connect to ' + ssid + ' without a password?')) return;
    await post('/api/wifi', { ssid, password });
    showToast('Saved. The bridge restarts and connects to ' + ssid + '.');
  });
}

// ---- Pairing ----

function pairingCodes(codes) {
  return [pairingQr(codes.qrPayload), el('p', { className: 'code' }, codes.pairingCode)];
}

// An iPhone also stores the bridge in Apple Keychain, which never stays connected
function describeStoredPairing(home) {
  return el('li', { className: 'home stored' },
    el('span', {}, home.app + ' (used by your iPhone)'),
    el('span', { className: 'detail' }, 'No connection needed'));
}

function describeHome(home) {
  if (!home.staysConnected) return describeStoredPairing(home);
  return el('li', { className: 'home' },
    el('span', { className: home.connected ? 'dot on' : 'dot' }),
    el('span', {}, home.app + (home.label ? ' (' + home.label + ')' : '')),
    el('span', { className: 'detail' }, home.connected ? 'Connected' : 'Not connected right now'));
}

// Also called when the bridge reports a change
async function showPairing() {
  const homes = bridgeStatus.homes || [];
  byId('homeList').replaceChildren(...(homes.length
    ? homes.map(describeHome)
    : [el('li', { className: 'detail' }, 'Not paired with a smart home app yet.')]));
  byId('pairButton').textContent = homes.length ? 'Pair another app' : 'Pair';
  byId('pairButton').hidden = !!bridgeStatus.pairingOpen;
  byId('unpairButton').hidden = !homes.length;
  byId('pairingNow').hidden = !bridgeStatus.pairingOpen;
  if (!bridgeStatus.pairingOpen || byId('settingsCodes').childElementCount) return;
  await attempt(async () => {
    byId('settingsCodes').replaceChildren(...pairingCodes(await getJson('/api/pairing')));
  });
}

function startPairing() {
  return attempt(async () => {
    await post('/api/pairing');
    showToast('The bridge can be paired during the next 15 minutes');
  });
}

// ---- Log level and PIN ----

function saveLogLevel() {
  return attempt(async () => {
    await post('/api/settings', { logLevel: Number(byId('logLevel').value) });
    showToast('Log level saved');
  });
}

function changePin() {
  return attempt(async () => {
    const pin = byId('newPin').value;
    if (!/^\d{4,8}$/.test(pin)) throw new Error('A PIN has 4 to 8 digits');
    if (pin !== byId('repeatPin').value) throw new Error("The two PINs aren't the same");
    await post('/api/settings', { pin });
    sessionStorage.setItem(PIN_KEY, pin);
    byId('newPin').value = byId('repeatPin').value = '';
    byId('defaultPin').hidden = pin !== '0000';
    showToast('PIN changed');
  });
}

function lockSettings() {
  sessionStorage.removeItem(PIN_KEY);
  location.hash = '';
}

window.addEventListener('hashchange', showPage);

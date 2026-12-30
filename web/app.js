// Overview: status, the list of WLED devices, and live updates from the bridge

let config = { lights: [], maxLights: 16, maxSharedLights: 16, maxPresets: 8 };
let bridgeStatus = {};

// Build an element. Text always goes in as text, never as HTML.
function el(tag, props = {}, ...children) {
  const node = document.createElement(tag);
  for (const [key, value] of Object.entries(props)) {
    if (key in node) node[key] = value;
    else node.setAttribute(key, value);
  }
  node.append(...children);
  return node;
}

function plural(count, one, many) {
  return count + ' ' + (count === 1 ? one : many);
}

// ---- Status ----

function describeHomes(s) {
  if (!s.matterRunning) return 'Waiting for Matter';
  const apps = s.homes.filter(home => home.staysConnected);
  if (!apps.length) return 'Not paired yet';
  return apps.map(home => home.app + (home.connected ? '' : ' (not connected)')).join(', ');
}

function setStatus(id, text, isGood) {
  byId(id).textContent = text;
  byId(id).className = isGood ? 'good' : 'bad';
}

function applyStatus(s) {
  bridgeStatus = s;
  const online = !s.apMode && s.wifi !== 'Not connected';
  setStatus('wifiStatus', s.apMode ? 'Hotspot for setup' : s.wifi, online);
  setStatus('matterStatus', s.matterRunning ? 'Running' : s.lightCount ? 'Starting or nothing shared' : 'Starts with your first device', s.matterRunning);
  setStatus('homeStatus', describeHomes(s), s.homes.some(home => home.connected));

  byId('wifiSetup').hidden = !s.apMode;
  byId('notShared').hidden = !s.notShared;
  byId('notShared').textContent = 'The bridge is short on memory, so ' +
    plural(s.notShared, 'item is', 'items are') + ' missing in your smart home app. Share fewer segments or presets.';
  showFirstPairing(s);
  if (settingsOpen()) showPairing();
}

// Only until the first app is paired. After that it is in the settings.
function showFirstPairing(s) {
  byId('pairingCard').hidden = !s.pairingCode;
  if (!s.pairingCode) return;
  byId('pairingOpen').hidden = !s.pairingOpen;
  byId('pairingClosed').hidden = s.pairingOpen;
  if (s.pairingOpen && !byId('firstCodes').childElementCount) {
    byId('firstCodes').replaceChildren(...pairingCodes(s));
  }
}

async function loadStatus() {
  try {
    applyStatus(await getJson('/api/status'));
  } catch(e) {
    setStatus('wifiStatus', 'No connection to the bridge', false);
  }
}

// ---- Configuration ----

async function loadConfig() {
  try {
    config = await getJson('/api/config');
    renderLights();
  } catch(e) {
    byId('lightList').replaceChildren(
      el('p', { className: 'empty' }, 'Could not load your WLED devices. Reload the page to try again.'));
  }
}

// Store a new list of devices. Throws with a message for the user.
async function saveLights(lights) {
  await post('/api/config', { lights });
  await loadConfig();
}

// ---- List of devices ----

function deviceUrl(light) {
  return 'http://' + light.wledHost + ':' + (light.wledPort || 80);
}

function describeShared(light) {
  const shared = [];
  if (light.shareLamp) shared.push('Whole lamp');
  if (light.segments.length) shared.push(plural(light.segments.length, 'segment', 'segments'));
  if (light.presets.length) shared.push(plural(light.presets.length, 'preset', 'presets'));
  return shared.length ? shared.join(', ') : 'Hidden from your smart home app';
}

function renderLight(light, index) {
  return el('li', { className: 'device' },
    el('span', { className: 'swatch', id: 'swatch-' + index }),
    el('div', { className: 'device-info' },
      el('div', { className: 'device-name' }, light.name,
        el('span', { className: 'badge', id: 'badge-' + index, hidden: true }, 'Offline')),
      el('div', { className: 'detail' }, describeShared(light)),
      el('a', { className: 'detail', href: deviceUrl(light), target: '_blank', rel: 'noopener' }, 'Open WLED')),
    el('button', { className: 'btn', 'aria-label': 'Set up ' + light.name, onclick: () => openEditor(index) }, 'Set up'));
}

function renderLights() {
  const count = config.lights.length;
  byId('addButton').disabled = count >= config.maxLights;
  byId('lightList').replaceChildren(...(count
    ? config.lights.map(renderLight)
    : [el('li', { className: 'empty' }, 'No WLED devices yet. Add one to use it in your smart home app.')]));
  applyLightStates(lastStates);
}

// A dimmed lamp stays recognizable: at its real brightness it would look off
const DARKEST_SWATCH = 110;

function swatchColor(l) {
  const channels = [l.r, l.g, l.b].map(value => value + (l.w || 0));
  const brightest = Math.max(...channels, 1);
  const scale = Math.min(255, Math.max(brightest, DARKEST_SWATCH)) / brightest;
  return 'rgb(' + channels.map(value => Math.round(value * scale)).join() + ')';
}

let lastStates = { lights: [] };

function applyLightStates(data) {
  lastStates = data;
  (data.lights || []).forEach((l, i) => {
    const swatch = byId('swatch-' + i);
    if (!swatch) return;
    swatch.style.background = l.on ? swatchColor(l) : '';
    byId('badge-' + i).hidden = l.reachable !== false;
  });
}

async function loadLightStates() {
  try {
    applyLightStates(await getJson('/api/lights/state'));
  } catch(e) { /* the next poll tries again */ }
}

// ---- Live updates, with polling when the event stream isn't available ----

function pollStatus() {
  loadStatus().finally(() => setTimeout(pollStatus, 5000));
}

function pollLightStates() {
  loadLightStates().finally(() => setTimeout(pollLightStates, 2000));
}

function startEvents() {
  const events = new EventSource('/api/events');
  events.addEventListener('status', e => applyStatus(JSON.parse(e.data)));
  events.addEventListener('lightstate', e => applyLightStates(JSON.parse(e.data)));
  events.onerror = () => {
    // It reconnects by itself, unless the browser gave up
    if (events.readyState !== EventSource.CLOSED) return;
    pollStatus();
    pollLightStates();
  };
}

Promise.all([loadStatus(), loadConfig()]).then(() => {
  checkUsageReport();
  startEvents();
  showPage();
});

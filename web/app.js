// Overview: status, the list of WLED devices, and live updates from the bridge

let config = { lights: [], maxLights: 16, maxSharedLights: 16, maxPresets: 8 };
let isApMode = false;

const byId = id => document.getElementById(id);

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

let toastTimer = null;
function showToast(text) {
  const toast = byId('toast');
  toast.textContent = text;
  toast.classList.add('active');
  clearTimeout(toastTimer);
  toastTimer = setTimeout(() => toast.classList.remove('active'), 5000);
}

// ---- Status ----

function applyStatus(s) {
  byId('wifiStatus').textContent = s.wifi || 'Unknown';
  byId('matterStatus').textContent = s.matter || 'Unknown';
  isApMode = s.apMode || false;
  byId('wifiSetup').hidden = !isApMode;
  byId('pairingCard').hidden = !s.pairingCode;
  if (!s.pairingCode) return;
  byId('pairingCode').textContent = s.pairingCode;
  if (s.qrPayload) {
    const link = byId('qrLink');
    link.href = 'https://api.qrserver.com/v1/create-qr-code/?size=300x300&data=' + encodeURIComponent(s.qrPayload);
    link.textContent = s.qrPayload;
  }
}

async function loadStatus() {
  try {
    const r = await fetch('/api/status');
    applyStatus(await r.json());
  } catch(e) {
    byId('wifiStatus').textContent = 'No connection to the bridge';
  }
}

// ---- Configuration ----

async function loadConfig() {
  try {
    const r = await fetch('/api/config');
    config = await r.json();
    renderLights();
  } catch(e) {
    byId('lightList').replaceChildren(
      el('p', { className: 'empty' }, 'Could not load your WLED devices. Reload the page to try again.'));
  }
}

// Store a new list of devices. Throws with a message for the user.
async function saveLights(lights) {
  const r = await fetch('/api/config', {
    method: 'POST',
    headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify({ lights })
  });
  if (!r.ok) {
    const problem = await r.json().catch(() => ({}));
    throw new Error(problem.error || 'The bridge did not accept the settings');
  }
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
  byId('lightCountStatus').textContent = count;
  byId('addButton').disabled = count >= config.maxLights;
  byId('lightList').replaceChildren(...(count
    ? config.lights.map(renderLight)
    : [el('li', { className: 'empty' }, 'No WLED devices yet. Add one to use it in your smart home app.')]));
  applyLightStates(lastStates);
}

let lastStates = { lights: [] };

function applyLightStates(data) {
  lastStates = data;
  (data.lights || []).forEach((l, i) => {
    const swatch = byId('swatch-' + i);
    if (!swatch) return;
    const channel = value => Math.min(255, value + (l.w || 0));
    swatch.style.background = l.on ? 'rgb(' + [l.r, l.g, l.b].map(channel).join() + ')' : '';
    byId('badge-' + i).hidden = l.reachable !== false;
  });
}

async function loadLightStates() {
  try {
    const r = await fetch('/api/lights/state');
    applyLightStates(await r.json());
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
});

// Dialog to choose what of a WLED device appears in the smart home app

const NAME_LENGTH = 32;

const BEHAVIOURS = [
  { key: 'keepEffect', title: 'Keep the effect when picking a color',
    help: 'The running effect takes over the new color. Turned off, a new color makes the light solid.' },
  { key: 'instantOn', title: 'Switch on right away',
    help: 'The light responds a little faster. A scene that also sets the brightness may first show the old brightness for a moment.' },
  { key: 'keepPreset', title: 'Keep preset switches on when dimming',
    help: 'A preset switch stays on until the effect or color changes. Turned off, it follows WLED, which leaves a preset after any change.' },
  { key: 'liveUpdates', title: 'Live updates',
    help: 'Changes made in WLED show up right away. Turn this off if WLED becomes slow or its own page stops connecting. The bridge then checks every 1.5 seconds.' },
];

const DEFAULTS = { shareLamp: true, keepEffect: false, instantOn: true, keepPreset: true, liveUpdates: true };

// What the dialog is editing. index is -1 for a new device. Segments and
// presets are rows: { id, wledName, detail, on, name, sharedName, ep }. sharedName
// is the name it already has in the smart home app, empty if it isn't there yet.
let editor = null;

function newDevice() {
  return { name: '', type: 'RGB', wledHost: '', wledPort: 80, mac: '', segments: [], presets: [], ...DEFAULTS };
}

function openEditor(index) {
  const light = index >= 0 ? structuredClone(config.lights[index]) : newDevice();
  editor = { index, light, segments: savedRows(light.segments), presets: savedRows(light.presets), nameTouched: index >= 0 };

  byId('editorTitle').textContent = index >= 0 ? light.name : 'Add a WLED device';
  byId('findSection').hidden = index >= 0;
  byId('shareSection').hidden = index < 0;
  byId('behaviourSection').hidden = index < 0;
  byId('deleteButton').hidden = index < 0;
  byId('connection').open = false;
  byId('discoveryResults').replaceChildren();
  byId('manualHost').value = '';
  showEditorError('');
  fillConnection();
  renderShared();
  renderBehaviours();
  byId('editor').showModal();
  if (index >= 0) readOptions();
}

function closeEditor() {
  byId('editor').close();
}

function showEditorError(text) {
  byId('editorError').textContent = text;
}

// ---- Finding a new device ----

async function discoverWled() {
  const button = byId('discoverBtn');
  const results = byId('discoveryResults');
  button.disabled = true;
  results.replaceChildren(el('p', { className: 'hint busy' }, 'Searching your network. This takes about 15 seconds.'));
  try {
    const r = await fetch('/api/wled/discover');
    const devices = (await r.json()).devices || [];
    results.replaceChildren(...(devices.length ? devices.map(renderFoundDevice)
      : [el('p', { className: 'hint' }, 'No WLED devices found. Check that they are on the same network, or enter the address below.')]));
  } catch(e) {
    results.replaceChildren(el('p', { className: 'error' }, 'Searching failed. Try again, or enter the address below.'));
  }
  button.disabled = false;
}

function renderFoundDevice(device) {
  const known = config.lights.some(l => l.mac && l.mac === device.mac);
  return el('button', {
    type: 'button', className: 'found', disabled: known,
    onclick: () => chooseDevice(device.hostname || device.host, device.port)
  }, el('strong', {}, device.name),
     el('span', { className: 'detail' }, device.host + ', ' + plural(device.ledCount, 'LED', 'LEDs') + (known ? ', already added' : '')));
}

function chooseManualDevice() {
  const address = byId('manualHost').value.trim().replace(/^https?:\/\//, '').replace(/\/.*$/, '');
  if (!address) return showEditorError('Enter the IP address or hostname of the WLED device.');
  const [host, port] = address.split(':');
  chooseDevice(host, parseInt(port) || 80);
}

async function chooseDevice(host, port) {
  editor.light.wledHost = host;
  editor.light.wledPort = port;
  byId('findSection').hidden = true;
  byId('shareSection').hidden = false;
  byId('behaviourSection').hidden = false;
  fillConnection();
  await readOptions();
}

// ---- Reading segments and presets from WLED ----

function savedRows(parts) {
  return parts.map(p => ({ id: p.id, wledName: p.name, detail: '', on: true, name: p.name, sharedName: p.name, ep: p.ep }));
}

// Rows for what WLED has, plus what was chosen before but is gone now
function mergeRows(rows, found) {
  const merged = found.map(f => {
    const row = rows.find(r => r.id === f.id);
    return { ...f, on: row ? row.on : false, name: row ? row.name : f.wledName.slice(0, NAME_LENGTH),
      sharedName: row ? row.sharedName : '', ep: row ? row.ep : 0 };
  });
  const gone = rows.filter(r => r.on && !found.some(f => f.id === r.id));
  return merged.concat(gone.map(r => ({ ...r, detail: 'No longer in WLED' })));
}

async function readOptions() {
  const current = editor;
  const { light } = current;
  showEditorError('');
  byId('readStatus').replaceChildren(el('p', { className: 'hint busy' }, 'Reading segments and presets from WLED'));
  try {
    const query = new URLSearchParams({ host: light.wledHost, port: light.wledPort });
    const r = await fetch('/api/wled/options?' + query);
    const options = await r.json();
    if (editor !== current) return;  // another device was opened meanwhile
    if (!r.ok) throw new Error(options.error);

    if (current.index < 0) light.type = options.type;
    light.mac = options.mac || light.mac;
    if (!current.nameTouched) light.name = options.name.slice(0, NAME_LENGTH);
    current.segments = mergeRows(current.segments, options.segments.map((s, i) => ({
      id: s.id, wledName: s.name || light.name + ' ' + (i + 1),
      detail: 'LED ' + (s.start + 1) + ' to ' + s.stop })));
    // An unreadable preset list is no reason to call the chosen ones gone
    if (options.presetsRead) {
      current.presets = mergeRows(current.presets, options.presets.map(p => ({
        id: p.id, wledName: p.name || 'Preset ' + p.id, detail: 'Preset ' + p.id })));
    }
    byId('readStatus').replaceChildren();
  } catch(e) {
    if (editor !== current) return;
    byId('readStatus').replaceChildren(
      el('p', { className: 'error' }, 'This WLED device does not answer. ',
        el('button', { type: 'button', className: 'link', onclick: readOptions }, 'Try again')));
  }
  fillConnection();
  renderShared();
}

// ---- What to share ----

function renderToggle(title, detail, on, onChange) {
  const box = el('input', { type: 'checkbox', className: 'toggle', checked: on, onchange: () => onChange(box.checked) });
  return el('label', { className: 'choice' },
    el('span', {}, el('span', { className: 'choice-title' }, title),
      ...(detail ? [el('span', { className: 'detail' }, detail)] : [])), box);
}

// Apple Home only reads a name when a device is new, so a rename has to be done there too
function renderNameField(value, sharedName, onInput) {
  const note = el('p', { className: 'hint' }, 'Already in Apple Home? Change the name there too.');
  const showNote = name => { note.hidden = !sharedName || name.trim() === sharedName; };
  const input = el('input', {
    type: 'text', value, maxLength: NAME_LENGTH, 'aria-label': 'Name in your smart home app',
    placeholder: 'Name in your smart home app',
    oninput: () => { onInput(input.value); showNote(input.value); } });
  showNote(value);
  return el('div', {}, input, note);
}

function renderRow(row) {
  const name = renderNameField(row.name, row.sharedName, value => { row.name = value; });
  name.hidden = !row.on;
  return el('li', {}, renderToggle(row.wledName, row.detail, row.on, on => {
    row.on = on;
    name.hidden = !on;
    updateUsage();
  }), name);
}

function renderRows(listId, rows, emptyText) {
  byId(listId).replaceChildren(...(rows.length ? rows.map(renderRow)
    : [el('li', { className: 'hint' }, emptyText)]));
}

function renderShared() {
  const { index, light, segments, presets } = editor;
  const saved = config.lights[index];
  const name = renderNameField(light.name, saved && saved.shareLamp ? saved.name : '', value => { light.name = value; editor.nameTouched = true; });
  byId('lampChoice').replaceChildren(
    renderToggle('Whole lamp', 'One light that controls every segment together', light.shareLamp, on => {
      light.shareLamp = on;
      updateUsage();
    }), name);
  renderRows('segmentList', segments, 'No segments found.');
  renderRows('presetList', presets, 'No presets found. Save one in WLED first.');
  byId('allSegments').hidden = segments.length < 2;
  updateUsage();
}

function toggleAllSegments() {
  const on = !editor.segments.every(s => s.on);
  editor.segments.forEach(s => { s.on = on; });
  renderShared();
}

function updateUsage() {
  const { index, light, segments, presets } = editor;
  const others = config.lights.filter((l, i) => i !== index);
  const chosenSegments = segments.filter(s => s.on).length;
  const chosenPresets = presets.filter(p => p.on).length;
  const lights = others.reduce((n, l) => n + (l.shareLamp ? 1 : 0) + l.segments.length, 0)
    + (light.shareLamp ? 1 : 0) + chosenSegments;
  const switches = others.reduce((n, l) => n + l.presets.length, 0) + chosenPresets;
  const tooMany = lights > config.maxSharedLights || switches > config.maxPresets;
  const nothing = !light.shareLamp && !chosenSegments && !chosenPresets;

  const usage = byId('usage');
  usage.textContent = 'All devices together use ' + lights + ' of ' + config.maxSharedLights + ' lights and '
    + switches + ' of ' + config.maxPresets + ' preset switches.'
    + (tooMany ? ' Turn something off to save.' : '');
  usage.classList.toggle('error', tooMany);
  byId('nothingShared').hidden = !nothing;
  byId('segmentHint').hidden = light.shareLamp || !chosenSegments;
  byId('allSegments').textContent = segments.every(s => s.on) ? 'Turn all off' : 'Turn all on';
  byId('saveButton').disabled = tooMany || !light.wledHost;
}

// ---- Behaviour and connection ----

function renderBehaviours() {
  const { light } = editor;
  byId('behaviourList').replaceChildren(...BEHAVIOURS.map(b =>
    el('li', {}, renderToggle(b.title, b.help, light[b.key], on => { light[b.key] = on; }))));
}

function fillConnection() {
  const { light } = editor;
  byId('wledHost').value = light.wledHost;
  byId('wledPort').value = light.wledPort;
  byId('lightType').value = light.type;
}

function readConnection() {
  const { light } = editor;
  light.wledHost = byId('wledHost').value.trim();
  light.wledPort = parseInt(byId('wledPort').value) || 80;
  light.type = byId('lightType').value;
}

function onAddressChange() {
  readConnection();
  updateUsage();
  if (editor.light.wledHost) readOptions();
}

// ---- Saving ----

function chosenParts(rows) {
  return rows.filter(r => r.on).map(r => ({ id: r.id, name: r.name.trim() || r.wledName.slice(0, NAME_LENGTH), ep: r.ep }));
}

async function saveEditor() {
  readConnection();
  const { index, light, segments, presets } = editor;
  const saved = { ...light, name: light.name.trim() || 'WLED', segments: chosenParts(segments), presets: chosenParts(presets) };
  const lights = config.lights.slice();
  if (index >= 0) lights[index] = saved;
  else lights.push(saved);
  await submit(lights, 'Saved. Your smart home app follows within a few seconds.');
}

async function deleteDevice() {
  if (!confirm('Remove "' + config.lights[editor.index].name + '"? It also disappears from your smart home app, together with the rooms and automations set up there.')) return;
  await submit(config.lights.filter((l, i) => i !== editor.index), 'Removed.');
}

async function submit(lights, message) {
  byId('saveButton').disabled = true;
  showEditorError('');
  try {
    await saveLights(lights);
    closeEditor();
    showToast(message);
  } catch(e) {
    showEditorError(e.message);
  }
  updateUsage();
}

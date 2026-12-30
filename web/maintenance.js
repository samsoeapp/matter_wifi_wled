// Restart, resets, firmware update, logs and usage reporting

// ---- Restart and reset ----

function restartBridge(path, question, message) {
  return attempt(async () => {
    if (!confirm(question)) return;
    await post(path);
    showToast(message);
  });
}

function restartDevice() {
  return restartBridge('/api/restart', 'Restart the bridge?',
    'Restarting. Your lamps respond again in about half a minute.');
}

function matterReset() {
  return restartBridge('/api/matter-reset',
    'Unpair from every smart home app? Your WiFi and WLED devices stay, but rooms and automations in those apps are lost.',
    'Unpaired. The bridge restarts and can be paired again.');
}

function factoryReset() {
  return restartBridge('/api/factory-reset',
    'Erase everything? This removes the WiFi network, the WLED devices, the pairing and your PIN.',
    'Erased. The bridge restarts and opens its hotspot.');
}

// ---- Firmware update ----

// Not with request(): only XMLHttpRequest reports the progress
function sendFirmware(file, onProgress) {
  return new Promise((resolve, reject) => {
    const form = new FormData();
    form.append('firmware', file);
    const xhr = new XMLHttpRequest();
    xhr.upload.onprogress = e => { if (e.lengthComputable) onProgress(Math.round(100 * e.loaded / e.total)); };
    xhr.onload = () => xhr.status === 200 ? resolve() : reject(new Error('Update failed: ' + xhr.responseText));
    xhr.onerror = () => reject(new Error('Update failed: the connection to the bridge was lost'));
    xhr.open('POST', '/api/ota');
    xhr.setRequestHeader('X-Pin', sessionStorage.getItem(PIN_KEY) || '');
    xhr.send(form);
  });
}

function updateFirmware() {
  return attempt(async () => {
    const file = byId('otaFile').files[0];
    if (!file) throw new Error('Choose a firmware file first');
    if (!confirm('Install ' + file.name + '? The bridge restarts afterwards.')) return;
    await getJson('/api/settings');  // asks for the PIN before the long upload
    byId('otaProgress').hidden = false;
    byId('otaButton').disabled = true;
    try {
      await sendFirmware(file, percent => {
        byId('otaBar').style.width = percent + '%';
        byId('otaStatus').textContent = percent < 100 ? 'Uploading: ' + percent + '%' : 'Installing...';
      });
      byId('otaStatus').textContent = 'Installed. The bridge restarts, reload this page in half a minute.';
    } catch (e) {
      byId('otaStatus').textContent = e.message;
    } finally {
      byId('otaButton').disabled = false;
    }
  });
}

// ---- Logs ----

let logTimer = null;

function refreshLogs() {
  return attempt(async () => {
    const output = byId('logOutput');
    output.textContent = await (await request('/api/logs')).text();
    output.scrollTop = output.scrollHeight;
  });
}

function clearLogs() {
  return attempt(async () => {
    await post('/api/logs/clear');
    byId('logOutput').textContent = 'Nothing logged yet.';
  });
}

function stopLogRefresh() {
  clearInterval(logTimer);
  byId('logAutoRefresh').checked = false;
}

function toggleLogAutoRefresh() {
  clearInterval(logTimer);
  if (!byId('logAutoRefresh').checked) return;
  refreshLogs();
  logTimer = setInterval(refreshLogs, 3000);
}

// ---- Usage Reporting ----
let usageInfo = null;

async function checkUsageReport() {
  if (bridgeStatus.apMode) return; // no internet access in AP mode
  try {
    usageInfo = await getJson('/api/usage-info');
    if (usageInfo.alwaysReport) {
      await sendUsageReport(usageInfo);
      await saveUsageConsent(true, true);
    } else if (usageInfo.shouldPrompt) {
      showUsagePrompt(usageInfo);
    }
  } catch(e) {
    console.log('Usage check failed:', e);
  }
}

function showUsagePrompt(info) {
  const isInstall = !info.previousVersion || info.previousVersion === '0.0.0';
  byId('usageModalTitle').textContent = isInstall
    ? 'Thank you for installing Matter WiFi WLED Bridge!'
    : 'Matter WiFi WLED Bridge updated!';
  byId('usageModalDesc').textContent = isInstall
    ? 'You are running version ' + info.version + '.'
    : 'Updated from ' + info.previousVersion + ' to ' + info.version + '.';
  byId('usageModal').showModal();
}

async function usageRespond(consent) {
  byId('usageModal').close();
  const remember = byId('usageSaveChoice').checked;
  if (consent && usageInfo) {
    try { await sendUsageReport(usageInfo); } catch(e) { console.log('Usage report failed:', e); }
  }
  await saveUsageConsent(consent, remember);
}

async function sendUsageReport(info) {
  const payload = {
    deviceId:         info.deviceId,
    version:          info.version,
    previousVersion:  info.previousVersion,
    releaseName:      info.releaseName,
    chip:             info.chip,
    ledCount:         info.ledCount,
    isMatrix:         info.isMatrix,
    bootloaderSHA256: info.bootloaderSHA256,
    brand:            info.brand,
    flashSize:        info.flashSize,
    repo:             info.repo,
    integrations:     info.integrations
  };
  await fetch('https://usage.wled.me/api/usage/upgrade', {
    method: 'POST',
    headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify(payload)
  });
}

async function saveUsageConsent(consent, remember) {
  try {
    await post('/api/usage-consent', { consent, remember });
  } catch(e) { console.log('Failed to save consent:', e); }
}

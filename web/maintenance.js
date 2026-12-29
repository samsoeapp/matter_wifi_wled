// WiFi setup, resets, firmware update, logs and usage reporting

async function saveWifi() {
  const ssid = document.getElementById('wifiSSID').value;
  const pass = document.getElementById('wifiPass').value;
  if (!ssid) { alert('Please enter SSID'); return; }

  try {
    await fetch('/api/wifi', {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify({ ssid, password: pass })
    });
    alert('WiFi credentials saved. The device will now restart and connect to your network.');
  } catch(e) {
    alert('Failed to save WiFi settings');
  }
}

async function factoryReset() {
  if (!confirm('This will erase all configuration including WiFi, Matter pairing, and light settings. Continue?')) return;
  try {
    await fetch('/api/factory-reset', { method: 'POST' });
    alert('Factory reset complete. Device will restart.');
  } catch(e) {
    alert('Failed to factory reset');
  }
}

async function matterReset() {
  if (!confirm('This will unpair the device from all Matter controllers (Apple Home, Google Home, etc). WiFi and light settings are preserved. Continue?')) return;
  try {
    await fetch('/api/matter-reset', { method: 'POST' });
    alert('Matter reset complete. Device will restart and can be re-paired.');
  } catch(e) {
    alert('Failed to reset Matter');
  }
}

async function restartDevice() {
  if (!confirm('Restart the bridge?')) return;
  try {
    await fetch('/api/restart', { method: 'POST' });
    document.getElementById('wifiStatus').textContent = 'Restarting...';
    document.getElementById('matterStatus').textContent = '...';
  } catch(e) { /* expected - device is restarting */ }
}

function uploadOTA() {
  const fileInput = document.getElementById('otaFile');
  if (!fileInput.files.length) { alert('Please select a firmware file'); return; }
  if (!confirm('Upload and flash firmware? The device will restart after flashing.')) return;

  const file = fileInput.files[0];
  const formData = new FormData();
  formData.append('firmware', file);

  const xhr = new XMLHttpRequest();
  const progress = document.getElementById('otaProgress');
  const bar = document.getElementById('otaBar');
  const status = document.getElementById('otaStatus');

  progress.style.display = 'block';
  status.textContent = 'Uploading...';
  bar.style.width = '0%';

  xhr.upload.addEventListener('progress', function(e) {
    if (e.lengthComputable) {
      const pct = Math.round((e.loaded / e.total) * 100);
      bar.style.width = pct + '%';
      status.textContent = 'Uploading: ' + pct + '%';
    }
  });

  xhr.addEventListener('load', function() {
    if (xhr.status === 200) {
      bar.style.width = '100%';
      status.textContent = 'Flashing complete! Device is restarting...';
      status.style.color = '#00d4ff';
    } else {
      status.textContent = 'Upload failed: ' + xhr.responseText;
      status.style.color = '#e74c3c';
    }
  });

  xhr.addEventListener('error', function() {
    status.textContent = 'Upload failed (network error)';
    status.style.color = '#e74c3c';
  });

  xhr.open('POST', '/api/ota');
  xhr.send(formData);
}

// ---- Usage Reporting ----
let usageInfo = null;

async function checkUsageReport() {
  if (isApMode) return; // no internet access in AP mode
  try {
    const r = await fetch('/api/usage-info');
    usageInfo = await r.json();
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
  document.getElementById('usageModalTitle').textContent = isInstall
    ? 'Thank you for installing Matter WiFi WLED Bridge!'
    : 'Matter WiFi WLED Bridge updated!';
  document.getElementById('usageModalDesc').textContent = isInstall
    ? 'You are running version ' + info.version + '.'
    : 'Updated from ' + info.previousVersion + ' to ' + info.version + '.';
  document.getElementById('usageModal').showModal();
}

async function usageRespond(consent) {
  document.getElementById('usageModal').close();
  const remember = document.getElementById('usageSaveChoice').checked;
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
    await fetch('/api/usage-consent', {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify({ consent, remember })
    });
  } catch(e) { console.log('Failed to save consent:', e); }
}

// ---- Device Logs ----
let logAutoTimer = null;

async function refreshLogs() {
  const el = document.getElementById('logOutput');
  try {
    const r = await fetch('/api/logs');
    const text = await r.text();
    el.textContent = text;
    el.scrollTop = el.scrollHeight;
  } catch(e) {
    el.textContent = 'Failed to load logs: ' + e.message;
  }
}

async function clearLogs() {
  try {
    await fetch('/api/logs/clear', { method: 'POST' });
    document.getElementById('logOutput').textContent = '(log buffer cleared)';
  } catch(e) {
    alert('Failed to clear logs: ' + e.message);
  }
}

function toggleLogAutoRefresh() {
  if (document.getElementById('logAutoRefresh').checked) {
    refreshLogs();
    logAutoTimer = setInterval(refreshLogs, 3000);
  } else {
    clearInterval(logAutoTimer);
    logAutoTimer = null;
  }
}


// Requests to the bridge. Asks for the PIN when a request needs it.

const byId = id => document.getElementById(id);

const PIN_KEY = 'bridgePin';  // remembered until the browser tab closes
let pinRequest = null;

class CancelledError extends Error {}

// The answer of the user, or a CancelledError
function askPin(message) {
  if (!pinRequest) {
    pinRequest = {};
    pinRequest.answer = new Promise((resolve, reject) => Object.assign(pinRequest, { resolve, reject }));
    byId('pinInput').value = '';
    byId('pinDialog').showModal();
  }
  byId('pinError').textContent = message;
  return pinRequest.answer;
}

function submitPin() {
  const { resolve } = pinRequest;
  pinRequest = null;
  sessionStorage.setItem(PIN_KEY, byId('pinInput').value);
  byId('pinDialog').close();
  resolve();
}

function cancelPin() {
  if (!pinRequest) return;
  pinRequest.reject(new CancelledError());
  pinRequest = null;
}

async function readProblem(response) {
  const problem = await response.json().catch(() => ({}));
  return problem.error || 'The bridge did not accept this';
}

// Throws an Error with a message for the user. Returns the response.
async function request(path, { method = 'GET', body } = {}) {
  for (;;) {
    const pin = sessionStorage.getItem(PIN_KEY);
    const headers = {};
    if (pin) headers['X-Pin'] = pin;
    if (body !== undefined) headers['Content-Type'] = 'application/json';
    let response;
    try {
      response = await fetch(path, { method, headers, body: body === undefined ? undefined : JSON.stringify(body) });
    } catch (e) {
      throw new Error('No connection to the bridge');
    }
    if (response.ok) return response;
    const problem = await readProblem(response);
    if (response.status !== 401) throw new Error(problem);
    sessionStorage.removeItem(PIN_KEY);
    await askPin(pin ? problem : '');
  }
}

const getJson = path => request(path).then(response => response.json());
const post = (path, body) => request(path, { method: 'POST', body });

let toastTimer = null;
function showToast(text) {
  const toast = byId('toast');
  toast.textContent = text;
  toast.classList.add('active');
  clearTimeout(toastTimer);
  toastTimer = setTimeout(() => toast.classList.remove('active'), 5000);
}

// Runs an action of the user and shows what went wrong, if anything
async function attempt(action) {
  try {
    await action();
  } catch (e) {
    if (!(e instanceof CancelledError)) showToast(e.message);
  }
}

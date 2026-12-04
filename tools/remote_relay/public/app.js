'use strict';
const $ = (selector) => document.querySelector(selector);
const storageKey = 'openosc-relay-token';
let token = sessionStorage.getItem(storageKey) || localStorage.getItem(storageKey) || '';
let devices = [];
let displayedDevice = '';

function setStatus(text, error = false) {
  $('#status').textContent = text;
  $('#status').classList.toggle('error', error);
}

async function api(path, body) {
  const response = await fetch(path, {
    method: body ? 'POST' : 'GET',
    headers: { Authorization: `Bearer ${token}`, ...(body ? { 'Content-Type': 'application/json' } : {}) },
    body: body ? JSON.stringify(body) : undefined,
  });
  if (response.status === 401) throw Object.assign(new Error('The token was refused.'), { status: 401 });
  const type = response.headers.get('Content-Type') || '';
  if (!response.ok) {
    const data = type.includes('json') ? await response.json() : null;
    throw new Error(data?.error?.message || `Request failed (${response.status}).`);
  }
  return type.startsWith('image/') ? response.blob() : (await response.json());
}

function fill(list, values) {
  list.replaceChildren();
  for (const [key, value] of Object.entries(values)) {
    if (value === undefined) continue;
    const dt = document.createElement('dt'), dd = document.createElement('dd');
    dt.textContent = key.replace(/_/g, ' ');
    dd.textContent = value === null ? '—' : typeof value === 'object' ? JSON.stringify(value) : String(value);
    list.append(dt, dd);
  }
}

function clearResults() {
  $('#summary').replaceChildren();
  $('#measurements').replaceChildren();
  $('#plot').hidden = true;
  const screen = $('#screen');
  if (screen.src) URL.revokeObjectURL(screen.src);
  screen.removeAttribute('src');
  screen.hidden = true;
  setStatus('');
}

function showError(error, requestToken) {
  if (requestToken !== token) return;
  if (error.status === 401) signOut();
  setStatus(error.message, true);
}

function plot(result) {
  const canvas = $('#plot'), g = canvas.getContext('2d');
  canvas.hidden = false;
  $('#screen').hidden = true;
  const w = canvas.width, h = canvas.height;
  g.fillStyle = '#0b0f14'; g.fillRect(0, 0, w, h);
  g.strokeStyle = '#ffffff22';
  for (let i = 1; i < 10; ++i) { g.beginPath(); g.moveTo(i * w / 10, 0); g.lineTo(i * w / 10, h); g.stroke(); }
  for (let i = 1; i < 8; ++i) { g.beginPath(); g.moveTo(0, i * h / 8); g.lineTo(w, i * h / 8); g.stroke(); }
  const values = result.channels.flatMap((c) => c.peak ? [...c.min, ...c.max] : c.volts);
  if (!values.length) { setStatus('No displayed channel.'); return; }
  let lo = Math.min(...values), hi = Math.max(...values);
  if (hi - lo < 1e-9) { lo -= 1; hi += 1; }
  const y = (v) => h - ((v - lo) / (hi - lo)) * (h - 20) - 10;
  const colors = { 1: '#f2cc0c', 2: '#3ad1f2' };
  for (const c of result.channels) {
    g.strokeStyle = colors[c.channel];
    const n = c.points;
    g.beginPath();
    for (let i = 0; i < n; ++i) {
      const x = (i + 0.5) * w / n;
      if (c.peak) { g.moveTo(x, y(c.min[i])); g.lineTo(x, y(c.max[i]) - 0.5); }
      else if (i) g.lineTo(x, y(c.volts[i])); else g.moveTo(x, y(c.volts[i]));
    }
    g.stroke();
  }
  setStatus(`Range ${lo.toPrecision(3)} V to ${hi.toPrecision(3)} V, ${result.channels.map((c) => `CH${c.channel}`).join(', ')}.`);
}

async function run(name, params = {}) {
  const device = $('#device').value;
  if (!device) return;
  const requestToken = token;
  const buttons = document.querySelectorAll('#app button, #device');
  buttons.forEach((b) => { b.disabled = true; });
  setStatus('Working…');
  try {
    const result = await api(`/api/devices/${encodeURIComponent(device)}/operations/${name}`, params);
    if (requestToken !== token || device !== $('#device').value) return;
    if (name === 'screenshot') {
      const img = $('#screen');
      if (img.src) URL.revokeObjectURL(img.src);
      img.src = URL.createObjectURL(result);
      img.hidden = false;
      $('#plot').hidden = true;
      setStatus('Screenshot received.');
    } else if (name === 'waveform') plot(result.result);
    else {
      const data = result.result;
      if (name === 'measurements') fill($('#measurements'), data);
      else if (name === 'scope_status') fill($('#summary'), { ...data.status, ...data.settings });
      else fill($('#summary'), data);
      setStatus('Done.');
    }
  } catch (error) {
    showError(error, requestToken);
  } finally {
    buttons.forEach((b) => { b.disabled = false; });
  }
}

function showDevice() {
  const selection = $('#device').value;
  if (selection !== displayedDevice) clearResults();
  displayedDevice = selection;
  const device = devices.find((d) => d.id === selection);
  document.querySelector('.control').hidden = !device?.permissions.includes('control');
  if (!device) {
    $('#presence').textContent = 'This token has no instruments assigned.';
    return;
  }
  $('#presence').textContent = device.online
    ? `Connected since ${new Date(device.since).toLocaleString()}${device.info?.fw ? `, firmware ${device.info.fw}` : ''}.`
    : 'Not connected. Check Internet access and Station mode in the Wireless Module.';
}

async function load() {
  const requestToken = token;
  try {
    const data = await api('/api/devices');
    if (requestToken !== token) return;
    devices = data.devices;
    const select = $('#device'), current = select.value;
    select.replaceChildren(...devices.map((d) => new Option(`${d.name}${d.online ? '' : ' (offline)'}`, d.id)));
    if (devices.some((d) => d.id === current)) select.value = current;
    $('#sign-in').hidden = true;
    $('#app').hidden = false;
    $('#sign-out').hidden = false;
    showDevice();
  } catch (error) {
    showError(error, requestToken);
  }
}

function signOut() {
  token = '';
  displayedDevice = '';
  devices = [];
  clearResults();
  sessionStorage.removeItem(storageKey);
  localStorage.removeItem(storageKey);
  $('#app').hidden = true;
  $('#sign-out').hidden = true;
  $('#sign-in').hidden = false;
}

$('#sign-in').addEventListener('submit', (event) => {
  event.preventDefault();
  token = $('#token').value.trim();
  $('#token').value = '';
  (($('#remember').checked) ? localStorage : sessionStorage).setItem(storageKey, token);
  load();
});
$('#sign-out').addEventListener('click', signOut);
$('#refresh').addEventListener('click', load);
$('#device').addEventListener('change', showDevice);
document.querySelectorAll('button[data-op]').forEach((button) => button.addEventListener('click', () => {
  const op = button.dataset.op;
  if (op === 'measurements') run(op, { channel: Number($('#meas-channel').value), basis: $('#meas-basis').value });
  else if (op === 'acquisition') run(op, { action: button.dataset.action });
  else if (op === 'set_mode') run(op, { mode: button.dataset.mode });
  else run(op);
}));
$('#timebase').addEventListener('submit', (event) => {
  event.preventDefault();
  const value = Number(event.target.seconds.value);
  if (!(value > 0)) return setStatus('Enter seconds per division, for example 0.001.', true);
  run('set_timebase', { seconds_per_div: value });
});
$('#channel').addEventListener('submit', (event) => {
  event.preventDefault();
  const form = event.target, params = { channel: Number(form.channel.value) };
  if (form.scale.value) params.volts_per_div = Number(form.scale.value);
  if (form.coupling.value) params.coupling = form.coupling.value;
  if (Object.keys(params).length === 1) return setStatus('Enter V/div or choose a coupling.', true);
  run('set_channel', params);
});
if (token) load();

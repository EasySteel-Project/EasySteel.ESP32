const { test } = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');

const source = fs.readFileSync(path.join(__dirname, '../include/network/training_page.h'), 'utf8');
const range = (start, end) => source.slice(source.indexOf(start), source.indexOf(end, source.indexOf(start) + 1));
const flush = () => new Promise(resolve => setImmediate(resolve));

function wakeHarness(play = async () => {}) {
  const requests = [];
  const button = { classList: { add() {}, remove() {} }, setAttribute() {} };
  let pauses = 0;
  const video = { play, pause() { pauses++; }, style: {}, setAttribute() {} };
  const page = {
    TEXT: { wakeOff: 'Off', wakeOn: 'On' },
    document: {
      getElementById: () => button, createElement: () => video,
      body: { appendChild() {} }, addEventListener() {},
    },
    navigator: { wakeLock: { request: () => new Promise((resolve, reject) =>
      requests.push({ resolve, reject })) } },
  };
  vm.runInNewContext(range('    let wakeLock =', '    let lastState =') +
    range('    function initWakeVideo()', '    // --- Optional phone feedback'), page);
  return { page, requests, button, getPauses: () => pauses };
}

test('switching off releases a late grant without starting video', async () => {
  let releases = 0, plays = 0;
  const { page, requests, button } = wakeHarness(async () => { plays++; });
  page.toggleWakeLock();
  page.toggleWakeLock();
  requests.shift().resolve({ addEventListener() {}, release() { releases++; } });
  await flush();
  assert.equal(releases, 1);
  assert.equal(plays, 0);
  assert.equal(button.innerHTML, 'Off');
});

test('a stale rejection cannot start video or override a newer screen lock', async () => {
  let plays = 0, releases = 0;
  const { page, requests, button } = wakeHarness(async () => { plays++; });
  page.toggleWakeLock();
  page.toggleWakeLock();
  page.toggleWakeLock();
  requests[1].resolve({ addEventListener() {}, release() { releases++; } });
  await flush();
  requests[0].reject(Error('denied'));
  await flush();
  assert.equal(plays, 0);
  assert.equal(button.innerHTML, 'On');
  page.toggleWakeLock();
  assert.equal(releases, 1);
});

test('switching off during video startup ignores late playback confirmation and pauses video', async () => {
  let started;
  const { page, requests, button, getPauses } = wakeHarness(() => new Promise(resolve => { started = resolve; }));
  page.toggleWakeLock();
  requests.shift().reject(Error('denied'));
  await flush();
  page.toggleWakeLock();
  const pausesBeforeResolve = getPauses();
  started();
  await flush();
  assert.equal(getPauses(), pausesBeforeResolve + 1);
  assert.equal(button.innerHTML, 'Off');
});

test('Keep Awake reports failure and allows retry when both methods fail', async () => {
  const { page, requests, button } = wakeHarness(async () => { throw Error('blocked'); });
  page.toggleWakeLock();
  assert.notEqual(button.innerHTML, 'On');
  requests.shift().reject(Error('denied'));
  await flush();
  assert.match(button.innerHTML, /⚠.*Off/);
  page.toggleWakeLock();
  assert.equal(requests.length, 1);
});

test('video fallback reports success only after playback starts', async () => {
  let started;
  const { page, requests, button } = wakeHarness(() => new Promise(resolve => { started = resolve; }));
  page.toggleWakeLock();
  requests.shift().reject(Error('denied'));
  await flush();
  assert.notEqual(button.innerHTML, 'On');
  started();
  await flush();
  assert.equal(button.innerHTML, 'On');
});

function harness() {
  const elements = new Map();
  const timers = new Map();
  const replies = [];
  const session = new Map();
  let nextTimer = 0;
  const sandbox = {
    TEXT: { secondsUnit: 's', penaltyLabel: 'penalty' },
    remoteToken: '',
    connectionFailed: false,
    actionPending: false,
    pollInterval: 450,
    lastState: 'STANDBY',
    performance: { now: () => 0 },
    document: {
      getElementById(id) {
        if (!elements.has(id)) {
          elements.set(id, {
            style: {}, classList: { add() {}, remove() {} },
            querySelector: () => ({}), matches: () => false,
          });
        }
        return elements.get(id);
      },
      querySelectorAll: selectors => selectors.split(',').map(s => s.trim())
        .filter(s => s.startsWith('#')).map(s => sandbox.document.getElementById(s.slice(1))),
    },
    sessionStorage: { removeItem: key => session.delete(key) },
    requestJson: (url, options) => url === '/api/state'
      ? new Promise((resolve, reject) => replies.push({ resolve, reject, options }))
      : Promise.resolve({ success: true }),
    updateRemoteUI() {},
    updateEstimatedReturnLatency() { return 0; },
    synchronizeStartBeep() {},
    showRequestError() {},
    playBeep() {},
    cancelScheduledStartBeep() {},
    recordTrainingResults() {},
    setTimeout(callback, delay) {
      timers.set(++nextTimer, { callback, delay });
      return nextTimer;
    },
    clearTimeout(id) { timers.delete(id); },
  };
  vm.createContext(sandbox);
  vm.runInContext(range('    function accessStorage(', '    let remoteToken =') +
    range('    function updateDashboard()', '    initStageSelection();'), sandbox);
  return { sandbox, elements, timers, replies, session };
}

test('an old delay reply cannot schedule a start beep after Stop', async () => {
  const { sandbox, timers } = harness();
  Object.assign(sandbox, {
    remoteToken: 'paired', audioEnabled: true, wakeLockEnabled: true,
    startBeepTimer: null, scheduledCountdownId: 0, observedCountdownId: 0,
    abortedCountdownId: 0, beepedCountdownId: 0, playStartBeep() {}, initAudio() {},
  });
  vm.runInContext(range('    function cancelScheduledStartBeep(', '    function playBeep(') +
    range('    async function sendAction(', '    async function pairPhone('), sandbox);
  const countdown = { state: 'DELAY', countdownId: 11, isController: true, startInMs: 100 };
  sandbox.synchronizeStartBeep(countdown, 0);
  assert.equal(timers.size, 1);
  await sandbox.sendAction('stop');
  sandbox.synchronizeStartBeep({ ...countdown, startInMs: 65 }, 15);
  assert.equal(timers.size, 0);
  sandbox.synchronizeStartBeep({ ...countdown, countdownId: 12 }, 0);
  assert.equal(timers.size, 1);
});

test('disconnect reuses the already scheduled poll', async () => {
  const h = harness();
  vm.runInContext(range('    async function unpairPhone(', '    function updateRemoteUI('), h.sandbox);
  h.sandbox.remoteToken = 'paired';
  h.sandbox.updateDashboard();
  h.replies.shift().resolve({ ...standby, isController: true });
  await flush();
  assert.equal(h.timers.size, 1);
  await h.sandbox.unpairPhone();
  assert.equal(h.sandbox.remoteToken, '');
  assert.equal(h.replies.length, 0);
  assert.equal(h.timers.size, 1);
});

test('the target grid follows Competition target count and restores all targets for Drill', async () => {
  const h = harness();
  h.sandbox.updateDashboard();
  h.replies.shift().resolve({ ...standby, targetCount: 3 });
  await flush();
  for (const index of [0, 1, 2]) assert.equal(h.elements.get('tgt-' + index).style.display, '');
  for (const index of [3, 4]) assert.equal(h.elements.get('tgt-' + index).style.display, 'none');

  h.sandbox.updateDashboard();
  h.replies.shift().resolve({ ...standby, mode: 2, targetCount: 3 });
  await flush();
  for (const index of [0, 1, 2, 3, 4]) assert.equal(h.elements.get('tgt-' + index).style.display, '');
});

test('the dashboard displays only the applied penalty when time is capped', async () => {
  const h = harness();
  h.sandbox.updateDashboard();
  h.replies.shift().resolve({
    ...standby, state: 'FINISHED', timeMs: 30000, penaltyCount: 1, penaltyTimeMs: 1000,
  });
  await flush();
  assert.equal(h.elements.get('timer-val').innerText, '30.000');
  assert.match(h.elements.get('penalty-val').innerText, /\+1\.000s/);
});

const standby = { state: 'STANDBY', mode: 0, targetCount: 5, timeMs: 0, isController: false };

for (const transition of ['RUNNING', 'offline']) {
  test('Prep Delay locks on ' + transition + ' until controlled Standby resumes', async () => {
    const h = harness();
    h.sandbox.remoteToken = 'paired';
    const select = h.sandbox.document.getElementById('prep-delay-select');
    const ready = { ...standby, isController: true, prepDelay: 3 };
    h.sandbox.updateDashboard();
    h.replies.shift().resolve(ready);
    await flush();
    assert.equal(select.disabled, false);
    assert.equal(select.value, '3');

    if (transition === 'RUNNING') {
      select.matches = selector => selector === ':focus';
      select.value = '5';
      h.sandbox.updateDashboard();
      h.replies.shift().resolve(ready);
      await flush();
      assert.equal(select.value, '5');
      h.sandbox.updateDashboard();
      h.replies.shift().resolve({ ...ready, state: 'RUNNING' });
    } else {
      h.sandbox.updateDashboard();
      h.replies.shift().reject(new Error('offline'));
    }
    await flush();
    assert.equal(select.disabled, true);
    assert.equal(h.sandbox.connectionFailed, transition === 'offline');

    select.matches = () => false;
    h.sandbox.updateDashboard();
    h.replies.shift().resolve(ready);
    await flush();
    assert.equal(select.disabled, false);
    assert.equal(select.value, '3');
  });
}

test('an outstanding unauthenticated poll preserves a newly paired session', async () => {
  const h = harness();
  h.sandbox.updateDashboard();
  assert.equal(Object.keys(h.replies[0].options.headers).length, 0);
  h.sandbox.remoteToken = 'paired';
  h.session.set('es_remote_token', 'paired');
  h.replies.shift().resolve(standby);
  await flush();
  assert.equal(h.sandbox.remoteToken, 'paired');
  assert.equal(h.session.get('es_remote_token'), 'paired');
  assert.equal(h.timers.size, 1);
});

test('invalid local history cannot prevent the first live poll', () => {
  const valid = { id: 'one', mode: 0, modeName: 'Competition', timestamp: 'today', finalTimeMs: 1200, hits: [] };
  const mixed = JSON.stringify([null, {}, { ...valid, hits: 'bad' }, { ...valid, hits: [null] }, valid]);
  for (const data of ['null', '{}', 'false', '"text"', '[', mixed]) {
    const h = harness();
    Object.assign(h.sandbox, {
      localStorage: { getItem: () => data }, historyFilter: 'all',
      initStageSelection() {}, getHistoryStageName: () => '',
    });
    vm.runInContext(range('    function loadHistory()', '    function saveHistory(') +
      range('    function renderHistoryUI()', '    function toggleHistSplits(') +
      range('    initStageSelection();', '</script>'), h.sandbox);
    assert.equal(h.replies.length, 1, data);
    assert.equal(h.elements.get('stat-count').innerText, data === mixed ? 1 : 0);
  }
});

for (const blocked of ['sessionStorage', 'localStorage']) {
  test('live updates start with blocked ' + blocked, async () => {
    const h = harness();
    Object.assign(h.sandbox, {
      localStorage: { getItem: () => null }, sessionStorage: { getItem: () => null },
      historyFilter: 'all', initStageSelection() {},
    });
    Object.defineProperty(h.sandbox, blocked, { get() { throw new Error('Access denied'); } });
    vm.runInContext(range('    let returnLatencyInitialized', '    function showRequestError') +
      range('    function loadHistory()', '    function saveHistory(') +
      range('    function renderHistoryUI()', '    function toggleHistSplits(') +
      range('    initStageSelection();', '</script>'), h.sandbox);
    assert.deepEqual(Object.keys(h.replies[0].options.headers), []);
    h.replies.shift().resolve({ ...standby, state: 'FINISHED', timeMs: 1200 });
    await flush();
    assert.equal(h.elements.get('timer-val').innerText, '1.200');
    assert.equal(h.elements.get('btn-start').disabled, true);
    assert.equal(h.elements.get('storage-warning').hidden, false);
    assert.equal(h.timers.size, 1);
  });
}

test('re-pairing resets countdown beep tracking for reused countdown IDs', async () => {
  const h = harness();
  let startBeeps = 0;
  Object.assign(h.sandbox, {
    remoteToken: 'old-token', audioEnabled: true, wakeLockEnabled: true,
    startBeepTimer: null, scheduledCountdownId: 0, observedCountdownId: 0,
    abortedCountdownId: 0, beepedCountdownId: 0, stageByCountdown: new Map(),
    playStartBeep() { startBeeps++; }, initAudio() {},
    sessionStorage: {
      setItem: (key, value) => h.session.set(key, value),
      removeItem: key => h.session.delete(key),
    },
    requestJson: (url) => url === '/api/pair'
      ? Promise.resolve({ success: true, token: 'new-token' })
      : Promise.resolve({ success: true }),
  });
  vm.runInContext(range('    function cancelScheduledStartBeep(', '    function playBeep(') +
    range('    async function sendAction(', '    async function unpairPhone('), h.sandbox);

  const countdown = { state: 'DELAY', countdownId: 1, isController: true, startInMs: 50 };
  h.sandbox.synchronizeStartBeep(countdown, 0);
  assert.equal(h.timers.size, 1);
  const [firstTimer] = h.timers.values();
  firstTimer.callback();
  h.timers.clear();
  assert.equal(startBeeps, 1);
  assert.equal(h.sandbox.beepedCountdownId, 1);

  h.sandbox.document.getElementById('pair-pin').value = '1234';
  await h.sandbox.pairPhone();
  assert.equal(h.sandbox.beepedCountdownId, 0);
  assert.equal(h.sandbox.abortedCountdownId, 0);
  assert.equal(h.sandbox.observedCountdownId, 0);

  h.sandbox.synchronizeStartBeep(countdown, 0);
  assert.equal(h.timers.size, 1);

  await h.sandbox.sendAction('stop');
  assert.equal(h.sandbox.abortedCountdownId, 1);
  h.sandbox.document.getElementById('pair-pin').value = '5678';
  await h.sandbox.pairPhone();
  assert.equal(h.sandbox.abortedCountdownId, 0);

  h.sandbox.synchronizeStartBeep(countdown, 0);
  assert.equal(h.timers.size, 1);
});

test('storage warning clears after a successful save or history clear', () => {
  const h = harness();
  let quotaExceeded = true;
  let removeFails = false;
  Object.assign(h.sandbox, {
    localStorage: {
      setItem() { if (quotaExceeded) throw new Error('QuotaExceededError'); },
      removeItem() { if (removeFails) throw new Error('Access denied'); },
    },
    confirm: () => true,
    renderHistoryUI() {},
  });
  vm.runInContext(range('    function saveHistory(', '    function buildTrainingRun(') +
    range('    function clearHistory(', '    async function sendAction('), h.sandbox);

  assert.equal(h.sandbox.saveHistory([]), false);
  assert.equal(h.elements.get('storage-warning').hidden, false);

  quotaExceeded = false;
  assert.equal(h.sandbox.saveHistory([]), true);
  assert.equal(h.elements.get('storage-warning').hidden, true);

  quotaExceeded = true;
  assert.equal(h.sandbox.saveHistory([]), false);
  assert.equal(h.elements.get('storage-warning').hidden, false);

  removeFails = true;
  h.sandbox.clearHistory();
  assert.equal(h.elements.get('storage-warning').hidden, false);

  removeFails = false;
  h.sandbox.clearHistory();
  assert.equal(h.elements.get('storage-warning').hidden, true);
});

test('revoked token is cleared even when another phone is paired', async () => {
  const h = harness();
  h.sandbox.remoteToken = 'phone-a';
  h.session.set('es_remote_token', 'phone-a');
  h.sandbox.updateDashboard();
  assert.equal(h.replies[0].options.headers['X-EasySteel-Token'], 'phone-a');
  h.replies.shift().resolve({ ...standby, remoteState: 'paired', isController: false });
  await flush();
  assert.equal(h.sandbox.remoteToken, '');
  assert.equal(h.session.has('es_remote_token'), false);

  h.sandbox.updateDashboard();
  assert.equal(Object.keys(h.replies[0].options.headers).length, 0);
});

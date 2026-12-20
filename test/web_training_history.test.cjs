const { test } = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');
const source = fs.readFileSync(path.join(__dirname, '../include/network/training_page.h'), 'utf8');
const begin = source.indexOf('    function recordTrainingResult(');
const end = source.indexOf('    function setHistoryFilter(', begin);
function harness() {
  const sandbox = {
    history: [], lastRecordedRoundId: '', selectedStageId: 'stage-one', renders: 0, stageByCountdown: new Map(),
    TEXT: { modeCompetition: 'Competition', modeAllTargets: 'All Targets', modeDrill: 'Reaction Drill' },
    localStorage: { setItem() {} },
  };
  sandbox.loadHistory = () => sandbox.history.map(item => ({ ...item }));
  sandbox.saveHistory = history => {
    sandbox.history = history;
    return true;
  };
  sandbox.renderHistoryUI = () => { sandbox.renders++; };
  vm.createContext(sandbox);
  vm.runInContext(source.slice(begin, end), sandbox);
  return sandbox;
}
const exportBegin = source.indexOf('    async function exportHistoryCSV(');
const exportEnd = source.indexOf('    function clearHistory(', exportBegin);

const run = { id: 'one', timeMs: 13000, rawTimeMs: 1000, mode: 0, penaltyCount: 4, missCount: 4 };
test('penalty correction updates one history entry while preserving stage and timestamp', () => {
  const h = harness();
  h.recordTrainingResult(run);
  const timestamp = h.history[0].timestamp;
  h.selectedStageId = 'stage-two';
  h.recordTrainingResult({ ...run, timeMs: 16000, penaltyCount: 5 });
  assert.equal(h.history.length, 1);
  assert.equal(h.history[0].finalTimeMs, 16000);
  assert.equal(h.history[0].penaltyCount, 5);
  assert.equal(h.history[0].timestamp, timestamp);
  assert.equal(h.history[0].stageId, 'stage-one');
  h.recordTrainingResult({ ...run, timeMs: 16000, penaltyCount: 5 });
  assert.equal(h.renders, 2);
});
test('a failed history write leaves the result eligible for retry', () => {
  const h = harness();
  const save = h.saveHistory;
  h.saveHistory = () => false;
  h.recordTrainingResult(run);
  assert.equal(h.history.length, 0);
  assert.equal(h.lastRecordedRoundId, '');
  h.saveHistory = save;
  h.recordTrainingResult(run);
  assert.equal(h.history.length, 1);
  assert.equal(h.lastRecordedRoundId, run.id);
});
test('one poll stores both retained results and later preserves a cleared history', () => {
  const h = harness();
  const second = { ...run, id: 'two', rawTimeMs: 2000, timeMs: 14000 };
  const data = { isController: true, trainingResults: [run, second] };
  h.recordTrainingResults(data);
  assert.deepEqual(Array.from(h.history, item => item.id), ['two', 'one']);
  h.history = [];
  h.recordTrainingResults(data);
  assert.equal(h.history.length, 0);
});
test('phone history labels a manual penalty without a Miss as procedural', () => {
  const renderBegin = source.indexOf('    function renderHistoryUI(');
  const renderEnd = source.indexOf('    function toggleHistSplits(', renderBegin);
  const h = harness();
  const elements = new Map();
  h.TEXT.missAbbreviation = 'M';
  h.historyFilter = 'all';
  h.getHistoryStageName = () => 'stage-one';
  h.document = { getElementById(id) {
    if (!elements.has(id)) elements.set(id, {});
    return elements.get(id);
  } };
  vm.runInContext(source.slice(renderBegin, renderEnd), h);
  h.recordTrainingResult({ ...run, missCount: 0, penaltyCount: 1 });
  assert.match(elements.get('hist-list').innerHTML, /\+1P/);
  assert.doesNotMatch(elements.get('hist-list').innerHTML, /\+1M/);
});
test('a late result retains the stage observed for its countdown', () => {
  const h = harness();
  const data = { isController: true, mode: 0, countdownId: 7 };
  h.recordTrainingResults({ ...data, state: 'DELAY' });
  h.selectedStageId = 'stage-two';
  h.recordTrainingResults({ ...data, state: 'RUNNING' });
  h.recordTrainingResults({ ...data, state: 'FINISHED', trainingResults: [{ ...run, countdownId: 7 }] });
  assert.equal(h.history[0].stageId, 'stage-one');
  h.recordTrainingResults({ ...data, state: 'FINISHED', trainingResults: [{ ...run, id: 'unseen', countdownId: 8 }] });
  assert.equal(h.history[0].stageId, '');
});
test('zero time is recorded and exported as the raw time after a penalty', async () => {
  const h = harness();
  const first = { ...run, rawTimeMs: 0, timeMs: 0, penaltyCount: 0, missCount: 0 };
  h.recordTrainingResult(first);
  assert.equal(h.history[0].finalTimeMs, 0);
  h.recordTrainingResult({ ...first, timeMs: 3000, penaltyCount: 1 });
  h.TEXT.csvHeader = 'header\n';
  h.getHistoryStageName = () => 'stage-one';
  h.navigator = {};
  let csv;
  h.prompt = (_, value) => { csv = value; };
  vm.runInContext(source.slice(exportBegin, exportEnd), h);
  await h.exportHistoryCSV();
  assert.match(csv, /,0\.000,3\.000,0,1,""/);
});
test('CSV preserves Miss and procedural counts when clipboard access is denied', async () => {
  const h = harness();
  h.recordTrainingResult({ ...run, missCount: 2, penaltyCount: 3 });
  h.TEXT.csvHeader = 'header\n';
  h.getHistoryStageName = () => 'stage-one';
  let clipboardCSV;
  let promptCSV;
  h.navigator = { clipboard: { async writeText(value) {
    clipboardCSV = value;
    throw new Error('Clipboard access denied');
  } } };
  h.prompt = (_, value) => { promptCSV = value; };
  h.alert = () => assert.fail('Copy was rejected');
  vm.runInContext(source.slice(exportBegin, exportEnd), h);

  await h.exportHistoryCSV();

  assert.match(clipboardCSV, /,2,1,""/);
  assert.equal(promptCSV, clipboardCSV);
});
test('polling does not restore an explicitly deleted entry', () => {
  const h = harness();
  h.recordTrainingResult(run);
  h.history = [];
  h.recordTrainingResult({ ...run, timeMs: 16000, penaltyCount: 5 });
  assert.equal(h.history.length, 0);
  h.recordTrainingResult({ ...run, id: 'two' });
  assert.equal(h.history.length, 1);
});

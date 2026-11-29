// The installer page: draws what installer/webview_app.py (Api) reports and calls it back through window.pywebview.api.
// Python pushes the run with kingdom.run / kingdom.finish, the update download with kingdom.updateProgress and the cheat
// search with kingdom.cheats.
'use strict';

const $ = (sel, root = document) => root.querySelector(sel);
const $$ = (sel, root = document) => [...root.querySelectorAll(sel)];
const FIELDS = ['base', 'update', 'keys', 'firmware', 'dest'];
const PROBLEM_FIELD = {need_dest: 'dest', need_base: 'base', need_update: 'update', need_keys: 'keys',
                       missing_base: 'base', missing_update: 'update', missing_keys: 'keys',
                       missing_firmware: 'firmware', need_lang: 'lang'};

const kingdom = window.kingdom = {};
let api = null;
let texts = {};
let boot = null;
let screen = null;
let touched = new Set();
let langTouched = false;
let checkTimer = 0;
let logOpen = false;
let update = null;
let finishData = null;

function t(id, params) {
  let s = texts[id];
  if (s === undefined) return id;
  if (params) s = s.replace(/\{(\w+)\}/g, (m, k) => (k in params ? String(params[k]) : m));
  return s;
}

function applyTexts() {
  for (const el of $$('[data-t]')) el.textContent = t(el.dataset.t);
  $('#cheats-query').placeholder = t('web.cheats_placeholder');
  document.title = t('ui.title');
  document.documentElement.lang = boot.ui_lang;
  $('#details-toggle').textContent = t($('#details').hidden ? 'ui.more_details' : 'ui.fewer_details');
  $('#log-toggle').textContent = t(logOpen ? 'ui.hide_log' : 'ui.show_log');
}

function fillLanguages(data) {
  const ui = $('#ui-lang');
  ui.replaceChildren(...data.ui_languages.map(([code, label]) => new Option(label, code, false, code === data.ui_lang)));
  const game = $('#game-lang');
  const current = game.value || boot.form.lang;
  game.replaceChildren(...data.game_languages.map(([code, label]) => new Option(label, code, false, code === current)));
}

// ---- screens ------------------------------------------------------------------------------------------------------

function show(name) {
  if (screen === name) return;
  screen = name;
  for (const s of $$('.screen')) s.hidden = s.id !== `screen-${name}`;
  $('#actions-form').hidden = name !== 'form';
  $('#actions-run').hidden = name !== 'run';
  $('#actions-finish').hidden = name !== 'finish';
  $('#status').textContent = '';
  const el = $(`#screen-${name}`);
  el.classList.remove('entered');
  el.classList.add('entering');
  requestAnimationFrame(() => requestAnimationFrame(() => {
    el.classList.remove('entering');
    el.classList.add('entered');
  }));
  $('main').scrollTop = 0;
}

function modal(title, text, yes, no) {
  return new Promise(resolve => {
    const m = $('#modal');
    $('#modal-title').textContent = title;
    $('#modal-text').textContent = text;
    $('#modal-yes').textContent = yes;
    $('#modal-no').textContent = no;
    m.hidden = false;
    m.classList.add('entering');
    requestAnimationFrame(() => requestAnimationFrame(() => m.classList.remove('entering')));
    const done = answer => {
      m.hidden = true;
      $('#modal-yes').onclick = $('#modal-no').onclick = null;
      document.removeEventListener('keydown', key);
      resolve(answer);
    };
    const key = e => { if (e.key === 'Escape') done(false); };
    document.addEventListener('keydown', key);
    $('#modal-yes').onclick = () => done(true);
    $('#modal-no').onclick = () => done(false);
    $('#modal-yes').focus();
  });
}

// ---- form ---------------------------------------------------------------------------------------------------------

function input(name) { return $(`[data-field="${name}"] input`); }

function form() {
  const f = {lang: $('#game-lang').value, dlss: $('#opt-dlss').checked, fsr: $('#opt-fsr').checked};
  for (const n of FIELDS) f[n] = input(n).value;
  return f;
}

function scheduleCheck() {
  clearTimeout(checkTimer);
  checkTimer = setTimeout(refreshForm, 180);
}

async function refreshForm() {
  const r = await api.check(form(), [...touched]);
  $('#update-hint').textContent = r.hint;
  if (r.lang && !langTouched) $('#game-lang').value = r.lang;
  for (const [name, value] of Object.entries(r.prefill)) {
    if (!touched.has(name) && input(name).value !== value) input(name).value = value;
  }
  $('#start').textContent = t(r.update_mode ? 'web.start_update' : 'ui.start');
}

function markProblems(ids) {
  for (const el of $$('.field')) el.classList.remove('problem');
  for (const id of ids) {
    const name = PROBLEM_FIELD[id.replace(/^ui\./, '')];
    const el = name && $(`[data-field="${name}"]`);
    if (el) el.classList.add('problem');
  }
}

async function start(data) {
  const r = await api.start(data || form());
  if (!r.ok) {
    markProblems(r.ids || []);
    $('#status').textContent = r.problems.join(' ');
    return false;
  }
  markProblems([]);
  beginRun();
  return true;
}

// ---- run ----------------------------------------------------------------------------------------------------------

function beginRun() {
  $('#log').textContent = '';
  $('#cancel').disabled = false;
  $('#cancel').textContent = t('ui.cancel');
  $('#run-steps').replaceChildren();
  $('#run-header').textContent = t('ui.running_install');
  show('run');
}

function stepItems(list, steps) {
  list.replaceChildren(...steps.map(s => {
    const li = document.createElement('li');
    li.className = s.state;
    const dot = document.createElement('span');
    dot.className = 'dot';
    const label = document.createElement('span');
    label.textContent = s.label;
    li.append(dot, label);
    if (s.state === 'skipped' || s.state === 'failed') {
      const st = document.createElement('span');
      st.className = 'state';
      st.textContent = t('ui.state_' + s.state);
      li.append(st);
    }
    return li;
  }));
}

function drawRun(run) {
  $('#run-header').textContent = run.header;
  stepItems($('#run-steps'), run.steps);
  $('#run-phase').textContent = run.phase;
  const bar = $('#run-bar');
  bar.classList.toggle('indeterminate', run.fraction === null && run.running);
  $('#run-fill').style.transform = run.fraction === null ? '' : `scaleX(${run.fraction})`;
  $('#run-overall').textContent = `${Math.round(run.overall * 100)}%`;
  $('#run-space').textContent = run.space;
  $('#run-warn').textContent = run.warnings.join('\n');
}

function appendLog(lines) {
  if (!lines.length) return;
  const log = $('#log');
  const stick = log.scrollTop + log.clientHeight >= log.scrollHeight - 4;
  log.textContent += lines.join('\n') + '\n';
  if (stick) log.scrollTop = log.scrollHeight;
}

kingdom.run = data => {
  if (screen !== 'run') beginRun();
  drawRun(data.run);
  appendLog(data.log);
};

kingdom.finish = data => {
  finishData = data;
  const ok = data.result === 'ok';
  $('#finish-eyebrow').textContent = t(ok ? 'web.finish_ok' : data.result === 'cancelled' ? 'web.finish_cancelled' : 'web.finish_failed');
  $('#finish-eyebrow').style.color = ok ? '' : data.result === 'failed' ? 'var(--bad)' : 'var(--ink-faint)';
  $('#finish-title').textContent = data.title;
  $('#finish-text').textContent = data.text;
  stepItems($('#finish-steps'), data.steps);
  $('#open-folder').disabled = !data.can_open;
  $('#finish-play').hidden = !data.can_play || (!ok && !data.rebuild);
  $('#back').hidden = data.rebuild;
  show('finish');
};

kingdom.askClose = async () => {
  if (await modal(t('web.confirm_title'), t('ui.confirm_cancel'), t('web.confirm_yes'), t('web.confirm_no'))) {
    api.confirm_close();
  }
};

// ---- launch and updates -------------------------------------------------------------------------------------------

function showUpdateChip() {
  const chip = $('#update-chip');
  chip.hidden = !(update && update.mode === 'update-setup');
  if (!chip.hidden) chip.textContent = t('web.update_available', {version: update.latest});
}

async function checkUpdate() {
  update = await api.check_update();
  showUpdateChip();
  if (screen === 'launch') drawLaunch();
}

function drawLaunch() {
  const dest = boot.form.dest;
  $('#launch-text').textContent = t('web.launch_text', {dest});
  const status = $('#launch-status');
  const btn = $('#launch-update');
  btn.hidden = true;
  $('#launch-notes').hidden = true;
  if (!update) {
    status.textContent = t('web.update_checking');
    return;
  }
  if (update.mode === 'update-setup') {
    status.textContent = t('web.launch_new_setup', {current: update.current, latest: update.latest});
    btn.textContent = t(update.can_apply ? 'web.update_now' : 'web.update_manual');
    btn.hidden = false;
    if (update.notes) {
      $('#launch-notes-text').textContent = update.notes;
      $('#launch-notes').hidden = false;
    }
  } else if (update.mode === 'update-game') {
    status.textContent = t('web.launch_update_game', {built: update.built || '?', current: update.current});
    btn.textContent = t('web.start_update');
    btn.hidden = false;
  } else {
    status.textContent = t('web.uptodate_text', {current: update.current});
  }
}

async function runUpdate() {
  if (update.mode === 'update-game') {
    await start({...boot.form, dest: boot.form.dest});
    return;
  }
  if (!update.can_apply) {
    api.open_url(update.url);
    return;
  }
  const ok = await modal(t('web.update_now'), t('web.update_confirm', {latest: update.latest}),
                         t('web.update_now'), t('ui.back'));
  if (!ok) return;
  if (screen !== 'launch') show('launch');
  $('#update-progress').hidden = false;
  for (const b of $$('.launch-actions .btn')) b.disabled = true;
  const r = await api.apply_update();
  if (!r.ok) {
    $('#update-progress').hidden = true;
    for (const b of $$('.launch-actions .btn')) b.disabled = false;
    $('#launch-status').textContent = r.error;
  }
}

kingdom.updateProgress = ({done, total}) => {
  $('#update-bar').style.transform = `scaleX(${total ? done / total : 0})`;
  $('#update-text').textContent = t('web.update_downloading', {done: (done / 1e6).toFixed(0), total: (total / 1e6).toFixed(0)});
};

// ---- community cheats ---------------------------------------------------------------------------------------------

async function searchCheats() {
  const q = $('#cheats-query').value.trim();
  $('#cheats-status').textContent = t('web.cheats_searching');
  $('#cheats-results').replaceChildren();
  $('#cheats-go').disabled = true;
  if (!(await api.cheats_search(q, input('dest').value.trim()))) $('#cheats-go').disabled = false;
}

kingdom.cheats = data => {
  $('#cheats-go').disabled = false;
  const status = $('#cheats-status');
  if (data.error) {
    status.textContent = data.error === 'rate_limited' ? t('web.cheats_rate') : t('web.cheats_error', {error: data.error});
    return;
  }
  const results = data.results || [];
  status.textContent = results.length ? t('web.cheats_found', {n: results.length})
                                      : t(data.searched_all ? 'web.cheats_empty' : 'web.cheats_empty_token');
  $('#cheats-results').replaceChildren(...results.map(item => {
    const li = document.createElement('li');
    const repo = document.createElement('span');
    repo.className = 'repo';
    repo.textContent = item.repo;
    const meta = document.createElement('span');
    meta.className = 'meta';
    meta.textContent = `${item.path}${item.stars !== undefined ? `  ·  ★ ${item.stars}` : ''}`;
    const btn = document.createElement('button');
    btn.className = 'btn btn-secondary';
    btn.textContent = t('web.cheats_install');
    btn.onclick = () => installCheat(item, btn);
    li.append(repo, btn, meta);
    if (item.names && item.names.length) {
      const names = document.createElement('span');
      names.className = 'names';
      names.textContent = item.names.slice(0, 12).join(' · ') + (item.names.length > 12 ? ' …' : '');
      li.append(names);
    }
    return li;
  }));
};

async function installCheat(item, btn) {
  const ok = await modal(t('web.cheats_install'), t('web.cheats_confirm', {repo: item.repo}),
                         t('web.cheats_install'), t('ui.back'));
  if (!ok) return;
  btn.disabled = true;
  const r = await api.cheats_install(item, input('dest').value.trim() || boot.form.dest);
  if (r.ok) {
    btn.textContent = t('web.cheats_installed');
    $('#cheats-status').textContent = t('web.cheats_restart');
  } else {
    btn.disabled = false;
    $('#cheats-status').textContent = r.error;
  }
}

// ---- wiring -------------------------------------------------------------------------------------------------------

function wire() {
  for (const n of FIELDS) {
    input(n).addEventListener('input', () => { touched.add(n); scheduleCheck(); });
  }
  for (const b of $$('[data-pick]')) {
    b.addEventListener('click', async () => {
      const path = await api.pick(b.dataset.pick);
      if (path) {
        input(b.dataset.pick).value = path;
        touched.add(b.dataset.pick);
        scheduleCheck();
      }
    });
  }
  $('#game-lang').addEventListener('change', () => { langTouched = true; });
  $('#ui-lang').addEventListener('change', async e => {
    const data = await api.set_language(e.target.value);
    texts = data.texts;
    boot.ui_lang = data.ui_lang;
    fillLanguages(data);
    applyTexts();
    $('#version').textContent = boot.release;
    showUpdateChip();
    if (screen === 'run') {
      $('#log').textContent = '';
      appendLog(data.log.filter(Boolean));
      drawRun(data.run);
    } else if (screen === 'launch') {
      drawLaunch();
    } else if (screen === 'form') {
      refreshForm();
    }
  });
  $('#details-toggle').addEventListener('click', () => {
    $('#details').hidden = !$('#details').hidden;
    applyTexts();
  });
  $('#start').addEventListener('click', () => start());
  $('#cancel').addEventListener('click', () => {
    $('#cancel').disabled = true;
    $('#cancel').textContent = t('ui.cancelling');
    api.cancel();
  });
  $('#log-toggle').addEventListener('click', () => {
    logOpen = !logOpen;
    $('#log-card').hidden = !logOpen;
    applyTexts();
    if (logOpen) $('#log').scrollTop = $('#log').scrollHeight;
  });
  $('#back').addEventListener('click', () => { show('form'); refreshForm(); });
  $('#open-folder').addEventListener('click', () => api.open_folder());
  $('#close').addEventListener('click', () => api.close());
  $('#finish-play').addEventListener('click', () => api.play(finishData && finishData.dest));
  $('#launch-play').addEventListener('click', () => api.play(boot.form.dest));
  $('#launch-settings').addEventListener('click', () => { show('form'); refreshForm(); });
  $('#launch-update').addEventListener('click', runUpdate);
  $('#update-chip').addEventListener('click', runUpdate);
  $('#cheats-go').addEventListener('click', searchCheats);
  $('#cheats-query').addEventListener('keydown', e => { if (e.key === 'Enter') searchCheats(); });
}

window.addEventListener('pywebviewready', async () => {
  api = window.pywebview.api;
  boot = await api.init();
  texts = boot.texts;
  fillLanguages(boot);
  for (const n of FIELDS) input(n).value = boot.form[n] || '';
  $('#opt-dlss').checked = boot.form.dlss;
  $('#opt-fsr').checked = boot.form.fsr;
  $('#version').textContent = boot.release;
  applyTexts();
  wire();
  if (boot.screen === 'rebuild') {
    $('#run-header').textContent = t('ui.rebuild_title');
    await start({...form(), dest: boot.form.dest});
  } else if (boot.screen === 'launch') {
    show('launch');
    drawLaunch();
  } else {
    show('form');
    refreshForm();
  }
  checkUpdate();
});

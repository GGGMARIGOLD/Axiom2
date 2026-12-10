// Axiom web client: shared helpers, session, dialogs, chrome. Plain JavaScript, no build step.
// Every piece of user content goes through esc() or textContent before it reaches the page.
'use strict';
window.AX = window.AX || {};
{
  const AX = window.AX;
  const $ = (s, r = document) => r.querySelector(s);
  const $$ = (s, r = document) => [...r.querySelectorAll(s)];
  const esc = (s) => String(s ?? '').replace(/[&<>"']/g, (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' }[c]));
  const fmt = (n) => (n >= 1e6 ? (n / 1e6).toFixed(1).replace(/\.0$/, '') + 'M' : n >= 1e4 ? (n / 1e3).toFixed(1).replace(/\.0$/, '') + 'K' : n >= 1000 ? n.toLocaleString() : String(n ?? 0));
  const ago = (ts) => {
    const s = Math.max(1, Date.now() / 1000 - ts);
    if (s < 60) return 'just now';
    if (s < 3600) return Math.floor(s / 60) + 'm ago';
    if (s < 86400) return Math.floor(s / 3600) + 'h ago';
    if (s < 86400 * 30) return Math.floor(s / 86400) + 'd ago';
    return new Date(ts * 1000).toLocaleDateString();
  };
  const date = (ts) => (ts ? new Date(ts * 1000).toLocaleDateString(undefined, { year: 'numeric', month: 'short', day: 'numeric' }) : '—');
  const dur = (s) => { s = Math.max(0, Math.round(s || 0)); const h = Math.floor(s / 3600), m = Math.floor((s % 3600) / 60), x = String(s % 60).padStart(2, '0'); return h ? `${h}:${String(m).padStart(2, '0')}:${x}` : `${m}:${x}`; };
  const when = (ts) => new Date(ts * 1000).toLocaleString(undefined, { month: 'short', day: 'numeric', hour: 'numeric', minute: '2-digit' });
  const hue = (name) => { let h = 0; for (const c of String(name)) h = (h * 31 + c.charCodeAt(0)) >>> 0; return 'c' + (h % 6); };
  const avatar = (name, size = '', url = '') => (url
    ? `<img class="av ${size}" src="${esc(url)}" alt="" loading="lazy">`
    : `<span class="av ${size} ${hue(name)}" aria-hidden="true">${esc(String(name || '?')[0])}</span>`);
  // Blue circle = verified personal account, gold circle = verified business account.
  const check = (kind) => (kind === 'personal' || kind === 'business'
    ? `<img class="vf" src="/badge-${kind}.png" alt="Verified ${kind} account" title="Verified ${kind} account">` : '');
  const richText = (s) => esc(s)
    .replace(/#([A-Za-z0-9_]{1,40})/g, '<a class="tag" href="#/discover?tag=$1">#$1</a>')
    .replace(/(^|[^A-Za-z0-9_.])@([a-z0-9_.]{3,24})/g, '$1<a class="tag" href="#/@$2">@$2</a>');
  const store = {
    get(k, d) { try { const v = localStorage.getItem('axiom.' + k); return v === null ? d : JSON.parse(v); } catch { return d; } },
    set(k, v) { try { localStorage.setItem('axiom.' + k, JSON.stringify(v)); } catch { /* private mode */ } },
  };

  const I = {
    repost: '<svg viewBox="0 0 24 24"><path d="M7 7h10v3l4-4-4-4v3H5v6h2zm10 10H7v-3l-4 4 4 4v-3h12v-6h-2z"/></svg>',
    history: '<svg viewBox="0 0 24 24"><path d="M13 3a9 9 0 1 1-8.5 12h2.2A7 7 0 1 0 6 9.3L8.5 12H2V5.5l2.4 2.4A9 9 0 0 1 13 3zm-1 5h2v4.6l3.5 2.1-1 1.7L12 13.7z"/></svg>',
    home: '<svg viewBox="0 0 24 24"><path d="M12 3 2 11h3v9h5v-6h4v6h5v-9h3z"/></svg>',
    shorts: '<svg viewBox="0 0 24 24"><path d="M15.6 2.6a4 4 0 0 1 3.8 6.9l-1.2.7a4 4 0 0 1 .5 7l-6.3 3.7a4 4 0 0 1-4-6.9l1.2-.7a4 4 0 0 1-.5-7zM10 8.5v7l5.5-3.5z"/></svg>',
    theater: '<svg viewBox="0 0 24 24"><path d="M2 6h20v12H2zm2 2v8h16V8z"/></svg>',
    poll: '<svg viewBox="0 0 24 24"><path d="M4 4h10v4H4zm0 6h16v4H4zm0 6h7v4H4z"/></svg>',
    plus: '<svg viewBox="0 0 24 24"><path d="M11 4h2v7h7v2h-7v7h-2v-7H4v-2h7z"/></svg>',
    keyboard: '<svg viewBox="0 0 24 24"><path d="M2 6h20v12H2zm3 3v2h2V9zm4 0v2h2V9zm4 0v2h2V9zm4 0v2h2V9zM7 13v2h10v-2z"/></svg>',
    heart: '<svg viewBox="0 0 24 24"><path d="M12 21s-8-5.2-8-11.2A4.6 4.6 0 0 1 12 6.6a4.6 4.6 0 0 1 8 3.2C20 15.8 12 21 12 21z"/></svg>',
    chat: '<svg viewBox="0 0 24 24"><path d="M12 3c5 0 9 3.4 9 7.6s-4 7.6-9 7.6c-1 0-2-.1-2.9-.4L4 20l1.3-3.9C3.8 14.7 3 12.8 3 10.6 3 6.4 7 3 12 3z"/></svg>',
    bookmark: '<svg viewBox="0 0 24 24"><path d="M6 3h12v18l-6-4-6 4z"/></svg>',
    share: '<svg viewBox="0 0 24 24"><path d="M14 4l8 8-8 8v-5c-6 0-9 2-11 5 1-6 4-10 11-11z"/></svg>',
    more: '<svg viewBox="0 0 24 24"><circle cx="5" cy="12" r="2"/><circle cx="12" cy="12" r="2"/><circle cx="19" cy="12" r="2"/></svg>',
    play: '<svg viewBox="0 0 24 24"><path d="M7 4v16l13-8z"/></svg>',
    pause: '<svg viewBox="0 0 24 24"><path d="M6 4h4v16H6zm8 0h4v16h-4z"/></svg>',
    mute: '<svg viewBox="0 0 24 24"><path d="M3 9h4l5-4v14l-5-4H3zm13.6 3 2.7-2.7 1.4 1.4-2.7 2.7 2.7 2.7-1.4 1.4-2.7-2.7-2.7 2.7-1.4-1.4 2.7-2.7-2.7-2.7 1.4-1.4z"/></svg>',
    sound: '<svg viewBox="0 0 24 24"><path d="M3 9h4l5-4v14l-5-4H3zm13-1a6 6 0 0 1 0 8l-1.4-1.4a4 4 0 0 0 0-5.2zm2.8-2.8a10 10 0 0 1 0 13.6l-1.4-1.4a8 8 0 0 0 0-10.8z"/></svg>',
    full: '<svg viewBox="0 0 24 24"><path d="M4 4h6v2H6v4H4zm10 0h6v6h-2V6h-4zM4 14h2v4h4v2H4zm14 0h2v6h-6v-2h4z"/></svg>',
    up: '<svg viewBox="0 0 24 24"><path d="M12 7l7 7-1.4 1.4L12 9.8l-5.6 5.6L5 14z"/></svg>',
    down: '<svg viewBox="0 0 24 24"><path d="M12 17l-7-7 1.4-1.4 5.6 5.6 5.6-5.6L19 10z"/></svg>',
    film: '<svg viewBox="0 0 24 24"><path d="M4 4h16v16H4zm2 2v2h2V6zm10 0v2h2V6zM6 11v2h2v-2zm10 0v2h2v-2zM6 16v2h2v-2zm10 0v2h2v-2zM10 6v12h4V6z"/></svg>',
    lock: '<svg viewBox="0 0 24 24"><path d="M12 2a5 5 0 0 1 5 5v3h2v12H5V10h2V7a5 5 0 0 1 5-5zm0 2a3 3 0 0 0-3 3v3h6V7a3 3 0 0 0-3-3z"/></svg>',
    upload: '<svg viewBox="0 0 24 24"><path d="M11 16V7.8L7.4 11.4 6 10l6-6 6 6-1.4 1.4L13 7.8V16zm-7 2h16v2H4z"/></svg>',
    note: '<svg viewBox="0 0 24 24"><path d="M9 18a3 3 0 1 1-2-2.8V5l12-2v11a3 3 0 1 1-2-2.8V6.4L9 7.7z"/></svg>',
    duet: '<svg viewBox="0 0 24 24"><path d="M3 4h8v16H3zm10 0h8v16h-8zm2 2v12h4V6z"/></svg>',
    send: '<svg viewBox="0 0 24 24"><path d="M3 20.5 22 12 3 3.5 3 10l13 2-13 2z"/></svg>',
    bell: '<svg viewBox="0 0 24 24"><path d="M12 22a2.5 2.5 0 0 0 2.4-2h-4.8a2.5 2.5 0 0 0 2.4 2zm7-6V11a7 7 0 0 0-5.5-6.8V3a1.5 1.5 0 0 0-3 0v1.2A7 7 0 0 0 5 11v5l-2 2v1h18v-1z"/></svg>',
    gear: '<svg viewBox="0 0 24 24"><path d="M19.4 13a7.5 7.5 0 0 0 0-2l2.1-1.6-2-3.5-2.5 1a7.6 7.6 0 0 0-1.7-1L15 3h-4l-.4 2.9c-.6.2-1.2.6-1.7 1l-2.5-1-2 3.5L6.6 11a7.5 7.5 0 0 0 0 2l-2.1 1.6 2 3.5 2.5-1c.5.4 1.1.8 1.7 1L11 21h4l.4-2.9c.6-.2 1.2-.6 1.7-1l2.5 1 2-3.5zM13 15.5a3.5 3.5 0 1 1 0-7 3.5 3.5 0 0 1 0 7z"/></svg>',
    pin: '<svg viewBox="0 0 24 24"><path d="M15 3l6 6-3 1-4 4 1 5-2 2-4-4-5 5-1-1 5-5-4-4 2-2 5 1 4-4z"/></svg>',
    list: '<svg viewBox="0 0 24 24"><path d="M3 5h12v2H3zm0 6h12v2H3zm0 6h8v2H3zm14-6 5 4-5 4z"/></svg>',
    eye: '<svg viewBox="0 0 24 24"><path d="M12 5c5 0 9 4.5 10 7-1 2.5-5 7-10 7S3 14.5 2 12c1-2.5 5-7 10-7zm0 3a4 4 0 1 0 0 8 4 4 0 0 0 0-8z"/></svg>',
    chart: '<svg viewBox="0 0 24 24"><path d="M4 20V10h3v10zm6 0V4h3v16zm6 0v-7h3v7z"/></svg>',
    check: '<svg viewBox="0 0 24 24"><path d="M9.5 16.2 5.3 12l-1.4 1.4 5.6 5.6L20.1 8.4 18.7 7z"/></svg>',
    flag: '<svg viewBox="0 0 24 24"><path d="M5 21V4h9l1 2h5v10h-7l-1-2H7v7z"/></svg>',
    block: '<svg viewBox="0 0 24 24"><path d="M12 2a10 10 0 1 1 0 20 10 10 0 0 1 0-20zm0 2a8 8 0 0 0-6.3 12.9L16.9 5.7A8 8 0 0 0 12 4zm6.3 3.1L7.1 18.3A8 8 0 0 0 18.3 7.1z"/></svg>',
    trash: '<svg viewBox="0 0 24 24"><path d="M9 3h6l1 2h4v2H4V5h4zm-3 6h12l-1 12H7z"/></svg>',
    link: '<svg viewBox="0 0 24 24"><path d="M10.6 13.4a1 1 0 0 1 0-1.4l3.5-3.5a1 1 0 1 1 1.4 1.4L12 13.4a1 1 0 0 1-1.4 0zM7 17a3 3 0 0 1 0-4.2l2-2 1.4 1.4-2 2a1 1 0 0 0 1.4 1.4l2-2 1.4 1.4-2 2A3 3 0 0 1 7 17zm6.6-5.4-1.4-1.4 2-2a1 1 0 0 0-1.4-1.4l-2 2-1.4-1.4 2-2a3 3 0 0 1 4.2 4.2z"/></svg>',
  };

  // ---------- session & API ----------
  AX.me = null; AX.csrf = ''; AX.unread = 0; AX.msgs = 0;
  class ApiError extends Error { constructor(msg, status, data = {}) { super(msg); this.status = status; this.data = data; } }

  async function api(path, { method = 'GET', body, form } = {}) {
    const opts = { method, credentials: 'same-origin', headers: {} };
    if (method !== 'GET') opts.headers['X-CSRF-Token'] = AX.csrf;
    if (form) opts.body = form;
    else if (body !== undefined) { opts.headers['Content-Type'] = 'application/json'; opts.body = JSON.stringify(body); }
    let res;
    try { res = await fetch(path, opts); } catch { throw new ApiError('Network error. Check your connection.', 0); }
    let data = {};
    try { data = await res.json(); } catch { /* empty body */ }
    if (!res.ok) {
      if (res.status === 401 && method !== 'GET') { AX.me = null; renderChrome(); }
      throw new ApiError(data.error || 'Something went wrong', res.status, data);
    }
    return data;
  }

  async function loadMe() {
    try {
      const d = await api('/api/auth/me');
      AX.me = d.user; AX.csrf = d.csrf || ''; AX.unread = d.unread || 0; AX.msgs = d.messages || 0;
    } catch { AX.me = null; }
    renderChrome();
    startPresence();
  }

  // ---------- presence: online / idle / offline, like Discord ----------
  // Each signed-in tab sends a heartbeat. You count as idle after 5 minutes without touching the
  // mouse or keyboard (unless a video is playing). No heartbeat for 2 minutes means offline.
  const IDLE_AFTER = 5 * 60000;
  let lastInput = Date.now(), beatTimer = null, sentIdle = null;
  const PRESENCE = { online: 'Online', idle: 'Idle', offline: 'Offline' };
  const isIdle = () => Date.now() - lastInput > IDLE_AFTER && ![...document.querySelectorAll('video')].some((v) => !v.paused);
  function myPresence() {
    const m = AX.me && AX.me.presence_mode;
    return m === 'invisible' ? 'offline' : m === 'idle' || sentIdle ? 'idle' : 'online';
  }
  function paintMyDot() {
    const d = $('#myDot');
    if (!d || !AX.me) return;
    const p = myPresence();
    d.className = 'pdot ' + p;
    d.title = AX.me.presence_mode === 'invisible' ? 'Appearing offline' : PRESENCE[p];
  }
  function beat() {
    if (!AX.me) return;
    sentIdle = isIdle();
    api('/api/me/heartbeat', { method: 'POST', body: { idle: sentIdle } }).catch(() => {});
    paintMyDot();
  }
  function startPresence() {
    clearInterval(beatTimer);
    if (!AX.me) return;
    beat();
    let n = 0;
    beatTimer = setInterval(() => { n += 1; if (isIdle() !== sentIdle || n % 4 === 0) beat(); }, 15000); // state change, or every minute
  }
  ['pointermove', 'pointerdown', 'keydown', 'wheel', 'touchstart'].forEach((ev) => addEventListener(ev, () => {
    lastInput = Date.now();
    if (sentIdle && AX.me) beat(); // back from idle right away
  }, { passive: true, capture: true }));
  AX.setPresence = async (mode) => {
    await api('/api/me/presence', { method: 'PUT', body: { mode } });
    AX.me.presence_mode = mode;
    beat();
  };
  AX.presenceLabel = PRESENCE;

  async function refreshCounts() {
    if (!AX.me || document.hidden) return;
    try {
      const d = await api('/api/auth/me');
      if (!d.user) { AX.me = null; renderChrome(); return; }
      AX.unread = d.unread || 0; AX.msgs = d.messages || 0;
      paintBadges();
    } catch { /* offline */ }
  }
  setInterval(refreshCounts, 30000);
  document.addEventListener('visibilitychange', refreshCounts);

  function paintBadges() {
    const set = (sel, n) => $$(sel).forEach((b) => { b.textContent = n > 99 ? '99+' : String(n); b.hidden = !AX.me || !n; });
    set('[data-badge="inbox"]', AX.unread);
    set('[data-badge="msgs"]', AX.msgs);
  }

  function needAuth(mode = 'login') {
    if (AX.me) return false;
    openAuth(mode);
    return true;
  }

  function fail(err) {
    if (err && err.status === 401) { openAuth('login'); return; }
    toast((err && err.message) || 'Something went wrong');
  }

  // ---------- chrome ----------
  function renderChrome() {
    const me = AX.me;
    $('#topRight').innerHTML = me
      ? `<a class="btn grad" href="#/upload">${I.upload} Upload</a>
        <a class="icon-btn bell" href="#/messages" aria-label="Messages" title="Messages">${I.send}<span class="badge-n" data-badge="msgs" hidden></span></a>
        <a class="icon-btn bell" href="#/inbox" aria-label="Inbox" title="Inbox">${I.bell}<span class="badge-n" data-badge="inbox" hidden></span></a>
        <a class="me-chip" href="#/@${esc(me.username)}" title="Your Channel"><span class="av-wrap">${avatar(me.display_name, 'sm', me.avatar)}<span class="pdot" id="myDot"></span></span><b>${esc(me.display_name)}</b>${check(me.verified)}</a>
        <a class="icon-btn" href="#/settings" aria-label="Settings" title="Settings">${I.gear}</a>`
      : '<button class="btn ghost" data-auth="signup">Sign up</button><button class="btn grad" data-auth="login">Sign in</button>';
    $('#sideCta').hidden = !!me;
    $$('[data-me-only]').forEach((el) => { el.hidden = !me; });
    $('#navAdmin').hidden = !(me && me.role === 'admin');
    $('#navProfile').href = me ? '#/@' + me.username : '#/me';
    const vb = $('#verifyBar');
    vb.hidden = !(me && !me.email_verified) || store.get('verifyDismissed', 0) === me.username;
    paintBadges();
  }

  async function loadAnnouncement() {
    const bar = $('#announce');
    try {
      const { announcement: a } = await api('/api/announcement');
      if (!a || store.get('annDismissed', 0) === a.id) { bar.hidden = true; return; }
      bar.className = 'announce ' + (a.level || 'info');
      bar.innerHTML = `<span>${esc(a.text)}</span>${a.link ? `<a href="${esc(a.link)}" ${a.link.startsWith('http') ? 'target="_blank" rel="noopener noreferrer"' : ''}>Learn more</a>` : ''}<button class="icon-btn x" aria-label="Dismiss">×</button>`;
      bar.hidden = false;
      $('.x', bar).onclick = () => { store.set('annDismissed', a.id); bar.hidden = true; };
    } catch { bar.hidden = true; }
  }

  let toastTimer;
  function toast(msg) {
    const t = $('#toast');
    t.textContent = msg;
    t.classList.add('on');
    clearTimeout(toastTimer);
    toastTimer = setTimeout(() => t.classList.remove('on'), 2600);
  }

  // ---------- modal ----------
  let modalClose = null;
  function openModal(html, onClose, wide = false) {
    $('#modalCard').className = 'modal-card' + (wide ? ' wide' : '');
    $('#modalCard').innerHTML = `<button class="icon-btn x" data-close-modal aria-label="Close">×</button>${html}`;
    $('#modal').hidden = false;
    modalClose = onClose || null;
    const first = $('#modalCard input:not([type=radio]):not([type=hidden]), #modalCard textarea');
    if (first) first.focus();
  }
  function closeModal() {
    if ($('#modal').hidden) return;
    $('#modal').hidden = true;
    $('#modalCard').innerHTML = '';
    if (modalClose) { const f = modalClose; modalClose = null; f(); }
  }
  $('#modal').addEventListener('mousedown', (e) => { if (e.target.id === 'modal') closeModal(); });

  function confirmBox({ title, text, ok = 'Confirm', danger = false }) {
    return new Promise((resolve) => {
      let answered = false;
      openModal(`<h2>${esc(title)}</h2><p class="sub">${esc(text)}</p>
        <div class="row-btns"><button class="btn ghost" data-close-modal>Cancel</button><button class="btn ${danger ? 'danger' : 'grad'}" id="okBtn">${esc(ok)}</button></div>`,
      () => { if (!answered) resolve(false); });
      $('#okBtn').onclick = () => { answered = true; closeModal(); resolve(true); };
    });
  }

  function inputBox({ title, label, value = '', ok = 'Save', max = 60 }) {
    return new Promise((resolve) => {
      let answered = false;
      openModal(`<h2>${esc(title)}</h2><form id="ibForm"><label class="field"><span>${esc(label)}</span><input name="v" maxlength="${max}" value="${esc(value)}" required></label>
        <div class="row-btns"><button type="button" class="btn ghost" data-close-modal>Cancel</button><button class="btn grad">${esc(ok)}</button></div></form>`,
      () => { if (!answered) resolve(null); });
      $('#ibForm').onsubmit = (e) => { e.preventDefault(); answered = true; const v = e.target.v.value.trim(); closeModal(); resolve(v); };
    });
  }

  // ---------- passwords ----------
  const pwField = (name, label, autocomplete, { meter = false, hint = '' } = {}) => `
    <label class="field"><span>${label}</span><span class="pw-wrap"><input name="${name}" type="password" autocomplete="${autocomplete}" maxlength="128" required ${meter ? 'data-meter' : ''}>
      <button type="button" class="pw-toggle" aria-label="Show password">Show</button></span>
      ${meter ? '<span class="meter" data-s="0" aria-hidden="true"><i></i><i></i><i></i><i></i></span>' : ''}
      <small>${hint}</small></label>`;
  function pwScore(pw) {
    if (pw.length < 10) return pw.length ? 1 : 0;
    const kinds = [/[a-z]/, /[A-Z]/, /[0-9]/, /[^A-Za-z0-9]/].filter((r) => r.test(pw)).length;
    let s = 2;
    if (pw.length >= 14 || kinds >= 3) s++;
    if (pw.length >= 18 || (pw.length >= 12 && kinds >= 4)) s++;
    if (new Set(pw.toLowerCase()).size < 5 || /^(?:password|qwerty|123456|letmein|welcome)/i.test(pw)) s = 1;
    return s;
  }
  const PW_WORDS = ['', 'Too weak', 'Okay', 'Good', 'Strong'];
  document.addEventListener('input', (e) => {
    const inp = e.target.closest('[data-meter]');
    if (!inp) return;
    const sc = pwScore(inp.value), field = inp.closest('.field');
    $('.meter', field).dataset.s = sc;
    $('small', field).textContent = inp.value ? PW_WORDS[sc] : 'At least 10 characters. A short phrase works well.';
  });

  // ---------- sign in / sign up / two-factor / forgot ----------
  function openAuth(mode) {
    if (mode === 'forgot') return openForgot();
    const signup = mode === 'signup';
    openModal(`<div class="auth-head"><img src="/logo.png" alt=""><div><h2>${signup ? 'Join Axiom' : 'Welcome back'}</h2>
      <p class="sub">${signup ? 'Create an account to post, like, comment and follow.' : 'Sign in to your Axiom account.'}</p></div></div>
      <form id="authForm" novalidate>${signup ? `
        <label class="field"><span>Username</span><input name="username" autocomplete="username" maxlength="24" required><small>3–24 characters: letters, numbers, _ or .</small></label>
        <label class="field"><span>Display name (optional)</span><input name="display_name" autocomplete="nickname" maxlength="40"></label>
        <label class="field"><span>Email</span><input name="email" type="email" autocomplete="email" maxlength="254" required></label>
        ${pwField('password', 'Password', 'new-password', { meter: true, hint: 'At least 10 characters. A short phrase works well.' })}
        <label class="field" id="codeField" hidden><span>Owner setup code</span><input name="setup_code" class="mono" autocomplete="off" maxlength="40"><small>Printed in the server terminal when Axiom starts.</small></label>` : `
        <label class="field"><span>Username or email</span><input name="login" autocomplete="username" maxlength="254" required></label>
        ${pwField('password', 'Password', 'current-password')}
        <p class="forgot"><button type="button" data-auth="forgot">Forgot password?</button></p>`}
        <p class="err" id="authErr"></p>
        <button class="btn grad wide">${signup ? 'Create account' : 'Sign in'}</button>
      </form>
      <p class="swap">${signup ? 'Already have an account? <button data-auth="login">Sign in</button>' : 'New to Axiom? <button data-auth="signup">Create an account</button>'}</p>`);
    $('#authForm').onsubmit = async (e) => {
      e.preventDefault();
      const f = e.target, btn = $('button.wide', f), body = Object.fromEntries(new FormData(f));
      if (!body.setup_code) delete body.setup_code;
      btn.disabled = true;
      $('#authErr').textContent = '';
      try {
        const r = await api(signup ? '/api/auth/signup' : '/api/auth/login', { method: 'POST', body });
        if (r.need_2fa) return openTwoFactor(r.ticket);
        await signedIn(signup);
      } catch (err) {
        $('#authErr').textContent = err.message;
        if (err.data && err.data.need_setup_code && $('#codeField')) { $('#codeField').hidden = false; $('#codeField input').focus(); }
        btn.disabled = false;
      }
    };
  }

  async function signedIn(isNew) {
    await loadMe();
    closeModal();
    toast(isNew ? `Welcome to Axiom, ${AX.me.display_name}! Check your email to confirm it.` : `Signed in as @${AX.me.username}`);
    AX.route();
  }

  function openTwoFactor(ticket) {
    openModal(`<div class="auth-head"><span class="auth-ico">${I.lock}</span><div><h2>Two-factor sign-in</h2>
      <p class="sub">Enter the 6-digit code from your authenticator app, or one of your recovery codes.</p></div></div>
      <form id="tfForm"><label class="field"><span>Code</span><input name="code" class="mono big-code" inputmode="numeric" autocomplete="one-time-code" maxlength="12" required></label>
      <p class="err" id="tfErr"></p><button class="btn grad wide">Verify</button></form>`);
    $('#tfForm').onsubmit = async (e) => {
      e.preventDefault();
      try {
        const r = await api('/api/auth/2fa', { method: 'POST', body: { ticket, code: e.target.code.value } });
        await signedIn(false);
        if (r.recovery_codes_left !== undefined && r.recovery_codes_left < 3) toast(`Only ${r.recovery_codes_left} recovery codes left. Make new ones in Settings.`);
      } catch (err) {
        $('#tfErr').textContent = err.message;
        if (err.status === 400 || err.status === 429) setTimeout(() => openAuth('login'), 1600);
      }
    };
  }

  function openForgot() {
    openModal(`<h2>Reset your password</h2><p class="sub">Enter your account's email and we'll send you a link to choose a new password.</p>
      <form id="fgForm"><label class="field"><span>Email</span><input name="email" type="email" autocomplete="email" required></label>
      <p class="err" id="fgErr"></p><button class="btn grad wide">Send reset link</button></form>
      <p class="swap"><button data-auth="login">Back to sign in</button></p>`);
    $('#fgForm').onsubmit = async (e) => {
      e.preventDefault();
      try {
        const r = await api('/api/auth/forgot', { method: 'POST', body: { email: e.target.email.value } });
        openModal(`<h2>Check your email</h2><p class="sub">If an account uses that address, a reset link is on its way. It works for 1 hour.</p>
          ${r.dev_mode ? '<p class="note-box">This server has no email service set up yet, so the email was printed in the server terminal instead. Copy the link from there.</p>' : ''}
          <button class="btn grad wide" data-close-modal>OK</button>`);
      } catch (err) { $('#fgErr').textContent = err.message; }
    };
  }

  // ---------- image cropper (re-encoding in the browser also drops EXIF data) ----------
  function openCropper(file, { aspect, outW, outH, round, title }) {
    return new Promise((resolve) => {
      let done = false;
      const finish = (v) => { if (!done) { done = true; resolve(v); } };
      const url = URL.createObjectURL(file);
      const img = new Image();
      img.onerror = () => { URL.revokeObjectURL(url); toast('That image couldn\'t be opened. Try a JPEG or PNG.'); finish(null); };
      img.onload = () => {
        const W = aspect === 1 ? 360 : 600, H = Math.round(W / aspect);
        openModal(`<h2>${esc(title)}</h2><p class="sub">Drag to move. Use the slider to zoom.</p>
          <div class="crop ${round ? 'round' : ''}"><canvas id="cropCv" width="${W}" height="${H}"></canvas></div>
          <label class="field"><span>Zoom</span><input type="range" id="cropZoom" min="1" max="4" step="0.01" value="1"></label>
          <div class="row-btns"><button class="btn ghost" data-close-modal>Cancel</button><button class="btn grad" id="cropOk">Save</button></div>`,
        () => { URL.revokeObjectURL(url); finish(null); }, true);
        const cv = $('#cropCv'), ctx = cv.getContext('2d');
        const base = Math.max(W / img.naturalWidth, H / img.naturalHeight);
        let zoom = 1, x = 0, y = 0;
        const clamp = () => {
          const sw = img.naturalWidth * base * zoom, sh = img.naturalHeight * base * zoom;
          x = Math.min(0, Math.max(W - sw, x)); y = Math.min(0, Math.max(H - sh, y));
        };
        const draw = (c, k) => { c.fillStyle = '#000'; c.fillRect(0, 0, W * k, H * k); c.drawImage(img, x * k, y * k, img.naturalWidth * base * zoom * k, img.naturalHeight * base * zoom * k); };
        x = (W - img.naturalWidth * base) / 2; y = (H - img.naturalHeight * base) / 2; draw(ctx, 1);
        $('#cropZoom').oninput = (e) => {
          const cx = W / 2, cy = H / 2, old = zoom;
          zoom = +e.target.value;
          x = cx - ((cx - x) * zoom) / old; y = cy - ((cy - y) * zoom) / old;
          clamp(); draw(ctx, 1);
        };
        let drag = null;
        cv.onpointerdown = (e) => { drag = { px: e.clientX, py: e.clientY, x, y }; cv.setPointerCapture(e.pointerId); };
        cv.onpointermove = (e) => { if (!drag) return; x = drag.x + e.clientX - drag.px; y = drag.y + e.clientY - drag.py; clamp(); draw(ctx, 1); };
        cv.onpointerup = () => { drag = null; };
        $('#cropOk').onclick = () => {
          const out = document.createElement('canvas');
          out.width = outW; out.height = outH;
          draw(out.getContext('2d'), outW / W);
          out.toBlob((b) => { finish(b); closeModal(); }, 'image/jpeg', 0.9);
        };
      };
      img.src = url;
    });
  }

  function describeUA(ua) {
    const b = /Edg\//.test(ua) ? 'Edge' : /OPR\//.test(ua) ? 'Opera' : /Firefox\//.test(ua) ? 'Firefox' : /Chrome\//.test(ua) ? 'Chrome' : /Safari\//.test(ua) ? 'Safari' : '';
    const os = /Windows/.test(ua) ? 'Windows' : /Mac OS X/.test(ua) ? 'Mac' : /Android/.test(ua) ? 'Android' : /iPhone|iPad/.test(ua) ? 'iOS' : /Linux/.test(ua) ? 'Linux' : '';
    return b && os ? `${b} on ${os}` : b || os || 'Unknown device';
  }

  const emptyState = (icon, title, text, action = '') =>
    `<div class="empty"><span class="empty-ico">${icon}</span><h2>${esc(title)}</h2><p>${esc(text)}</p>${action}</div>`;

  // ---------- charts (plain SVG) ----------
  // Draws a smooth area chart of [{day, n}] into `el`, redrawn on resize.
  function areaChart(el, points, { label = '' } = {}) {
    const draw = () => {
      const W = el.clientWidth, H = el.clientHeight || 180;
      if (!W) return;
      const pad = { l: 36, r: 8, t: 10, b: 22 };
      const max = Math.max(1, ...points.map((p) => p.n));
      const nice = max <= 5 ? 5 : Math.ceil(max / Math.pow(10, Math.floor(Math.log10(max)))) * Math.pow(10, Math.floor(Math.log10(max)));
      const X = (i) => pad.l + (i * (W - pad.l - pad.r)) / Math.max(1, points.length - 1);
      const Y = (n) => pad.t + (H - pad.t - pad.b) * (1 - n / nice);
      const line = points.map((p, i) => `${i ? 'L' : 'M'}${X(i).toFixed(1)},${Y(p.n).toFixed(1)}`).join('');
      const area = `${line}L${X(points.length - 1)},${Y(0)}L${X(0)},${Y(0)}Z`;
      const ticks = [0, nice / 2, nice].map((v) => `<line x1="${pad.l}" x2="${W - pad.r}" y1="${Y(v)}" y2="${Y(v)}" class="grid"/><text x="${pad.l - 6}" y="${Y(v) + 4}" text-anchor="end">${fmt(Math.round(v))}</text>`).join('');
      const step = Math.max(1, Math.ceil(points.length / (W < 500 ? 4 : 7)));
      const xl = points.map((p, i) => ((i % step === 0 && i < points.length - step / 2) || i === points.length - 1 ? `<text x="${X(i)}" y="${H - 4}" text-anchor="${i === 0 ? 'start' : i === points.length - 1 ? 'end' : 'middle'}">${new Date(p.day * 1000).toLocaleDateString(undefined, { month: 'short', day: 'numeric', timeZone: 'UTC' })}</text>` : '')).join('');
      const gid = 'g' + Math.random().toString(36).slice(2, 8);
      el.innerHTML = `<svg width="${W}" height="${H}" role="img" aria-label="${esc(label)}"><defs><linearGradient id="${gid}" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#1a7cff" stop-opacity=".45"/><stop offset="1" stop-color="#1a7cff" stop-opacity="0"/></linearGradient></defs>
        ${ticks}<path d="${area}" fill="url(#${gid})"/><path d="${line}" class="ln"/>${xl}
        ${points.map((p, i) => `<circle cx="${X(i)}" cy="${Y(p.n)}" r="9" class="hit"><title>${new Date(p.day * 1000).toLocaleDateString(undefined, { timeZone: 'UTC' })}: ${p.n}</title></circle>`).join('')}</svg>`;
    };
    draw();
    const ro = new ResizeObserver(draw);
    ro.observe(el);
  }

  Object.assign(AX, { $, $$, esc, fmt, ago, date, when, dur, hue, avatar, check, richText, store, I, ApiError, api, loadMe, refreshCounts, paintBadges, needAuth, fail, renderChrome, loadAnnouncement, toast, openModal, closeModal, confirmBox, inputBox, pwField, openAuth, openCropper, describeUA, emptyState, areaChart });
}

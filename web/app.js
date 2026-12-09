// Axiom web client. Plain JavaScript, no build step.
// Every piece of user content goes through esc() or textContent before it reaches the page.
'use strict';
{
  const $ = (s, r = document) => r.querySelector(s);
  const $$ = (s, r = document) => [...r.querySelectorAll(s)];
  const view = $('#view');

  // ---------- small helpers ----------
  const esc = (s) => String(s ?? '').replace(/[&<>"']/g, (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' }[c]));
  const fmt = (n) => (n >= 1e6 ? (n / 1e6).toFixed(1).replace(/\.0$/, '') + 'M' : n >= 1e4 ? (n / 1e3).toFixed(1).replace(/\.0$/, '') + 'K' : String(n));
  const ago = (ts) => {
    const s = Math.max(1, Date.now() / 1000 - ts);
    if (s < 60) return 'just now';
    if (s < 3600) return Math.floor(s / 60) + 'm ago';
    if (s < 86400) return Math.floor(s / 3600) + 'h ago';
    if (s < 86400 * 30) return Math.floor(s / 86400) + 'd ago';
    return new Date(ts * 1000).toLocaleDateString();
  };
  const date = (ts) => (ts ? new Date(ts * 1000).toLocaleDateString(undefined, { year: 'numeric', month: 'short', day: 'numeric' }) : '—');
  const hue = (name) => { let h = 0; for (const c of String(name)) h = (h * 31 + c.charCodeAt(0)) >>> 0; return 'c' + (h % 6); };
  const avatar = (name, size = '', url = '') => (url
    ? `<img class="av ${size}" src="${esc(url)}" alt="" loading="lazy">`
    : `<span class="av ${size} ${hue(name)}" aria-hidden="true">${esc(String(name || '?')[0])}</span>`);
  // Blue checkmark = verified personal account, gold = verified business account.
  const check = (kind) => (kind === 'personal' || kind === 'business'
    ? `<svg class="vf vf-${kind}" viewBox="0 0 24 24" role="img" aria-label="Verified ${kind} account"><title>Verified ${kind} account</title><path d="M12 1.5l2.4 1.8 3-.2.9 2.9 2.5 1.7-.9 2.9.9 2.9-2.5 1.7-.9 2.9-3-.2L12 22.5l-2.4-1.8-3 .2-.9-2.9-2.5-1.7.9-2.9-.9-2.9 2.5-1.7.9-2.9 3 .2z"/><path class="tick" d="M10.6 15.6 7.3 12.3l1.4-1.4 1.9 1.9 4.7-4.7 1.4 1.4z"/></svg>`
    : '');
  const richText = (s) => esc(s)
    .replace(/#([A-Za-z0-9_]{1,40})/g, '<a class="tag" href="#/discover?tag=$1">#$1</a>')
    .replace(/(^|\s)@([a-z0-9_.]{3,24})/g, '$1<a class="tag" href="#/@$2">@$2</a>');

  const I = {
    heart: '<svg viewBox="0 0 24 24"><path d="M12 21s-8-5.2-8-11.2A4.6 4.6 0 0 1 12 6.6a4.6 4.6 0 0 1 8 3.2C20 15.8 12 21 12 21z"/></svg>',
    chat: '<svg viewBox="0 0 24 24"><path d="M12 3c5 0 9 3.4 9 7.6s-4 7.6-9 7.6c-1 0-2-.1-2.9-.4L4 20l1.3-3.9C3.8 14.7 3 12.8 3 10.6 3 6.4 7 3 12 3z"/></svg>',
    share: '<svg viewBox="0 0 24 24"><path d="M14 4l8 8-8 8v-5c-6 0-9 2-11 5 1-6 4-10 11-11z"/></svg>',
    more: '<svg viewBox="0 0 24 24"><circle cx="5" cy="12" r="2"/><circle cx="12" cy="12" r="2"/><circle cx="19" cy="12" r="2"/></svg>',
    play: '<svg viewBox="0 0 24 24" fill="#fff"><path d="M7 4v16l13-8z"/></svg>',
    mute: '<svg viewBox="0 0 24 24"><path d="M3 9h4l5-4v14l-5-4H3zm13.6 3 2.7-2.7 1.4 1.4-2.7 2.7 2.7 2.7-1.4 1.4-2.7-2.7-2.7 2.7-1.4-1.4 2.7-2.7-2.7-2.7 1.4-1.4z"/></svg>',
    sound: '<svg viewBox="0 0 24 24"><path d="M3 9h4l5-4v14l-5-4H3zm13-1a6 6 0 0 1 0 8l-1.4-1.4a4 4 0 0 0 0-5.2zm2.8-2.8a10 10 0 0 1 0 13.6l-1.4-1.4a8 8 0 0 0 0-10.8z"/></svg>',
    up: '<svg viewBox="0 0 24 24"><path d="M12 7l7 7-1.4 1.4L12 9.8l-5.6 5.6L5 14z"/></svg>',
    down: '<svg viewBox="0 0 24 24"><path d="M12 17l-7-7 1.4-1.4 5.6 5.6 5.6-5.6L19 10z"/></svg>',
    film: '<svg viewBox="0 0 24 24"><path d="M4 4h16v16H4zm2 2v2h2V6zm10 0v2h2V6zM6 11v2h2v-2zm10 0v2h2v-2zM6 16v2h2v-2zm10 0v2h2v-2zM10 6v12h4V6z"/></svg>',
    lock: '<svg viewBox="0 0 24 24"><path d="M12 2a5 5 0 0 1 5 5v3h2v12H5V10h2V7a5 5 0 0 1 5-5zm0 2a3 3 0 0 0-3 3v3h6V7a3 3 0 0 0-3-3z"/></svg>',
    upload: '<svg viewBox="0 0 24 24"><path d="M11 16V7.8L7.4 11.4 6 10l6-6 6 6-1.4 1.4L13 7.8V16zm-7 2h16v2H4z"/></svg>',
  };

  // ---------- session & API ----------
  let me = null;
  let csrf = '';
  let unread = 0;

  class ApiError extends Error { constructor(msg, status, data = {}) { super(msg); this.status = status; this.data = data; } }

  async function api(path, { method = 'GET', body } = {}) {
    const opts = { method, credentials: 'same-origin', headers: {} };
    if (method !== 'GET') opts.headers['X-CSRF-Token'] = csrf;
    if (body !== undefined) { opts.headers['Content-Type'] = 'application/json'; opts.body = JSON.stringify(body); }
    let res;
    try { res = await fetch(path, opts); } catch { throw new ApiError('Network error. Check your connection.', 0); }
    let data = {};
    try { data = await res.json(); } catch { /* empty body */ }
    if (!res.ok) {
      if (res.status === 401 && method !== 'GET') { me = null; renderChrome(); }
      throw new ApiError(data.error || 'Something went wrong', res.status, data);
    }
    return data;
  }

  async function loadMe() {
    try {
      const d = await api('/api/auth/me');
      me = d.user; csrf = d.csrf || ''; unread = d.unread || 0;
    } catch { me = null; }
    renderChrome();
  }

  // Keep the inbox badge fresh without re-rendering the page.
  async function refreshUnread() {
    if (!me || document.hidden) return;
    try {
      const d = await api('/api/auth/me');
      if (!d.user) { me = null; renderChrome(); return; }
      unread = d.unread || 0;
      paintBadges();
    } catch { /* offline: try again later */ }
  }
  setInterval(refreshUnread, 45000);
  document.addEventListener('visibilitychange', refreshUnread);

  function paintBadges() {
    const txt = unread > 99 ? '99+' : String(unread);
    $$('[data-badge]').concat([$('#navBadge')]).forEach((b) => { if (!b) return; b.textContent = txt; b.hidden = !me || !unread; });
  }

  function needAuth(mode = 'login') {
    if (me) return false;
    openAuth(mode);
    return true;
  }

  function fail(err) {
    if (err.status === 401) { openAuth('login'); return; }
    toast(err.message || 'Something went wrong');
  }

  // ---------- chrome ----------
  function renderChrome() {
    const tr = $('#topRight');
    if (me) {
      tr.innerHTML = `<a class="btn ghost" href="#/upload">${I.upload.replace('<svg', '<svg width="18" height="18"')} Upload</a>
        <a class="icon-btn bell" href="#/inbox" aria-label="Inbox" title="Inbox"><svg viewBox="0 0 24 24" width="22" height="22"><path d="M12 22a2.5 2.5 0 0 0 2.4-2h-4.8a2.5 2.5 0 0 0 2.4 2zm7-6V11a7 7 0 0 0-5.5-6.8V3a1.5 1.5 0 0 0-3 0v1.2A7 7 0 0 0 5 11v5l-2 2v1h18v-1z"/></svg><span class="badge-n" data-badge hidden></span></a>
        <a class="me-chip" href="#/@${esc(me.username)}" title="Your Channel">${avatar(me.display_name, 'sm', me.avatar)}<b>${esc(me.display_name)}</b>${check(me.verified)}</a>
        <a class="icon-btn" href="#/settings" aria-label="Settings" title="Settings"><svg viewBox="0 0 24 24" width="22" height="22"><path d="M19.4 13a7.5 7.5 0 0 0 0-2l2.1-1.6-2-3.5-2.5 1a7.6 7.6 0 0 0-1.7-1L15 3h-4l-.4 2.9c-.6.2-1.2.6-1.7 1l-2.5-1-2 3.5L6.6 11a7.5 7.5 0 0 0 0 2l-2.1 1.6 2 3.5 2.5-1c.5.4 1.1.8 1.7 1L11 21h4l.4-2.9c.6-.2 1.2-.6 1.7-1l2.5 1 2-3.5zM13 15.5a3.5 3.5 0 1 1 0-7 3.5 3.5 0 0 1 0 7z"/></svg></a>`;
    } else {
      tr.innerHTML = '<button class="btn ghost" data-auth="signup">Sign up</button><button class="btn" data-auth="login">Sign in</button>';
    }
    $('#sideCta').hidden = !!me;
    $('#navAdmin').hidden = !(me && me.role === 'admin');
    $('#navProfile').href = me ? '#/@' + me.username : '#/me';
    paintBadges();
  }

  let toastTimer;
  function toast(msg) {
    const t = $('#toast');
    t.textContent = msg;
    t.classList.add('on');
    clearTimeout(toastTimer);
    toastTimer = setTimeout(() => t.classList.remove('on'), 2400);
  }

  // ---------- modal ----------
  let modalClose = null;
  function openModal(html, onClose) {
    $('#modalCard').innerHTML = `<button class="icon-btn x" data-close-modal aria-label="Close">×</button>${html}`;
    $('#modal').hidden = false;
    modalClose = onClose || null;
    const first = $('#modalCard input, #modalCard textarea, #modalCard .btn');
    if (first) first.focus();
  }
  function closeModal() {
    $('#modal').hidden = true;
    $('#modalCard').innerHTML = '';
    if (modalClose) { const f = modalClose; modalClose = null; f(); }
  }
  $('#modal').addEventListener('mousedown', (e) => { if (e.target.id === 'modal') closeModal(); });

  function confirmBox({ title, text, ok = 'Confirm', danger = false }) {
    return new Promise((resolve) => {
      let answered = false;
      openModal(`<h2>${esc(title)}</h2><p class="sub">${esc(text)}</p>
        <div class="row-btns"><button class="btn ghost" data-close-modal>Cancel</button><button class="btn ${danger ? 'danger' : ''}" id="okBtn">${esc(ok)}</button></div>`,
        () => { if (!answered) resolve(false); });
      $('#okBtn').onclick = () => { answered = true; closeModal(); resolve(true); };
    });
  }

  const pwField = (name, label, autocomplete, { meter = false, hint = '' } = {}) => `
    <label class="field"><span>${label}</span><span class="pw-wrap"><input name="${name}" type="password" autocomplete="${autocomplete}" maxlength="128" required ${meter ? 'data-meter' : ''}>
      <button type="button" class="pw-toggle" aria-label="Show password">Show</button></span>
      ${meter ? '<span class="meter" data-s="0" aria-hidden="true"><i></i><i></i><i></i><i></i></span>' : ''}
      <small>${hint}</small></label>`;

  // Rough strength estimate for the meter; the server enforces the real rules.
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
    const sc = pwScore(inp.value);
    const field = inp.closest('.field');
    $('.meter', field).dataset.s = sc;
    $('small', field).textContent = inp.value ? PW_WORDS[sc] : 'At least 10 characters. A short phrase works well.';
  });

  function openAuth(mode) {
    const signup = mode === 'signup';
    openModal(signup ? `
      <h2>Join Axiom</h2><p class="sub">Create an account to post, like, comment and follow.</p>
      <form id="authForm" novalidate>
        <label class="field"><span>Username</span><input name="username" autocomplete="username" maxlength="24" required><small>3–24 characters: letters, numbers, _ or .</small></label>
        <label class="field"><span>Display name (optional)</span><input name="display_name" autocomplete="nickname" maxlength="40"></label>
        <label class="field"><span>Email</span><input name="email" type="email" autocomplete="email" maxlength="254" required></label>
        ${pwField('password', 'Password', 'new-password', { meter: true, hint: 'At least 10 characters. A short phrase works well.' })}
        <label class="field" id="codeField" hidden><span>Owner setup code</span><input name="setup_code" class="code-box" autocomplete="off" maxlength="40"><small>Printed in the server terminal when Axiom starts.</small></label>
        <p class="err" id="authErr"></p>
        <button class="btn">Create account</button>
      </form>
      <p class="swap">Already have an account? <button data-auth="login">Sign in</button></p>` : `
      <h2>Welcome back</h2><p class="sub">Sign in to your Axiom account.</p>
      <form id="authForm" novalidate>
        <label class="field"><span>Username or email</span><input name="login" autocomplete="username" maxlength="254" required></label>
        ${pwField('password', 'Password', 'current-password')}
        <p class="err" id="authErr"></p>
        <button class="btn">Sign in</button>
      </form>
      <p class="swap">New to Axiom? <button data-auth="signup">Create an account</button></p>`);
    $('#authForm').onsubmit = async (e) => {
      e.preventDefault();
      const f = e.target, btn = $('button:not(.pw-toggle)', f), body = Object.fromEntries(new FormData(f));
      if (!body.setup_code) delete body.setup_code;
      btn.disabled = true;
      $('#authErr').textContent = '';
      try {
        await api(signup ? '/api/auth/signup' : '/api/auth/login', { method: 'POST', body });
        await loadMe();
        closeModal();
        toast(signup ? `Welcome to Axiom, ${me.display_name}!` : `Signed in as @${me.username}`);
        route();
      } catch (err) {
        $('#authErr').textContent = err.message;
        if (err.data && err.data.need_setup_code && $('#codeField')) { $('#codeField').hidden = false; $('#codeField input').focus(); }
        btn.disabled = false;
      }
    };
  }

  // ---------- video pieces ----------
  let muted = true;
  const viewed = new Set();

  const playerHtml = (v) => `
    <div class="player">
      <video src="${esc(v.url)}" ${v.poster ? `poster="${esc(v.poster)}"` : ''} loop playsinline preload="metadata" ${muted ? 'muted' : ''}></video>
      <div class="shade"></div>
      <button class="mute" data-act="mute" aria-label="${muted ? 'Unmute' : 'Mute'}">${muted ? I.mute : I.sound}</button>
      <div class="paused" hidden>${I.play}</div>
      <div class="info"><a class="handle" href="#/@${esc(v.author.username)}">@${esc(v.author.username)}${check(v.author.verified)}</a> <span class="muted">· ${ago(v.created_at)}</span>
        ${v.caption ? `<p>${richText(v.caption)}</p>` : ''}</div>
      <div class="progress"><i></i></div>
    </div>`;

  const railHtml = (v) => `
    <div class="rail">
      <div class="who"><a href="#/@${esc(v.author.username)}" title="${esc(v.author.display_name)}">${avatar(v.author.display_name, '', v.author.avatar)}</a>
        ${v.mine ? '' : `<button class="fol ${v.following ? 'done' : ''}" data-follow="${esc(v.author.username)}" aria-label="${v.following ? 'Unfollow' : 'Follow'} @${esc(v.author.username)}">${v.following ? '✓' : '+'}</button>`}</div>
      <button class="act ${v.liked ? 'liked' : ''}" data-act="like" aria-label="Like"><span class="ic">${I.heart}</span><span class="n">${fmt(v.likes)}</span></button>
      <button class="act" data-act="comment" aria-label="Comments"><span class="ic">${I.chat}</span><span class="n">${fmt(v.comments)}</span></button>
      <button class="act" data-act="share" aria-label="Copy link"><span class="ic">${I.share}</span><span>Share</span></button>
      <button class="act" data-act="more" aria-label="More options"><span class="ic">${I.more}</span></button>
    </div>`;

  const tileHtml = (v) => `<a class="tile" href="#/v/${v.id}" data-preview>
      <video src="${esc(v.url)}${v.poster ? '' : '#t=0.1'}" ${v.poster ? `poster="${esc(v.poster)}" preload="none"` : 'preload="metadata"'} muted loop playsinline></video>
      <span class="meta"><span>@${esc(v.author ? v.author.username : '')}${v.author ? check(v.author.verified) : ''}</span><span>♥ ${fmt(v.likes)}</span></span></a>`;

  // Videos currently on screen, by id, so actions can update their counts.
  const videos = new Map();
  let activeVideo = null;

  function activate(el) {
    if (activeVideo === el) return;
    if (activeVideo) activeVideo.pause();
    activeVideo = el;
    if (!el) return;
    el.muted = muted;
    el.currentTime = 0;
    el.play().catch(() => {});
    const host = el.closest('[data-id]');
    const id = host && host.dataset.id;
    if (id && !viewed.has(id)) {
      setTimeout(() => {
        if (activeVideo === el && !viewed.has(id)) { viewed.add(id); api(`/api/videos/${id}/view`, { method: 'POST' }).catch(() => {}); }
      }, 2000);
    }
  }

  function tick() {
    requestAnimationFrame(tick);
    if (!activeVideo || !activeVideo.duration) return;
    const bar = activeVideo.parentElement.querySelector('.progress i');
    if (bar) bar.style.width = (activeVideo.currentTime / activeVideo.duration) * 100 + '%';
  }
  requestAnimationFrame(tick);

  function burst(player, e) {
    const r = player.getBoundingClientRect();
    const d = document.createElement('div');
    d.className = 'burst';
    d.innerHTML = I.heart;
    d.style.left = e.clientX - r.left + 'px';
    d.style.top = e.clientY - r.top + 'px';
    player.appendChild(d);
    setTimeout(() => d.remove(), 800);
  }

  async function toggleLike(id, host, forceOn = false) {
    if (needAuth()) return;
    const v = videos.get(String(id));
    if (forceOn && v && v.liked) return;
    try {
      const r = await api(`/api/videos/${id}/like`, { method: 'POST' });
      if (v) { v.liked = r.liked; v.likes = r.likes; }
      $$(`[data-id="${id}"] [data-act="like"]`).forEach((b) => { b.classList.toggle('liked', r.liked); $('.n', b).textContent = fmt(r.likes); });
    } catch (err) { fail(err); }
    void host;
  }

  async function toggleFollow(username) {
    if (needAuth()) return;
    try {
      const r = await api(`/api/users/${encodeURIComponent(username)}/follow`, { method: 'POST' });
      $$(`[data-follow="${CSS.escape(username)}"]`).forEach((b) => {
        b.classList.toggle('done', r.following);
        if (b.classList.contains('fol')) b.textContent = r.following ? '✓' : '+';
        else { b.textContent = r.following ? 'Following' : 'Follow'; b.classList.toggle('ghost', r.following); }
      });
      for (const v of videos.values()) if (v.author.username === username) v.following = r.following;
      toast(r.following ? `Following @${username}` : `Unfollowed @${username}`);
    } catch (err) { fail(err); }
  }

  async function copyLink(id) {
    const link = `${location.origin}/#/v/${id}`;
    try { await navigator.clipboard.writeText(link); toast('Link copied'); } catch { toast(link); }
  }

  function moreMenu(id) {
    const v = videos.get(String(id));
    if (!v) return;
    const canDelete = me && (v.mine || me.role === 'admin');
    openModal(`<h2>Video options</h2><p class="sub">@${esc(v.author.username)}</p>
      <div class="chips">
        <button class="btn ghost" id="mCopy">Copy link</button>
        ${v.mine ? '' : '<button class="btn ghost" id="mReport">Report</button>'}
        ${canDelete ? '<button class="btn danger" id="mDelete">Delete video</button>' : ''}
      </div>`);
    $('#mCopy').onclick = () => { closeModal(); copyLink(id); };
    if ($('#mReport')) $('#mReport').onclick = () => { closeModal(); report(id); };
    if ($('#mDelete')) $('#mDelete').onclick = async () => {
      closeModal();
      if (!(await confirmBox({ title: 'Delete this video?', text: 'It will be removed for everyone, with its likes and comments. This cannot be undone.', ok: 'Delete', danger: true }))) return;
      try {
        await api(`/api/videos/${id}`, { method: 'DELETE' });
        toast('Video deleted');
        $$(`.post[data-id="${id}"]`).forEach((p) => p.remove());
        if (location.hash.startsWith('#/v/')) location.hash = '#/';
      } catch (err) { fail(err); }
    };
  }

  const REASONS = ['Spam or misleading', 'Nudity or sexual content', 'Violence or dangerous acts', 'Harassment or hate', 'Copyright', 'Something else'];
  function report(id) {
    if (needAuth()) return;
    openModal(`<h2>Report video</h2><p class="sub">Our moderators review every report. The creator isn't told who reported.</p>
      <form id="repForm">${REASONS.map((r, i) => `<label class="field"><span><input type="radio" name="reason" value="${esc(r)}" ${i === 0 ? 'checked' : ''}> ${esc(r)}</span></label>`).join('')}
      <p class="err" id="repErr"></p><button class="btn">Send report</button></form>`);
    $('#repForm').onsubmit = async (e) => {
      e.preventDefault();
      try {
        await api(`/api/videos/${id}/report`, { method: 'POST', body: { reason: new FormData(e.target).get('reason') } });
        closeModal();
        toast('Thanks. We\'ll take a look.');
      } catch (err) { $('#repErr').textContent = err.message; }
    };
  }

  // ---------- comments (drawer on the feed, side column on the watch page) ----------
  let commentVideo = null;
  let commentTarget = null; // { list, form, input }

  async function loadComments() {
    const { list } = commentTarget;
    list.innerHTML = '<p class="muted">Loading…</p>';
    try {
      const { comments } = await api(`/api/videos/${commentVideo}/comments`);
      if ($('#drawerTitle') && commentTarget.list === $('#drawerBody')) $('#drawerTitle').textContent = `${comments.length} comment${comments.length === 1 ? '' : 's'}`;
      list.innerHTML = comments.length ? comments.map((c) => `
        <div class="cm">${`<a href="#/@${esc(c.author.username)}">${avatar(c.author.display_name, 'sm', c.author.avatar)}</a>`}
          <div class="txt"><b>${esc(c.author.display_name)}${check(c.author.verified)}</b> <small>@${esc(c.author.username)} · ${ago(c.created_at)}</small><p>${richText(c.body)}</p></div>
          ${c.can_delete ? `<button class="del" data-del-comment="${c.id}">Delete</button>` : ''}</div>`).join('')
        : '<div class="empty"><p>No comments yet. Start the conversation.</p></div>';
    } catch (err) { list.innerHTML = `<p class="err">${esc(err.message)}</p>`; }
  }

  function openDrawer(id) {
    commentVideo = id;
    commentTarget = { list: $('#drawerBody'), input: $('#commentInput') };
    $('#drawer').classList.add('on');
    $('#drawer').setAttribute('aria-hidden', 'false');
    loadComments();
    if (me) $('#commentInput').focus();
  }
  function closeDrawer() {
    $('#drawer').classList.remove('on');
    $('#drawer').setAttribute('aria-hidden', 'true');
  }

  async function postComment(input) {
    if (needAuth()) return;
    const body = input.value.trim();
    if (!body) return;
    try {
      await api(`/api/videos/${commentVideo}/comments`, { method: 'POST', body: { body } });
      input.value = '';
      bumpComments(commentVideo, 1);
      loadComments();
    } catch (err) { fail(err); }
  }

  function bumpComments(id, d) {
    const v = videos.get(String(id));
    if (v) v.comments = Math.max(0, v.comments + d);
    $$(`[data-id="${id}"] [data-act="comment"] .n`).forEach((n) => { n.textContent = fmt(v ? v.comments : 0); });
  }

  $('#commentForm').addEventListener('submit', (e) => { e.preventDefault(); postComment($('#commentInput')); });

  // ---------- global click handling ----------
  let tapTimer = null;
  let lastTap = 0;
  document.addEventListener('click', async (e) => {
    const t = e.target;
    const auth = t.closest('[data-auth]');
    if (auth) { e.preventDefault(); openAuth(auth.dataset.auth); return; }
    if (t.closest('[data-close-modal]')) { closeModal(); return; }
    const pwt = t.closest('.pw-toggle');
    if (pwt) {
      const inp = pwt.parentElement.querySelector('input');
      const show = inp.type === 'password';
      inp.type = show ? 'text' : 'password';
      pwt.textContent = show ? 'Hide' : 'Show';
      pwt.setAttribute('aria-label', show ? 'Hide password' : 'Show password');
      return;
    }
    const seek = t.closest('.player .progress');
    if (seek) {
      const v = seek.parentElement.querySelector('video');
      const r = seek.getBoundingClientRect();
      if (v.duration) v.currentTime = ((e.clientX - r.left) / r.width) * v.duration;
      return;
    }
    if (t.closest('[data-close-drawer]')) { closeDrawer(); return; }

    const fol = t.closest('[data-follow]');
    if (fol) { toggleFollow(fol.dataset.follow); return; }

    const del = t.closest('[data-del-comment]');
    if (del) {
      if (!(await confirmBox({ title: 'Delete comment?', text: 'This cannot be undone.', ok: 'Delete', danger: true }))) return;
      try { await api(`/api/comments/${del.dataset.delComment}`, { method: 'DELETE' }); bumpComments(commentVideo, -1); loadComments(); } catch (err) { fail(err); }
      return;
    }

    const host = t.closest('[data-id]');
    const act = t.closest('[data-act]');
    if (host && act) {
      const id = host.dataset.id;
      const a = act.dataset.act;
      if (a === 'mute') {
        muted = !muted;
        $$('video').forEach((v) => { if (!v.closest('.tile')) v.muted = muted; });
        $$('[data-act="mute"]').forEach((b) => { b.innerHTML = muted ? I.mute : I.sound; b.setAttribute('aria-label', muted ? 'Unmute' : 'Mute'); });
      } else if (a === 'like') toggleLike(id, host);
      else if (a === 'comment') {
        if (host.classList.contains('stage')) $('#watchInput') && $('#watchInput').focus();
        else openDrawer(id);
      } else if (a === 'share') copyLink(id);
      else if (a === 'more') moreMenu(id);
      return;
    }

    // tap = pause/play, double tap = like
    const vid = t.closest('.player video');
    if (vid) {
      const now = Date.now();
      if (now - lastTap < 280) {
        clearTimeout(tapTimer);
        burst(vid.parentElement, e);
        toggleLike(vid.closest('[data-id]').dataset.id, null, true);
      } else {
        tapTimer = setTimeout(() => {
          const paused = vid.parentElement.querySelector('.paused');
          if (vid.paused) { vid.play().catch(() => {}); paused.hidden = true; } else { vid.pause(); paused.hidden = false; }
        }, 280);
      }
      lastTap = now;
    }
  });

  // hover-to-preview on grid tiles
  document.addEventListener('mouseover', (e) => { const t = e.target.closest('[data-preview]'); if (t) { const v = $('video', t); v.play().catch(() => {}); } });
  document.addEventListener('mouseout', (e) => { const t = e.target.closest('[data-preview]'); if (t && !t.contains(e.relatedTarget)) $('video', t).pause(); });

  document.addEventListener('keydown', (e) => {
    if (e.key === 'Escape') { if (!$('#modal').hidden) closeModal(); else closeDrawer(); return; }
    if (e.target.closest('input, textarea, select') || !$('#modal').hidden) return;
    const feed = $('#feed');
    if (!feed) return;
    if (e.key === 'ArrowDown' || e.key === 'j') { e.preventDefault(); feed.scrollBy({ top: feed.clientHeight, behavior: 'smooth' }); }
    if (e.key === 'ArrowUp' || e.key === 'k') { e.preventDefault(); feed.scrollBy({ top: -feed.clientHeight, behavior: 'smooth' }); }
    if (e.key === ' ' && activeVideo) { e.preventDefault(); activeVideo.paused ? activeVideo.play() : activeVideo.pause(); }
    if (e.key === 'm') $('[data-act="mute"]') && $('[data-act="mute"]').click();
  });

  $('#searchForm').addEventListener('submit', (e) => {
    e.preventDefault();
    const q = $('#searchInput').value.trim();
    location.hash = q ? '#/discover?q=' + encodeURIComponent(q) : '#/discover';
  });

  // ---------- views ----------
  let feedObserver = null;

  function cleanup() {
    if (feedObserver) { feedObserver.disconnect(); feedObserver = null; }
    activate(null);
    closeDrawer();
    videos.clear();
  }

  function emptyState(icon, title, text, action = '') {
    return `<div class="empty">${icon.replace('<svg', '<svg class="big"')}<h2>${esc(title)}</h2><p>${esc(text)}</p>${action}</div>`;
  }

  async function viewFeed(mode) {
    if (mode === 'following' && !me) {
      view.innerHTML = emptyState(I.lock, 'See who you follow', 'Sign in and follow creators to fill this feed with their latest videos.', '<button class="btn" data-auth="login">Sign in</button>');
      return;
    }
    view.innerHTML = `<div class="feed" id="feed"></div>
      <div class="feed-nav"><button id="prevBtn" aria-label="Previous video">${I.up}</button><button id="nextBtn" aria-label="Next video">${I.down}</button></div>`;
    const feed = $('#feed');
    $('#prevBtn').onclick = () => feed.scrollBy({ top: -feed.clientHeight, behavior: 'smooth' });
    $('#nextBtn').onclick = () => feed.scrollBy({ top: feed.clientHeight, behavior: 'smooth' });
    let next = 0, loading = false, done = false;

    feedObserver = new IntersectionObserver((entries) => {
      for (const en of entries) {
        if (en.isIntersecting && en.intersectionRatio > 0.6) {
          activate($('video', en.target));
          const posts = $$('.post', feed);
          if (posts.indexOf(en.target) >= posts.length - 2) more();
        }
      }
    }, { root: feed, threshold: [0.6] });

    async function more() {
      if (loading || done) return;
      loading = true;
      try {
        const d = await api(`/api/feed?mode=${mode}${next ? '&before=' + next : ''}`);
        if (!d.videos.length && !feed.children.length) {
          view.innerHTML = mode === 'following'
            ? emptyState(I.film, 'Nothing here yet', 'Creators you follow haven\'t posted yet. Find people to follow on Discover.', '<a class="btn" href="#/discover">Discover creators</a>')
            : emptyState(I.film, 'No videos yet', 'Axiom is brand new. Be the first to post a video.', '<a class="btn" href="#/upload">Upload a video</a>');
          return;
        }
        for (const v of d.videos) {
          videos.set(String(v.id), v);
          const s = document.createElement('section');
          s.className = 'post';
          s.dataset.id = v.id;
          s.innerHTML = playerHtml(v) + railHtml(v);
          feed.appendChild(s);
          feedObserver.observe(s);
        }
        next = d.next;
        done = !d.next;
      } catch (err) { fail(err); }
      loading = false;
    }
    await more();
  }

  async function viewWatch(id) {
    view.innerHTML = '<div class="empty"><p>Loading…</p></div>';
    let v;
    try { v = await api(`/api/videos/${id}`); } catch (err) {
      view.innerHTML = emptyState(I.film, 'Video not found', 'It may have been deleted.', '<a class="btn" href="#/">Back to For You</a>');
      return;
    }
    videos.set(String(v.id), v);
    view.innerHTML = `<div class="watch">
      <div class="stage" data-id="${v.id}">${playerHtml(v)}${railHtml(v)}</div>
      <div class="side-comments"><div class="drawer-head"><b>Comments</b></div><div class="cbody" id="watchList"></div>
        <form class="cform" id="watchForm"><input id="watchInput" maxlength="500" placeholder="${me ? 'Add a comment…' : 'Sign in to comment'}" aria-label="Add a comment" autocomplete="off"><button class="btn">Post</button></form></div></div>`;
    commentVideo = v.id;
    commentTarget = { list: $('#watchList') };
    $('#watchForm').onsubmit = (e) => { e.preventDefault(); postComment($('#watchInput')); };
    loadComments();
    activate($('.stage video'));
  }

  async function viewDiscover(params) {
    const q = params.get('q') || '';
    const tag = params.get('tag') || '';
    const term = tag ? '#' + tag : q;
    $('#searchInput').value = term;
    view.innerHTML = `<div class="page"><h1>${term ? `Results for “${esc(term)}”` : 'Discover'}</h1>
      <div class="chips" id="trend"></div><div id="res"><p class="muted">Loading…</p></div></div>`;
    api('/api/trending').then(({ tags }) => {
      $('#trend').innerHTML = tags.map((t) => `<a class="chip ${t.tag === tag.toLowerCase() ? 'on' : ''}" href="#/discover?tag=${encodeURIComponent(t.tag)}">#${esc(t.tag)}<small>${t.count}</small></a>`).join('');
    }).catch(() => {});
    try {
      if (term) {
        const d = await api('/api/search?q=' + encodeURIComponent(term));
        d.videos.forEach((v) => videos.set(String(v.id), v));
        $('#res').innerHTML = (d.users.length ? `<h2>Creators</h2><div class="people">${d.users.map((u) => `<a class="person" href="#/@${esc(u.username)}">${avatar(u.display_name, '', u.avatar)}<span><b>${esc(u.display_name)}${check(u.verified)}</b><small>@${esc(u.username)}</small></span></a>`).join('')}</div>` : '')
          + `<h2>Videos</h2>` + (d.videos.length ? `<div class="grid">${d.videos.map(tileHtml).join('')}</div>` : '<p class="muted">No videos match. Try a different word or tag.</p>');
      } else {
        let next = 0;
        $('#res').innerHTML = '<h2>Latest</h2><div class="grid" id="latest"></div><p><button class="btn ghost" id="moreBtn" hidden>Load more</button></p>';
        const load = async () => {
          const d = await api('/api/feed?mode=foryou' + (next ? '&before=' + next : ''));
          $('#latest').insertAdjacentHTML('beforeend', d.videos.map(tileHtml).join(''));
          if (!$('#latest').children.length) $('#latest').outerHTML = '<p class="muted">No videos yet.</p>';
          next = d.next;
          $('#moreBtn').hidden = !next;
        };
        $('#moreBtn').onclick = () => load().catch(fail);
        await load();
      }
    } catch (err) { $('#res').innerHTML = `<p class="err">${esc(err.message)}</p>`; }
  }

  function viewUpload() {
    if (!me) {
      view.innerHTML = emptyState(I.upload, 'Sign in to upload', 'You need an account to post videos.', '<button class="btn" data-auth="login">Sign in</button>');
      return;
    }
    view.innerHTML = `<div class="page"><h1>Upload a video</h1>
      <div class="upload">
        <label class="drop" id="drop"><input type="file" id="file" accept="video/*,.mp4,.mov,.m4v,.webm,.mkv" hidden>
          <span>${I.upload}<b>Choose a video</b><span class="muted">or drag and drop it here<br>MP4, MOV, WebM or MKV · up to 100 MB<br>Vertical 9:16 looks best</span></span></label>
        <div class="form-col">
          <div class="card">
            <label class="field"><span>Caption</span><textarea id="cap" rows="4" maxlength="300" placeholder="Describe your video. Add #tags and @mentions."></textarea><small id="capCount">0 / 300</small></label>
            <div id="prog" hidden><div class="bar"><i id="progBar"></i></div><small class="muted" id="progTxt"></small></div>
            <p class="err" id="upErr"></p>
            <button class="btn" id="postBtn" disabled>Post</button>
          </div>
          <h2>Before you post</h2>
          <ul class="rules"><li>Only upload videos you made or have the rights to share.</li><li>No nudity, graphic violence, harassment or hate.</li><li>Anyone can report a video; moderators remove what breaks the rules.</li></ul>
        </div>
      </div></div>`;
    let file = null;
    const drop = $('#drop');
    const pick = (f) => {
      $('#upErr').textContent = '';
      if (!f) return;
      const okExt = /\.(mp4|mov|m4v|webm|mkv)$/i.test(f.name);
      if (!(f.type.startsWith('video/') || okExt)) { $('#upErr').textContent = `"${f.name}" isn't a video. Choose an MP4, MOV, WebM or MKV file.`; return; }
      if (f.size > 100 * 1024 * 1024) { $('#upErr').textContent = `That video is ${(f.size / 1048576).toFixed(0)} MB. The limit is 100 MB.`; return; }
      file = f;
      const old = $('video', drop);
      if (old) { URL.revokeObjectURL(old.src); old.remove(); }
      const pv = document.createElement('video');
      pv.src = URL.createObjectURL(f); pv.muted = true; pv.loop = true; pv.autoplay = true; pv.playsInline = true;
      drop.appendChild(pv);
      $('#postBtn').disabled = false;
    };
    $('#file').onchange = (e) => pick(e.target.files[0]);
    drop.ondragover = (e) => { e.preventDefault(); drop.classList.add('over'); };
    drop.ondragleave = () => drop.classList.remove('over');
    drop.ondrop = (e) => { e.preventDefault(); drop.classList.remove('over'); pick(e.dataTransfer.files[0]); };
    $('#cap').oninput = () => { $('#capCount').textContent = `${$('#cap').value.length} / 300`; };
    $('#postBtn').onclick = () => {
      if (!file) return;
      const fd = new FormData();
      fd.append('file', file);
      fd.append('caption', $('#cap').value);
      const xhr = new XMLHttpRequest();
      xhr.open('POST', '/api/videos');
      xhr.setRequestHeader('X-CSRF-Token', csrf);
      $('#prog').hidden = false;
      $('#postBtn').disabled = true;
      xhr.upload.onprogress = (e) => {
        if (!e.lengthComputable) return;
        const p = Math.round((e.loaded / e.total) * 100);
        $('#progBar').style.width = p + '%';
        $('#progTxt').textContent = p < 100 ? `Uploading… ${p}%` : 'Processing your video… this can take up to a minute.';
      };
      xhr.onload = () => {
        let d = {};
        try { d = JSON.parse(xhr.responseText); } catch { /* ignore */ }
        if (xhr.status === 201) { toast('Posted!'); location.hash = '#/v/' + d.id; return; }
        const why = d.error
          || (xhr.status === 401 ? 'Your session ended. Sign in again, then retry.'
            : xhr.status === 413 ? 'That file is too large for the server.'
              : xhr.status === 502 || xhr.status === 504 ? 'The connection timed out while uploading. Try a shorter or smaller video.'
                : `Upload failed (error ${xhr.status}).`);
        $('#upErr').textContent = why;
        if (xhr.status === 401) openAuth('login');
        $('#postBtn').disabled = false; $('#prog').hidden = true;
      };
      xhr.onerror = () => { $('#upErr').textContent = 'Network error. Try again.'; $('#postBtn').disabled = false; $('#prog').hidden = true; };
      xhr.send(fd);
    };
  }

  async function viewProfile(username, tab) {
    view.innerHTML = '<div class="empty"><p>Loading…</p></div>';
    let u;
    try { u = await api('/api/users/' + encodeURIComponent(username)); } catch {
      view.innerHTML = emptyState(I.lock, 'User not found', 'This account doesn\'t exist or has been suspended.', '<a class="btn" href="#/">Back to For You</a>');
      return;
    }
    const showLiked = tab === 'liked' && u.is_me;
    const badge = u.owner ? '<span class="badge">Owner</span>' : u.admin ? '<span class="badge">Admin</span>' : '';
    const site = u.website ? (() => { try { return new URL(u.website); } catch { return null; } })() : null;
    const meta = [
      u.location ? `<span><svg viewBox="0 0 24 24"><path d="M12 2a7 7 0 0 1 7 7c0 5-7 13-7 13S5 14 5 9a7 7 0 0 1 7-7zm0 4.5a2.5 2.5 0 1 0 0 5 2.5 2.5 0 0 0 0-5z"/></svg>${esc(u.location)}</span>` : '',
      site && /^https?:$/.test(site.protocol) ? `<a class="tag" href="${esc(site.href)}" target="_blank" rel="nofollow noopener noreferrer ugc"><svg viewBox="0 0 24 24"><path d="M10.6 13.4a1 1 0 0 1 0-1.4l3.5-3.5a1 1 0 1 1 1.4 1.4L12 13.4a1 1 0 0 1-1.4 0zM7 17a3 3 0 0 1 0-4.2l2-2 1.4 1.4-2 2a1 1 0 0 0 1.4 1.4l2-2 1.4 1.4-2 2A3 3 0 0 1 7 17zm6.6-5.4-1.4-1.4 2-2a1 1 0 0 0-1.4-1.4l-2 2-1.4-1.4 2-2a3 3 0 0 1 4.2 4.2z"/></svg>${esc(site.host + (site.pathname === '/' ? '' : site.pathname))}</a>` : '',
      `<span>Joined ${date(u.joined)}</span>`,
    ].filter(Boolean).join('');
    view.innerHTML = `<div class="page">
      <div class="prof-banner acc-${esc(u.accent || 'blue')}" aria-hidden="true">${u.banner ? `<img src="${esc(u.banner)}" alt="">` : ''}</div>
      <div class="prof-head with-banner">${avatar(u.display_name, 'lg', u.avatar)}
        <div>${u.is_me ? '<p class="eyebrow">Your Channel</p>' : ''}<h1>${esc(u.display_name)}${check(u.verified)}${badge}</h1><div class="handle">@${esc(u.username)}</div>
          ${u.is_me ? '<a class="btn ghost" href="#/settings">Customize channel</a> <a class="btn" href="#/upload">Upload</a>' : `<button class="btn ${u.following ? 'ghost' : ''}" data-follow="${esc(u.username)}">${u.following ? 'Following' : 'Follow'}</button>`}
          <div class="stats"><span><b>${fmt(u.following_count)}</b><span>Following</span></span><span><b>${fmt(u.followers)}</b><span>Followers</span></span><span><b>${fmt(u.likes)}</b><span>Likes</span></span></div>
          ${u.bio ? `<p class="bio">${richText(u.bio)}</p>` : ''}<div class="prof-meta">${meta}</div></div></div>
      <div class="tabs"><a href="#/@${esc(u.username)}" class="${showLiked ? '' : 'on'}">Videos</a>${u.is_me ? `<a href="#/@${esc(u.username)}/liked" class="${showLiked ? 'on' : ''}">Liked</a>` : ''}</div>
      <div id="pgrid"></div></div>`;
    let list = u.videos;
    if (showLiked) { try { list = (await api('/api/me/liked')).videos; } catch (err) { fail(err); list = []; } }
    $('#pgrid').innerHTML = list.length ? `<div class="grid">${list.map(tileHtml).join('')}</div>`
      : `<p class="muted">${showLiked ? 'Videos you like will show up here.' : u.is_me ? 'You haven\'t posted yet. <a class="tag" href="#/upload">Upload your first video</a>.' : 'No videos yet.'}</p>`;
  }

  const NOTE_ICON = {
    like: '<svg class="ico" viewBox="0 0 24 24"><path d="M12 21s-8-5.2-8-11.2A4.6 4.6 0 0 1 12 6.6a4.6 4.6 0 0 1 8 3.2C20 15.8 12 21 12 21z"/></svg>',
    comment: '<svg class="ico" viewBox="0 0 24 24"><path d="M12 3c5 0 9 3.4 9 7.6s-4 7.6-9 7.6c-1 0-2-.1-2.9-.4L4 20l1.3-3.9C3.8 14.7 3 12.8 3 10.6 3 6.4 7 3 12 3z"/></svg>',
    follow: '<svg class="ico" viewBox="0 0 24 24"><path d="M9 11a4 4 0 1 0 0-8 4 4 0 0 0 0 8zm-7 9c.7-4 3.6-6 7-6s6.3 2 7 6zM17 8h2v3h3v2h-3v3h-2v-3h-3v-2h3z"/></svg>',
  };

  async function viewInbox() {
    if (!me) {
      view.innerHTML = emptyState(I.lock, 'Sign in to see your inbox', 'Likes, comments and new followers show up here.', '<button class="btn" data-auth="login">Sign in</button>');
      return;
    }
    view.innerHTML = '<div class="page"><h1>Inbox</h1><div id="notes" class="notes"><p class="muted">Loading…</p></div></div>';
    let list;
    try { list = (await api('/api/notifications')).notifications; } catch (err) { $('#notes').innerHTML = `<p class="err">${esc(err.message)}</p>`; return; }
    if (!list.length) {
      $('#notes').innerHTML = emptyState(NOTE_ICON.like, 'No activity yet', 'When people like or comment on your videos, or follow you, you\'ll see it here.', '<a class="btn" href="#/upload">Upload a video</a>');
    } else {
      $('#notes').innerHTML = list.map((n) => {
        const who = `<a href="#/@${esc(n.actor.username)}"><b>${esc(n.actor.display_name)}${check(n.actor.verified)}</b></a>`;
        const what = n.type === 'like' ? 'liked your video' : n.type === 'comment' ? 'commented:' : 'started following you';
        const side = n.video ? `<a class="thumb" href="#/v/${n.video.id}">${n.video.poster ? `<img src="${esc(n.video.poster)}" alt="">` : `<video src="${esc(n.video.url)}#t=0.1" muted preload="metadata"></video>`}</a>`
          : n.type === 'follow' ? `<button class="btn small ${n.following ? 'ghost' : ''}" data-follow="${esc(n.actor.username)}">${n.following ? 'Following' : 'Follow back'}</button>` : '';
        return `<div class="note ${n.seen ? '' : 'new'}">${NOTE_ICON[n.type] || ''}<a href="#/@${esc(n.actor.username)}">${avatar(n.actor.display_name, '', n.actor.avatar)}</a>
          <div class="txt"><p>${who} ${what} ${n.type === 'comment' ? `<span class="quote">${esc(n.text)}</span>` : ''}</p><small>${ago(n.created_at)}</small></div>${side}</div>`;
      }).join('');
    }
    if (list.some((n) => !n.seen)) {
      api('/api/notifications/seen', { method: 'POST' }).then(() => { unread = 0; paintBadges(); }).catch(() => {});
    }
  }

  const ACCENTS = [['blue', 'Axiom blue'], ['sky', 'Sky'], ['indigo', 'Indigo'], ['teal', 'Teal'], ['silver', 'Silver'], ['midnight', 'Midnight']];

  async function viewSettings() {
    if (!me) {
      view.innerHTML = emptyState(I.lock, 'Sign in to change settings', '', '<button class="btn" data-auth="login">Sign in</button>');
      return;
    }
    let p;
    try { p = await api('/api/me/profile'); } catch (err) { fail(err); return; }
    const req = p.request;
    const verifyBox = p.verified
      ? `<p class="vf-line">${check(p.verified)} Your channel has a <b>${p.verified === 'business' ? 'gold business' : 'blue personal'}</b> checkmark.</p>`
      : req && req.status === 'open'
        ? `<p class="vf-line">Your request for a <b>${req.kind === 'business' ? 'gold business' : 'blue personal'}</b> checkmark is waiting for review.</p><button class="btn ghost small" id="cancelVf">Cancel request</button>`
        : '';
    const canRequest = !(req && req.status === 'open');
    view.innerHTML = `<div class="page"><h1>Settings</h1><div class="form-col wide">
      <div class="card"><h2>Customize your channel</h2>
        <div class="cust-banner acc-${esc(p.accent)}" id="custBanner">${p.banner ? `<img src="${esc(p.banner)}" alt="">` : ''}
          <div class="cust-banner-btns"><button type="button" class="btn small ghost" data-pick="banner">${p.banner ? 'Change banner' : 'Add banner'}</button>${p.banner ? '<button type="button" class="btn small ghost" data-remove="banner">Remove</button>' : ''}</div></div>
        <div class="cust-avatar"><span id="custAvatar">${avatar(p.display_name, 'xl', p.avatar)}</span>
          <div><button type="button" class="btn small ghost" data-pick="avatar">${p.avatar ? 'Change photo' : 'Add photo'}</button>${p.avatar ? ' <button type="button" class="btn small ghost" data-remove="avatar">Remove</button>' : ''}
          <p class="muted small">JPEG or PNG. You can crop it before it's saved. Location and camera details are removed.</p></div></div>
        <input type="file" id="imgPick" accept="image/jpeg,image/png,image/webp,image/heic" hidden>
        <form id="profForm">
          <label class="field"><span>Display name</span><input name="display_name" maxlength="40" required value="${esc(p.display_name)}"></label>
          <label class="field"><span>Bio</span><textarea name="bio" rows="3" maxlength="160" data-count="bioCount">${esc(p.bio)}</textarea><small id="bioCount">${p.bio.length} / 160</small></label>
          <div class="two"><label class="field"><span>Website</span><input name="website" maxlength="120" placeholder="yoursite.com" value="${esc(p.website)}"></label>
          <label class="field"><span>Location</span><input name="location" maxlength="40" placeholder="City, Country" value="${esc(p.location)}"></label></div>
          <fieldset class="field swatches"><span>Channel colour</span><div>${ACCENTS.map(([k, n]) => `<label class="sw acc-${k}" title="${n}"><input type="radio" name="accent" value="${k}" ${p.accent === k ? 'checked' : ''}><span class="sr">${n}</span></label>`).join('')}</div>
            <small>Used for your banner when you don't upload one.</small></fieldset>
          <p class="err" id="profErr"></p><div class="chips"><button class="btn">Save changes</button><a class="btn ghost" href="#/@${esc(me.username)}">View channel</a></div></form></div>

      <h2>Verification</h2>
      <div class="card">
        <div class="vf-legend"><span>${check('personal')} <b>Blue</b>: verified personal account</span><span>${check('business')} <b>Gold</b>: verified business account</span></div>
        ${verifyBox}
        ${canRequest ? `<form id="vfForm"><p class="muted">${p.verified ? 'Need the other kind? ' : ''}Ask the Axiom team to verify that this channel is really you or your business.</p>
          <div class="vf-kinds">
            <label class="vf-kind"><input type="radio" name="kind" value="personal" ${p.verified === 'personal' ? 'disabled' : 'checked'}><span>${check('personal')}<b>Personal</b><small>A real person: creator, artist, public figure.</small></span></label>
            <label class="vf-kind"><input type="radio" name="kind" value="business" ${p.verified === 'personal' ? 'checked' : ''} ${p.verified === 'business' ? 'disabled' : ''}><span>${check('business')}<b>Business</b><small>A company, brand, shop or organization.</small></span></label>
          </div>
          <label class="field"><span>Who are you?</span><textarea name="note" rows="3" maxlength="500" placeholder="Your real name or business name, and where people can confirm it (website, other social accounts)."></textarea></label>
          <p class="err" id="vfErr"></p><button class="btn">Request verification</button></form>` : ''}
      </div>

      <h2>Password</h2>
      <div class="card"><form id="pwForm">
        ${pwField('current', 'Current password', 'current-password')}
        ${pwField('new', 'New password', 'new-password', { meter: true, hint: 'Changing it signs you out on every other device.' })}
        <p class="err" id="pwErr"></p><button class="btn">Change password</button></form></div>
      <h2>Where you're signed in</h2>
      <div class="card"><div class="devices" id="devices"><p class="muted">Loading…</p></div>
        <div class="chips"><button class="btn ghost" id="logoutBtn">Sign out</button><button class="btn ghost" id="othersBtn">Sign out all other devices</button></div></div>
      ${me.owner ? '<h2>Owner account</h2><div class="card"><p class="muted">@' + esc(me.username) + ' is the site owner. It is always an admin and can\'t be suspended, demoted or deleted.</p></div>' : `
      <h2>Delete account</h2>
      <div class="card danger-zone"><p class="muted">Permanently deletes your channel, videos, likes, comments and follows. This can't be undone.</p>
        <form id="delForm">${pwField('password', 'Enter your password to confirm', 'current-password')}<p class="err" id="delErr"></p><button class="btn danger">Delete my account</button></form></div>`}
    </div></div>`;
    const loadDevices = async () => {
      try {
        const { sessions } = await api('/api/me/sessions');
        $('#devices').innerHTML = sessions.map((d) => `<div class="device"><div class="txt"><b>${esc(describeUA(d.user_agent))}</b>${d.current ? ' <span class="pill adm">This device</span>' : ''}<br>
          <small>Signed in ${ago(d.created_at)} · IP ${esc(d.ip || 'unknown')}</small></div>${d.current ? '' : `<button class="btn small ghost" data-revoke="${esc(d.id)}">Sign out</button>`}</div>`).join('');
        $('#othersBtn').hidden = sessions.length < 2;
        $$('[data-revoke]').forEach((b) => { b.onclick = async () => { try { await api('/api/me/sessions/revoke', { method: 'POST', body: { id: b.dataset.revoke } }); toast('Device signed out'); loadDevices(); } catch (err) { fail(err); } }; });
      } catch (err) { $('#devices').innerHTML = `<p class="err">${esc(err.message)}</p>`; }
    };
    loadDevices();
    $('#othersBtn').onclick = async () => {
      try { const r = await api('/api/me/sessions/revoke', { method: 'POST', body: { id: 'others' } }); toast(`Signed out ${r.signed_out} other device${r.signed_out === 1 ? '' : 's'}`); loadDevices(); } catch (err) { fail(err); }
    };
    if ($('#delForm')) $('#delForm').onsubmit = async (e) => {
      e.preventDefault();
      const password = new FormData(e.target).get('password');
      if (!(await confirmBox({ title: 'Delete your account?', text: 'Your channel and everything on it will be gone for good.', ok: 'Delete forever', danger: true }))) return;
      try {
        await api('/api/me/delete', { method: 'POST', body: { password } });
        me = null; csrf = '';
        renderChrome();
        toast('Your account was deleted');
        location.hash = '#/';
      } catch (err) { $('#delErr').textContent = err.message; }
    };
    $('#profForm').onsubmit = async (e) => {
      e.preventDefault();
      $('#profErr').textContent = '';
      try {
        const r = await api('/api/me', { method: 'PUT', body: Object.fromEntries(new FormData(e.target)) });
        e.target.website.value = r.website;
        await loadMe();
        toast('Channel saved');
      } catch (err) { $('#profErr').textContent = err.message; }
    };
    $$('.swatches input').forEach((r) => { r.onchange = () => { $('#custBanner').className = 'cust-banner acc-' + r.value; }; });
    $('[data-count]').oninput = (e) => { $('#' + e.target.dataset.count).textContent = `${e.target.value.length} / 160`; };
    let picking = 'avatar';
    $$('[data-pick]').forEach((b) => { b.onclick = () => { picking = b.dataset.pick; $('#imgPick').value = ''; $('#imgPick').click(); }; });
    $('#imgPick').onchange = async (e) => {
      const f = e.target.files[0];
      if (!f) return;
      const opts = picking === 'avatar' ? { aspect: 1, outW: 512, outH: 512, round: true, title: 'Crop your photo' } : { aspect: 3, outW: 1800, outH: 600, round: false, title: 'Crop your banner' };
      const blob = await openCropper(f, opts);
      if (!blob) return;
      const fd = new FormData();
      fd.append('file', blob, picking + '.jpg');
      try {
        const res = await fetch('/api/me/' + picking, { method: 'POST', body: fd, credentials: 'same-origin', headers: { 'X-CSRF-Token': csrf } });
        const d = await res.json().catch(() => ({}));
        if (!res.ok) throw new ApiError(d.error || 'Upload failed', res.status);
        toast(picking === 'avatar' ? 'Photo updated' : 'Banner updated');
        await loadMe();
        viewSettings();
      } catch (err) { fail(err); }
    };
    $$('[data-remove]').forEach((b) => {
      b.onclick = async () => {
        try { await api('/api/me/' + b.dataset.remove, { method: 'DELETE' }); await loadMe(); toast('Removed'); viewSettings(); } catch (err) { fail(err); }
      };
    });
    if ($('#vfForm')) $('#vfForm').onsubmit = async (e) => {
      e.preventDefault();
      try {
        await api('/api/me/verification', { method: 'POST', body: Object.fromEntries(new FormData(e.target)) });
        toast('Request sent. An admin will review it.');
        viewSettings();
      } catch (err) { $('#vfErr').textContent = err.message; }
    };
    if ($('#cancelVf')) $('#cancelVf').onclick = async () => {
      try { await api('/api/me/verification', { method: 'DELETE' }); viewSettings(); } catch (err) { fail(err); }
    };
    $('#pwForm').onsubmit = async (e) => {
      e.preventDefault();
      try {
        await api('/api/auth/password', { method: 'POST', body: Object.fromEntries(new FormData(e.target)) });
        e.target.reset();
        $('#pwErr').textContent = '';
        toast('Password changed. Other devices were signed out.');
        loadDevices();
      } catch (err) { $('#pwErr').textContent = err.message; }
    };
    $('#logoutBtn').onclick = async () => {
      try { await api('/api/auth/logout', { method: 'POST' }); } catch { /* signed out anyway */ }
      me = null; csrf = '';
      renderChrome();
      toast('Signed out');
      location.hash = '#/';
    };
  }

  // Crop + resize in the browser. The canvas re-encode also drops any EXIF data before upload.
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
          <div class="crop ${round ? 'round' : ''}" id="cropBox"><canvas id="cropCv" width="${W}" height="${H}"></canvas></div>
          <label class="field"><span>Zoom</span><input type="range" id="cropZoom" min="1" max="4" step="0.01" value="1"></label>
          <div class="row-btns"><button class="btn ghost" data-close-modal>Cancel</button><button class="btn" id="cropOk">Save</button></div>`, () => { URL.revokeObjectURL(url); finish(null); });
        $('#modalCard').classList.add('wide');
        const cv = $('#cropCv'), ctx = cv.getContext('2d');
        const base = Math.max(W / img.naturalWidth, H / img.naturalHeight);
        let zoom = 1, x = 0, y = 0;
        const clamp = () => {
          const sw = img.naturalWidth * base * zoom, sh = img.naturalHeight * base * zoom;
          x = Math.min(0, Math.max(W - sw, x)); y = Math.min(0, Math.max(H - sh, y));
        };
        const center = () => { x = (W - img.naturalWidth * base * zoom) / 2; y = (H - img.naturalHeight * base * zoom) / 2; };
        const draw = (c, k) => { c.fillStyle = '#000'; c.fillRect(0, 0, W * k, H * k); c.drawImage(img, x * k, y * k, img.naturalWidth * base * zoom * k, img.naturalHeight * base * zoom * k); };
        center(); draw(ctx, 1);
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
    const browser = /Edg\//.test(ua) ? 'Edge' : /OPR\//.test(ua) ? 'Opera' : /Firefox\//.test(ua) ? 'Firefox' : /Chrome\//.test(ua) ? 'Chrome' : /Safari\//.test(ua) ? 'Safari' : '';
    const os = /Windows/.test(ua) ? 'Windows' : /Mac OS X/.test(ua) ? 'Mac' : /Android/.test(ua) ? 'Android' : /iPhone|iPad/.test(ua) ? 'iOS' : /Linux/.test(ua) ? 'Linux' : '';
    return browser && os ? `${browser} on ${os}` : browser || os || 'Unknown device';
  }

  // ---------- admin ----------
  async function viewAdmin(section) {
    if (!me || me.role !== 'admin') {
      view.innerHTML = emptyState(I.lock, 'Admins only', 'You need an admin account to open this page.', me ? '' : '<button class="btn" data-auth="login">Sign in</button>');
      return;
    }
    const tabs = [['', 'Overview'], ['users', 'Users'], ['verification', 'Verification'], ['reports', 'Reports'], ['videos', 'Videos'], ['audit', 'Audit log']];
    view.innerHTML = `<div class="page"><h1>Admin</h1>
      <div class="tabs admin-tabs">${tabs.map(([k, n]) => `<a href="#/admin${k ? '/' + k : ''}" class="${section === k ? 'on' : ''}">${n}</a>`).join('')}</div>
      <div id="adm"><p class="muted">Loading…</p></div></div>`;
    const box = $('#adm');
    try {
      if (section === '') await adminOverview(box);
      else if (section === 'users') await adminUsers(box, '');
      else if (section === 'reports') await adminReports(box, 'open');
      else if (section === 'verification') await adminVerifications(box, 'open');
      else if (section === 'videos') await adminVideos(box);
      else if (section === 'audit') await adminAudit(box);
    } catch (err) { box.innerHTML = `<p class="err">${esc(err.message)}</p>`; }
  }

  async function adminOverview(box) {
    const s = await api('/api/admin/stats');
    const card = (n, label, extra = '', cls = '') => `<div class="stat ${cls}"><b>${fmt(n)}</b><span>${label}</span>${extra ? `<br><small>${extra}</small>` : ''}</div>`;
    box.innerHTML = `<div class="stat-grid">
      ${card(s.users, 'Accounts', s.new_users_7d ? `+${s.new_users_7d} this week` : '')}
      ${card(s.videos, 'Videos', s.new_videos_7d ? `+${s.new_videos_7d} this week` : '')}
      ${card(s.views, 'Views')}${card(s.likes, 'Likes')}${card(s.comments, 'Comments')}
      ${card(s.open_reports, 'Open reports', '', s.open_reports ? 'alert' : '')}
      ${card(s.open_verifications, 'Verification requests', '', s.open_verifications ? 'alert' : '')}${card(s.verified, 'Verified channels')}
      ${card(s.banned, 'Suspended accounts')}${card(s.active_sessions, 'Active sessions')}</div>
      <p class="chips">${s.open_reports ? '<a class="btn" href="#/admin/reports">Review open reports</a>' : ''}${s.open_verifications ? '<a class="btn" href="#/admin/verification">Review verification requests</a>' : ''}</p>`;
  }

  async function adminUsers(box, q) {
    const { users } = await api('/api/admin/users?q=' + encodeURIComponent(q));
    box.innerHTML = `<form class="toolbar" id="uSearch"><input class="input" name="q" placeholder="Search username or email" value="${esc(q)}"><button class="btn ghost">Search</button><span class="muted">${users.length} shown</span></form>
      <div class="tbl-wrap"><table><thead><tr><th>User</th><th>Email</th><th>Joined</th><th>Last sign-in</th><th class="num">Videos</th><th>Checkmark</th><th>Role</th><th>Status</th><th></th></tr></thead><tbody>
      ${users.map((u) => {
        const self = u.id === me.id;
        const locked = self || u.owner;
        return `<tr><td><a class="person-cell" href="#/@${esc(u.username)}">${avatar(u.display_name, 'sm', u.avatar)}<span><b>${esc(u.display_name)}${check(u.verified)}</b><br><small class="muted">@${esc(u.username)}</small></span></a></td>
          <td>${esc(u.email)}</td><td class="nowrap">${date(u.created_at)}</td><td class="nowrap">${u.last_login ? ago(u.last_login) : '—'}</td><td class="num">${u.videos}</td>
          <td><select data-verify="${u.id}" aria-label="Checkmark for @${esc(u.username)}"><option value="" ${!u.verified ? 'selected' : ''}>None</option><option value="personal" ${u.verified === 'personal' ? 'selected' : ''}>Blue · personal</option><option value="business" ${u.verified === 'business' ? 'selected' : ''}>Gold · business</option></select></td>
          <td><select data-role="${u.id}" ${locked ? `disabled title="${u.owner ? 'The site owner is always an admin' : 'You can\'t change your own role'}"` : ''} aria-label="Role for @${esc(u.username)}"><option value="user" ${u.role === 'user' ? 'selected' : ''}>User</option><option value="admin" ${u.role === 'admin' ? 'selected' : ''}>Admin</option></select></td>
          <td>${u.owner ? '<span class="pill own">Owner</span>' : u.banned ? '<span class="pill bad">Suspended</span>' : '<span class="pill ok">Active</span>'}</td>
          <td><div class="btns">${self ? '<span class="muted">You</span>' : u.owner ? '<span class="muted">Protected</span>' : `<button class="btn small ${u.banned ? 'ghost' : 'danger'}" data-ban="${u.id}" data-to="${u.banned ? 0 : 1}" data-name="${esc(u.username)}">${u.banned ? 'Restore' : 'Suspend'}</button>`}</div></td></tr>`;
      }).join('') || '<tr><td colspan="9" class="muted">No users match.</td></tr>'}</tbody></table></div>`;
    $('#uSearch').onsubmit = (e) => { e.preventDefault(); adminUsers(box, new FormData(e.target).get('q')).catch(fail); };
    $$('[data-role]', box).forEach((sel) => {
      sel.onchange = async () => {
        try { await api(`/api/admin/users/${sel.dataset.role}/role`, { method: 'POST', body: { role: sel.value } }); toast('Role updated'); } catch (err) { fail(err); adminUsers(box, q); }
      };
    });
    $$('[data-verify]', box).forEach((sel) => {
      sel.onchange = async () => {
        try { await api(`/api/admin/users/${sel.dataset.verify}/verified`, { method: 'POST', body: { verified: sel.value } }); toast(sel.value ? 'Checkmark given' : 'Checkmark removed'); adminUsers(box, q); } catch (err) { fail(err); adminUsers(box, q); }
      };
    });
    $$('[data-ban]', box).forEach((b) => {
      b.onclick = async () => {
        const suspend = b.dataset.to === '1';
        if (suspend && !(await confirmBox({ title: `Suspend @${b.dataset.name}?`, text: 'They are signed out everywhere, can\'t sign in, and their profile and videos are hidden until restored.', ok: 'Suspend', danger: true }))) return;
        try { await api(`/api/admin/users/${b.dataset.ban}/ban`, { method: 'POST', body: { banned: suspend } }); toast(suspend ? 'Account suspended' : 'Account restored'); adminUsers(box, q); } catch (err) { fail(err); }
      };
    });
  }

  async function adminReports(box, status) {
    const { reports } = await api('/api/admin/reports?status=' + status);
    box.innerHTML = `<div class="toolbar">${['open', 'actioned', 'dismissed'].map((s) => `<button class="chip ${s === status ? 'on' : ''}" data-rs="${s}">${s[0].toUpperCase() + s.slice(1)}</button>`).join('')}</div>
      <div class="tbl-wrap"><table><thead><tr><th>Video</th><th>Caption</th><th>Creator</th><th>Reason</th><th>Reported by</th><th>When</th><th></th></tr></thead><tbody>
      ${reports.map((r) => `<tr><td><a class="thumb" href="#/v/${r.video.id}"><video src="${esc(r.video.url)}#t=0.1" muted preload="metadata"></video></a></td>
        <td class="cap-cell">${esc(r.video.caption) || '<span class="muted">No caption</span>'}</td><td>@${esc(r.video.author)}</td>
        <td>${esc(r.reason)}${r.open_on_video > 1 ? `<br><span class="pill bad">${r.open_on_video} open reports</span>` : ''}</td><td>@${esc(r.reporter)}</td><td class="nowrap">${ago(r.created_at)}</td>
        <td><div class="btns">${status === 'open' ? `<button class="btn small danger" data-remove="${r.video.id}" data-rid="${r.id}">Remove video</button><button class="btn small ghost" data-dismiss="${r.id}">Dismiss</button>` : `<button class="btn small ghost" data-reopen="${r.id}">Reopen</button>`}</div></td></tr>`).join('')
        || `<tr><td colspan="7" class="muted">No ${status} reports.</td></tr>`}</tbody></table></div>`;
    $$('[data-rs]', box).forEach((b) => { b.onclick = () => adminReports(box, b.dataset.rs).catch(fail); });
    $$('[data-dismiss]', box).forEach((b) => { b.onclick = async () => { try { await api(`/api/admin/reports/${b.dataset.dismiss}`, { method: 'POST', body: { status: 'dismissed' } }); toast('Report dismissed'); adminReports(box, status); } catch (err) { fail(err); } }; });
    $$('[data-reopen]', box).forEach((b) => { b.onclick = async () => { try { await api(`/api/admin/reports/${b.dataset.reopen}`, { method: 'POST', body: { status: 'open' } }); adminReports(box, status); } catch (err) { fail(err); } }; });
    $$('[data-remove]', box).forEach((b) => {
      b.onclick = async () => {
        if (!(await confirmBox({ title: 'Remove this video?', text: 'It is deleted for everyone along with its likes, comments and reports.', ok: 'Remove', danger: true }))) return;
        try {
          await api(`/api/admin/reports/${b.dataset.rid}`, { method: 'POST', body: { status: 'actioned' } });
          await api(`/api/videos/${b.dataset.remove}`, { method: 'DELETE' });
          toast('Video removed');
          adminReports(box, status);
        } catch (err) { fail(err); }
      };
    });
  }

  async function adminVerifications(box, status) {
    const { requests } = await api('/api/admin/verifications?status=' + status);
    box.innerHTML = `<div class="toolbar">${['open', 'approved', 'denied'].map((x) => `<button class="chip ${x === status ? 'on' : ''}" data-vs="${x}">${x[0].toUpperCase() + x.slice(1)}</button>`).join('')}
      <span class="muted">Check who they are before approving. Blue = personal, gold = business.</span></div>
      <div class="vf-list">${requests.map((r) => `<div class="card vf-req">
        <div class="vf-req-head"><a class="person-cell" href="#/@${esc(r.user.username)}">${avatar(r.user.display_name, 'md', r.user.avatar)}<span><b>${esc(r.user.display_name)}${check(r.user.verified)}</b><br><small class="muted">@${esc(r.user.username)} · ${esc(r.user.email)}</small></span></a>
          <span class="pill ${r.kind === 'business' ? 'gold' : 'adm'}">${check(r.kind)} ${r.kind === 'business' ? 'Business' : 'Personal'}</span></div>
        <p class="vf-note">${esc(r.note)}</p>
        <small class="muted">Joined ${date(r.user.joined)} · ${fmt(r.user.followers)} followers · ${r.user.videos} videos · asked ${ago(r.created_at)}</small>
        ${status === 'open' ? `<div class="row-btns"><button class="btn ghost small" data-vdec="deny" data-rid="${r.id}">Deny</button><button class="btn small" data-vdec="approve" data-rid="${r.id}">Approve</button></div>` : ''}
      </div>`).join('') || `<p class="muted">No ${status} requests.</p>`}</div>`;
    $$('[data-vs]', box).forEach((b) => { b.onclick = () => adminVerifications(box, b.dataset.vs).catch(fail); });
    $$('[data-vdec]', box).forEach((b) => {
      b.onclick = async () => {
        try { await api(`/api/admin/verifications/${b.dataset.rid}`, { method: 'POST', body: { decision: b.dataset.vdec } }); toast(b.dataset.vdec === 'approve' ? 'Checkmark approved' : 'Request denied'); adminVerifications(box, status); } catch (err) { fail(err); }
      };
    });
  }

  async function adminVideos(box) {
    const { videos: list } = await api('/api/admin/videos');
    box.innerHTML = `<div class="tbl-wrap"><table><thead><tr><th>Video</th><th>Caption</th><th>Creator</th><th class="num">Views</th><th class="num">Likes</th><th class="num">Open reports</th><th>Posted</th><th></th></tr></thead><tbody>
      ${list.map((v) => `<tr><td><a class="thumb" href="#/v/${v.id}"><video src="${esc(v.url)}#t=0.1" muted preload="metadata"></video></a></td>
        <td class="cap-cell">${esc(v.caption) || '<span class="muted">No caption</span>'}</td><td>@${esc(v.author)}</td>
        <td class="num">${fmt(v.views)}</td><td class="num">${fmt(v.likes)}</td><td class="num">${v.reports ? `<span class="pill bad">${v.reports}</span>` : '0'}</td>
        <td class="nowrap">${ago(v.created_at)}</td><td><div class="btns"><button class="btn small danger" data-vdel="${v.id}">Delete</button></div></td></tr>`).join('')
        || '<tr><td colspan="8" class="muted">No videos yet.</td></tr>'}</tbody></table></div>`;
    $$('[data-vdel]', box).forEach((b) => {
      b.onclick = async () => {
        if (!(await confirmBox({ title: 'Delete this video?', text: 'This cannot be undone.', ok: 'Delete', danger: true }))) return;
        try { await api(`/api/videos/${b.dataset.vdel}`, { method: 'DELETE' }); toast('Video deleted'); adminVideos(box); } catch (err) { fail(err); }
      };
    });
  }

  async function adminAudit(box) {
    const { entries } = await api('/api/admin/audit');
    const label = { verify_personal: 'Gave blue checkmark', verify_business: 'Gave gold checkmark', unverify: 'Removed checkmark', deny_verification: 'Denied verification', suspend_user: 'Suspended', restore_user: 'Restored', set_role_admin: 'Made admin', set_role_user: 'Removed admin', delete_video: 'Deleted video', delete_comment: 'Deleted comment', report_dismissed: 'Dismissed', report_actioned: 'Actioned', report_open: 'Reopened' };
    box.innerHTML = `<p class="muted">Every admin action is recorded here and can't be edited from the site.</p>
      <div class="tbl-wrap"><table><thead><tr><th>When</th><th>Admin</th><th>Action</th><th>Target</th></tr></thead><tbody>
      ${entries.map((a) => `<tr><td class="nowrap">${new Date(a.created_at * 1000).toLocaleString()}</td><td>@${esc(a.admin)}</td><td>${esc(label[a.action] || a.action)}</td><td>${esc(a.target)}</td></tr>`).join('')
        || '<tr><td colspan="4" class="muted">No admin actions yet.</td></tr>'}</tbody></table></div>`;
  }

  // ---------- router ----------
  async function route() {
    cleanup();
    const raw = location.hash.replace(/^#/, '') || '/';
    const [path, query = ''] = raw.split('?');
    const params = new URLSearchParams(query);
    const parts = path.split('/').filter(Boolean);
    let nav = '';
    if (!parts.length) { nav = 'foryou'; await viewFeed('foryou'); }
    else if (parts[0] === 'following') { nav = 'following'; await viewFeed('following'); }
    else if (parts[0] === 'discover') { nav = 'discover'; await viewDiscover(params); }
    else if (parts[0] === 'upload') { nav = 'upload'; viewUpload(); }
    else if (parts[0] === 'settings') { viewSettings(); }
    else if (parts[0] === 'inbox') { nav = 'inbox'; await viewInbox(); }
    else if (parts[0] === 'me') { if (me) { location.hash = '#/@' + me.username; return; } nav = 'foryou'; await viewFeed('foryou'); openAuth('login'); }
    else if (parts[0] === 'v' && /^\d+$/.test(parts[1] || '')) { await viewWatch(parts[1]); }
    else if (parts[0] === 'admin') { nav = 'admin'; await viewAdmin(parts[1] || ''); }
    else if (parts[0].startsWith('@')) { nav = me && parts[0].slice(1) === me.username ? 'profile' : ''; await viewProfile(decodeURIComponent(parts[0].slice(1)), parts[1]); }
    else { view.innerHTML = emptyState(I.film, 'Page not found', 'That link doesn\'t go anywhere.', '<a class="btn" href="#/">Back to For You</a>'); }
    $$('#nav a').forEach((a) => a.classList.toggle('on', a.dataset.r === nav));
    if (!parts.length || parts[0] !== 'discover') $('#searchInput').value = '';
  }

  window.addEventListener('hashchange', route);
  $('#year').textContent = new Date().getFullYear();
  loadMe().then(route);
}

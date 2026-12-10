// Video player, feed, actions (like, save, share, follow), comments and the single-video page.
'use strict';
{
  const AX = window.AX;
  const { $, $$, esc, fmt, ago, when, avatar, check, richText, store, I, api, needAuth, fail, toast, openModal, closeModal, confirmBox, emptyState } = AX;

  const videos = new Map(); // id -> video data, for anything on screen
  AX.videos = videos;
  let muted = store.get('muted', true);
  let volume = store.get('volume', 0.8);
  let active = null; // <video> currently playing
  let watchStart = 0, watchedFor = 0;
  const viewed = new Set();

  // ---------- markup ----------
  const statusBadge = (v) => (v.status === 'draft' ? '<span class="vbadge">Draft · only you can see this</span>'
    : v.status === 'scheduled' && v.publish_at * 1000 > Date.now() ? `<span class="vbadge">Scheduled for ${esc(when(v.publish_at))}</span>` : '');

  AX.playerHtml = (v) => `
    <div class="player" data-player>
      <video src="${esc(v.url)}" ${v.poster ? `poster="${esc(v.poster)}"` : ''} loop playsinline preload="metadata" ${muted ? 'muted' : ''}></video>
      <div class="ovl" aria-live="polite"></div>
      <div class="shade"></div>
      ${statusBadge(v)}${v.duet_of ? `<a class="vbadge duet" href="#/v/${v.duet_of}">${I.duet} Duet · see original</a>` : ''}
      <div class="pctl">
        <button class="pbtn" data-act="mute" aria-label="${muted ? 'Unmute' : 'Mute'}">${muted ? I.mute : I.sound}</button>
        <input class="vol" type="range" min="0" max="1" step="0.05" value="${volume}" aria-label="Volume">
        <button class="pbtn" data-act="full" aria-label="Full screen">${I.full}</button>
      </div>
      <div class="paused" hidden>${I.play}</div>
      <div class="info"><a class="handle" href="#/@${esc(v.author.username)}">@${esc(v.author.username)}${check(v.author.verified)}</a> <span class="muted">· ${ago(v.created_at)}</span>
        ${v.caption ? `<p>${richText(v.caption)}</p>` : ''}
        <a class="sound-tick" href="#/sound/${v.sound.id}">${I.note}<span>${esc(v.sound.name)}</span></a></div>
      <div class="progress" aria-hidden="true"><i></i></div>
    </div>`;

  AX.railHtml = (v) => `
    <div class="rail">
      <div class="who"><a href="#/@${esc(v.author.username)}" title="${esc(v.author.display_name)}">${avatar(v.author.display_name, '', v.author.avatar)}</a>
        ${v.mine ? '' : `<button class="fol ${v.following ? 'done' : ''}" data-follow="${esc(v.author.username)}" aria-label="Follow @${esc(v.author.username)}">${v.following ? '✓' : v.requested ? '…' : '+'}</button>`}</div>
      <button class="act ${v.liked ? 'liked' : ''}" data-act="like" aria-label="Like"><span class="ic">${I.heart}</span><span class="n">${fmt(v.likes)}</span></button>
      <button class="act" data-act="comment" aria-label="Comments"><span class="ic">${I.chat}</span><span class="n">${fmt(v.comments)}</span></button>
      <button class="act ${v.saved ? 'saved' : ''}" data-act="save" aria-label="Save"><span class="ic">${I.bookmark}</span><span>${v.saved ? 'Saved' : 'Save'}</span></button>
      <button class="act" data-act="share" aria-label="Share"><span class="ic">${I.share}</span><span>Share</span></button>
      <button class="act" data-act="more" aria-label="More options"><span class="ic">${I.more}</span></button>
    </div>`;

  AX.tileHtml = (v, { showStatus = false, channel = false } = {}) => `<a class="tile" href="#/v/${v.id}" data-preview>
      <video src="${esc(v.url)}${v.poster ? '' : '#t=0.1'}" ${v.poster ? `poster="${esc(v.poster)}" preload="none"` : 'preload="metadata"'} muted loop playsinline></video>
      ${channel && v.pinned ? `<span class="tbadge pin">${I.pin} Pinned</span>` : ''}
      ${showStatus && v.status !== 'published' ? `<span class="tbadge">${v.status === 'draft' ? 'Draft' : 'Scheduled'}</span>` : ''}
      ${v.processing === 1 ? '<span class="tbadge proc">Processing…</span>' : v.processing === 2 ? '<span class="tbadge fail">Processing failed</span>' : ''}
      ${v.kind === 'video' ? `<span class="tdur">${AX.dur(v.duration)}</span>` : ''}
      <span class="meta"><span class="who">@${esc(v.author ? v.author.username : '')}${v.author ? check(v.author.verified) : ''}</span>
        <span class="stats">${I.eye}${fmt(v.views)}</span></span></a>`;

  // ---------- playback ----------
  function sendWatch() {
    if (!active) return;
    const host = active.closest('[data-id]');
    if (!host) return;
    const secs = watchedFor + (active.paused ? 0 : (performance.now() - watchStart) / 1000);
    if (secs > 1) {
      const done = active.duration && secs >= active.duration * 0.9;
      api(`/api/videos/${host.dataset.id}/watch`, { method: 'POST', body: { seconds: Math.round(secs * 10) / 10, completed: !!done } }).catch(() => {});
    }
  }

  function activate(el) {
    if (active === el) return;
    if (active) { sendWatch(); active.pause(); }
    active = el;
    watchedFor = 0;
    watchStart = performance.now();
    if (!el) return;
    el.muted = muted;
    el.volume = volume;
    el.currentTime = 0;
    el.play().catch(() => {});
    const host = el.closest('[data-id]');
    const id = host && host.dataset.id;
    if (id && !viewed.has(id)) {
      setTimeout(() => {
        if (active === el && !viewed.has(id)) { viewed.add(id); api(`/api/videos/${id}/view`, { method: 'POST' }).catch(() => {}); }
      }, 2000);
    }
  }
  AX.activate = activate;
  window.addEventListener('pagehide', sendWatch);

  // Progress bar + text overlays + fit (portrait fills, landscape/duet letterboxes).
  function tick() {
    requestAnimationFrame(tick);
    if (!active || !active.duration) return;
    const p = active.parentElement;
    const bar = p.querySelector('.progress i');
    if (bar) bar.style.width = (active.currentTime / active.duration) * 100 + '%';
    const host = active.closest('[data-id]');
    const v = host && videos.get(host.dataset.id);
    const ovl = p.querySelector('.ovl');
    if (v && ovl) {
      const t = active.currentTime;
      const show = (v.overlays || []).filter((o) => t >= o.start && t < o.end);
      const key = show.map((o) => o.text + o.start).join('|');
      if (ovl.dataset.key !== key) {
        ovl.dataset.key = key;
        ovl.replaceChildren(...show.map((o) => { const s = document.createElement('span'); s.className = `otext ${o.pos} ${o.style}`; s.textContent = o.text; return s; }));
      }
    }
  }
  requestAnimationFrame(tick);
  document.addEventListener('loadedmetadata', (e) => {
    const v = e.target;
    if (v.tagName === 'VIDEO' && v.closest('.player')) v.classList.toggle('contain', v.videoWidth >= v.videoHeight);
  }, true);
  document.addEventListener('play', (e) => { if (e.target === active) watchStart = performance.now(); }, true);
  document.addEventListener('pause', (e) => { if (e.target === active) watchedFor += (performance.now() - watchStart) / 1000; }, true);

  function setMuted(m) {
    muted = m;
    store.set('muted', m);
    $$('.player video').forEach((v) => { v.muted = m; });
    $$('[data-act="mute"]').forEach((b) => { b.innerHTML = m ? I.mute : I.sound; b.setAttribute('aria-label', m ? 'Unmute' : 'Mute'); });
  }
  AX.toggleMute = () => setMuted(!muted);
  document.addEventListener('input', (e) => {
    if (!e.target.classList.contains('vol')) return;
    volume = +e.target.value;
    store.set('volume', volume);
    $$('.player video').forEach((v) => { v.volume = volume; });
    $$('.vol').forEach((r) => { if (r !== e.target) r.value = volume; });
    if (volume > 0 && muted) setMuted(false);
  });

  function burst(player, e) {
    const r = player.getBoundingClientRect(), d = document.createElement('div');
    d.className = 'burst';
    d.innerHTML = I.heart;
    d.style.left = e.clientX - r.left + 'px';
    d.style.top = e.clientY - r.top + 'px';
    player.appendChild(d);
    setTimeout(() => d.remove(), 800);
  }

  // ---------- actions ----------
  async function toggleLike(id, forceOn = false) {
    if (needAuth()) return;
    const v = videos.get(String(id));
    if (forceOn && v && v.liked) return;
    try {
      const r = await api(`/api/videos/${id}/like`, { method: 'POST' });
      if (v) { v.liked = r.liked; v.likes = r.likes; }
      $$(`[data-id="${id}"] [data-act="like"]`).forEach((b) => { b.classList.toggle('liked', r.liked); $('.n', b).textContent = fmt(r.likes); });
    } catch (err) { fail(err); }
  }

  async function toggleSave(id) {
    if (needAuth()) return;
    try {
      const r = await api(`/api/videos/${id}/save`, { method: 'POST' });
      const v = videos.get(String(id));
      if (v) v.saved = r.saved;
      $$(`[data-id="${id}"] [data-act="save"]`).forEach((b) => { b.classList.toggle('saved', r.saved); b.lastElementChild.textContent = r.saved ? 'Saved' : 'Save'; });
      toast(r.saved ? 'Saved. Find it on your channel under Saved.' : 'Removed from Saved');
    } catch (err) { fail(err); }
  }

  AX.toggleFollow = async (username, btn) => {
    if (needAuth()) return;
    try {
      const r = await api(`/api/users/${encodeURIComponent(username)}/follow`, { method: 'POST' });
      $$(`[data-follow="${CSS.escape(username)}"]`).forEach((b) => {
        if (b.classList.contains('fol')) { b.classList.toggle('done', r.following); b.textContent = r.following ? '✓' : r.requested ? '…' : '+'; } else {
          b.textContent = r.following ? 'Following' : r.requested ? 'Requested' : 'Follow';
          b.classList.toggle('ghost', r.following || r.requested);
          b.classList.toggle('grad', !(r.following || r.requested));
        }
      });
      for (const v of videos.values()) if (v.author.username === username) { v.following = r.following; v.requested = r.requested; }
      toast(r.following ? `Following @${username}` : r.requested ? `Request sent to @${username}` : `Unfollowed @${username}`);
    } catch (err) { fail(err); }
    void btn;
  };

  async function share(id) {
    const v = videos.get(String(id));
    const link = `${location.origin}/v/${id}`;
    openModal(`<h2>Share</h2><p class="sub">Links show a preview with the thumbnail in chat apps.</p>
      <div class="share-row"><input class="input mono" readonly value="${esc(link)}" id="shareLink"><button class="btn grad" id="copyBtn">Copy</button></div>
      ${AX.me ? `<h3>Send in a message</h3><div id="dmPick" class="dm-pick"><p class="muted">Loading…</p></div>` : ''}`);
    $('#copyBtn').onclick = async () => { try { await navigator.clipboard.writeText(link); toast('Link copied'); } catch { $('#shareLink').select(); } };
    if (!AX.me) return;
    try {
      const { chats } = await api('/api/messages');
      $('#dmPick').innerHTML = chats.length
        ? chats.slice(0, 8).map((c) => `<button class="person sm" data-dm="${esc(c.user.username)}">${avatar(c.user.display_name, 'sm', c.user.avatar)}<span>${esc(c.user.display_name)}${check(c.user.verified)}</span></button>`).join('')
        : '<p class="muted">Start a conversation from someone\'s channel to share videos with them.</p>';
      $$('[data-dm]').forEach((b) => {
        b.onclick = async () => {
          try { await api(`/api/messages/${b.dataset.dm}`, { method: 'POST', body: { body: '', video_id: +id } }); toast(`Sent to @${b.dataset.dm}`); b.disabled = true; } catch (err) { fail(err); }
        };
      });
    } catch { /* ignore */ }
    void v;
  }

  async function playlistMenu(id) {
    if (needAuth()) return;
    let lists;
    try { lists = (await api('/api/me/playlists?video_id=' + id)).playlists; } catch (err) { fail(err); return; }
    openModal(`<h2>Save to playlist</h2><div class="pl-pick">${lists.map((p) => `<label class="pl-row"><input type="checkbox" data-pl="${p.id}" ${p.has ? 'checked' : ''}><span>${esc(p.title)}</span><small>${p.count} videos</small></label>`).join('') || '<p class="muted">No playlists yet.</p>'}</div>
      <form id="newPl" class="share-row"><input class="input" name="title" maxlength="60" placeholder="New playlist name"><button class="btn ghost">Create</button></form>`);
    $$('[data-pl]').forEach((c) => {
      c.onchange = async () => {
        try { const r = await api(`/api/playlists/${c.dataset.pl}/items`, { method: 'POST', body: { video_id: +id } }); toast(r.added ? 'Added to playlist' : 'Removed from playlist'); } catch (err) { fail(err); c.checked = !c.checked; }
      };
    });
    $('#newPl').onsubmit = async (e) => {
      e.preventDefault();
      const title = e.target.title.value.trim();
      if (!title) return;
      try {
        const r = await api('/api/playlists', { method: 'POST', body: { title } });
        await api(`/api/playlists/${r.id}/items`, { method: 'POST', body: { video_id: +id } });
        toast(`Added to “${title}”`);
        playlistMenu(id);
      } catch (err) { fail(err); }
    };
  }

  function moreMenu(id) {
    const v = videos.get(String(id));
    if (!v) return;
    const me = AX.me, mine = v.mine, admin = me && me.role === 'admin';
    openModal(`<h2>${mine ? 'Your video' : 'Video options'}</h2><p class="sub">@${esc(v.author.username)}</p>
      <div class="menu">
        <button data-m="playlist">${I.list} Save to playlist</button>
        <a href="#/upload?sound=${v.sound.id}" data-close-modal>${I.note} Use this sound</a>
        ${v.kind === 'short' ? `<a href="#/upload?duet=${v.id}" data-close-modal>${I.duet} Duet with this video</a>` : ''}
        ${!mine && me ? `<button data-m="repost">${I.repost} ${v.reposted ? 'Undo repost' : 'Repost to your channel'}</button>` : ''}
        ${mine ? `
          <button data-m="edit">${I.gear} Edit caption &amp; comments</button>
          <button data-m="pin">${I.pin} ${v.pinned ? 'Unpin from' : 'Pin to'} your channel</button>
          <button data-m="thumb">${I.film} Pick a thumbnail frame</button>
          <button data-m="thumbimg">${I.upload} Upload a thumbnail image</button>
          ${v.status !== 'published' ? `<button data-m="publish">${I.upload} Publish now</button>` : ''}` : `
          <button data-m="report">${I.flag} Report</button>
          ${me ? `<button data-m="mute">${I.mute} Mute @${esc(v.author.username)}</button><button data-m="block" class="danger-txt">${I.block} Block @${esc(v.author.username)}</button>` : ''}`}
        ${mine || admin ? `<button data-m="delete" class="danger-txt">${I.trash} Delete video</button>` : ''}
      </div>`);
    const on = (k, f) => { const b = $(`[data-m="${k}"]`); if (b) b.onclick = f; };
    on('playlist', () => { closeModal(); playlistMenu(id); });
    on('report', () => { closeModal(); report(id); });
    on('edit', () => { closeModal(); editVideo(v); });
    on('thumb', () => { closeModal(); pickThumb(v); });
    on('thumbimg', () => { closeModal(); AX.uploadThumb(v); });
    on('repost', () => { closeModal(); AX.toggleRepost(v); });
    on('pin', async () => {
      closeModal();
      try { await api(`/api/videos/${id}`, { method: 'PUT', body: { pinned: !v.pinned } }); v.pinned = !v.pinned; toast(v.pinned ? 'Pinned to your channel' : 'Unpinned'); } catch (err) { fail(err); }
    });
    on('publish', async () => {
      closeModal();
      try { await api(`/api/videos/${id}/publish`, { method: 'POST', body: { status: 'published' } }); toast('Published!'); AX.route(); } catch (err) { fail(err); }
    });
    on('mute', async () => {
      closeModal();
      try { const r = await api(`/api/users/${v.author.username}/mute`, { method: 'POST' }); toast(r.muted ? `Muted @${v.author.username}. Their videos won't show in your feed.` : 'Unmuted'); } catch (err) { fail(err); }
    });
    on('block', async () => {
      closeModal();
      if (!(await confirmBox({ title: `Block @${v.author.username}?`, text: 'You won\'t see each other\'s videos, comments or messages, and any follows between you are removed. They aren\'t told.', ok: 'Block', danger: true }))) return;
      try { await api(`/api/users/${v.author.username}/block`, { method: 'POST' }); toast('Blocked'); AX.route(); } catch (err) { fail(err); }
    });
    on('delete', async () => {
      closeModal();
      if (!(await confirmBox({ title: 'Delete this video?', text: 'It will be removed for everyone, with its likes and comments. This can\'t be undone.', ok: 'Delete', danger: true }))) return;
      try {
        await api(`/api/videos/${id}`, { method: 'DELETE' });
        toast('Video deleted');
        $$(`.post[data-id="${id}"]`).forEach((p) => p.remove());
        if (location.hash.startsWith('#/v/')) location.hash = '#/';
      } catch (err) { fail(err); }
    });
  }

  function editVideo(v) {
    const long = v.kind === 'video';
    openModal(`<h2>Edit video</h2><form id="evForm">
      ${long ? `<label class="field"><span>Title</span><input class="input" name="title" maxlength="100" value="${esc(v.title)}"></label>` : ''}
      <label class="field"><span>${long ? 'Description' : 'Caption'}</span><textarea name="caption" rows="${long ? 8 : 3}" maxlength="${long ? 5000 : 300}">${esc(v.caption)}</textarea></label>
      ${long ? '<small class="muted">Add chapters with lines like “0:00 Intro” and “2:15 The good part”.</small>' : ''}
      <label class="field"><span>Who can comment</span><select name="comments_mode">
        <option value="everyone" ${v.comments_mode === 'everyone' ? 'selected' : ''}>Everyone</option>
        <option value="followers" ${v.comments_mode === 'followers' ? 'selected' : ''}>Only followers</option>
        <option value="off" ${v.comments_mode === 'off' ? 'selected' : ''}>No one (comments off)</option></select></label>
      <p class="err" id="evErr"></p><div class="row-btns"><button type="button" class="btn ghost" data-close-modal>Cancel</button><button class="btn grad">Save</button></div></form>`);
    $('#evForm').onsubmit = async (e) => {
      e.preventDefault();
      const body = Object.fromEntries(new FormData(e.target));
      try { await api(`/api/videos/${v.id}`, { method: 'PUT', body }); Object.assign(v, body); closeModal(); toast('Saved'); AX.route(); } catch (err) { $('#evErr').textContent = err.message; }
    };
  }

  function pickThumb(v) {
    openModal(`<h2>Choose a thumbnail</h2><p class="sub">Slide to the moment you want people to see on your channel and in search.</p>
      <div class="thumb-pick"><video src="${esc(v.url)}" muted playsinline preload="auto"></video></div>
      <input type="range" id="thumbT" min="0" max="${Math.max(0.1, v.duration || 10)}" step="0.05" value="0.5" aria-label="Thumbnail time">
      <p class="err" id="thErr"></p><div class="row-btns"><button class="btn ghost" data-close-modal>Cancel</button><button class="btn grad" id="thOk">Use this frame</button></div>`, null, true);
    const vid = $('.thumb-pick video');
    vid.addEventListener('loadedmetadata', () => { $('#thumbT').max = vid.duration; vid.currentTime = 0.5; });
    $('#thumbT').oninput = (e) => { vid.currentTime = +e.target.value; };
    $('#thOk').onclick = async () => {
      try { await api(`/api/videos/${v.id}/thumbnail`, { method: 'POST', body: { time: +$('#thumbT').value } }); closeModal(); toast('Thumbnail updated'); } catch (err) { $('#thErr').textContent = err.message; }
    };
  }

  const REASONS = ['Spam or misleading', 'Nudity or sexual content', 'Violence or dangerous acts', 'Harassment or hate', 'Copyright', 'Something else'];
  function report(id) {
    if (needAuth()) return;
    openModal(`<h2>Report video</h2><p class="sub">Moderators review every report. The creator isn't told who reported.</p>
      <form id="repForm"><div class="radios">${REASONS.map((r, i) => `<label><input type="radio" name="reason" value="${esc(r)}" ${i === 0 ? 'checked' : ''}> ${esc(r)}</label>`).join('')}</div>
      <p class="err" id="repErr"></p><button class="btn grad wide">Send report</button></form>`);
    $('#repForm').onsubmit = async (e) => {
      e.preventDefault();
      try { await api(`/api/videos/${id}/report`, { method: 'POST', body: { reason: new FormData(e.target).get('reason') } }); closeModal(); toast('Thanks. We\'ll take a look.'); } catch (err) { $('#repErr').textContent = err.message; }
    };
  }

  // ---------- comments ----------
  let cVideo = null, cType = 'video', cList = null, cForm = null, replyTo = null;
  const cUrl = () => `/api/${cType}s/${cVideo}/comments`;
  const cItem = () => (cType === 'post' ? '/api/post-comments' : '/api/comments');

  function commentHtml(c, isReply = false) {
    return `<div class="cm ${isReply ? 'reply' : ''}" data-cid="${c.id}">
      <a href="#/@${esc(c.author.username)}">${avatar(c.author.display_name, 'sm', c.author.avatar)}</a>
      <div class="txt"><b>${esc(c.author.display_name)}${check(c.author.verified)}</b>${c.author.is_creator ? ' <span class="pill adm">Creator</span>' : ''}
        <small>@${esc(c.author.username)} · ${ago(c.created_at)}</small>
        <p>${richText(c.body)}</p>
        <div class="cm-acts"><button data-reply="${c.id}" data-name="${esc(c.author.username)}">Reply</button>${c.can_delete ? `<button data-del-comment="${c.id}">Delete</button>` : ''}</div></div>
      <button class="clike ${c.liked ? 'on' : ''}" data-clike="${c.id}" aria-label="Like comment">${I.heart}<span>${c.likes ? fmt(c.likes) : ''}</span></button></div>
      ${!isReply && c.replies && c.replies.length ? `<div class="replies">${c.replies.map((r) => commentHtml(r, true)).join('')}</div>` : ''}`;
  }

  async function loadComments() {
    cList.innerHTML = '<p class="muted pad">Loading…</p>';
    try {
      const d = await api(cUrl());
      const n = d.comments.reduce((a, c) => a + 1 + c.replies.length, 0);
      const title = $('#drawerTitle');
      if (title && cList.id === 'drawerBody') title.textContent = `${n} comment${n === 1 ? '' : 's'}`;
      const lwc = $('#lwCount');
      if (lwc && cList.id === 'watchList') lwc.textContent = `${fmt(n)} comment${n === 1 ? '' : 's'}`;
      cList.innerHTML = (d.hidden ? `<p class="note-box">${d.hidden} comment${d.hidden === 1 ? ' was' : 's were'} hidden by your word filter.</p>` : '')
        + (d.comments.length ? d.comments.map((c) => commentHtml(c)).join('') : emptyState(I.chat, 'No comments yet', d.can_comment ? 'Start the conversation.' : ''));
      const input = cForm && $('input', cForm);
      if (input) {
        input.disabled = !d.can_comment;
        input.placeholder = !AX.me ? 'Sign in to comment' : d.mode === 'off' ? 'Comments are turned off' : !d.can_comment ? 'Only followers can comment' : 'Add a comment…';
      }
    } catch (err) { cList.innerHTML = `<p class="err pad">${esc(err.message)}</p>`; }
  }

  function bindComments(list, form) {
    cList = list; cForm = form; replyTo = null;
    form.onsubmit = async (e) => {
      e.preventDefault();
      if (needAuth()) return;
      const input = $('input', form), body = input.value.trim();
      if (!body) return;
      try {
        await api(cUrl(), { method: 'POST', body: { body, parent_id: replyTo || undefined } });
        input.value = '';
        replyTo = null;
        $('.replying', form) && $('.replying', form).remove();
        bumpComments(cVideo, 1);
        loadComments();
      } catch (err) { fail(err); }
    };
  }

  function bumpComments(id, d) {
    if (cType === 'post') {
      $$(`[data-pcomments="${id}"] span`).forEach((n) => { n.textContent = fmt(Math.max(0, (+n.dataset.n || 0) + d)); n.dataset.n = Math.max(0, (+n.dataset.n || 0) + d); });
      return;
    }
    const v = videos.get(String(id));
    if (v) v.comments = Math.max(0, v.comments + d);
    $$(`[data-id="${id}"] [data-act="comment"] .n`).forEach((n) => { n.textContent = fmt(v ? v.comments : 0); });
  }

  AX.mountComments = (list, form, id, type = 'video') => {
    cVideo = id; cType = type;
    bindComments(list, form);
    loadComments();
  };
  AX.openDrawer = (id, type = 'video') => {
    cVideo = id; cType = type;
    bindComments($('#drawerBody'), $('#commentForm'));
    $('#drawer').classList.add('on');
    $('#drawer').setAttribute('aria-hidden', 'false');
    loadComments();
  };
  AX.closeDrawer = () => { $('#drawer').classList.remove('on'); $('#drawer').setAttribute('aria-hidden', 'true'); };

  // ---------- global clicks ----------
  let tapTimer = null, lastTap = 0;
  document.addEventListener('click', async (e) => {
    const t = e.target;
    const fol = t.closest('[data-follow]');
    if (fol) { AX.toggleFollow(fol.dataset.follow, fol); return; }

    const rep = t.closest('[data-reply]');
    if (rep && cForm) {
      if (needAuth()) return;
      replyTo = +rep.dataset.reply;
      const input = $('input', cForm);
      $('.replying', cForm) && $('.replying', cForm).remove();
      cForm.insertAdjacentHTML('afterbegin', `<span class="replying">Replying to @${esc(rep.dataset.name)} <button type="button" aria-label="Cancel reply">×</button></span>`);
      $('.replying button', cForm).onclick = () => { replyTo = null; $('.replying', cForm).remove(); };
      input.focus();
      return;
    }
    const cl = t.closest('[data-clike]');
    if (cl) {
      if (needAuth()) return;
      try { const r = await api(`${cItem()}/${cl.dataset.clike}/like`, { method: 'POST' }); cl.classList.toggle('on', r.liked); $('span', cl).textContent = r.likes ? fmt(r.likes) : ''; } catch (err) { fail(err); }
      return;
    }
    const del = t.closest('[data-del-comment]');
    if (del) {
      if (!(await confirmBox({ title: 'Delete comment?', text: 'Replies to it are deleted too. This can\'t be undone.', ok: 'Delete', danger: true }))) return;
      try { await api(`${cItem()}/${del.dataset.delComment}`, { method: 'DELETE' }); bumpComments(cVideo, -1); loadComments(); } catch (err) { fail(err); }
      return;
    }

    const seek = t.closest('.player .progress');
    if (seek) {
      const v = seek.parentElement.querySelector('video'), r = seek.getBoundingClientRect();
      if (v.duration) v.currentTime = ((e.clientX - r.left) / r.width) * v.duration;
      return;
    }
    const host = t.closest('[data-id]');
    const act = t.closest('[data-act]');
    if (host && act) {
      const id = host.dataset.id, a = act.dataset.act;
      if (a === 'mute') setMuted(!muted);
      else if (a === 'full') { const p = act.closest('.player'); (document.fullscreenElement ? document.exitFullscreen() : p.requestFullscreen()).catch(() => {}); }
      else if (a === 'like') toggleLike(id);
      else if (a === 'save') toggleSave(id);
      else if (a === 'comment') { if (host.classList.contains('stage')) { const i = $('#watchInput'); if (i) i.focus(); } else AX.openDrawer(id); }
      else if (a === 'share') share(id);
      else if (a === 'more') moreMenu(id);
      return;
    }
    const vid = t.closest('.player video, .player .ovl');
    if (vid) {
      const video = vid.closest('.player').querySelector('video');
      const now = Date.now();
      if (now - lastTap < 280) {
        clearTimeout(tapTimer);
        burst(video.parentElement, e);
        toggleLike(video.closest('[data-id]').dataset.id, true);
      } else {
        tapTimer = setTimeout(() => {
          const paused = video.parentElement.querySelector('.paused');
          if (video.paused) { video.play().catch(() => {}); paused.hidden = true; } else { video.pause(); paused.hidden = false; }
        }, 280);
      }
      lastTap = now;
    }
  });

  document.addEventListener('mouseover', (e) => { const t = e.target.closest('[data-preview]'); if (t) $('video', t).play().catch(() => {}); });
  document.addEventListener('mouseout', (e) => { const t = e.target.closest('[data-preview]'); if (t && !t.contains(e.relatedTarget)) $('video', t).pause(); });

  // ---------- views ----------
  let feedObserver = null;
  AX.cleanups = [];
  AX.cleanupPlayer = () => {
    AX.cleanups.splice(0).forEach((f) => { try { f(); } catch { /* ignore */ } });
    if (feedObserver) { feedObserver.disconnect(); feedObserver = null; }
    activate(null);
    AX.closeDrawer();
    videos.clear();
  };

  function postEl(v) {
    videos.set(String(v.id), v);
    const s = document.createElement('section');
    s.className = 'post';
    s.dataset.id = v.id;
    s.innerHTML = `${v.poster ? `<div class="ambient" aria-hidden="true"></div>` : ''}<div class="post-inner">${AX.playerHtml(v)}${AX.railHtml(v)}</div>`;
    if (v.poster) s.firstElementChild.style.backgroundImage = `url("${v.poster.replace(/"/g, '')}")`;
    return s;
  }

  AX.viewFeed = async (view, mode, kind = 'short') => {
    if (mode === 'following' && !AX.me) {
      view.innerHTML = emptyState(I.lock, 'See who you follow', 'Sign in and follow creators to fill this feed with their latest videos.', '<button class="btn grad" data-auth="login">Sign in</button>');
      return;
    }
    view.innerHTML = `<div class="feed" id="feed"></div>
      <div class="feed-nav"><button id="prevBtn" aria-label="Previous video">${I.up}</button><button id="nextBtn" aria-label="Next video">${I.down}</button></div>`;
    const feed = $('#feed');
    $('#prevBtn').onclick = () => feed.scrollBy({ top: -feed.clientHeight, behavior: 'smooth' });
    $('#nextBtn').onclick = () => feed.scrollBy({ top: feed.clientHeight, behavior: 'smooth' });
    let cursor = 0, loading = false, done = false;
    feedObserver = new IntersectionObserver((entries) => {
      for (const en of entries) {
        if (en.isIntersecting && en.intersectionRatio > 0.6) {
          activate($('video', en.target));
          const posts = $$('.post', feed);
          if (posts.indexOf(en.target) >= posts.length - 3) more();
        }
      }
    }, { root: feed, threshold: [0.6] });
    async function more() {
      if (loading || done) return;
      loading = true;
      try {
        const d = await api(`/api/feed?mode=${mode}&kind=${kind}${cursor ? '&cursor=' + cursor : ''}`);
        if (!d.videos.length && !feed.children.length) {
          view.innerHTML = mode === 'following'
            ? emptyState(I.film, 'Nothing here yet', 'Creators you follow haven\'t posted yet. Find people to follow on Discover.', '<a class="btn grad" href="#/discover">Discover creators</a>')
            : emptyState(I.shorts, 'No Shorts yet', 'Shorts are videos under 3 minutes. Be the first to post one.', '<a class="btn grad" href="#/upload">Upload a Short</a>');
          return;
        }
        for (const v of d.videos) { const el = postEl(v); feed.appendChild(el); feedObserver.observe(el); }
        cursor = d.next;
        done = !d.next;
      } catch (err) { fail(err); }
      loading = false;
    }
    await more();
  };

  AX.viewWatch = async (view, id) => {
    view.innerHTML = '<div class="empty"><p>Loading…</p></div>';
    let v;
    try { v = await api(`/api/videos/${id}`); } catch {
      view.innerHTML = emptyState(I.film, 'Video not available', 'It may have been deleted, or the account is private.', '<a class="btn grad" href="#/">Back to Home</a>');
      return;
    }
    videos.set(String(v.id), v);
    if (v.processing) {
      view.innerHTML = v.processing === 2
        ? emptyState(I.film, 'We couldn\'t process this video', 'The file may be damaged or in a format we can\'t read. Try exporting it as MP4 and uploading again.', '<a class="btn grad" href="#/upload">Upload again</a>')
        : emptyState(I.upload, 'Processing your video…', 'We\'re converting it so it plays smoothly everywhere. Long videos can take a few minutes. This page updates by itself.', '<span class="spinner" aria-hidden="true"></span>');
      if (v.processing === 1) {
        const t = setInterval(async () => {
          try { const n = await api(`/api/videos/${id}`); if (n.processing !== 1) { clearInterval(t); AX.route(); } } catch { clearInterval(t); }
        }, 3000);
        AX.cleanups.push(() => clearInterval(t));
      }
      return;
    }
    if (v.kind === 'video') { await AX.viewLongWatch(view, v); return; }
    view.innerHTML = `<div class="watch">
      <div class="stage" data-id="${v.id}">${v.poster ? '<div class="ambient" aria-hidden="true"></div>' : ''}<div class="post-inner">${AX.playerHtml(v)}${AX.railHtml(v)}</div></div>
      <div class="side-comments"><div class="drawer-head"><b>Comments</b></div><div class="cbody" id="watchList"></div>
        <form class="cform" id="watchForm"><input id="watchInput" maxlength="500" placeholder="Add a comment…" aria-label="Add a comment" autocomplete="off"><button class="btn grad">Post</button></form></div></div>`;
    if (v.poster) $('.stage .ambient').style.backgroundImage = `url("${v.poster.replace(/"/g, '')}")`;
    AX.mountComments($('#watchList'), $('#watchForm'), v.id);
    activate($('.stage video'));
  };
}

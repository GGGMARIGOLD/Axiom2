// Long videos (3 minutes and up): Home grid, watch page with chapters, Up next, resume and theater mode.
// Also: watch history, the Following page, stories and the keyboard-shortcut help.
'use strict';
{
  const AX = window.AX;
  const { $, $$, esc, fmt, ago, dur, avatar, check, richText, store, I, api, needAuth, fail, toast, openModal, closeModal, confirmBox, emptyState } = AX;

  const views = (n) => `${fmt(n)} view${n === 1 ? '' : 's'}`;
  const paintW = (root) => $$('[data-w]', root).forEach((i) => { i.style.width = Math.min(100, Math.round(+i.dataset.w * 100)) + '%'; });

  // ---------- cards ----------
  AX.vcardHtml = (v, { showStatus = false, removable = false } = {}) => {
    AX.videos.set(String(v.id), v);
    const pct = v.position && v.duration ? Math.min(1, v.position / v.duration) : 0;
    return `<div class="vcard" data-vid="${v.id}">
      <a class="vthumb" href="#/v/${v.id}" data-preview>
        ${v.poster ? `<img src="${esc(v.poster)}" alt="" loading="lazy">` : ''}
        <video src="${esc(v.url)}" muted playsinline preload="none"></video>
        ${v.processing === 1 ? '<span class="tbadge proc">Processing…</span>' : v.processing === 2 ? '<span class="tbadge fail">Processing failed</span>' : ''}
        ${showStatus && v.status !== 'published' ? `<span class="tbadge">${v.status === 'draft' ? 'Draft' : 'Scheduled'}</span>` : ''}
        <span class="tdur">${dur(v.duration)}</span>
        ${pct > 0.02 ? `<span class="vprog"><i data-w="${pct}"></i></span>` : ''}</a>
      <div class="vinfo"><a href="#/@${esc(v.author.username)}" class="vav">${avatar(v.author.display_name, 'sm', v.author.avatar)}</a>
        <div><a class="vtitle" href="#/v/${v.id}">${esc(v.title || v.caption.split('\n')[0] || 'Untitled video')}</a>
          <a class="vby" href="#/@${esc(v.author.username)}">${esc(v.author.display_name)}${check(v.author.verified)}</a>
          <small class="muted">${views(v.views)} · ${ago(v.created_at)}</small></div>
        ${removable ? `<button class="icon-btn vrm" data-unhist="${v.id}" aria-label="Remove from history">×</button>` : ''}</div></div>`;
  };
  const vgrid = (list, opts) => `<div class="vgrid">${list.map((v) => AX.vcardHtml(v, opts)).join('')}</div>`;
  const shortTiles = (list) => list.map((v) => { AX.videos.set(String(v.id), v); return AX.tileHtml(v); }).join('');
  AX.vgrid = (box, list, opts) => { box.innerHTML = vgrid(list, opts); paintW(box); };

  document.addEventListener('mouseover', (e) => {
    const t = e.target.closest('.vthumb');
    if (!t) return;
    const v = $('video', t);
    if (!v.dataset.started) { v.dataset.started = '1'; v.currentTime = Math.min(30, (AX.videos.get(t.closest('[data-vid]').dataset.vid) || {}).duration / 4 || 0); }
    t.classList.add('playing');
  });
  document.addEventListener('mouseout', (e) => { const t = e.target.closest('.vthumb'); if (t && !t.contains(e.relatedTarget)) t.classList.remove('playing'); });

  // ---------- shared actions ----------
  AX.toggleRepost = async (v) => {
    if (needAuth()) return;
    try {
      const r = await api(`/api/videos/${v.id}/repost`, { method: 'POST' });
      v.reposted = r.reposted;
      v.reposts = Math.max(0, (v.reposts || 0) + (r.reposted ? 1 : -1));
      $$(`[data-id="${v.id}"] [data-act="repost"]`).forEach((b) => { b.classList.toggle('on', r.reposted); $('.n', b).textContent = v.reposts ? fmt(v.reposts) : 'Repost'; });
      toast(r.reposted ? 'Reposted. It shows on your channel under Reposts.' : 'Repost removed');
    } catch (err) { fail(err); }
  };

  AX.uploadThumb = (v) => {
    openModal(`<h2>Upload a thumbnail</h2><p class="sub">A JPEG or PNG. 16:9 (1280×720) looks best for long videos, 9:16 for Shorts.</p>
      <label class="btn grad wide">${I.upload} Choose image<input type="file" id="thFile" accept="image/jpeg,image/png" hidden></label><p class="err" id="thErr"></p>`);
    $('#thFile').onchange = async (e) => {
      const f = e.target.files[0];
      if (!f) return;
      const fd = new FormData();
      try {
        fd.append('file', await AX.shrinkImage(f), 'thumb.jpg');
        const r = await api(`/api/videos/${v.id}/thumbnail-image`, { method: 'POST', form: fd });
        v.poster = r.poster;
        closeModal();
        toast('Thumbnail updated');
      } catch (err) { $('#thErr').textContent = err.message; }
    };
  };

  // ---------- Home ----------
  AX.viewHome = async (view) => {
    view.innerHTML = `<div class="page home">
      <div class="stories" id="stories"></div>
      <div id="homeTop"></div>
      <section class="shelf" id="shortsShelf" hidden><div class="shelf-head"><h2>${I.shorts} Shorts</h2><a class="btn small ghost" href="#/shorts">Watch Shorts</a></div>
        <div class="shelf-row" id="shelfRow"></div></section>
      <div id="homeRest"></div>
      <div class="sentinel" id="homeMore"></div></div>`;
    AX.renderStories($('#stories'));
    let cursor = 0, done = false, loading = false, first = true;
    const load = async () => {
      if (loading || done) return;
      loading = true;
      try {
        const d = await api(`/api/feed?mode=foryou&kind=video&limit=24${cursor ? '&cursor=' + cursor : ''}`);
        if (first) {
          AX.vgrid($('#homeTop'), d.videos.slice(0, 8));
          $('#homeRest').innerHTML = vgrid(d.videos.slice(8));
          if (!d.videos.length) $('#homeTop').innerHTML = `<div class="home-empty card">${I.film}<div><h2>No long videos yet</h2><p class="muted">Upload something 3 minutes or longer and it appears here, with a title, chapters and an Up next list.</p></div><a class="btn grad" href="#/upload">Upload a video</a></div>`;
          first = false;
        } else {
          $('#homeRest').insertAdjacentHTML('beforeend', vgrid(d.videos));
        }
        paintW(view);
        cursor = d.next;
        done = !d.next;
      } catch (err) { fail(err); done = true; }
      loading = false;
    };
    await load();
    api('/api/feed?mode=foryou&kind=short&limit=16').then((d) => {
      if (!d.videos.length || !$('#shelfRow')) return;
      $('#shelfRow').innerHTML = shortTiles(d.videos);
      $('#shortsShelf').hidden = false;
    }).catch(() => {});
    const io = new IntersectionObserver((en) => { if (en[0].isIntersecting) load(); }, { root: view, rootMargin: '600px' });
    io.observe($('#homeMore'));
    AX.cleanups.push(() => io.disconnect());
  };

  // ---------- long-video watch page ----------
  const CHAPTER = /^\s*(?:(\d{1,2}):)?(\d{1,2}):(\d{2})\s+[-–—:]?\s*(.+)$/;
  function chapters(text, length) {
    const out = [];
    for (const line of (text || '').split('\n')) {
      const m = line.match(CHAPTER);
      if (m) out.push({ t: (+m[1] || 0) * 3600 + +m[2] * 60 + +m[3], name: m[4].trim() });
    }
    // Like the big sites: chapters count only if the first starts at 0:00 and there are at least 2.
    return out.length >= 2 && out[0].t === 0 && out.every((c, i) => !i || c.t > out[i - 1].t) && (!length || out[out.length - 1].t < length) ? out : [];
  }
  // Timestamps in descriptions and comments become seek links.
  const stampy = (html) => html.replace(/(^|[\s(>])((?:\d{1,2}:)?\d{1,2}:\d{2})(?=[\s.,)<]|$)/g, (all, pre, ts) => {
    const p = ts.split(':').map(Number), s = p.reduce((a, n) => a * 60 + n, 0);
    return `${pre}<a href="#" class="ts" data-seek="${s}">${ts}</a>`;
  });

  let lw = null; // state for the open long-video page
  AX.viewLongWatch = async (view, v) => {
    const theater = store.get('theater', false), auto = store.get('autoplay', true);
    const ch = chapters(v.caption, v.duration);
    view.innerHTML = `<div class="lw ${theater ? 'theater' : ''}" data-id="${v.id}">
      <div class="lw-main">
        <div class="lw-player"><video id="lwVideo" src="${esc(v.url)}" ${v.poster ? `poster="${esc(v.poster)}"` : ''} controls playsinline preload="metadata"></video>
          <div class="lw-next-ovl" id="lwNextOvl" hidden></div></div>
        ${ch.length ? `<div class="chapters" id="chapters">${ch.map((c, i) => `<button class="chap" data-seek="${c.t}" data-ci="${i}"><b>${dur(c.t)}</b><span>${esc(c.name)}</span></button>`).join('')}</div>` : ''}
        <h1 class="lw-title">${esc(v.title || 'Untitled video')}</h1>
        <div class="lw-bar">
          <a class="lw-ch" href="#/@${esc(v.author.username)}">${avatar(v.author.display_name, '', v.author.avatar)}<span><b>${esc(v.author.display_name)}${check(v.author.verified)}</b><small>@${esc(v.author.username)}</small></span></a>
          ${v.mine ? '<a class="btn ghost small" href="#/studio">Studio</a>' : `<button class="btn small ${v.following ? 'ghost' : 'grad'}" data-follow="${esc(v.author.username)}">${v.following ? 'Following' : v.requested ? 'Requested' : 'Follow'}</button>`}
          <span class="grow"></span>
          <div class="lw-acts">
            <button class="pill-btn ${v.liked ? 'liked' : ''}" data-act="like">${I.heart}<span class="n">${fmt(v.likes)}</span></button>
            ${v.mine ? '' : `<button class="pill-btn ${v.reposted ? 'on' : ''}" data-act="repost">${I.repost}<span class="n">${v.reposts ? fmt(v.reposts) : 'Repost'}</span></button>`}
            <button class="pill-btn" data-act="share">${I.share}<span>Share</span></button>
            <button class="pill-btn ${v.saved ? 'saved' : ''}" data-act="save">${I.bookmark}<span>${v.saved ? 'Saved' : 'Save'}</span></button>
            <button class="pill-btn" id="theaterBtn" title="Theater mode (t)">${I.theater}<span>Theater</span></button>
            <button class="pill-btn icon" data-act="more" aria-label="More options">${I.more}</button></div></div>
        <div class="lw-desc ${v.caption.length > 260 || v.caption.split('\n').length > 4 ? 'clamp' : ''}" id="lwDesc">
          <b>${views(v.views)} · ${ago(v.created_at)}</b>
          ${v.caption ? `<p>${stampy(richText(v.caption))}</p>` : '<p class="muted">No description.</p>'}
          <button class="more-btn" id="descMore">Show more</button></div>
        <section class="lw-comments"><h2 id="lwCount">${fmt(v.comments)} comments</h2>
          <form class="cform" id="watchForm"><input id="watchInput" maxlength="500" placeholder="Add a comment…" aria-label="Add a comment" autocomplete="off"><button class="btn grad">Post</button></form>
          <div class="cbody" id="watchList"></div></section>
      </div>
      <aside class="lw-side"><div class="lw-side-head"><h2>Up next</h2>
        <label class="switch"><input type="checkbox" id="autoNext" ${auto ? 'checked' : ''}><span></span>Autoplay</label></div>
        <div class="upnext" id="upnext"><p class="muted">Loading…</p></div></aside></div>`;

    const video = $('#lwVideo');
    lw = { v, video, next: [], timer: null, saveTimer: null, lastSaved: -1 };
    const state = lw;
    AX.activate(video);
    video.muted = false;
    video.play().catch(() => { video.muted = true; video.play().catch(() => {}); });
    if (v.position > 5 && v.position < v.duration - 10) {
      const resume = () => { video.currentTime = v.position; toast(`Resuming from ${dur(v.position)}`); };
      if (video.readyState >= 1) resume(); else video.addEventListener('loadedmetadata', resume, { once: true });
    }

    // Save how far you got, so you can pick up where you left off.
    const save = (force) => {
      if (!AX.me || !video.duration) return;
      let pos = video.currentTime;
      if (pos > video.duration - 10) pos = 0; // finished
      if (!force && Math.abs(pos - state.lastSaved) < 4) return;
      state.lastSaved = pos;
      api(`/api/videos/${v.id}/progress`, { method: 'POST', body: { position: Math.round(pos * 10) / 10 } }).catch(() => {});
    };
    state.saveTimer = setInterval(() => { if (!video.paused) save(false); }, 10000);
    video.addEventListener('pause', () => save(true));
    const onHide = () => save(true);
    window.addEventListener('pagehide', onHide);
    AX.cleanups.push(() => { save(true); clearInterval(state.saveTimer); clearInterval(state.timer); window.removeEventListener('pagehide', onHide); if (lw === state) lw = null; });

    // Current chapter highlight.
    if (ch.length) {
      video.addEventListener('timeupdate', () => {
        let cur = 0;
        ch.forEach((c, i) => { if (video.currentTime >= c.t) cur = i; });
        $$('.chap').forEach((b) => b.classList.toggle('on', +b.dataset.ci === cur));
      });
    }

    $('#theaterBtn').onclick = () => { const on = !$('.lw').classList.contains('theater'); $('.lw').classList.toggle('theater', on); store.set('theater', on); };
    $('#autoNext').onchange = (e) => { store.set('autoplay', e.target.checked); if (!e.target.checked) cancelNext(); };
    $('#descMore').onclick = () => { const d = $('#lwDesc'); d.classList.toggle('open'); $('#descMore').textContent = d.classList.contains('open') ? 'Show less' : 'Show more'; };
    $('#lwDesc').hidden = false;

    AX.mountComments($('#watchList'), $('#watchForm'), v.id);

    try {
      const { videos: next } = await api(`/api/videos/${v.id}/next`);
      state.next = next;
      $('#upnext').innerHTML = next.length ? next.map((n) => { AX.videos.set(String(n.id), n); return `<a class="unx" href="#/v/${n.id}">
          <span class="unx-th">${n.poster ? `<img src="${esc(n.poster)}" alt="" loading="lazy">` : ''}<span class="tdur">${dur(n.duration)}</span></span>
          <span class="unx-tx"><b>${esc(n.title || 'Untitled video')}</b><small>${esc(n.author.display_name)}${check(n.author.verified)}</small><small>${views(n.views)} · ${ago(n.created_at)}</small></span></a>`; }).join('')
        : '<p class="muted">Nothing else to watch yet. Check out <a class="tag" href="#/shorts">Shorts</a>.</p>';
    } catch { $('#upnext').innerHTML = ''; }

    video.addEventListener('ended', () => {
      save(true);
      const n = state.next[0];
      if (!n || !$('#autoNext').checked) return;
      let left = 5;
      const ovl = $('#lwNextOvl');
      ovl.hidden = false;
      ovl.innerHTML = `<p class="muted">Up next in <b id="nxIn">${left}</b></p>${n.poster ? `<img src="${esc(n.poster)}" alt="">` : ''}<h3>${esc(n.title || 'Untitled video')}</h3><small>${esc(n.author.display_name)}</small>
        <div class="row-btns"><button class="btn ghost" id="nxCancel">Cancel</button><a class="btn grad" href="#/v/${n.id}">Play now</a></div>`;
      $('#nxCancel').onclick = cancelNext;
      state.timer = setInterval(() => {
        left -= 1;
        if ($('#nxIn')) $('#nxIn').textContent = left;
        if (left <= 0) { clearInterval(state.timer); location.hash = '#/v/' + n.id; }
      }, 1000);
    });
    function cancelNext() { clearInterval(state.timer); const o = $('#lwNextOvl'); if (o) o.hidden = true; }
  };

  document.addEventListener('click', (e) => {
    const s = e.target.closest('[data-seek]');
    if (s && lw) {
      e.preventDefault();
      lw.video.currentTime = +s.dataset.seek;
      lw.video.play().catch(() => {});
      $('.lw-player').scrollIntoView({ behavior: 'smooth', block: 'nearest' });
      return;
    }
    const rp = e.target.closest('.lw [data-act="repost"]');
    if (rp && lw) { AX.toggleRepost(lw.v); }
  });

  // Keyboard on the long-video page (returns true when handled).
  AX.lwKey = (e) => {
    if (!lw) return false;
    const v = lw.video;
    const k = e.key.length === 1 ? e.key.toLowerCase() : e.key;
    const seek = (d) => { v.currentTime = Math.max(0, Math.min(v.duration || 0, v.currentTime + d)); };
    if (k === ' ' || k === 'k') { e.preventDefault(); if (v.paused) v.play().catch(() => {}); else v.pause(); }
    else if (k === 'j') seek(-10);
    else if (k === 'l') seek(10);
    else if (k === 'ArrowLeft') { e.preventDefault(); seek(-5); }
    else if (k === 'ArrowRight') { e.preventDefault(); seek(5); }
    else if (k === 'm') v.muted = !v.muted;
    else if (k === 'f') (document.fullscreenElement ? document.exitFullscreen() : v.requestFullscreen()).catch(() => {});
    else if (k === 't') $('#theaterBtn').click();
    else if (k === 'n' && e.shiftKey && lw.next[0]) location.hash = '#/v/' + lw.next[0].id;
    else if (/^[0-9]$/.test(k) && v.duration) v.currentTime = (v.duration * +k) / 10;
    else return false;
    return true;
  };

  // ---------- History ----------
  AX.viewHistory = async (view) => {
    if (!AX.me) { view.innerHTML = emptyState(I.history, 'Keep track of what you watch', 'Sign in to see your watch history and pick up long videos where you left off.', '<button class="btn grad" data-auth="login">Sign in</button>'); return; }
    view.innerHTML = '<div class="page"><div class="empty"><p>Loading…</p></div></div>';
    const d = await api('/api/me/history');
    view.innerHTML = `<div class="page"><section class="hero slim"><div><p class="eyebrow">Library</p><h1>Watch history</h1>
        <p class="lead">${d.paused ? 'History is paused. New videos you watch aren\'t saved.' : 'Long videos remember where you stopped.'}</p></div>
        <div class="row-btns"><button class="btn ghost" id="hPause">${d.paused ? 'Turn history on' : 'Pause history'}</button><button class="btn danger" id="hClear" ${d.videos.length ? '' : 'disabled'}>Clear all</button></div></section>
      <div id="hList"></div></div>`;
    const long = d.videos.filter((v) => v.kind === 'video'), short = d.videos.filter((v) => v.kind !== 'video');
    $('#hList').innerHTML = d.videos.length
      ? (long.length ? `<h2>Videos</h2>${vgrid(long, { removable: true })}` : '') + (short.length ? `<h2>Shorts</h2><div class="grid">${shortTiles(short)}</div>` : '')
      : emptyState(I.history, 'Nothing here yet', d.paused ? 'Turn history back on to start saving what you watch.' : 'Videos you watch show up here.');
    paintW(view);
    $('#hPause').onclick = async () => { try { await api('/api/me/history/pause', { method: 'PUT', body: { paused: !d.paused } }); AX.route(); } catch (err) { fail(err); } };
    $('#hClear').onclick = async () => {
      if (!(await confirmBox({ title: 'Clear watch history?', text: 'Everything you\'ve watched is removed, including where you left off in long videos.', ok: 'Clear', danger: true }))) return;
      try { await api('/api/me/history', { method: 'DELETE' }); AX.route(); } catch (err) { fail(err); }
    };
  };
  document.addEventListener('click', async (e) => {
    const b = e.target.closest('[data-unhist]');
    if (!b) return;
    try { await api(`/api/me/history/${b.dataset.unhist}`, { method: 'DELETE' }); b.closest('.vcard').remove(); toast('Removed from history'); } catch (err) { fail(err); }
  });

  // ---------- Following ----------
  AX.viewFollowing = async (view, tab = 'videos') => {
    if (!AX.me) {
      view.innerHTML = emptyState(I.lock, 'See who you follow', 'Sign in and follow creators to see their latest videos, Shorts and posts here.', '<button class="btn grad" data-auth="login">Sign in</button>');
      return;
    }
    const tabs = [['videos', 'Videos'], ['shorts', 'Shorts'], ['posts', 'Posts']];
    view.innerHTML = `<div class="page"><div class="stories" id="stories"></div>
      <div class="tabs">${tabs.map(([k, n]) => `<a href="#/following${k === 'videos' ? '' : '/' + k}" class="${tab === k ? 'on' : ''}">${n}</a>`).join('')}</div>
      <div id="fbox"><p class="muted">Loading…</p></div><p class="center"><button class="btn ghost" id="fMore" hidden>Load more</button></p></div>`;
    AX.renderStories($('#stories'));
    const box = $('#fbox');
    const none = emptyState(I.film, 'Nothing here yet', 'People you follow haven\'t shared anything here yet. Find creators on Discover.', '<a class="btn grad" href="#/discover">Discover creators</a>');
    let cursor = 0;
    if (tab === 'posts') {
      const load = async () => {
        const d = await api('/api/feed/posts' + (cursor ? '?before=' + cursor : ''));
        if (!cursor) AX.renderPostList(box, d.posts, none);
        else { box.insertAdjacentHTML('beforeend', d.posts.map((p) => AX.postHtml(p)).join('')); AX.paintPosts(box); }
        cursor = d.next; $('#fMore').hidden = !d.next;
      };
      box.classList.add('plist');
      $('#fMore').onclick = () => load().catch(fail);
      await load();
      return;
    }
    const kind = tab === 'shorts' ? 'short' : 'video';
    const load = async () => {
      const d = await api(`/api/feed?mode=following&kind=${kind}&limit=24${cursor ? '&cursor=' + cursor : ''}`);
      const html = kind === 'video' ? d.videos.map((v) => AX.vcardHtml(v)).join('') : shortTiles(d.videos);
      if (!cursor) box.innerHTML = d.videos.length ? `<div class="${kind === 'video' ? 'vgrid' : 'grid'}" id="fgrid">${html}</div>` : none;
      else $('#fgrid').insertAdjacentHTML('beforeend', html);
      paintW(box);
      cursor = d.next; $('#fMore').hidden = !d.next;
    };
    $('#fMore').onclick = () => load().catch(fail);
    await load();
  };

  // ---------- Stories ----------
  let storyUsers = [];
  AX.renderStories = async (box) => {
    if (!box) return;
    if (!AX.me) { box.remove(); return; }
    let d;
    try { d = await api('/api/stories'); } catch { box.remove(); return; }
    storyUsers = d.users;
    const mine = d.users.find((u) => u.mine);
    box.innerHTML = `<button class="story add" id="addStory"><span class="ring ${mine ? 'seen' : 'none'}">${avatar(AX.me.display_name, '', AX.me.avatar)}<i>${I.plus}</i></span><small>Your story</small></button>
      ${d.users.filter((u) => !u.mine).map((u) => `<button class="story" data-story="${esc(u.username)}"><span class="ring ${u.unseen ? '' : 'seen'}">${avatar(u.display_name, '', u.avatar)}</span><small>${esc(u.display_name)}</small></button>`).join('')}
      <input type="file" id="storyFile" accept="image/jpeg,image/png,image/webp,video/*" hidden>`;
    $('#addStory').onclick = () => { if (mine) openStory(AX.me.username); else $('#storyFile').click(); };
    $('#storyFile').onchange = (e) => postStory(e.target.files[0], box);
  };

  async function postStory(f, box) {
    if (!f) return;
    const fd = new FormData();
    try {
      if (f.type.startsWith('image/')) fd.append('file', await AX.shrinkImage(f), 'story.jpg');
      else {
        if (f.size > 55 * 1048576) throw new Error('Story videos can be up to 50 MB and 60 seconds.');
        fd.append('file', f);
      }
      toast('Posting your story…');
      await api('/api/stories', { method: 'POST', form: fd });
      toast('Story posted. It disappears in 24 hours.');
      closeModal();
      AX.renderStories(box || $('#stories'));
    } catch (err) { fail(err); }
  }

  function openStory(username) {
    let ui = storyUsers.findIndex((u) => u.username === username);
    if (ui < 0) return;
    let ii = Math.max(0, storyUsers[ui].items.findIndex((x) => !x.seen && !storyUsers[ui].mine));
    let timer = null, start = 0, length = 5000, paused = false, elapsed = 0;
    openModal('<div class="story-view" id="sv"></div>', () => { cancelAnimationFrame(timer); AX.renderStories($('#stories')); }, true);
    $('#modalCard').classList.add('story-card');
    const show = () => {
      cancelAnimationFrame(timer);
      const u = storyUsers[ui], it = u.items[ii];
      $('#sv').innerHTML = `<div class="sv-bars">${u.items.map((_, i) => `<span><i class="${i < ii ? 'full' : ''}"></i></span>`).join('')}</div>
        <div class="sv-head"><a href="#/@${esc(u.username)}" data-close-modal>${avatar(u.display_name, 'sm', u.avatar)}<b>${esc(u.display_name)}${check(u.verified)}</b></a><small>${ago(it.created_at)}</small>
          <span class="grow"></span>${u.mine ? `<button class="icon-btn" id="svDel" aria-label="Delete story">${I.trash}</button>` : ''}<button class="icon-btn" data-close-modal aria-label="Close">×</button></div>
        <div class="sv-media">${it.media === 'video' ? `<video src="${esc(it.url)}" autoplay playsinline></video>` : `<img src="${esc(it.url)}" alt="">`}</div>
        <button class="sv-tap prev" aria-label="Previous"></button><button class="sv-tap next" aria-label="Next"></button>
        ${u.mine ? `<button class="sv-views" id="svViews">${I.eye} ${fmt(it.views || 0)} viewer${it.views === 1 ? '' : 's'}</button>` : ''}`;
      if (!u.mine && !it.seen) { it.seen = true; api(`/api/stories/${it.id}/view`, { method: 'POST' }).catch(() => {}); }
      if (u.items.every((x) => x.seen)) u.unseen = false;
      $('.sv-tap.prev').onclick = () => step(-1);
      $('.sv-tap.next').onclick = () => step(1);
      if ($('#svDel')) $('#svDel').onclick = async () => {
        if (!(await confirmBox({ title: 'Delete this story?', text: 'It\'s removed right away for everyone.', ok: 'Delete', danger: true }))) return;
        try { await api(`/api/stories/${it.id}`, { method: 'DELETE' }); toast('Story deleted'); } catch (err) { fail(err); }
        AX.renderStories($('#stories'));
      };
      if ($('#svViews')) $('#svViews').onclick = async () => {
        paused = true;
        const { viewers } = await api(`/api/stories/${it.id}/viewers`);
        $('#sv').insertAdjacentHTML('beforeend', `<div class="sv-viewers"><b>Viewers</b>${viewers.length ? viewers.map((x) => `<a class="person sm" href="#/@${esc(x.username)}" data-close-modal>${avatar(x.display_name, 'sm', x.avatar)}<span>${esc(x.display_name)}${check(x.verified)}<small>${ago(x.at)}</small></span></a>`).join('') : '<p class="muted">No one yet.</p>'}<button class="btn ghost small" id="svBack">Back</button></div>`);
        $('#svBack').onclick = () => { $('.sv-viewers').remove(); paused = false; start = performance.now() - elapsed; };
      };
      const vid = $('.sv-media video');
      length = 5000; elapsed = 0; start = performance.now();
      if (vid) vid.addEventListener('loadedmetadata', () => { length = Math.min(60, vid.duration || 5) * 1000; }, { once: true });
      const bar = $$('.sv-bars i')[ii];
      const frame = (t) => {
        if (!$('#sv')) return;
        if (paused) { timer = requestAnimationFrame(frame); return; }
        elapsed = vid ? vid.currentTime * 1000 : t - start;
        bar.style.width = Math.min(100, (elapsed / length) * 100) + '%';
        if (elapsed >= length || (vid && vid.ended)) { step(1); return; }
        timer = requestAnimationFrame(frame);
      };
      timer = requestAnimationFrame(frame);
    };
    const step = (d) => {
      const u = storyUsers[ui];
      ii += d;
      if (ii >= u.items.length) { ui += 1; ii = 0; }
      if (ii < 0) { ui -= 1; ii = ui >= 0 ? storyUsers[ui].items.length - 1 : 0; }
      if (ui < 0) { ui = 0; ii = 0; }
      if (ui >= storyUsers.length) { closeModal(); return; }
      show();
    };
    show();
    if (storyUsers[ui].mine) $('#sv').insertAdjacentHTML('beforeend', '<label class="btn small grad sv-add">+ Add to story<input type="file" accept="image/jpeg,image/png,image/webp,video/*" hidden></label>');
    const add = $('.sv-add input');
    if (add) add.onchange = (e) => postStory(e.target.files[0]);
  }
  document.addEventListener('click', (e) => { const s = e.target.closest('[data-story]'); if (s) openStory(s.dataset.story); });
  document.addEventListener('keydown', (e) => {
    if (!$('#sv')) return;
    if (e.key === 'ArrowRight') $('.sv-tap.next').click();
    if (e.key === 'ArrowLeft') $('.sv-tap.prev').click();
  });

  // ---------- keyboard shortcuts help ----------
  AX.showShortcuts = () => {
    const row = (keys, what) => `<tr><td>${keys.map((k) => `<kbd>${esc(k)}</kbd>`).join(' ')}</td><td>${esc(what)}</td></tr>`;
    openModal(`<h2>${I.keyboard} Keyboard shortcuts</h2>
      <div class="kbd-cols"><div><h3>Long videos</h3><table class="kbd">
        ${row(['Space', 'K'], 'Play or pause')}${row(['J'], 'Back 10 seconds')}${row(['L'], 'Forward 10 seconds')}
        ${row(['←', '→'], 'Back or forward 5 seconds')}${row(['0–9'], 'Jump to 0%–90%')}${row(['M'], 'Mute')}${row(['F'], 'Full screen')}
        ${row(['T'], 'Theater mode')}${row(['Shift', 'N'], 'Next video')}</table></div>
      <div><h3>Shorts</h3><table class="kbd">
        ${row(['↓', 'J'], 'Next Short')}${row(['↑', 'K'], 'Previous Short')}${row(['Space'], 'Play or pause')}${row(['M'], 'Mute')}${row(['F'], 'Full screen')}</table>
        <h3>Anywhere</h3><table class="kbd">${row(['/'], 'Search')}${row(['?'], 'Show this help')}${row(['Esc'], 'Close a window')}</table></div></div>`, null, true);
  };
}

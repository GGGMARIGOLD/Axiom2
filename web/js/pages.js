// Pages: Discover, channels, playlists, sounds, inbox, messages, settings, email links.
'use strict';
{
  const AX = window.AX;
  const { $, $$, esc, fmt, ago, date, avatar, check, richText, I, api, fail, toast, openModal, closeModal, confirmBox, inputBox, pwField, emptyState, openCropper, describeUA, store } = AX;
  const grid = (list, opts) => `<div class="grid">${list.map((v) => { AX.videos.set(String(v.id), v); return AX.tileHtml(v, opts); }).join('')}</div>`;

  // ---------- Discover ----------
  AX.viewDiscover = async (view, params) => {
    const q = params.get('q') || '', tag = params.get('tag') || '';
    const term = tag ? '#' + tag : q;
    $('#searchInput').value = term;
    view.innerHTML = `<div class="page">
      <section class="hero"><div><p class="eyebrow">Discover</p><h1>${term ? `Results for “${esc(term)}”` : 'Find your next favourite creator'}</h1>
        <p class="lead">${term ? 'Creators, videos and sounds that match.' : 'Trending tags, rising creators and the newest videos on Axiom.'}</p></div>
        <img class="hero-logo" src="/logo.png" alt=""></section>
      <div class="chips trend" id="trend"></div>
      <div id="res"><p class="muted">Loading…</p></div></div>`;
    api('/api/trending').then(({ tags }) => {
      $('#trend').innerHTML = tags.map((t) => `<a class="chip ${t.tag === tag.toLowerCase() ? 'on' : ''}" href="#/discover?tag=${encodeURIComponent(t.tag)}">#${esc(t.tag)}<small>${t.count}</small></a>`).join('');
    }).catch(() => {});
    try {
      if (term) {
        const d = await api('/api/search?q=' + encodeURIComponent(term));
        $('#res').innerHTML = (d.users.length ? `<h2>Creators</h2><div class="people">${d.users.map((u) => `<a class="person" href="#/@${esc(u.username)}">${avatar(u.display_name, '', u.avatar)}<span><b>${esc(u.display_name)}${check(u.verified)}</b><small>@${esc(u.username)}${u.private ? ' · private' : ''}</small></span></a>`).join('')}</div>` : '')
          + '<h2>Videos</h2>' + (d.videos.length ? grid(d.videos) : '<p class="muted">No videos match. Try a different word or tag.</p>');
      } else {
        let next = 0;
        $('#res').innerHTML = '<h2>Popular right now</h2><div class="grid" id="latest"></div><p class="center"><button class="btn ghost" id="moreBtn" hidden>Load more</button></p>';
        const load = async () => {
          const d = await api('/api/feed?mode=foryou' + (next ? '&cursor=' + next : ''));
          d.videos.forEach((v) => AX.videos.set(String(v.id), v));
          $('#latest').insertAdjacentHTML('beforeend', d.videos.map((v) => AX.tileHtml(v)).join(''));
          if (!$('#latest').children.length) $('#latest').outerHTML = '<p class="muted">No videos yet.</p>';
          next = d.next;
          if ($('#moreBtn')) $('#moreBtn').hidden = !next;
        };
        $('#moreBtn').onclick = () => load().catch(fail);
        await load();
      }
    } catch (err) { $('#res').innerHTML = `<p class="err">${esc(err.message)}</p>`; }
  };

  // ---------- Channel ----------
  // Discord-style status dot on the channel photo. On your own channel it's a button to change it.
  function presenceDot(u) {
    if (!u.presence) return '';
    const mode = u.is_me ? (AX.me && AX.me.presence_mode) || u.presence_mode : '';
    const p = u.is_me ? (mode === 'invisible' ? 'offline' : mode === 'idle' ? 'idle' : 'online') : u.presence;
    const label = mode === 'invisible' ? 'Appearing offline' : AX.presenceLabel[p];
    return u.is_me
      ? `<button class="pdot ${p}" id="statusBtn" title="${label}. Click to change." aria-label="Your status: ${label}. Change status"></button>`
      : `<span class="pdot ${p}" title="${label}" role="img" aria-label="${label}"></span>`;
  }
  function statusMenu(u) {
    const cur = AX.me.presence_mode || 'auto';
    const opt = (mode, cls, name, sub) => `<button class="status-opt ${cur === mode ? 'on' : ''}" data-mode="${mode}"><span class="pdot ${cls}"></span><span><b>${name}</b><small>${sub}</small></span></button>`;
    openModal(`<h2>Set your status</h2><p class="sub">Shown as a dot on your channel photo to anyone who can see your channel.</p>
      <div class="status-list">
        ${opt('auto', 'online', 'Online', 'Goes to Idle by itself after 5 minutes away')}
        ${opt('idle', 'idle', 'Idle', 'Show as away even while you\'re here')}
        ${opt('invisible', 'offline', 'Appear offline', 'Use Axiom as normal, but everyone sees you as offline')}</div>`);
    $$('[data-mode]').forEach((b) => {
      b.onclick = async () => {
        try { await AX.setPresence(b.dataset.mode); closeModal(); toast(`Status: ${b.querySelector('b').textContent}`); AX.route(); } catch (err) { fail(err); }
      };
    });
    void u;
  }
  AX.viewProfile = async (view, username, tab = 'videos') => {
    view.innerHTML = '<div class="empty"><p>Loading…</p></div>';
    let u;
    try { u = await api('/api/users/' + encodeURIComponent(username)); } catch {
      view.innerHTML = emptyState(I.lock, 'This account isn\'t available', 'It doesn\'t exist, has been suspended, or you can\'t view it.', '<a class="btn grad" href="#/">Back to Home</a>');
      return;
    }
    if (u.blocked) {
      view.innerHTML = `<div class="page center">${avatar(u.display_name, 'lg', u.avatar)}<h1>@${esc(u.username)}</h1><p class="muted">You blocked this account.</p><button class="btn ghost" id="unblock">Unblock</button></div>`;
      $('#unblock').onclick = async () => { try { await api(`/api/users/${u.username}/block`, { method: 'POST' }); toast('Unblocked'); AX.route(); } catch (err) { fail(err); } };
      return;
    }
    const badge = u.owner ? '<span class="badge">Owner</span>' : u.admin ? '<span class="badge">Admin</span>' : '';
    const site = u.website ? (() => { try { return new URL(u.website); } catch { return null; } })() : null;
    const meta = [
      u.location ? `<span><svg viewBox="0 0 24 24"><path d="M12 2a7 7 0 0 1 7 7c0 5-7 13-7 13S5 14 5 9a7 7 0 0 1 7-7zm0 4.5a2.5 2.5 0 1 0 0 5 2.5 2.5 0 0 0 0-5z"/></svg>${esc(u.location)}</span>` : '',
      site && /^https?:$/.test(site.protocol) ? `<a class="tag" href="${esc(site.href)}" target="_blank" rel="nofollow noopener noreferrer ugc">${I.link}${esc(site.host + (site.pathname === '/' ? '' : site.pathname))}</a>` : '',
      `<span>Joined ${date(u.joined)}</span>`, u.follows_you ? '<span class="pill adm">Follows you</span>' : '',
    ].filter(Boolean).join('');
    const followBtn = u.following ? '<button class="btn ghost" data-follow="' + esc(u.username) + '">Following</button>'
      : u.requested ? '<button class="btn ghost" data-follow="' + esc(u.username) + '">Requested</button>'
        : '<button class="btn grad" data-follow="' + esc(u.username) + '">Follow</button>';
    const tabs = [['videos', 'Videos'], ['shorts', 'Shorts'], ['posts', 'Posts'], ['playlists', 'Playlists'], ['reposts', 'Reposts']].concat(u.is_me ? [['liked', 'Liked'], ['saved', 'Saved']] : []);
    view.innerHTML = `<div class="page">
      <div class="prof-banner acc-${esc(u.accent || 'blue')}" aria-hidden="true">${u.banner ? `<img src="${esc(u.banner)}" alt="">` : ''}</div>
      <div class="prof-head with-banner"><span class="av-wrap">${avatar(u.display_name, 'lg', u.avatar)}${presenceDot(u)}</span>
        <div>${u.is_me ? '<p class="eyebrow">Your Channel</p>' : ''}<h1>${esc(u.display_name)}${check(u.verified)}${badge}</h1>
          <div class="handle">@${esc(u.username)}${u.private ? ` <span class="pill">${I.lock} Private</span>` : ''}</div>
          <div class="stats"><span><b>${fmt(u.following_count)}</b> Following</span><span><b>${fmt(u.followers)}</b> Followers</span><span><b>${fmt(u.likes)}</b> Likes</span></div>
          ${u.bio ? `<p class="bio">${richText(u.bio)}</p>` : ''}<div class="prof-meta">${meta}</div>
          <div class="prof-btns">${u.is_me ? '<a class="btn ghost" href="#/settings">Customize channel</a><a class="btn ghost" href="#/studio">Studio</a><a class="btn grad" href="#/upload">Upload</a>'
            : `${followBtn}<a class="btn ghost" href="#/messages/${esc(u.username)}">Message</a><button class="icon-btn" id="profMore" aria-label="More">${I.more}</button>`}</div></div></div>
      ${u.locked ? `<div class="locked">${I.lock}<h2>This account is private</h2><p class="muted">Follow @${esc(u.username)} to see their videos. They'll need to accept your request.</p></div>` : `
      <div class="tabs">${tabs.map(([k, n]) => `<a href="#/@${esc(u.username)}${k === 'videos' ? '' : '/' + k}" class="${tab === k ? 'on' : ''}">${n}</a>`).join('')}</div>
      <div id="pgrid"></div>`}</div>`;
    if ($('#statusBtn')) $('#statusBtn').onclick = () => statusMenu(u);
    if ($('#profMore')) $('#profMore').onclick = () => {
      openModal(`<h2>@${esc(u.username)}</h2><div class="menu">
        <button data-m="mute">${I.mute} ${u.muted ? 'Unmute' : 'Mute'}</button>
        <button data-m="block" class="danger-txt">${I.block} Block</button>
        <button data-m="copy">${I.share} Copy channel link</button></div>`);
      $('[data-m="mute"]').onclick = async () => { closeModal(); try { const r = await api(`/api/users/${u.username}/mute`, { method: 'POST' }); toast(r.muted ? 'Muted. Their videos won\'t appear in your feed.' : 'Unmuted'); } catch (err) { fail(err); } };
      $('[data-m="block"]').onclick = async () => {
        closeModal();
        if (!(await confirmBox({ title: `Block @${u.username}?`, text: 'You won\'t see each other\'s videos, comments or messages, and follows between you are removed. They aren\'t told.', ok: 'Block', danger: true }))) return;
        try { await api(`/api/users/${u.username}/block`, { method: 'POST' }); toast('Blocked'); AX.route(); } catch (err) { fail(err); }
      };
      $('[data-m="copy"]').onclick = async () => { closeModal(); try { await navigator.clipboard.writeText(`${location.origin}/@${u.username}`); toast('Link copied'); } catch { toast(`${location.origin}/@${u.username}`); } };
    };
    if (u.locked) return;
    const box = $('#pgrid');
    if (tab === 'posts') { await AX.renderPosts(box, u); return; }
    if (tab === 'playlists') {
      const { playlists } = await api(`/api/users/${u.username}/playlists`);
      box.innerHTML = (u.is_me ? '<p><button class="btn ghost" id="newPl">+ New playlist</button></p>' : '')
        + (playlists.length ? `<div class="pl-grid">${playlists.map((p) => `<a class="pl-card" href="#/playlist/${p.id}"><span class="pl-cover">${p.cover ? `<img src="${esc(p.cover)}" alt="">` : I.list}<span class="pl-count">${I.list} ${p.count}</span></span><b>${esc(p.title)}</b></a>`).join('')}</div>` : `<p class="muted">${u.is_me ? 'Group your videos, or anyone\'s, into playlists. Use “Save to playlist” from a video\'s ⋯ menu.' : 'No playlists yet.'}</p>`);
      if ($('#newPl')) $('#newPl').onclick = async () => { const t = await inputBox({ title: 'New playlist', label: 'Name', ok: 'Create' }); if (!t) return; try { await api('/api/playlists', { method: 'POST', body: { title: t } }); AX.route(); } catch (err) { fail(err); } };
      return;
    }
    if (tab === 'reposts') {
      const { items } = await api(`/api/users/${u.username}/reposts`);
      const label = `<p class="rp-label">${I.repost} ${u.is_me ? 'You' : esc(u.display_name)} reposted</p>`;
      box.innerHTML = items.length ? `<div class="rp-list">${items.map((it) => (it.type === 'post' ? AX.postHtml(it.post, label)
        : `<div class="rp-vid">${label}${it.video.kind === 'video' ? AX.vcardHtml(it.video) : `<div class="grid one">${AX.tileHtml(it.video)}</div>`}</div>`)).join('')}</div>`
        : `<p class="muted">${u.is_me ? 'Repost videos and posts you love to share them with your followers. They show up here.' : 'No reposts yet.'}</p>`;
      items.forEach((it) => { if (it.video) AX.videos.set(String(it.video.id), it.video); });
      AX.paintPosts(box);
      return;
    }
    if (tab === 'videos') {
      const long = u.videos.filter((v) => v.kind === 'video');
      if (long.length) { AX.vgrid(box, long, { showStatus: u.is_me }); return; }
      if (!u.videos.length || !u.is_me) {
        box.innerHTML = u.videos.length ? `<p class="muted">No long videos yet. See their <a class="tag" href="#/@${esc(u.username)}/shorts">Shorts</a>.</p>`
          : `<p class="muted">${u.is_me ? 'You haven\'t posted yet. <a class="tag" href="#/upload">Upload your first video</a>.' : 'No videos yet.'}</p>`;
        return;
      }
      box.innerHTML = '<p class="muted">Videos 3 minutes or longer show up here. Your shorter clips are under <a class="tag" href="#/@' + esc(u.username) + '/shorts">Shorts</a>.</p>';
      return;
    }
    let list = tab === 'shorts' ? u.videos.filter((v) => v.kind !== 'video') : u.videos;
    try {
      if (tab === 'liked' && u.is_me) list = (await api('/api/me/liked')).videos;
      if (tab === 'saved' && u.is_me) list = (await api('/api/me/saved')).videos;
    } catch (err) { fail(err); list = []; }
    box.innerHTML = list.length ? grid(list, { showStatus: u.is_me, channel: tab === 'shorts' })
      : `<p class="muted">${tab === 'liked' ? 'Videos you like show up here.' : tab === 'saved' ? 'Tap Save on any video to keep it here. Only you can see this.' : u.is_me ? 'Videos under 3 minutes become Shorts. <a class="tag" href="#/upload">Upload one</a>.' : 'No Shorts yet.'}</p>`;
  };

  // ---------- Playlist & sound ----------
  AX.viewPlaylist = async (view, id) => {
    let p;
    try { p = await api('/api/playlists/' + id); } catch { view.innerHTML = emptyState(I.list, 'Playlist not found', 'It may have been deleted or be private.'); return; }
    view.innerHTML = `<div class="page"><section class="hero slim"><div><p class="eyebrow">Playlist</p><h1>${esc(p.title)}</h1>
      <p class="lead">by <a class="tag" href="#/@${esc(p.owner.username)}">${esc(p.owner.display_name)}</a>${check(p.owner.verified)} · ${p.videos.length} videos</p>
      ${p.mine ? '<div class="prof-btns"><button class="btn ghost" id="plRename">Rename</button><button class="btn danger" id="plDelete">Delete playlist</button></div>' : ''}</div></section>
      ${p.videos.length ? grid(p.videos) : '<p class="muted">This playlist is empty.</p>'}</div>`;
    if (!p.mine) return;
    $('#plRename').onclick = async () => { const t = await inputBox({ title: 'Rename playlist', label: 'Name', value: p.title }); if (!t) return; try { await api('/api/playlists/' + id, { method: 'PUT', body: { title: t } }); AX.route(); } catch (err) { fail(err); } };
    $('#plDelete').onclick = async () => {
      if (!(await confirmBox({ title: 'Delete this playlist?', text: 'The videos stay; only the playlist is removed.', ok: 'Delete', danger: true }))) return;
      try { await api('/api/playlists/' + id, { method: 'DELETE' }); location.hash = '#/@' + AX.me.username + '/playlists'; } catch (err) { fail(err); }
    };
  };

  AX.viewSound = async (view, id) => {
    let s;
    try { s = await api('/api/sounds/' + id); } catch { view.innerHTML = emptyState(I.note, 'Sound not available', 'The original video may have been removed.'); return; }
    view.innerHTML = `<div class="page"><section class="hero slim sound-hero"><span class="disc">${I.note}</span><div><p class="eyebrow">Sound</p><h1>${esc(s.name)}</h1>
      <p class="lead">${s.uses} video${s.uses === 1 ? '' : 's'} use this sound</p>
      <a class="btn grad" href="#/upload?sound=${s.id}">${I.note} Use this sound</a></div></section>${grid(s.videos)}</div>`;
  };

  // ---------- Inbox (activity + follow requests) ----------
  const NOTE = {
    like: [I.heart, 'liked your video'], comment: [I.chat, 'commented:'], reply: [I.chat, 'replied to your comment:'],
    mention: ['@', 'mentioned you:'], comment_like: [I.heart, 'liked your comment:'], follow: [I.check, 'started following you'],
    follow_request: [I.lock, 'asked to follow you'], post_like: [I.heart, 'liked your post:'], follow_accept: [I.check, 'accepted your follow request'],
    post_comment: [I.chat, 'commented on your post:'],
  };
  AX.viewInbox = async (view) => {
    if (!AX.me) { view.innerHTML = emptyState(I.bell, 'Sign in to see your inbox', 'Likes, comments, mentions and new followers show up here.', '<button class="btn grad" data-auth="login">Sign in</button>'); return; }
    view.innerHTML = '<div class="page"><h1>Inbox</h1><div id="reqs"></div><div id="notes" class="notes"><p class="muted">Loading…</p></div></div>';
    const [{ notifications: list }, { requests }] = await Promise.all([api('/api/notifications'), api('/api/me/requests')]).catch((e) => { fail(e); return [{ notifications: [] }, { requests: [] }]; });
    if (requests.length) {
      $('#reqs').innerHTML = `<div class="card req-card"><h2>Follow requests <span class="badge-n">${requests.length}</span></h2>${requests.map((r) => `
        <div class="note"><a href="#/@${esc(r.username)}">${avatar(r.display_name, '', r.avatar)}</a><div class="txt"><p><b>${esc(r.display_name)}${check(r.verified)}</b> <span class="muted">@${esc(r.username)}</span></p><small>${ago(r.requested_at)}</small></div>
        <button class="btn small grad" data-req="${esc(r.username)}" data-acc="1">Accept</button><button class="btn small ghost" data-req="${esc(r.username)}" data-acc="0">Decline</button></div>`).join('')}</div>`;
      $$('[data-req]').forEach((b) => {
        b.onclick = async () => {
          try { await api(`/api/me/requests/${b.dataset.req}`, { method: 'POST', body: { accept: b.dataset.acc === '1' } }); toast(b.dataset.acc === '1' ? 'Accepted' : 'Declined'); AX.route(); } catch (err) { fail(err); }
        };
      });
    }
    const shown = list.filter((n) => n.type !== 'follow_request');
    $('#notes').innerHTML = shown.length ? shown.map((n) => {
      const [ico, what] = n.type === 'repost' ? [I.repost, n.video ? 'reposted your video' : 'reposted your post'] : NOTE[n.type] || ['', n.type];
      const who = `<a href="#/@${esc(n.actor.username)}"><b>${esc(n.actor.display_name)}${check(n.actor.verified)}</b></a>`;
      const side = n.video ? `<a class="thumb" href="#/v/${n.video.id}">${n.video.poster ? `<img src="${esc(n.video.poster)}" alt="">` : `<video src="${esc(n.video.url)}#t=0.1" muted preload="metadata"></video>`}</a>`
        : n.type === 'follow' ? `<button class="btn small ${n.following ? 'ghost' : 'grad'}" data-follow="${esc(n.actor.username)}">${n.following ? 'Following' : 'Follow back'}</button>` : '';
      return `<div class="note ${n.seen ? '' : 'new'}"><span class="nico">${ico}</span><a href="#/@${esc(n.actor.username)}">${avatar(n.actor.display_name, '', n.actor.avatar)}</a>
        <div class="txt"><p>${who} ${what} ${n.text ? `<span class="quote">${esc(n.text)}</span>` : ''}</p><small>${ago(n.created_at)}</small></div>${side}</div>`;
    }).join('') : emptyState(I.bell, 'No activity yet', 'When people like, comment, mention or follow you, it shows up here.', '<a class="btn grad" href="#/upload">Upload a video</a>');
    if (list.some((n) => !n.seen)) api('/api/notifications/seen', { method: 'POST' }).then(() => { AX.unread = 0; AX.paintBadges(); }).catch(() => {});
  };

  // ---------- Messages ----------
  let msgPoll = null;
  AX.stopMessages = () => { clearInterval(msgPoll); msgPoll = null; };
  AX.viewMessages = async (view, other) => {
    if (!AX.me) { view.innerHTML = emptyState(I.send, 'Sign in to message', 'Chat privately with creators and friends.', '<button class="btn grad" data-auth="login">Sign in</button>'); return; }
    view.innerHTML = `<div class="dm"><aside class="dm-list"><div class="dm-head"><h2>Messages</h2></div><div id="dmChats"></div></aside>
      <section class="dm-thread" id="dmThread">${other ? '' : emptyState(I.send, 'Your messages', 'Pick a conversation, or open someone\'s channel and tap Message.')}</section></div>`;
    const loadList = async () => {
      const { chats, requests } = await api('/api/messages');
      const row = (c, req) => `<a class="dm-row ${c.user.username === other ? 'on' : ''}" href="#/messages/${esc(c.user.username)}">${avatar(c.user.display_name, '', c.user.avatar)}
        <span class="dm-txt"><b>${esc(c.user.display_name)}${check(c.user.verified)}</b><small>${c.from_me ? 'You: ' : ''}${esc(c.last)}</small></span>
        <span class="dm-side"><small>${ago(c.at)}</small>${c.unread && !req ? `<span class="badge-n">${c.unread}</span>` : ''}</span></a>`;
      $('#dmChats').innerHTML = (requests.length ? `<p class="dm-sec">Message requests · ${requests.length}</p>${requests.map((c) => row(c, true)).join('')}<p class="dm-sec">Chats</p>` : '')
        + (chats.map((c) => row(c, false)).join('') || '<p class="muted pad">No conversations yet.</p>');
    };
    await loadList().catch(fail);
    if (!other) return;
    const th = $('#dmThread');
    let lastCount = -1;
    const loadThread = async (scroll) => {
      let d;
      try { d = await api('/api/messages/' + encodeURIComponent(other)); } catch (err) { th.innerHTML = `<p class="err pad">${esc(err.message)}</p>`; AX.stopMessages(); return; }
      if (!$('#dmMsgs')) {
        th.innerHTML = `<div class="dm-top"><a href="#/@${esc(d.user.username)}">${avatar(d.user.display_name, 'sm', d.user.avatar)}<b>${esc(d.user.display_name)}${check(d.user.verified)}</b></a><small class="muted">@${esc(d.user.username)}</small></div>
          <div class="dm-req" id="dmReq" hidden></div><div class="dm-msgs" id="dmMsgs"></div>
          <form class="dm-form" id="dmForm"><input maxlength="1000" placeholder="Message…" aria-label="Message" autocomplete="off"><button class="btn grad" aria-label="Send">${I.send}</button></form>`;
        $('#dmForm').onsubmit = async (e) => {
          e.preventDefault();
          const input = $('input', e.target), body = input.value.trim();
          if (!body) return;
          try { await api('/api/messages/' + encodeURIComponent(other), { method: 'POST', body: { body } }); input.value = ''; await loadThread(true); loadList(); } catch (err) { fail(err); }
        };
      }
      const req = $('#dmReq');
      req.hidden = !d.is_request;
      if (d.is_request) {
        req.innerHTML = `<p><b>${esc(d.user.display_name)}</b> wants to message you. They can't see whether you've read this until you accept.</p>
          <div class="chips"><button class="btn small grad" id="dmAccept">Accept</button><button class="btn small ghost" id="dmDelete">Delete</button><button class="btn small danger" id="dmBlock">Block</button></div>`;
        $('#dmAccept').onclick = async () => { await api(`/api/messages/${other}/accept`, { method: 'POST' }).catch(fail); loadThread(); loadList(); };
        $('#dmDelete').onclick = async () => { await api(`/api/messages/${other}`, { method: 'DELETE' }).catch(fail); location.hash = '#/messages'; };
        $('#dmBlock').onclick = async () => { await api(`/api/users/${other}/block`, { method: 'POST' }).catch(fail); toast('Blocked'); location.hash = '#/messages'; };
      }
      if (d.messages.length === lastCount && !scroll) return;
      lastCount = d.messages.length;
      const box = $('#dmMsgs');
      box.innerHTML = d.messages.length ? d.messages.map((m) => `<div class="bubble ${m.mine ? 'mine' : ''}">
          ${m.video ? `<a class="dm-video" href="#/v/${m.video.id}">${m.video.poster ? `<img src="${esc(m.video.poster)}" alt="">` : I.film}<span>Shared a video</span></a>` : ''}
          ${m.body ? `<p>${richText(m.body)}</p>` : ''}<small>${ago(m.at)}${m.mine && m.seen ? ' · Seen' : ''}</small></div>`).join('')
        : `<p class="muted center pad">Say hi to ${esc(d.user.display_name)} 👋</p>`;
      box.scrollTop = box.scrollHeight;
    };
    await loadThread(true);
    loadList().catch(() => {});
    AX.refreshCounts();
    AX.stopMessages();
    msgPoll = setInterval(() => { if (!document.hidden) loadThread(false); }, 5000);
  };

  // ---------- Settings ----------
  const ACCENTS = [['blue', 'Axiom blue'], ['sky', 'Sky'], ['indigo', 'Indigo'], ['teal', 'Teal'], ['silver', 'Silver'], ['midnight', 'Midnight']];
  AX.viewSettings = async (view, section = 'channel') => {
    if (!AX.me) { view.innerHTML = emptyState(I.lock, 'Sign in to change settings', '', '<button class="btn grad" data-auth="login">Sign in</button>'); return; }
    let p;
    try { p = await api('/api/me/profile'); } catch (err) { fail(err); return; }
    const secs = [['channel', 'Channel'], ['privacy', 'Privacy & safety'], ['security', 'Sign-in & security'], ['verification', 'Verification'], ['account', 'Account']];
    view.innerHTML = `<div class="page settings"><h1>Settings</h1><div class="set-layout">
      <nav class="set-nav">${secs.map(([k, n]) => `<a href="#/settings/${k}" class="${k === section ? 'on' : ''}">${n}</a>`).join('')}</nav>
      <div class="set-body" id="setBody"></div></div></div>`;
    const body = $('#setBody');
    ({ channel: setChannel, privacy: setPrivacy, security: setSecurity, verification: setVerification, account: setAccount }[section] || setChannel)(body, p);
  };

  function setChannel(body, p) {
    body.innerHTML = `<div class="card"><h2>Customize your channel</h2>
      <div class="cust-banner acc-${esc(p.accent)}" id="custBanner">${p.banner ? `<img src="${esc(p.banner)}" alt="">` : ''}
        <div class="cust-banner-btns"><button type="button" class="btn small ghost" data-pick="banner">${p.banner ? 'Change banner' : 'Add banner'}</button>${p.banner ? '<button type="button" class="btn small ghost" data-remove="banner">Remove</button>' : ''}</div></div>
      <div class="cust-avatar">${avatar(p.display_name, 'xl', p.avatar)}
        <div><button type="button" class="btn small ghost" data-pick="avatar">${p.avatar ? 'Change photo' : 'Add photo'}</button>${p.avatar ? ' <button type="button" class="btn small ghost" data-remove="avatar">Remove</button>' : ''}
        <p class="muted small">JPEG or PNG. Crop it before saving. Location and camera details are removed.</p></div></div>
      <input type="file" id="imgPick" accept="image/jpeg,image/png,image/webp" hidden>
      <form id="profForm">
        <label class="field"><span>Display name</span><input name="display_name" maxlength="40" required value="${esc(p.display_name)}"></label>
        <label class="field"><span>Bio</span><textarea name="bio" rows="3" maxlength="160" data-count="bioCount">${esc(p.bio)}</textarea><small id="bioCount">${p.bio.length} / 160</small></label>
        <div class="two"><label class="field"><span>Website</span><input name="website" maxlength="120" placeholder="yoursite.com" value="${esc(p.website)}"></label>
        <label class="field"><span>Location</span><input name="location" maxlength="40" placeholder="City, Country" value="${esc(p.location)}"></label></div>
        <fieldset class="field swatches"><span>Channel colour</span><div>${ACCENTS.map(([k, n]) => `<label class="sw acc-${k}" title="${n}"><input type="radio" name="accent" value="${k}" ${p.accent === k ? 'checked' : ''}><span class="sr">${n}</span></label>`).join('')}</div>
          <small>Used for your banner when you don't upload one.</small></fieldset>
        <p class="err" id="profErr"></p><div class="chips"><button class="btn grad">Save changes</button><a class="btn ghost" href="#/@${esc(AX.me.username)}">View channel</a></div></form></div>`;
    $('#profForm').onsubmit = async (e) => {
      e.preventDefault();
      $('#profErr').textContent = '';
      try { const r = await api('/api/me', { method: 'PUT', body: Object.fromEntries(new FormData(e.target)) }); e.target.website.value = r.website; await AX.loadMe(); toast('Channel saved'); } catch (err) { $('#profErr').textContent = err.message; }
    };
    $$('.swatches input').forEach((r) => { r.onchange = () => { $('#custBanner').className = 'cust-banner acc-' + r.value; }; });
    $('[data-count]').oninput = (e) => { $('#' + e.target.dataset.count).textContent = `${e.target.value.length} / 160`; };
    let picking = 'avatar';
    $$('[data-pick]').forEach((b) => { b.onclick = () => { picking = b.dataset.pick; $('#imgPick').value = ''; $('#imgPick').click(); }; });
    $('#imgPick').onchange = async (e) => {
      const f = e.target.files[0];
      if (!f) return;
      const blob = await openCropper(f, picking === 'avatar' ? { aspect: 1, outW: 512, outH: 512, round: true, title: 'Crop your photo' } : { aspect: 3, outW: 1800, outH: 600, round: false, title: 'Crop your banner' });
      if (!blob) return;
      const fd = new FormData();
      fd.append('file', blob, picking + '.jpg');
      try { await api('/api/me/' + picking, { method: 'POST', form: fd }); toast(picking === 'avatar' ? 'Photo updated' : 'Banner updated'); await AX.loadMe(); AX.route(); } catch (err) { fail(err); }
    };
    $$('[data-remove]').forEach((b) => { b.onclick = async () => { try { await api('/api/me/' + b.dataset.remove, { method: 'DELETE' }); await AX.loadMe(); toast('Removed'); AX.route(); } catch (err) { fail(err); } }; });
  }

  async function setPrivacy(body, p) {
    body.innerHTML = `<div class="card"><h2>Privacy</h2><form id="privForm">
        <label class="toggle"><input type="checkbox" name="private" ${p.private ? 'checked' : ''}><span class="tg"></span><span><b>Private account</b><small>Only followers you approve can see your videos, playlists and likes. Going public again lets everyone who asked in.</small></span></label>
        <label class="field"><span>Hidden words</span><textarea name="filter_words" rows="4" maxlength="2000" placeholder="One word or phrase per line">${esc(p.filter_words)}</textarea>
          <small>Comments on your videos containing these are hidden from everyone except the person who wrote them. Up to 50.</small></label>
        <p class="err" id="privErr"></p><button class="btn grad">Save</button></form></div>
      <h2>Blocked accounts</h2><div class="card" id="blockedBox"><p class="muted">Loading…</p></div>
      <h2>Muted accounts</h2><div class="card" id="mutedBox"><p class="muted">Loading…</p></div>`;
    $('#privForm').onsubmit = async (e) => {
      e.preventDefault();
      try {
        const r = await api('/api/me/privacy', { method: 'PUT', body: { private: e.target.private.checked, filter_words: e.target.filter_words.value } });
        e.target.filter_words.value = r.filter_words;
        await AX.loadMe();
        toast(r.accepted_requests ? `Saved. ${r.accepted_requests} pending follow request${r.accepted_requests === 1 ? ' was' : 's were'} accepted.` : 'Saved');
      } catch (err) { $('#privErr').textContent = err.message; }
    };
    const { blocked, muted } = await api('/api/me/blocked').catch(() => ({ blocked: [], muted: [] }));
    const rows = (list, act, label) => list.length ? list.map((u) => `<div class="note"><a href="#/@${esc(u.username)}">${avatar(u.display_name, '', u.avatar)}</a><div class="txt"><p><b>${esc(u.display_name)}</b></p><small>@${esc(u.username)}</small></div><button class="btn small ghost" data-un="${act}" data-u="${esc(u.username)}">${label}</button></div>`).join('') : '<p class="muted">No one.</p>';
    $('#blockedBox').innerHTML = rows(blocked, 'block', 'Unblock');
    $('#mutedBox').innerHTML = rows(muted, 'mute', 'Unmute');
    $$('[data-un]').forEach((b) => { b.onclick = async () => { try { await api(`/api/users/${b.dataset.u}/${b.dataset.un}`, { method: 'POST' }); b.closest('.note').remove(); } catch (err) { fail(err); } }; });
  }

  async function setSecurity(body, p) {
    body.innerHTML = `<div class="card"><h2>Email</h2><p>${esc(p.email)} ${p.email_verified ? '<span class="pill ok">Verified</span>' : '<span class="pill bad">Not verified</span>'}</p>
        ${p.email_verified ? '<p class="muted">You can use this address to reset your password.</p>' : '<p class="muted">Confirm your email so you can reset your password if you forget it.</p><button class="btn ghost" id="sendVerify">Send confirmation email</button>'}</div>
      <h2>Two-factor sign-in</h2><div class="card" id="tfaBox"></div>
      <h2>Password</h2><div class="card"><form id="pwForm">${pwField('current', 'Current password', 'current-password')}
        ${pwField('new', 'New password', 'new-password', { meter: true, hint: 'Changing it signs you out on every other device.' })}<p class="err" id="pwErr"></p><button class="btn grad">Change password</button></form></div>
      <h2>Where you're signed in</h2><div class="card"><div class="devices" id="devices"><p class="muted">Loading…</p></div>
        <div class="chips"><button class="btn ghost" id="logoutBtn">Sign out</button><button class="btn ghost" id="othersBtn">Sign out all other devices</button></div></div>`;
    if ($('#sendVerify')) $('#sendVerify').onclick = async () => {
      try { const r = await api('/api/auth/verify/send', { method: 'POST' }); toast(r.dev_mode ? 'No email service is set up, so the email was printed in the server terminal.' : 'Sent! Check your inbox.'); } catch (err) { fail(err); }
    };
    const tfa = $('#tfaBox');
    const paintTfa = (on) => {
      tfa.innerHTML = on
        ? `<p><span class="pill ok">On</span> Signing in needs your password and a code from your authenticator app.</p><form id="tfOff">${pwField('password', 'Password', 'current-password')}<label class="field"><span>Code from your app (or a recovery code)</span><input name="code" class="mono" autocomplete="one-time-code" maxlength="12" required></label><p class="err" id="tfOffErr"></p><button class="btn danger">Turn off two-factor</button></form>`
        : `<p class="muted">Protect your account with a code from an authenticator app (Google Authenticator, Microsoft Authenticator, 1Password, Authy…) whenever you sign in.</p><button class="btn grad" id="tfOn">Set up two-factor</button>`;
      if ($('#tfOn')) $('#tfOn').onclick = setupTfa;
      if ($('#tfOff')) $('#tfOff').onsubmit = async (e) => {
        e.preventDefault();
        try { await api('/api/me/2fa/disable', { method: 'POST', body: Object.fromEntries(new FormData(e.target)) }); toast('Two-factor sign-in is off'); paintTfa(false); } catch (err) { $('#tfOffErr').textContent = err.message; }
      };
    };
    const setupTfa = async () => {
      let s;
      try { s = await api('/api/me/2fa/setup', { method: 'POST' }); } catch (err) { fail(err); return; }
      let qr = '';
      try { const q = window.qrcode(0, 'M'); q.addData(s.uri); q.make(); qr = q.createSvgTag({ cellSize: 5, margin: 2, scalable: true }); } catch { /* show the key instead */ }
      tfa.innerHTML = `<ol class="steps"><li>Open your authenticator app and scan this code:<div class="qr">${qr}</div>
        <small>Can't scan? Enter this key: <code class="mono">${esc(s.secret.replace(/(.{4})/g, '$1 ').trim())}</code></small></li>
        <li>Type the 6-digit code it shows:<form id="tfEn" class="share-row"><input name="code" class="input mono big-code" inputmode="numeric" autocomplete="one-time-code" maxlength="6" required><button class="btn grad">Turn on</button></form><p class="err" id="tfEnErr"></p></li></ol>`;
      $('#tfEn').onsubmit = async (e) => {
        e.preventDefault();
        try {
          const r = await api('/api/me/2fa/enable', { method: 'POST', body: { code: e.target.code.value } });
          tfa.innerHTML = `<p><span class="pill ok">On</span> Two-factor sign-in is on. Other devices were signed out.</p>
            <div class="note-box"><b>Save these recovery codes somewhere safe.</b> Each one works once if you lose your phone. They won't be shown again.
            <pre class="codes">${r.recovery_codes.map(esc).join('\n')}</pre><button class="btn small ghost" id="copyCodes">Copy codes</button></div><button class="btn ghost" id="tfDone">I've saved them</button>`;
          $('#copyCodes').onclick = async () => { try { await navigator.clipboard.writeText(r.recovery_codes.join('\n')); toast('Copied'); } catch { /* select manually */ } };
          $('#tfDone').onclick = () => paintTfa(true);
        } catch (err) { $('#tfEnErr').textContent = err.message; }
      };
    };
    paintTfa(p.totp_enabled);
    $('#pwForm').onsubmit = async (e) => {
      e.preventDefault();
      try { await api('/api/auth/password', { method: 'POST', body: Object.fromEntries(new FormData(e.target)) }); e.target.reset(); $('#pwErr').textContent = ''; toast('Password changed. Other devices were signed out.'); loadDevices(); } catch (err) { $('#pwErr').textContent = err.message; }
    };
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
    $('#othersBtn').onclick = async () => { try { const r = await api('/api/me/sessions/revoke', { method: 'POST', body: { id: 'others' } }); toast(`Signed out ${r.signed_out} other device${r.signed_out === 1 ? '' : 's'}`); loadDevices(); } catch (err) { fail(err); } };
    $('#logoutBtn').onclick = async () => {
      try { await api('/api/auth/logout', { method: 'POST' }); } catch { /* signed out anyway */ }
      AX.me = null; AX.csrf = '';
      AX.renderChrome();
      toast('Signed out');
      location.hash = '#/';
    };
  }

  function setVerification(body, p) {
    const req = p.request;
    const status = p.verified
      ? `<p class="vf-line">${check(p.verified)} Your channel has a <b>${p.verified === 'business' ? 'gold business' : 'blue personal'}</b> checkmark.</p>`
      : req && req.status === 'open'
        ? `<p class="vf-line">Your request for a <b>${req.kind === 'business' ? 'gold business' : 'blue personal'}</b> checkmark is waiting for review.</p><button class="btn ghost small" id="cancelVf">Cancel request</button>`
        : req && req.status === 'denied' ? '<p class="muted">Your last request wasn\'t approved. You can send a new one with more detail.</p>' : '';
    const canRequest = !(req && req.status === 'open');
    body.innerHTML = `<div class="card"><h2>Verification</h2>
      <div class="vf-legend"><span>${check('personal')} <b>Blue</b>: verified personal account</span><span>${check('business')} <b>Gold</b>: verified business account</span></div>${status}
      ${canRequest ? `<form id="vfForm"><p class="muted">${p.verified ? 'Need the other kind? ' : ''}Ask the Axiom team to confirm this channel is really you or your business.${p.email_verified ? '' : ' <b>Confirm your email first</b> (Sign-in &amp; security) so we can reach you.'}</p>
        <div class="vf-kinds">
          <label class="vf-kind"><input type="radio" name="kind" value="personal" ${p.verified === 'personal' ? 'disabled' : 'checked'}><span>${check('personal')}<b>Personal</b><small>A real person: creator, artist, public figure.</small></span></label>
          <label class="vf-kind"><input type="radio" name="kind" value="business" ${p.verified === 'personal' ? 'checked' : ''} ${p.verified === 'business' ? 'disabled' : ''}><span>${check('business')}<b>Business</b><small>A company, brand, shop or organization.</small></span></label></div>
        <label class="field"><span>Who are you?</span><textarea name="note" rows="3" maxlength="500" placeholder="Your real name or business name, and where people can confirm it (website, other social accounts)."></textarea></label>
        <p class="err" id="vfErr"></p><button class="btn grad">Request verification</button></form>` : ''}</div>`;
    if ($('#vfForm')) $('#vfForm').onsubmit = async (e) => {
      e.preventDefault();
      try { await api('/api/me/verification', { method: 'POST', body: Object.fromEntries(new FormData(e.target)) }); toast('Request sent. An admin will review it.'); AX.route(); } catch (err) { $('#vfErr').textContent = err.message; }
    };
    if ($('#cancelVf')) $('#cancelVf').onclick = async () => { try { await api('/api/me/verification', { method: 'DELETE' }); AX.route(); } catch (err) { fail(err); } };
  }

  function setAccount(body) {
    body.innerHTML = AX.me.owner ? '<div class="card"><h2>Owner account</h2><p class="muted">@' + esc(AX.me.username) + ' is the site owner. It is always an admin and can\'t be suspended, demoted or deleted.</p></div>' : `
      <div class="card danger-zone"><h2>Delete account</h2><p class="muted">Permanently deletes your channel, videos, playlists, messages, likes, comments and follows. This can't be undone.</p>
        <form id="delForm">${pwField('password', 'Enter your password to confirm', 'current-password')}<p class="err" id="delErr"></p><button class="btn danger">Delete my account</button></form></div>`;
    if ($('#delForm')) $('#delForm').onsubmit = async (e) => {
      e.preventDefault();
      const password = new FormData(e.target).get('password');
      if (!(await confirmBox({ title: 'Delete your account?', text: 'Your channel and everything on it will be gone for good.', ok: 'Delete forever', danger: true }))) return;
      try { await api('/api/me/delete', { method: 'POST', body: { password } }); AX.me = null; AX.csrf = ''; AX.renderChrome(); toast('Your account was deleted'); location.hash = '#/'; } catch (err) { $('#delErr').textContent = err.message; }
    };
  }

  // ---------- links from emails ----------
  AX.viewVerify = async (view, params) => {
    view.innerHTML = '<div class="empty"><p>Confirming…</p></div>';
    try {
      await api('/api/auth/verify', { method: 'POST', body: { token: params.get('token') || '' } });
      if (AX.me) await AX.loadMe();
      view.innerHTML = emptyState(I.check, 'Email confirmed', 'Thanks! You can now reset your password by email if you ever need to.', '<a class="btn grad" href="#/">Go to Axiom</a>');
    } catch (err) { view.innerHTML = emptyState(I.lock, 'Link didn\'t work', err.message, '<a class="btn grad" href="#/settings/security">Send a new one</a>'); }
  };

  AX.viewReset = (view, params) => {
    view.innerHTML = `<div class="page narrow"><div class="card"><h1>Choose a new password</h1>
      <form id="rsForm">${pwField('password', 'New password', 'new-password', { meter: true, hint: 'At least 10 characters. A short phrase works well.' })}
      <p class="err" id="rsErr"></p><button class="btn grad wide">Save new password</button></form></div></div>`;
    $('#rsForm').onsubmit = async (e) => {
      e.preventDefault();
      try {
        await api('/api/auth/reset', { method: 'POST', body: { token: params.get('token') || '', password: e.target.password.value } });
        view.innerHTML = emptyState(I.check, 'Password changed', 'You\'ve been signed out everywhere. Sign in with your new password.', '<button class="btn grad" data-auth="login">Sign in</button>');
      } catch (err) { $('#rsErr').textContent = err.message; }
    };
  };

  void store; void closeModal;
}

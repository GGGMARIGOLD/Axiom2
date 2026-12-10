// Channel posts: text updates with up to 4 images.
'use strict';
{
  const AX = window.AX;
  const { $, $$, esc, fmt, ago, avatar, check, richText, I, api, fail, toast, openModal, closeModal, confirmBox, needAuth } = AX;
  const MAX = 4;

  // Resize to at most 1600 px and re-encode as JPEG in the browser. This also drops EXIF (GPS) data.
  function shrink(file) {
    return new Promise((resolve, reject) => {
      const url = URL.createObjectURL(file);
      const img = new Image();
      img.onload = () => {
        const k = Math.min(1, 1600 / Math.max(img.naturalWidth, img.naturalHeight));
        const c = document.createElement('canvas');
        c.width = Math.round(img.naturalWidth * k);
        c.height = Math.round(img.naturalHeight * k);
        const ctx = c.getContext('2d');
        ctx.fillStyle = '#000';
        ctx.fillRect(0, 0, c.width, c.height);
        ctx.drawImage(img, 0, 0, c.width, c.height);
        URL.revokeObjectURL(url);
        c.toBlob((b) => (b ? resolve(b) : reject(new Error('Could not read that image'))), 'image/jpeg', 0.88);
      };
      img.onerror = () => { URL.revokeObjectURL(url); reject(new Error(`“${file.name}” couldn't be opened. Use JPEG, PNG or WebP.`)); };
      img.src = url;
    });
  }

  AX.shrinkImage = shrink;

  function pollHtml(p) {
    const q = p.poll;
    if (!q) return '';
    const pct = (n) => (q.total ? Math.round((n / q.total) * 100) : 0);
    return `<div class="poll ${q.show_results ? 'shown' : ''}" data-poll="${p.id}">${q.options.map((o, i) => (q.show_results
      ? `<button class="poll-opt res ${q.voted === i ? 'mine' : ''}" data-vote="${i}"><i data-w="${pct(o.votes) / 100}"></i><span>${esc(o.text)}</span><b>${pct(o.votes)}%</b></button>`
      : `<button class="poll-opt" data-vote="${i}"><span>${esc(o.text)}</span></button>`)).join('')}
      <small class="muted">${fmt(q.total)} vote${q.total === 1 ? '' : 's'}${q.show_results && q.voted >= 0 ? ' · tap another option to change your vote' : q.show_results ? '' : ' · results show after you vote'}</small></div>`;
  }

  const postHtml = (p, label = '') => `<article class="pcard" data-post="${p.id}">${label}
      <header class="pc-head"><a href="#/@${esc(p.author.username)}">${avatar(p.author.display_name, '', p.author.avatar)}</a>
        <div class="pc-who"><a href="#/@${esc(p.author.username)}"><b>${esc(p.author.display_name)}${check(p.author.verified)}</b></a><small>@${esc(p.author.username)} · ${ago(p.created_at)}</small></div>
        ${p.can_delete ? `<button class="icon-btn" data-pmore="${p.id}" aria-label="Post options">${I.more}</button>` : ''}</header>
      ${p.body ? `<p class="pc-body">${richText(p.body)}</p>` : ''}
      ${p.images.length ? `<div class="pimgs n${p.images.length}">${p.images.map((src, i) => `<button class="pimg" data-lb="${p.id}" data-i="${i}" aria-label="Open image ${i + 1}"><img src="${esc(src)}" alt="" loading="lazy"></button>`).join('')}</div>` : ''}
      ${pollHtml(p)}
      <footer class="pc-foot"><button class="pc-like ${p.liked ? 'on' : ''}" data-plike="${p.id}" aria-label="Like post">${I.heart}<span>${p.likes ? fmt(p.likes) : 'Like'}</span></button>
        <button class="pc-like" data-pcomments="${p.id}" aria-label="Comments">${I.chat}<span data-n="${p.comments}">${fmt(p.comments)}</span></button>
        ${p.author.username === (AX.me && AX.me.username) ? '' : `<button class="pc-like ${p.reposted ? 'on rp' : ''}" data-prepost="${p.id}" aria-label="Repost">${I.repost}<span>${p.reposts ? fmt(p.reposts) : 'Repost'}</span></button>`}</footer>
    </article>`;

  const posts = new Map();
  const paintBars = (root) => $$('[data-w]', root).forEach((i) => { i.style.width = Math.round(+i.dataset.w * 100) + '%'; });

  AX.postHtml = (p, label) => { posts.set(String(p.id), p); return postHtml(p, label); };
  AX.paintPosts = paintBars;
  AX.renderPostList = (box, list, empty) => {
    box.innerHTML = list.length ? list.map((p) => AX.postHtml(p)).join('') : empty;
    paintBars(box);
  };

  AX.renderPosts = async (box, u) => {
    box.innerHTML = `${u.is_me ? `<form class="card composer" id="composer">
        <div class="cp-row">${avatar(AX.me.display_name, '', AX.me.avatar)}
          <textarea name="body" rows="3" maxlength="1000" placeholder="Share an update with your followers… add #tags and @mentions"></textarea></div>
        <div class="cp-thumbs" id="cpThumbs"></div>
        <div class="cp-poll" id="cpPoll" hidden><div id="cpOpts"></div><button type="button" class="btn small ghost" id="cpAddOpt">+ Add option</button></div>
        <div class="cp-bar"><label class="btn small ghost cp-add">${I.film} Add images<input type="file" id="cpFiles" accept="image/*" multiple hidden></label>
          <button type="button" class="btn small ghost" id="cpPollBtn">${I.poll} Poll</button>
          <small class="muted" id="cpCount">0 / 1000</small><span class="grow"></span><p class="err" id="cpErr"></p><button class="btn grad" id="cpPost">Post</button></div>
      </form>` : ''}<div class="plist" id="plist"><p class="muted">Loading…</p></div>`;
    const load = async () => {
      let d;
      try { d = await api(`/api/users/${encodeURIComponent(u.username)}/posts`); } catch (err) { $('#plist').innerHTML = `<p class="err">${esc(err.message)}</p>`; return; }
      AX.renderPostList($('#plist'), d.posts,
        AX.emptyState(I.chat, 'No posts yet', u.is_me ? 'Share an update, a photo, a poll or a sneak peek. Posts show up here on your channel.' : `@${u.username} hasn't posted anything yet.`));
    };
    await load();
    if (!u.is_me) return;

    const files = [];
    const paint = () => {
      $('#cpThumbs').innerHTML = files.map((f, i) => `<span class="cp-thumb"><img src="${f.url}" alt=""><button type="button" data-rm="${i}" aria-label="Remove image">×</button></span>`).join('');
      $('.cp-add').classList.toggle('disabled', files.length >= MAX);
    };
    let opts = null; // null = no poll
    const paintOpts = () => {
      $('#cpPoll').hidden = !opts;
      $('#cpPollBtn').classList.toggle('on', !!opts);
      if (!opts) return;
      $('#cpOpts').innerHTML = opts.map((o, i) => `<div class="cp-opt"><input class="input" maxlength="60" data-opt="${i}" placeholder="Option ${i + 1}" value="${esc(o)}">${opts.length > 2 ? `<button type="button" class="icon-btn" data-rmopt="${i}" aria-label="Remove option">×</button>` : ''}</div>`).join('');
      $('#cpAddOpt').hidden = opts.length >= 4;
    };
    $('#cpPollBtn').onclick = () => { opts = opts ? null : ['', '']; paintOpts(); if (opts) $('[data-opt="0"]').focus(); };
    $('#cpAddOpt').onclick = () => { if (opts.length < 4) { opts.push(''); paintOpts(); $(`[data-opt="${opts.length - 1}"]`).focus(); } };
    $('#cpOpts').oninput = (e) => { if (e.target.dataset.opt) opts[+e.target.dataset.opt] = e.target.value; };
    $('#cpOpts').onclick = (e) => { const b = e.target.closest('[data-rmopt]'); if (b) { opts.splice(+b.dataset.rmopt, 1); paintOpts(); } };
    $('#composer').body.oninput = (e) => { $('#cpCount').textContent = `${e.target.value.length} / 1000`; };
    $('#cpFiles').onchange = async (e) => {
      $('#cpErr').textContent = '';
      for (const f of [...e.target.files]) {
        if (files.length >= MAX) { $('#cpErr').textContent = 'Up to 4 images per post.'; break; }
        try { const blob = await shrink(f); files.push({ blob, url: URL.createObjectURL(blob) }); } catch (err) { $('#cpErr').textContent = err.message; }
      }
      e.target.value = '';
      paint();
    };
    $('#cpThumbs').onclick = (e) => {
      const b = e.target.closest('[data-rm]');
      if (!b) return;
      URL.revokeObjectURL(files[+b.dataset.rm].url);
      files.splice(+b.dataset.rm, 1);
      paint();
    };
    $('#composer').onsubmit = async (e) => {
      e.preventDefault();
      const body = e.target.body.value.trim();
      if (!body && !files.length) { $('#cpErr').textContent = 'Write something or add an image.'; return; }
      const pollOpts = opts ? opts.map((o) => o.trim()).filter(Boolean) : [];
      if (opts && pollOpts.length < 2) { $('#cpErr').textContent = 'A poll needs at least 2 options.'; return; }
      if (opts && !body) { $('#cpErr').textContent = 'Write your poll question in the text box.'; return; }
      const fd = new FormData();
      fd.append('body', body);
      if (pollOpts.length) fd.append('poll', JSON.stringify(pollOpts));
      files.forEach((f, i) => fd.append('image' + i, f.blob, `image${i}.jpg`));
      $('#cpPost').disabled = true;
      try {
        await api('/api/posts', { method: 'POST', form: fd });
        e.target.reset();
        files.splice(0).forEach((f) => URL.revokeObjectURL(f.url));
        paint();
        opts = null; paintOpts();
        $('#cpCount').textContent = '0 / 1000';
        toast('Posted!');
        await load();
      } catch (err) { $('#cpErr').textContent = err.message; }
      $('#cpPost').disabled = false;
    };
  };

  function lightbox(p, i) {
    openModal(`<div class="lb"><img id="lbImg" src="${esc(p.images[i])}" alt="">
      ${p.images.length > 1 ? `<button class="lb-nav prev" aria-label="Previous image"><svg viewBox="0 0 24 24"><path d="M15.4 7.4 14 6l-6 6 6 6 1.4-1.4L10.8 12z"/></svg></button><button class="lb-nav next" aria-label="Next image"><svg viewBox="0 0 24 24"><path d="M8.6 16.6 10 18l6-6-6-6-1.4 1.4 4.6 4.6z"/></svg></button><span class="lb-count" id="lbCount">${i + 1} / ${p.images.length}</span>` : ''}</div>`, null, true);
    $('#modalCard').classList.add('lb-card');
    const show = (n) => { i = (n + p.images.length) % p.images.length; $('#lbImg').src = p.images[i]; $('#lbCount').textContent = `${i + 1} / ${p.images.length}`; };
    if ($('.lb-nav.prev')) { $('.lb-nav.prev').onclick = () => show(i - 1); $('.lb-nav.next').onclick = () => show(i + 1); }
    const key = (e) => {
      if ($('#modal').hidden) { document.removeEventListener('keydown', key); return; }
      if (e.key === 'ArrowLeft' && p.images.length > 1) show(i - 1);
      if (e.key === 'ArrowRight' && p.images.length > 1) show(i + 1);
    };
    document.addEventListener('keydown', key);
  }

  document.addEventListener('click', async (e) => {
    const lb = e.target.closest('[data-lb]');
    if (lb) { const p = posts.get(lb.dataset.lb); if (p) lightbox(p, +lb.dataset.i); return; }
    const like = e.target.closest('[data-plike]');
    if (like) {
      if (needAuth()) return;
      try {
        const r = await api(`/api/posts/${like.dataset.plike}/like`, { method: 'POST' });
        like.classList.toggle('on', r.liked);
        $('span', like).textContent = r.likes ? fmt(r.likes) : 'Like';
      } catch (err) { fail(err); }
      return;
    }
    const vote = e.target.closest('[data-vote]');
    if (vote) {
      if (needAuth()) return;
      const box = vote.closest('[data-poll]'), id = box.dataset.poll;
      try {
        const p = await api(`/api/posts/${id}/vote`, { method: 'POST', body: { option: +vote.dataset.vote } });
        posts.set(String(id), p);
        box.outerHTML = pollHtml(p);
        $$(`[data-poll="${id}"]`).forEach(paintBars);
      } catch (err) { fail(err); }
      return;
    }
    const pc = e.target.closest('[data-pcomments]');
    if (pc) { AX.openDrawer(pc.dataset.pcomments, 'post'); return; }
    const rp = e.target.closest('[data-prepost]');
    if (rp) {
      if (needAuth()) return;
      try {
        const r = await api(`/api/posts/${rp.dataset.prepost}/repost`, { method: 'POST' });
        const p = posts.get(rp.dataset.prepost);
        if (p) { p.reposted = r.reposted; p.reposts = Math.max(0, p.reposts + (r.reposted ? 1 : -1)); }
        $$(`[data-prepost="${rp.dataset.prepost}"]`).forEach((b) => { b.classList.toggle('on', r.reposted); b.classList.toggle('rp', r.reposted); $('span', b).textContent = p && p.reposts ? fmt(p.reposts) : 'Repost'; });
        toast(r.reposted ? 'Reposted to your channel' : 'Repost removed');
      } catch (err) { fail(err); }
      return;
    }
    const more = e.target.closest('[data-pmore]');
    if (more) {
      const id = more.dataset.pmore;
      openModal(`<h2>Post options</h2><div class="menu"><button data-m="del" class="danger-txt">${I.trash} Delete post</button></div>`);
      $('[data-m="del"]').onclick = async () => {
        closeModal();
        if (!(await confirmBox({ title: 'Delete this post?', text: 'It and its images will be removed for everyone. This can\'t be undone.', ok: 'Delete', danger: true }))) return;
        try { await api(`/api/posts/${id}`, { method: 'DELETE' }); $(`[data-post="${id}"]`).remove(); toast('Post deleted'); } catch (err) { fail(err); }
      };
    }
  });

  void $$;
}

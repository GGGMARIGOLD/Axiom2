// Creator tools: the upload studio (text overlays, thumbnail, schedule, sounds, duets) and analytics.
'use strict';
{
  const AX = window.AX;
  const { $, $$, esc, fmt, ago, when, avatar, check, I, api, fail, toast, emptyState, areaChart } = AX;

  // ---------- Upload studio ----------
  AX.viewUpload = async (view, params) => {
    if (!AX.me) {
      view.innerHTML = emptyState(I.upload, 'Sign in to upload', 'You need an account to post videos.', '<button class="btn grad" data-auth="login">Sign in</button>');
      return;
    }
    const soundId = +params.get('sound') || 0, duetId = +params.get('duet') || 0;
    let extra = '';
    try {
      if (soundId) { const s = await api('/api/sounds/' + soundId); extra = `<div class="using">${I.note}<span>Using sound <b>${esc(s.name)}</b>. It replaces your video's audio.</span><a href="#/upload" class="btn small ghost">Remove</a></div>`; }
      if (duetId) { const v = await api('/api/videos/' + duetId); extra = `<div class="using">${I.duet}<span>Duet with <b>@${esc(v.author.username)}</b>${check(v.author.verified)}. Your video plays side by side with theirs.</span><a href="#/upload" class="btn small ghost">Remove</a></div>`; }
    } catch { extra = '<div class="using warn">That sound or video isn\'t available any more.</div>'; }
    const minLocal = new Date(Date.now() + 10 * 60000 - new Date().getTimezoneOffset() * 60000).toISOString().slice(0, 16);
    view.innerHTML = `<div class="page"><h1>Upload</h1>${extra}
      <div class="upload">
        <div class="up-left">
          <label class="drop" id="drop"><input type="file" id="file" accept="video/*,.mp4,.mov,.m4v,.webm,.mkv" hidden>
            <span class="drop-txt">${I.upload}<b>Choose a video</b><span class="muted">or drag and drop it here<br>MP4, MOV, WebM or MKV · up to 2 GB and 1 hour<br>Under 3 min → Short (vertical looks best)<br>3 min or longer → Video (16:9 looks best)</span></span>
            <div class="ovl" id="prevOvl"></div></label>
          <p class="muted small center" id="prevHint" hidden>Click the preview to play or pause.</p>
        </div>
        <div class="up-right">
          <div class="card"><h2>Details <span class="kind-pill" id="kindPill" hidden></span></h2>
            <label class="field" id="titleField" hidden><span>Title</span><input class="input" id="vtitle" maxlength="100" placeholder="Give your video a title people will click"><small id="titleCount">0 / 100</small></label>
            <label class="field"><span id="capLbl">Caption</span><textarea id="cap" rows="3" maxlength="300" placeholder="Describe your video. Add #tags and @mentions."></textarea><small id="capCount">0 / 300</small></label>
            <p class="muted small" id="chapHint" hidden>Add chapters by putting timestamps on their own lines, starting at 0:00. For example “0:00 Intro”, “1:45 Setup”, “6:30 Results”.</p>
            <label class="field"><span>Who can comment</span><select id="cmode"><option value="everyone">Everyone</option><option value="followers">Only followers</option><option value="off">No one</option></select></label></div>

          <div class="card"><h2>Text on video</h2><p class="muted small">Words that pop up while your video plays. Use the preview to find the right moments.</p>
            <div id="ovlList"></div><button type="button" class="btn small ghost" id="addOvl">+ Add text</button></div>

          <div class="card"><h2>Thumbnail</h2><p class="muted small">The frame people see on your channel and in search.</p>
            <input type="range" id="thumbT" min="0" max="10" step="0.05" value="0.5" disabled aria-label="Thumbnail time"><small class="muted" id="thumbLbl">Choose a video first</small></div>

          <div class="card"><h2>When to post</h2>
            <div class="radios">
              <label><input type="radio" name="when" value="published" checked> Post now</label>
              <label><input type="radio" name="when" value="draft"> Save as draft <small class="muted">(only you can see it)</small></label>
              <label><input type="radio" name="when" value="scheduled"> Schedule for later</label></div>
            <input type="datetime-local" class="input" id="schedAt" min="${minLocal}" hidden>
          </div>
          <div id="prog" hidden><div class="bar"><i id="progBar"></i></div><small class="muted" id="progTxt"></small></div>
          <p class="err" id="upErr"></p>
          <button class="btn grad wide big" id="postBtn" disabled>Post</button>
          <ul class="rules"><li>Only upload videos you made or have the rights to share.</li><li>No nudity, graphic violence, harassment or hate.</li><li>Location and camera details are removed from your video.</li></ul>
        </div>
      </div></div>`;

    let file = null, pv = null, length = 0;
    const setKind = () => {
      const long = length >= 180;
      $('#kindPill').hidden = !length;
      $('#kindPill').textContent = long ? `Video · ${AX.dur(length)}` : `Short · ${AX.dur(length)}`;
      $('#kindPill').classList.toggle('long', long);
      $('#titleField').hidden = !long;
      $('#drop').classList.toggle('long', long);
      $('#chapHint').hidden = !long;
      $('#capLbl').textContent = long ? 'Description' : 'Caption';
      $('#cap').maxLength = long ? 5000 : 300;
      $('#cap').rows = long ? 8 : 3;
      $('#cap').placeholder = long ? 'Tell viewers about your video. Add chapters, links, #tags and @mentions.' : 'Describe your video. Add #tags and @mentions.';
      $('#capCount').textContent = `${$('#cap').value.length} / ${$('#cap').maxLength}`;
      $('#duetNote') && ($('#duetNote').hidden = !long);
    };
    $('#vtitle').oninput = () => { $('#titleCount').textContent = `${$('#vtitle').value.length} / 100`; };
    const overlays = [];
    const drop = $('#drop');
    const paintOvl = () => {
      $('#ovlList').innerHTML = overlays.map((o, i) => `<div class="ovl-row" data-i="${i}">
        <input class="input" data-k="text" maxlength="80" placeholder="Text" value="${esc(o.text)}">
        <div class="ovl-times"><label>From <input class="input" type="number" min="0" step="0.1" data-k="start" value="${o.start}"></label><button type="button" class="btn small ghost" data-now="start">Now</button>
          <label>to <input class="input" type="number" min="0" step="0.1" data-k="end" value="${o.end}"></label><button type="button" class="btn small ghost" data-now="end">Now</button></div>
        <div class="ovl-times"><select class="input" data-k="pos"><option value="top">Top</option><option value="middle">Middle</option><option value="bottom">Bottom</option></select>
          <select class="input" data-k="style"><option value="plain">Plain</option><option value="box">Dark box</option><option value="blue">Blue</option></select>
          <button type="button" class="btn small danger" data-del="${i}">Remove</button></div></div>`).join('');
      $$('.ovl-row').forEach((r) => {
        const o = overlays[+r.dataset.i];
        $('[data-k="pos"]', r).value = o.pos;
        $('[data-k="style"]', r).value = o.style;
      });
    };
    $('#ovlList').addEventListener('input', (e) => {
      const r = e.target.closest('.ovl-row');
      if (!r) return;
      const o = overlays[+r.dataset.i], k = e.target.dataset.k;
      o[k] = k === 'start' || k === 'end' ? +e.target.value : e.target.value;
    });
    $('#ovlList').addEventListener('click', (e) => {
      const r = e.target.closest('.ovl-row');
      if (!r) return;
      if (e.target.dataset.del !== undefined) { overlays.splice(+e.target.dataset.del, 1); paintOvl(); }
      if (e.target.dataset.now && pv) { overlays[+r.dataset.i][e.target.dataset.now] = Math.round(pv.currentTime * 10) / 10; paintOvl(); }
    });
    $('#addOvl').onclick = () => {
      const t = pv ? Math.round(pv.currentTime * 10) / 10 : 0;
      overlays.push({ text: '', start: t, end: Math.round((t + 3) * 10) / 10, pos: 'middle', style: 'box' });
      paintOvl();
      $$('.ovl-row [data-k="text"]').pop().focus();
    };
    // Live overlay preview while the chosen video plays.
    const prevTick = () => {
      if (!document.body.contains(drop)) return;
      requestAnimationFrame(prevTick);
      if (!pv) return;
      const t = pv.currentTime, box = $('#prevOvl');
      const show = overlays.filter((o) => o.text && t >= o.start && t < o.end);
      const key = show.map((o) => o.text + o.pos + o.style).join('|');
      if (box.dataset.key === key) return;
      box.dataset.key = key;
      box.replaceChildren(...show.map((o) => { const s = document.createElement('span'); s.className = `otext ${o.pos} ${o.style}`; s.textContent = o.text; return s; }));
    };
    requestAnimationFrame(prevTick);

    const pick = (f) => {
      $('#upErr').textContent = '';
      if (!f) return;
      const okExt = /\.(mp4|mov|m4v|webm|mkv)$/i.test(f.name);
      if (!(f.type.startsWith('video/') || okExt)) { $('#upErr').textContent = `“${f.name}” isn't a video. Choose an MP4, MOV, WebM or MKV file.`; return; }
      if (f.size > 2048 * 1024 * 1024) { $('#upErr').textContent = `That video is ${(f.size / 1073741824).toFixed(1)} GB. The limit is 2 GB.`; return; }
      file = f;
      if (pv) { URL.revokeObjectURL(pv.src); pv.remove(); }
      pv = document.createElement('video');
      pv.src = URL.createObjectURL(f); pv.muted = true; pv.loop = true; pv.autoplay = true; pv.playsInline = true;
      pv.addEventListener('loadedmetadata', () => {
        $('#thumbT').max = pv.duration; $('#thumbT').disabled = false; $('#thumbLbl').textContent = 'Drag to choose the frame';
        length = Number.isFinite(pv.duration) ? pv.duration : 0;
        if (length > 3600) $('#upErr').textContent = 'Videos can be up to 1 hour. Only the first hour will be kept.';
        if (length >= 180 && (soundId || duetId)) $('#upErr').textContent = 'Sounds and duets are for Shorts (under 3 minutes). Remove them or pick a shorter clip.';
        setKind();
      });
      drop.insertBefore(pv, $('#prevOvl'));
      drop.classList.add('has');
      $('#prevHint').hidden = false;
      $('#postBtn').disabled = false;
    };
    $('#file').onchange = (e) => pick(e.target.files[0]);
    drop.addEventListener('click', (e) => { if (pv && e.target === pv) { e.preventDefault(); pv.paused ? pv.play() : pv.pause(); } });
    drop.ondragover = (e) => { e.preventDefault(); drop.classList.add('over'); };
    drop.ondragleave = () => drop.classList.remove('over');
    drop.ondrop = (e) => { e.preventDefault(); drop.classList.remove('over'); pick(e.dataTransfer.files[0]); };
    $('#thumbT').oninput = (e) => { if (pv) { pv.pause(); pv.currentTime = +e.target.value; } $('#thumbLbl').textContent = `Frame at ${(+e.target.value).toFixed(1)} s`; };
    $('#cap').oninput = () => { $('#capCount').textContent = `${$('#cap').value.length} / ${$('#cap').maxLength}`; };
    const label = { published: 'Post', draft: 'Save draft', scheduled: 'Schedule' };
    $$('[name="when"]').forEach((r) => { r.onchange = () => { $('#schedAt').hidden = r.value !== 'scheduled' || !r.checked; $('#postBtn').textContent = label[$('[name="when"]:checked').value]; }; });

    $('#postBtn').onclick = () => {
      if (!file) return;
      const status = $('[name="when"]:checked').value;
      const fd = new FormData();
      if (length >= 180 && !$('#vtitle').value.trim()) { $('#upErr').textContent = 'Give your video a title.'; $('#vtitle').focus(); return; }
      // Text fields go first so the server can read them before the big file part.
      fd.append('title', length >= 180 ? $('#vtitle').value : '');
      if (length) fd.append('duration', length.toFixed(2));
      fd.append('caption', $('#cap').value);
      fd.append('comments_mode', $('#cmode').value);
      fd.append('status', status);
      if (status === 'scheduled') {
        const t = Date.parse($('#schedAt').value);
        if (!t) { $('#upErr').textContent = 'Pick a date and time to schedule.'; return; }
        fd.append('publish_at', Math.floor(t / 1000));
      }
      const ov = overlays.filter((o) => o.text.trim());
      if (ov.some((o) => !(o.end > o.start))) { $('#upErr').textContent = 'Each text needs an end time after its start time.'; return; }
      fd.append('overlays', JSON.stringify(ov));
      fd.append('thumb_at', $('#thumbT').value);
      if (soundId) fd.append('sound_id', soundId);
      if (duetId) fd.append('duet_of', duetId);
      fd.append('file', file);
      const xhr = new XMLHttpRequest();
      xhr.open('POST', '/api/videos');
      xhr.setRequestHeader('X-CSRF-Token', AX.csrf);
      $('#prog').hidden = false;
      $('#postBtn').disabled = true;
      $('#upErr').textContent = '';
      xhr.upload.onprogress = (e) => {
        if (!e.lengthComputable) return;
        const p = Math.round((e.loaded / e.total) * 100);
        $('#progBar').style.width = p + '%';
        const mb = (n) => (n / 1048576).toFixed(n > 1e8 ? 0 : 1);
        $('#progTxt').textContent = p < 100 ? `Uploading… ${p}% (${mb(e.loaded)} of ${mb(e.total)} MB). Keep this tab open.` : 'Finishing upload…';
      };
      xhr.onload = () => {
        let d = {};
        try { d = JSON.parse(xhr.responseText); } catch { /* ignore */ }
        if (xhr.status === 201) {
          toast(d.processing ? 'Uploaded! We\'re processing it now. You can keep browsing.' : status === 'draft' ? 'Draft saved. Only you can see it.' : status === 'scheduled' ? 'Scheduled!' : 'Posted!');
          location.hash = '#/v/' + d.id;
          return;
        }
        $('#upErr').textContent = d.error || (xhr.status === 401 ? 'Your session ended. Sign in again, then retry.' : xhr.status === 413 ? 'That file is too large for the server.'
          : xhr.status === 502 || xhr.status === 504 ? 'The connection timed out while uploading. Try a shorter or smaller video.' : `Upload failed (error ${xhr.status}).`);
        if (xhr.status === 401) AX.openAuth('login');
        $('#postBtn').disabled = false; $('#prog').hidden = true;
      };
      xhr.onerror = () => { $('#upErr').textContent = 'Network error. Try again.'; $('#postBtn').disabled = false; $('#prog').hidden = true; };
      xhr.send(fd);
    };
  };

  // ---------- Creator studio (analytics + drafts) ----------
  AX.viewStudio = async (view, params) => {
    if (!AX.me) { view.innerHTML = emptyState(I.chart, 'Sign in to see your stats', '', '<button class="btn grad" data-auth="login">Sign in</button>'); return; }
    const days = [7, 30, 90].includes(+params.get('days')) ? +params.get('days') : 30;
    view.innerHTML = '<div class="page"><div class="empty"><p>Loading…</p></div></div>';
    let a;
    try { a = await api('/api/me/analytics?days=' + days); } catch (err) { fail(err); return; }
    const t = a.totals;
    const pending = a.videos.filter((v) => v.status !== 'published');
    const pct = (x) => Math.round(x * 100) + '%';
    view.innerHTML = `<div class="page"><section class="hero slim"><div><p class="eyebrow">Studio</p><h1>How your channel is doing</h1>
      <div class="chips">${[7, 30, 90].map((d) => `<a class="chip ${d === days ? 'on' : ''}" href="#/studio?days=${d}">Last ${d} days</a>`).join('')}</div></div>
      <a class="btn grad" href="#/upload">${I.upload} Upload</a></section>
      <div class="kpis">
        <div class="kpi"><span>Views</span><b>${fmt(t.views_period)}</b><small>${fmt(t.views)} all time</small></div>
        <div class="kpi"><span>New followers</span><b>${fmt(t.followers_period)}</b><small>${fmt(t.followers)} total</small></div>
        <div class="kpi"><span>Likes</span><b>${fmt(t.likes_period)}</b><small>${fmt(t.likes)} all time</small></div>
        <div class="kpi"><span>Watch time</span><b>${t.watch_hours < 10 ? t.watch_hours.toFixed(1) : fmt(Math.round(t.watch_hours))} h</b><small>${fmt(t.videos)} videos · ${fmt(t.comments)} comments</small></div></div>
      <div class="charts">
        <div class="card"><h2>Views</h2><div class="chart" id="chViews"></div></div>
        <div class="card"><h2>New followers</h2><div class="chart" id="chFol"></div></div>
        <div class="card"><h2>Likes</h2><div class="chart" id="chLikes"></div></div></div>
      ${pending.length ? `<h2>Drafts &amp; scheduled</h2><div class="tbl-wrap"><table><thead><tr><th>Video</th><th>Caption</th><th>Status</th><th></th></tr></thead><tbody>
        ${pending.map((v) => `<tr><td><a class="thumb" href="#/v/${v.id}">${v.poster ? `<img src="${esc(v.poster)}" alt="">` : ''}</a></td><td class="cap-cell">${esc(v.caption) || '<span class="muted">No caption</span>'}</td>
          <td>${v.status === 'draft' ? '<span class="pill">Draft</span>' : `<span class="pill adm">Scheduled · ${esc(when(v.publish_at))}</span>`}</td>
          <td><div class="btns"><button class="btn small grad" data-pub="${v.id}">Publish now</button></div></td></tr>`).join('')}</tbody></table></div>` : ''}
      <h2>Your videos</h2>${a.videos.length ? `<div class="tbl-wrap"><table><thead><tr><th>Video</th><th>Caption</th><th class="num">Views</th><th class="num">Likes</th><th class="num">Comments</th><th class="num">Saves</th><th class="num">Avg. watch</th><th class="num">Watched to end</th><th>Posted</th></tr></thead><tbody>
        ${a.videos.filter((v) => v.status === 'published' || v.publish_at * 1000 <= Date.now()).map((v) => `<tr><td><a class="thumb" href="#/v/${v.id}">${v.poster ? `<img src="${esc(v.poster)}" alt="">` : ''}</a></td>
          <td class="cap-cell">${esc(v.caption) || '<span class="muted">No caption</span>'}</td><td class="num">${fmt(v.views)}</td><td class="num">${fmt(v.likes)}</td><td class="num">${fmt(v.comments)}</td><td class="num">${fmt(v.saves)}</td>
          <td class="num">${v.avg_watch.toFixed(1)} s</td><td class="num"><span class="meterbar"><i data-w="${v.completion}"></i></span> ${pct(v.completion)}</td><td class="nowrap">${ago(v.created_at)}</td></tr>`).join('')}</tbody></table></div>`
        : '<p class="muted">Post your first video to start seeing stats.</p>'}</div>`;
    $$('[data-w]').forEach((i) => { i.style.width = Math.round(+i.dataset.w * 100) + '%'; }); // CSP forbids inline style attributes
    areaChart($('#chViews'), a.views, { label: 'Views per day' });
    areaChart($('#chFol'), a.followers, { label: 'New followers per day' });
    areaChart($('#chLikes'), a.likes, { label: 'Likes per day' });
    $$('[data-pub]').forEach((b) => { b.onclick = async () => { try { await api(`/api/videos/${b.dataset.pub}/publish`, { method: 'POST', body: { status: 'published' } }); toast('Published!'); AX.route(); } catch (err) { fail(err); } }; });
    void avatar;
  };
}

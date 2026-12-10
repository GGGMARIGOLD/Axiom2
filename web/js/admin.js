// Admin panel: overview, analytics, users, verification, reports, videos, announcement, audit log.
'use strict';
{
  const AX = window.AX;
  const { $, $$, esc, fmt, ago, date, avatar, check, I, api, fail, toast, confirmBox, emptyState, areaChart } = AX;
  AX.viewAdmin = async function viewAdmin(view, section) {
    if (!AX.me || AX.me.role !== 'admin') {
      view.innerHTML = emptyState(I.lock, 'Admins only', 'You need an admin account to open this page.', AX.me ? '' : '<button class="btn grad" data-auth="login">Sign in</button>');
      return;
    }
    const tabs = [['', 'Overview'], ['analytics', 'Analytics'], ['users', 'Users'], ['verification', 'Verification'], ['reports', 'Reports'], ['videos', 'Videos'], ['announce', 'Announcement'], ['audit', 'Audit log']];
    view.innerHTML = `<div class="page"><h1>Admin</h1>
      <div class="tabs admin-tabs">${tabs.map(([k, n]) => `<a href="#/admin${k ? '/' + k : ''}" class="${section === k ? 'on' : ''}">${n}</a>`).join('')}</div>
      <div id="adm"><p class="muted">Loading…</p></div></div>`;
    const box = $('#adm');
    try {
      if (section === '') await adminOverview(box);
      else if (section === 'users') await adminUsers(box, '');
      else if (section === 'reports') await adminReports(box, 'open');
      else if (section === 'verification') await adminVerifications(box, 'open');
      else if (section === 'analytics') await adminAnalytics(box, 30);
      else if (section === 'announce') await adminAnnounce(box);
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
      <p class="chips">${s.open_reports ? '<a class="btn grad" href="#/admin/reports">Review open reports</a>' : ''}${s.open_verifications ? '<a class="btn grad" href="#/admin/verification">Review verification requests</a>' : ''}</p>`;
  }

  async function adminUsers(box, q) {
    const { users } = await api('/api/admin/users?q=' + encodeURIComponent(q));
    box.innerHTML = `<form class="toolbar" id="uSearch"><input class="input" name="q" placeholder="Search username or email" value="${esc(q)}"><button class="btn ghost">Search</button><span class="muted">${users.length} shown</span></form>
      <div class="tbl-wrap"><table><thead><tr><th>User</th><th>Email</th><th>Joined</th><th>Last sign-in</th><th class="num">Videos</th><th>Checkmark</th><th>Role</th><th>Status</th><th></th></tr></thead><tbody>
      ${users.map((u) => {
        const self = u.id === AX.me.id;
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
    const label = { set_announcement: 'Posted announcement', clear_announcement: 'Removed announcement', verify_personal: 'Gave blue checkmark', verify_business: 'Gave gold checkmark', unverify: 'Removed checkmark', deny_verification: 'Denied verification', suspend_user: 'Suspended', restore_user: 'Restored', set_role_admin: 'Made admin', set_role_user: 'Removed admin', delete_video: 'Deleted video', delete_comment: 'Deleted comment', report_dismissed: 'Dismissed', report_actioned: 'Actioned', report_open: 'Reopened' };
    box.innerHTML = `<p class="muted">Every admin action is recorded here and can't be edited from the site.</p>
      <div class="tbl-wrap"><table><thead><tr><th>When</th><th>Admin</th><th>Action</th><th>Target</th></tr></thead><tbody>
      ${entries.map((a) => `<tr><td class="nowrap">${new Date(a.created_at * 1000).toLocaleString()}</td><td>@${esc(a.admin)}</td><td>${esc(label[a.action] || a.action)}</td><td>${esc(a.target)}</td></tr>`).join('')
        || '<tr><td colspan="4" class="muted">No admin actions yet.</td></tr>'}</tbody></table></div>`;
  }


  async function adminAnalytics(box, days) {
    const a = await api('/api/admin/analytics?days=' + days);
    const sum = (arr) => arr.reduce((t, p) => t + p.n, 0);
    box.innerHTML = `<div class="toolbar">${[7, 30, 90].map((d) => `<button class="chip ${d === days ? 'on' : ''}" data-days="${d}">Last ${d} days</button>`).join('')}</div>
      <div class="kpis"><div class="kpi"><span>Sign-ups</span><b>${fmt(sum(a.signups))}</b></div><div class="kpi"><span>Uploads</span><b>${fmt(sum(a.uploads))}</b></div>
        <div class="kpi"><span>Views</span><b>${fmt(sum(a.views))}</b></div><div class="kpi"><span>Sign-ins</span><b>${fmt(sum(a.signins))}</b></div></div>
      <div class="charts"><div class="card"><h2>Sign-ups</h2><div class="chart" id="aSign"></div></div><div class="card"><h2>Uploads</h2><div class="chart" id="aUp"></div></div>
        <div class="card"><h2>Views</h2><div class="chart" id="aViews"></div></div><div class="card"><h2>People signing in</h2><div class="chart" id="aIn"></div></div></div>
      <h2>Top creators</h2><div class="tbl-wrap"><table><thead><tr><th>Creator</th><th class="num">Followers</th><th class="num">Views</th></tr></thead><tbody>
      ${a.top_creators.map((c) => `<tr><td><a class="person-cell" href="#/@${esc(c.username)}">${avatar(c.display_name, 'sm', c.avatar)}<span><b>${esc(c.display_name)}${check(c.verified)}</b><br><small class="muted">@${esc(c.username)}</small></span></a></td><td class="num">${fmt(c.followers)}</td><td class="num">${fmt(c.views)}</td></tr>`).join('')}</tbody></table></div>`;
    areaChart($('#aSign'), a.signups, { label: 'Sign-ups per day' });
    areaChart($('#aUp'), a.uploads, { label: 'Uploads per day' });
    areaChart($('#aViews'), a.views, { label: 'Views per day' });
    areaChart($('#aIn'), a.signins, { label: 'People signing in per day' });
    $$('[data-days]', box).forEach((b) => { b.onclick = () => adminAnalytics(box, +b.dataset.days).catch(fail); });
  }

  async function adminAnnounce(box) {
    const { announcement: a } = await api('/api/announcement');
    box.innerHTML = `<div class="card form-col"><h2>Site announcement</h2><p class="muted">A banner shown at the top of every page until each person dismisses it. Posting a new one shows it to everyone again.</p>
      <form id="annForm"><label class="field"><span>Message</span><textarea name="text" rows="2" maxlength="280" placeholder="e.g. New: duets and sounds are here!">${esc(a ? a.text : '')}</textarea></label>
      <div class="two"><label class="field"><span>Style</span><select name="level"><option value="info">Blue (info)</option><option value="success">Green (good news)</option><option value="warning">Amber (warning)</option></select></label>
      <label class="field"><span>Link (optional)</span><input name="link" maxlength="200" placeholder="https://… or #/discover" value="${esc(a ? a.link : '')}"></label></div>
      <p class="err" id="annErr"></p><div class="chips"><button class="btn grad">Post announcement</button>${a ? '<button type="button" class="btn ghost" id="annClear">Remove banner</button>' : ''}</div></form></div>`;
    if (a) $('[name="level"]', box).value = a.level;
    $('#annForm').onsubmit = async (e) => {
      e.preventDefault();
      try { await api('/api/admin/announcement', { method: 'PUT', body: Object.fromEntries(new FormData(e.target)) }); toast('Announcement posted'); AX.loadAnnouncement(); adminAnnounce(box); } catch (err) { $('#annErr').textContent = err.message; }
    };
    if ($('#annClear')) $('#annClear').onclick = async () => { try { await api('/api/admin/announcement', { method: 'PUT', body: { text: '' } }); toast('Banner removed'); AX.loadAnnouncement(); adminAnnounce(box); } catch (err) { fail(err); } };
  }
}

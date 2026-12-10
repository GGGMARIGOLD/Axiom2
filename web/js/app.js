// Router and start-up.
'use strict';
{
  const AX = window.AX;
  const { $, $$, emptyState, I } = AX;
  const view = $('#view');

  document.addEventListener('click', (e) => {
    const auth = e.target.closest('[data-auth]');
    if (auth) { e.preventDefault(); AX.openAuth(auth.dataset.auth); return; }
    if (e.target.closest('[data-close-modal]')) { AX.closeModal(); return; }
    if (e.target.closest('[data-close-drawer]')) AX.closeDrawer();
    if (e.target.closest('#verifyBar .x')) { AX.store.set('verifyDismissed', AX.me && AX.me.username); $('#verifyBar').hidden = true; }
  });

  document.addEventListener('keydown', (e) => {
    if (e.key === 'Escape') { if (!$('#modal').hidden) AX.closeModal(); else AX.closeDrawer(); return; }
    if (e.target.closest('input, textarea, select') || !$('#modal').hidden) return;
    if (e.ctrlKey || e.metaKey || e.altKey) return;
    if (e.key === '?') { e.preventDefault(); AX.showShortcuts(); return; }
    if (e.key === '/') { e.preventDefault(); $('#searchInput').focus(); return; }
    if (AX.lwKey(e)) return;
    const feed = $('#feed');
    if (e.key === 'm') { AX.toggleMute(); return; }
    if (!feed) return;
    if (e.key === 'ArrowDown' || e.key === 'j') { e.preventDefault(); feed.scrollBy({ top: feed.clientHeight, behavior: 'smooth' }); }
    if (e.key === 'ArrowUp' || e.key === 'k') { e.preventDefault(); feed.scrollBy({ top: -feed.clientHeight, behavior: 'smooth' }); }
    if (e.key === ' ') { e.preventDefault(); const v = $('.post video:not([paused])'); const a = [...$$('#feed video')].find((x) => !x.paused) || null; if (a) a.pause(); else if (v) v.play(); }
    if (e.key === 'f') { const p = $('#feed .player'); if (p) p.requestFullscreen().catch(() => {}); }
  });

  $('#kbdHelp').onclick = () => AX.showShortcuts();
  $('#searchForm').addEventListener('submit', (e) => {
    e.preventDefault();
    const q = $('#searchInput').value.trim();
    location.hash = q ? '#/discover?q=' + encodeURIComponent(q) : '#/discover';
  });

  AX.route = async function route() {
    AX.cleanupPlayer();
    AX.stopMessages();
    const raw = location.hash.replace(/^#/, '') || '/';
    const [path, query = ''] = raw.split('?');
    const params = new URLSearchParams(query);
    const parts = path.split('/').filter(Boolean);
    const p0 = parts[0] || '';
    let nav = '';
    view.scrollTop = 0;
    view.classList.toggle('no-pad', p0 === 'shorts' || p0 === 'v' || p0 === 'messages');
    try {
      if (!p0) { nav = 'home'; await AX.viewHome(view); }
      else if (p0 === 'shorts') { nav = 'shorts'; await AX.viewFeed(view, 'foryou', 'short'); }
      else if (p0 === 'following') { nav = 'following'; await AX.viewFollowing(view, ['shorts', 'posts'].includes(parts[1]) ? parts[1] : 'videos'); }
      else if (p0 === 'history') { nav = 'history'; await AX.viewHistory(view); }
      else if (p0 === 'discover') { nav = 'discover'; await AX.viewDiscover(view, params); }
      else if (p0 === 'upload') { nav = 'upload'; await AX.viewUpload(view, params); }
      else if (p0 === 'studio') { nav = 'studio'; await AX.viewStudio(view, params); }
      else if (p0 === 'inbox') { nav = 'inbox'; await AX.viewInbox(view); }
      else if (p0 === 'messages') { nav = 'messages'; await AX.viewMessages(view, parts[1] ? decodeURIComponent(parts[1]) : ''); }
      else if (p0 === 'settings') { await AX.viewSettings(view, parts[1]); }
      else if (p0 === 'v' && /^\d+$/.test(parts[1] || '')) { await AX.viewWatch(view, parts[1]); }
      else if (p0 === 'sound' && /^\d+$/.test(parts[1] || '')) { await AX.viewSound(view, parts[1]); }
      else if (p0 === 'playlist' && /^\d+$/.test(parts[1] || '')) { await AX.viewPlaylist(view, parts[1]); }
      else if (p0 === 'verify') { await AX.viewVerify(view, params); }
      else if (p0 === 'reset') { AX.viewReset(view, params); }
      else if (p0 === 'admin') { nav = 'admin'; await AX.viewAdmin(view, parts[1] || ''); }
      else if (p0 === 'me') { if (AX.me) { location.hash = '#/@' + AX.me.username; return; } nav = 'home'; await AX.viewHome(view); AX.openAuth('login'); }
      else if (p0.startsWith('@')) { const u = decodeURIComponent(p0.slice(1)); nav = AX.me && u === AX.me.username ? 'profile' : ''; await AX.viewProfile(view, u, parts[1] || 'videos'); }
      else view.innerHTML = emptyState(I.film, 'Page not found', 'That link doesn\'t go anywhere.', '<a class="btn grad" href="#/">Back to Home</a>');
    } catch (err) {
      view.innerHTML = emptyState(I.film, 'Something went wrong', err.message || 'Try again in a moment.', '<a class="btn grad" href="#/">Back to Home</a>');
    }
    $$('#nav a').forEach((a) => a.classList.toggle('on', a.dataset.r === nav));
    if (p0 !== 'discover') $('#searchInput').value = '';
  };

  window.addEventListener('hashchange', AX.route);
  $('#year').textContent = new Date().getFullYear();
  AX.loadMe().then(AX.route);
  AX.loadAnnouncement();
}

// Puente entre PS Menu y la página de YouTube Music (dentro de Pear Desktop).
// PS Menu solo lo ejecuta en https://music.youtube.com. No lee contraseñas ni cookies.
(() => {
  if (location.protocol !== 'https:' || location.hostname !== 'music.youtube.com') return false;

  const $ = (s) => document.querySelector(s);
  const app = () => $('ytmusic-app');
  const player = () => $('#movie_player');
  const bar = () => $('ytmusic-player-bar');

  const text = (o) => {
    if (!o) return '';
    if (typeof o === 'string') return o;
    if (Array.isArray(o.runs)) return o.runs.map((r) => r.text).join('');
    return o.simpleText || '';
  };

  // Primer valor con esa clave, buscando en profundidad.
  const find = (o, key, depth = 0) => {
    if (!o || typeof o !== 'object' || depth > 14) return undefined;
    if (!Array.isArray(o) && o[key] !== undefined) return o[key];
    for (const k of Object.keys(o)) {
      const r = find(o[k], key, depth + 1);
      if (r !== undefined) return r;
    }
    return undefined;
  };

  // Todas las listas de miniaturas que haya dentro, en orden.
  const thumbLists = (o, out = [], depth = 0) => {
    if (!o || typeof o !== 'object' || depth > 14 || out.length >= 8) return out;
    for (const [key, value] of Object.entries(o)) {
      if (key === 'thumbnails' && Array.isArray(value)) out.push(value);
      else thumbLists(value, out, depth + 1);
    }
    return out;
  };

  // Solo los servidores de imágenes de los que PS Menu descarga.
  const IMAGE_HOST = /^https:\/\/[^/?#@:]+\.(googleusercontent\.com|ytimg\.com|ggpht\.com|gstatic\.com)\//;

  // Miniatura de unos "size" píxeles.
  const image = (o, size) => {
    for (const list of thumbLists(o)) {
      if (!list.length) continue;
      const pick = list.find((t) => (t.width || 0) >= size) || list[list.length - 1];
      let url = pick.url || '';
      if (url.startsWith('//')) url = 'https:' + url;
      if (IMAGE_HOST.test(url)) return url.replace(/=w\d+-h\d+/, `=w${size}-h${size}`);
    }
    return '';
  };

  const fromEndpoint = (ep) => {
    if (!ep) return null;
    const w = ep.watchEndpoint;
    if (w && w.videoId) return { v: w.videoId, p: w.playlistId || '' };
    const wp = ep.watchPlaylistEndpoint;
    if (wp && wp.playlistId) return { p: wp.playlistId };
    const b = ep.browseEndpoint;
    if (b && b.browseId) return { b: b.browseId };
    return null;
  };

  // Una canción, vídeo, álbum, artista o playlist de una lista o carrusel.
  const item = (wrapper) => {
    const two = wrapper.musicTwoRowItemRenderer;
    if (two) {
      const target = fromEndpoint(two.navigationEndpoint);
      const t = text(two.title);
      if (!target || !t) return null;
      return { t, s: text(two.subtitle), img: image(two.thumbnailRenderer, 226) || image(two, 226), ...target };
    }
    const row = wrapper.musicResponsiveListItemRenderer;
    if (row) {
      const cols = (row.flexColumns || []).map((c) => text(c.musicResponsiveListItemFlexColumnRenderer?.text));
      const t = cols[0];
      const watch = find(row.overlay, 'watchEndpoint') || find(row.flexColumns, 'watchEndpoint');
      const videoId = row.playlistItemData?.videoId || watch?.videoId;
      let target = null;
      if (videoId) target = { v: videoId, p: watch?.playlistId || '' };
      else target = fromEndpoint(row.navigationEndpoint);
      if (!target || !t) return null;
      return { t, s: cols.slice(1).filter(Boolean).join(' · '), img: image(row.thumbnail, 226) || image(row, 226), ...target };
    }
    return null;
  };

  const SHELVES = [
    'musicCarouselShelfRenderer',
    'musicImmersiveCarouselShelfRenderer',
    'musicShelfRenderer',
    'musicPlaylistShelfRenderer',
    'gridRenderer',
  ];

  const sections = (root) => {
    const out = [];
    const walk = (o, depth) => {
      if (!o || typeof o !== 'object' || depth > 30 || out.length >= 16) return;
      if (Array.isArray(o)) {
        for (const child of o) walk(child, depth + 1);
        return;
      }
      for (const [key, value] of Object.entries(o)) {
        if (SHELVES.includes(key)) {
          const title = text(find(value.header, 'title')) || text(value.title);
          const items = (value.contents || value.items || []).map(item).filter(Boolean).slice(0, 100);
          if (items.length) out.push({ title, items });
        } else {
          walk(value, depth + 1);
        }
      }
    };
    walk(root, 0);
    return out;
  };

  const loggedIn = () => !!(window.ytcfg && window.ytcfg.get && window.ytcfg.get('LOGGED_IN'));

  const fetchBrowse = (body) => app().networkManager.fetch('/browse', body);

  const browse = async (browseId, pages = 1) => {
    if (!app()?.networkManager) return { err: 'cargando' };
    let res = await fetchBrowse({ browseId });
    const out = sections(res);
    // El inicio llega en trozos: pide unos pocos más.
    for (let i = 1; i < pages; i++) {
      const token = find(res, 'nextContinuationData')?.continuation;
      if (!token) break;
      try {
        res = await fetchBrowse({ continuation: token });
      } catch {
        break;
      }
      out.push(...sections(res));
    }
    return { sections: out.slice(0, 16) };
  };

  const state = () => {
    const p = player();
    if (!p || !p.getPlayerResponse) return { ready: false, logged: loggedIn() };
    const d = p.getPlayerResponse()?.videoDetails;
    const b = bar();
    const st = p.getPlayerState();
    return {
      ready: true,
      logged: loggedIn(),
      playing: st === 1 || st === 3,
      title: d?.title || '',
      artist: (d?.author || '').replace(/ - Topic$/, ''),
      video: d?.videoId || '',
      list: p.getPlaylistId?.() || p.getVideoData?.()?.list || '',
      img: d ? image(d.thumbnail, 226) : '',
      time: Math.floor(p.getCurrentTime() || 0),
      dur: Math.floor(p.getDuration() || 0),
      volume: Math.round(p.getVolume()),
      muted: !!p.isMuted(),
      like: $('#like-button-renderer')?.getAttribute('like-status') || '',
      repeat: b?.getState?.()?.queue?.repeatMode || '',
    };
  };

  // Pone algo a sonar. Primero como lo haría un clic (sin recargar la página);
  // si a los 3 segundos no ha cambiado, abre la dirección normal.
  const play = (v, p) => {
    const before = player()?.getVideoData?.()?.video_id || '';
    const endpoint = v
      ? { watchEndpoint: { videoId: v, ...(p ? { playlistId: p } : {}) } }
      : { watchPlaylistEndpoint: { playlistId: p } };
    app()?.dispatchEvent(new CustomEvent('yt-navigate', { bubbles: true, composed: true, detail: { endpoint } }));
    setTimeout(() => {
      const now = player()?.getVideoData?.()?.video_id || '';
      const ok = v ? now === v : now !== before || location.search.includes(p);
      if (!ok) {
        const q = v ? `v=${encodeURIComponent(v)}${p ? `&list=${encodeURIComponent(p)}` : ''}` : `list=${encodeURIComponent(p)}`;
        location.assign(`/watch?${q}`);
      } else {
        player()?.playVideo?.();
      }
    }, 3000);
    return { ok: true };
  };

  const toggle = () => {
    const p = player();
    if (!p) return { err: 'cargando' };
    const st = p.getPlayerState();
    if (st === 1 || st === 3) p.pauseVideo();
    else p.playVideo();
    return { ok: true };
  };

  const click = (selector) => {
    const el = $(selector);
    if (!el) return { err: 'sin_boton' };
    el.click();
    return { ok: true };
  };

  const like = () => {
    const r = $('#like-button-renderer');
    if (!r) return { err: 'sin_boton' };
    const button = r.querySelector('#button-shape-like button');
    if (button) button.click();
    else r.updateLikeStatus?.(r.getAttribute('like-status') === 'LIKE' ? 'INDIFFERENT' : 'LIKE');
    return { ok: true };
  };

  const shuffle = () => {
    const q = bar()?.queue;
    if (!q?.shuffle) return { err: 'sin_boton' };
    q.shuffle();
    return { ok: true };
  };

  const repeat = () => {
    const b = bar();
    if (!b?.onRepeatButtonClick) return { err: 'sin_boton' };
    b.onRepeatButtonClick();
    return { ok: true };
  };

  const volume = (value) => {
    const v = Math.max(0, Math.min(100, Math.round(value)));
    bar()?.updateVolume?.(v);
    const p = player();
    p?.setVolume?.(v);
    if (v > 0) p?.unMute?.();
    return { ok: true };
  };

  const queue = () => {
    const items = $('#queue')?.queue?.getItems?.() || [];
    const all = items.map((it, index) => {
      const r = it.playlistPanelVideoRenderer
        || it.playlistPanelVideoWrapperRenderer?.primaryRenderer?.playlistPanelVideoRenderer;
      if (!r) return null;
      return {
        t: text(r.title),
        s: text(r.shortBylineText || r.longBylineText),
        img: image(r.thumbnail, 120),
        v: r.videoId,
        sel: !!r.selected,
        i: index,
      };
    }).filter(Boolean);
    const current = Math.max(0, all.findIndex((x) => x.sel));
    return { items: all.slice(Math.max(0, current - 1), current + 40) };
  };

  const jump = (index) => {
    const q = $('#queue');
    if (!q?.dispatch) return { err: 'sin_cola' };
    q.dispatch({ type: 'SET_INDEX', payload: index });
    setTimeout(() => player()?.playVideo?.(), 300);
    return { ok: true };
  };

  window.__psmenu = {
    version: 1,
    state,
    home: () => browse('FEmusic_home', 3),
    charts: () => browse('FEmusic_charts'),
    library: () => browse('FEmusic_liked_playlists'),
    open: (id) => browse(id),
    play,
    toggle,
    next: () => click('.next-button.ytmusic-player-bar'),
    prev: () => click('.previous-button.ytmusic-player-bar'),
    like,
    shuffle,
    repeat,
    volume,
    queue,
    jump,
  };
  return true;
})()
